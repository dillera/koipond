/* Koi Pond for AGA Amigas: a koi pond in a Japanese garden at midday.
 * Nothing to do; click the water to scatter food. 0-9 set how many koi
 * there are (they come and go by the stream), S turns the sound on and
 * off, I shows who made it and the versions, H lists the keys, Esc or
 * the right button leaves.
 *
 * Four Exec tasks share the work:
 *   main    the Workbench process: screen, window, input, shutdown
 *   koi.sim fixed 50 Hz simulation, publishes world snapshots
 *   koi.paint  draws each snapshot into a chunky frame, converts the
 *          changed tiles to planar and flips the screen buffers
 *   koi.light  per-frame palette: caustics, glints, fades
 *   koi.sound  the garden's sounds on Paula's four channels
 */
#include <string.h>
#include <exec/exec.h>
#include <exec/semaphores.h>
#include <intuition/intuition.h>
#include <intuition/screens.h>
#include <graphics/gfxbase.h>
#include <graphics/videocontrol.h>
#include <graphics/modeid.h>
#include <graphics/sprite.h>
#include <graphics/text.h>
#include <dos/dos.h>
#include <proto/exec.h>
#include <proto/intuition.h>
#include <proto/graphics.h>
#include <proto/dos.h>
#include <proto/timer.h>
#include <devices/timer.h>
#include <stdio.h>
#include <clib/alib_protos.h>
#include "koi.h"
#include "synth.h"

void sound_task(void);

struct IntuitionBase *IntuitionBase;
struct GfxBase *GfxBase;
struct Device *TimerBase;

static const char version[] __attribute__((used)) = "$VER: KoiPond 1.0 (21.11.2026)";

static struct Screen *scr;
static struct Window *win;
static struct ScreenBuffer *sb[2];
static UBYTE *planes[2][8];
static LONG bpr;
static int rows, yofs;
static UBYTE *frame, *above;
static UWORD *blank;

static struct SignalSemaphore worldLock, displayLock;
static World *worlds;                   /* two: sim fills one, paint reads the other */
static volatile int latest = -1, reading = -1;

static struct Task *mainTask;
static struct Task *volatile simTask, *volatile paintTask, *volatile lightTask, *volatile soundTask;
static BYTE sigSim = -1, sigPaint = -1, sigLight = -1, sigSound = -1;
static volatile BOOL fadeOut;

static ULONG rgb32[2 + 256 * 3];
static struct timerequest treq;

/* run from a Shell with STATS to have frame rate and costs printed */
static volatile ULONG frames, simTicks;
static BOOL stats;
static ULONG drawTime, c2pTime, simTime, efreq;

static ULONG eclock(void)
{
    struct EClockVal ev;
    efreq = ReadEClock(&ev);
    return ev.ev_lo;
}

extern ULONG (*scene_clock)(void);
extern ULONG scene_prof[6];
#define US(t) ((unsigned long)((t) / frames * 1000 / (efreq / 1000)))
static UBYTE rgb8[256 * 3];

/* The dragonflies share two body sprites and two wing sprites, each with
 * one buffer in chip RAM that dragon_sprites fills every frame, the
 * position words worked out from where MoveSprite put a sprite at 0,0. */
static struct SimpleSprite ss[2][2];
static UWORD *live[2][2];
static UWORD *spool;
static WORD hstart0, vstart0;           /* hardware position of 0,0 */
static struct cprlist *spriteList;
static BOOL dfOk;
static const UBYTE dfHw[2][2] = { { 2, 6 }, { 3, 7 } };   /* each pair's body, wings */

static BOOL make_sprites(void)
{
    int c, p;
    dragon_images();
    /* the buffers hold 16-pixel sprites, the width the hardware is fetching */
    if (GfxBase->SpriteWidth != 1)
        return FALSE;
    spool = (UWORD *)AllocMem(4 * DF_SWORDS * 2, MEMF_CHIP | MEMF_CLEAR);
    if (!spool)
        return FALSE;
    for (c = 0; c < 2; c++)
        for (p = 0; p < 2; p++) {
            live[c][p] = spool + DF_SWORDS * (c * 2 + p);
            ss[c][p].height = 16;
            if (GetSprite(&ss[c][p], dfHw[c][p]) < 0)
                return FALSE;
            ChangeSprite(&scr->ViewPort, &ss[c][p], (APTR)live[c][p]);
        }
    MoveSprite(&scr->ViewPort, &ss[0][0], 0, 0);
    vstart0 = (live[0][0][0] >> 8) | (live[0][0][1] & 4) << 6;
    hstart0 = (live[0][0][0] & 0xff) << 1 | (live[0][0][1] & 1);
    return TRUE;
}

static void free_sprites(void)
{
    int c, p;
    for (c = 0; c < 2; c++)
        for (p = 0; p < 2; p++)
            if (ss[c][p].num)
                FreeSprite(ss[c][p].num);
    if (spool)
        FreeMem(spool, 4 * DF_SWORDS * 2);
}

/* every frame: lay the dragonflies out on the sprites */
static void move_sprites(void)
{
    static Dragonfly at[DRAGONS];
    int d, n = 0;
    if (!dfOk)
        return;
    for (d = 0; d < DRAGONS; d++) {
        at[n] = *(Dragonfly *)&dragon[d];
        if (at[n].on)
            at[n++].y -= yofs;
    }
    ObtainSemaphore(&displayLock);
    /* a rebuilt display may have forgotten the buffers */
    if (GfxBase->ActiView && GfxBase->ActiView->LOFCprList != spriteList) {
        spriteList = GfxBase->ActiView->LOFCprList;
        for (d = 0; d < 4; d++)
            ChangeSprite(&scr->ViewPort, &ss[d >> 1][d & 1], (APTR)live[d >> 1][d & 1]);
    }
    dragon_sprites(at, n, live, hstart0, vstart0);
    ReleaseSemaphore(&displayLock);
}

/* ------------------------------------------------------------ tasks */

static void task_done(BYTE sig)
{
    /* the task ends inside Forbid, so main can't unload its code first */
    Forbid();
    Signal(mainTask, 1UL << sig);
}

static void sim_task(void)
{
    for (;;) {
        if (SetSignal(0, 0) & SIGBREAKF_CTRL_C)
            break;
        ULONG t0;
        WaitTOF();
        t0 = TimerBase ? eclock() : 0;
        sim_step();
        simTicks++;
        if (latest < 0) {
            int slot;
            ObtainSemaphore(&worldLock);
            for (slot = 0; slot == reading; slot++)
                ;
            ReleaseSemaphore(&worldLock);
            sim_snapshot(&worlds[slot]);
            ObtainSemaphore(&worldLock);
            latest = slot;
            ReleaseSemaphore(&worldLock);
            Signal(paintTask, SIGBREAKF_CTRL_F);
        }
        if (TimerBase)
            simTime += eclock() - t0;
    }
    task_done(sigSim);
}

static void paint_task(void)
{
    struct MsgPort *safe = CreateMsgPort();
    int cur = 1, full = 0;
    BOOL canDraw = TRUE;

    if (safe) {
        sb[0]->sb_DBufInfo->dbi_SafeMessage.mn_ReplyPort = safe;
        sb[1]->sb_DBufInfo->dbi_SafeMessage.mn_ReplyPort = safe;
    }
    while (safe) {
        ULONG sig = Wait(SIGBREAKF_CTRL_F | SIGBREAKF_CTRL_C);
        const UBYTE *tiles;
        if (sig & SIGBREAKF_CTRL_C)
            break;
        ObtainSemaphore(&worldLock);
        reading = latest;
        latest = -1;
        ReleaseSemaphore(&worldLock);
        if (reading < 0)
            continue;
        {
            ULONG t0 = TimerBase ? eclock() : 0;
            tiles = scene_render(&worlds[reading]);
            if (TimerBase)
                drawTime += eclock() - t0;
        }
        ObtainSemaphore(&worldLock);
        reading = -1;
        ReleaseSemaphore(&worldLock);

        while (!canDraw) {
            if (GetMsg(safe))
                canDraw = TRUE;
            else
                Wait(1UL << safe->mp_SigBit);
        }
        {
            ULONG t0 = TimerBase ? eclock() : 0;
            if (full) {
                c2p_full(frame, planes[cur], bpr, 8, yofs, rows);
                full--;
            } else {
                c2p_tiles(frame, planes[cur], bpr, 8, tiles, yofs, rows);
            }
            if (TimerBase)
                c2pTime += eclock() - t0;
            frames++;
        }
        ObtainSemaphore(&displayLock);
        if (ChangeScreenBuffer(scr, sb[cur])) {
            cur ^= 1;
            canDraw = FALSE;
        } else {
            full = 2;           /* this buffer wasn't shown: resend both */
        }
        ReleaseSemaphore(&displayLock);
    }
    if (safe) {
        while (!canDraw) {
            if (GetMsg(safe))
                canDraw = TRUE;
            else
                Wait(1UL << safe->mp_SigBit);
        }
        /* leave the screen's own bitmap showing, for CloseScreen */
        if (cur == 0) {
            ObtainSemaphore(&displayLock);
            if (ChangeScreenBuffer(scr, sb[0])) {
                while (!GetMsg(safe))
                    Wait(1UL << safe->mp_SigBit);
            }
            ReleaseSemaphore(&displayLock);
        }
        DeleteMsgPort(safe);
    }
    task_done(sigPaint);
}

static void load_palette(ULONG t, int fade)
{
    int first, n, i;
    ULONG *p = rgb32;
    n = light_compute(t, fade, rgb8, &first);
    *p++ = ((ULONG)n << 16) | first;
    for (i = 0; i < n * 3; i++)
        *p++ = rgb8[i] * 0x01010101UL;
    *p = 0;
    ObtainSemaphore(&displayLock);
    LoadRGB32(&scr->ViewPort, rgb32);
    ReleaseSemaphore(&displayLock);
}

static void light_task(void)
{
    ULONG t = 0;
    int fade = 0;
    for (;;) {
        WaitTOF();
        if (fadeOut) {
            fade -= 12;
            if (fade <= 0) {
                load_palette(t, 0);
                break;
            }
        } else if (fade < 256) {
            fade += 2;
        }
        load_palette(t++, fade > 256 ? 256 : fade);
        move_sprites();
    }
    task_done(sigLight);
}

static void sound_entry(void)
{
    sound_task();
    task_done(sigSound);
}

/* ------------------------------------------------------------ text */

static TextImg info, soundOff, soundOn, help, count[10], flies[DRAGONS + 1];

static const char helpText[] =
    "      Koi Pond keys\n"
    "\n"
    "click     scatter food\n"
    "0 - 9     how many koi\n"
    "Ctrl 1-4  dragonflies\n"
    "S         sound on or off\n"
    "I         app information\n"
    "H         this help\n"
    "Esc       leave";

/* text in the ROM's topaz 8, lines split at newlines (each centred, or
 * all to the left), as a 0/1 mask the painter can draw */
static BOOL make_text(TextImg *t, const char *s, BOOL centre)
{
    struct TextAttr ta;
    struct TextFont *tf;
    struct RastPort rp;
    struct BitMap *bm;
    int w = 0, h, x, y, lines = 1, lh;
    const char *p, *q;
    ta.ta_Name = (STRPTR)"topaz.font";
    ta.ta_YSize = 8;
    ta.ta_Style = 0;
    ta.ta_Flags = 0;
    if (!(tf = OpenFont(&ta)))
        return FALSE;
    InitRastPort(&rp);
    SetFont(&rp, tf);
    lh = tf->tf_YSize + 2;
    for (p = s; *p; p = *q ? q + 1 : q) {
        int lw;
        for (q = p; *q && *q != '\n'; q++)
            ;
        lw = TextLength(&rp, (STRPTR)p, q - p);
        if (lw > w)
            w = lw;
        if (*q)
            lines++;
    }
    h = lines == 1 ? tf->tf_YSize : lines * lh;
    bm = AllocBitMap(w + 16, h, 1, BMF_CLEAR, NULL);
    t->mask = (UBYTE *)AllocVec(w * h, MEMF_ANY);
    if (bm && t->mask) {
        int line = 0;
        rp.BitMap = bm;
        SetAPen(&rp, 1);
        SetDrMd(&rp, JAM1);
        for (p = s; *p; p = *q ? q + 1 : q, line++) {
            for (q = p; *q && *q != '\n'; q++)
                ;
            Move(&rp, centre ? (w - TextLength(&rp, (STRPTR)p, q - p)) / 2 : 0, line * lh + tf->tf_Baseline);
            Text(&rp, (STRPTR)p, q - p);
        }
        WaitBlit();
        for (y = 0; y < h; y++)
            for (x = 0; x < w; x++)
                t->mask[y * w + x] = (bm->Planes[0][y * bm->BytesPerRow + (x >> 3)] >> (7 - (x & 7))) & 1;
        t->w = w;
        t->h = h;
        t->x = (POND_W - w) / 2;
    }
    if (bm)
        FreeBitMap(bm);
    CloseFont(tf);
    return t->mask != NULL && bm != NULL;
}

static void free_text(TextImg *t)
{
    if (t->mask)
        FreeVec(t->mask);
    t->mask = NULL;
}

/* the info lines sit near the bottom; a note goes just above them if
 * they're up */
static void place_texts(void)
{
    int n;
    info.y = yofs + rows - 14 - (ABOUT_LINES - 1) * 10;
    soundOff.y = soundOn.y = scene_text[0] ? info.y - 12 : info.y;
    for (n = 0; n < 10; n++)
        count[n].y = soundOn.y;
    for (n = 1; n <= DRAGONS; n++)
        flies[n].y = soundOn.y;
    help.y = yofs + (rows - help.h) / 2 - 10;
    help.panel = 1;
}

static void note_text(TextImg *t, int *note)
{
    if (t->mask) {
        place_texts();
        scene_text[1] = t;
        *note = 20;
    }
}

/* ------------------------------------------------------------ setup */

static void tell(const char *what)
{
    struct EasyStruct es;
    es.es_StructSize = sizeof es;
    es.es_Flags = 0;
    es.es_Title = (UBYTE *)"Koi Pond";
    es.es_TextFormat = (UBYTE *)what;
    es.es_GadgetFormat = (UBYTE *)"OK";
    EasyRequestArgs(NULL, &es, NULL, NULL);
}

static BOOL open_display(void)
{
    int i, b;
    ULONG *black = (ULONG *)AllocVec(sizeof(ULONG) * (2 + 256 * 3), MEMF_CLEAR);
    if (!black)
        return FALSE;
    black[0] = 256L << 16;
    rows = GfxBase->NormalDisplayRows >= POND_H ? POND_H : GfxBase->NormalDisplayRows;
    yofs = (POND_H - rows) / 2;
    scr = OpenScreenTags(NULL,
                         SA_Width, POND_W, SA_Height, rows, SA_Depth, 8,
                         SA_DisplayID, LORES_KEY,
                         SA_Type, CUSTOMSCREEN, SA_Quiet, TRUE, SA_ShowTitle, FALSE,
                         SA_Draggable, FALSE, SA_Exclusive, TRUE,
                         SA_Colors32, (ULONG)black, SA_Title, (ULONG)"Koi Pond",
                         TAG_DONE);
    FreeVec(black);
    if (!scr)
        return FALSE;
    /* the pointer's colours: 33..35 are the creamy whites of the koi ramp */
    VideoControlTags(scr->ViewPort.ColorMap, VTAG_SPEVEN_BASE_SET, 32,
                     VTAG_SPODD_BASE_SET, 32, TAG_DONE);
    MakeScreen(scr);
    RethinkDisplay();

    win = OpenWindowTags(NULL, WA_CustomScreen, (ULONG)scr, WA_Left, 0, WA_Top, 0,
                         WA_Width, POND_W, WA_Height, rows, WA_Backdrop, TRUE,
                         WA_Borderless, TRUE, WA_Activate, TRUE, WA_RMBTrap, TRUE,
                         WA_SimpleRefresh, TRUE, WA_NoCareRefresh, TRUE,
                         WA_ReportMouse, TRUE,
                         WA_IDCMP, IDCMP_RAWKEY | IDCMP_MOUSEBUTTONS | IDCMP_MOUSEMOVE |
                                   IDCMP_INTUITICKS,
                         TAG_DONE);
    if (!win)
        return FALSE;
    blank = (UWORD *)AllocVec(16, MEMF_CHIP | MEMF_CLEAR);
    if (blank)
        SetPointer(win, blank, 1, 16, 0, 0);

    sb[0] = AllocScreenBuffer(scr, NULL, SB_SCREEN_BITMAP);
    sb[1] = AllocScreenBuffer(scr, NULL, SB_COPY_BITMAP);
    if (!sb[0] || !sb[1])
        return FALSE;
    bpr = sb[0]->sb_BitMap->BytesPerRow;
    for (b = 0; b < 2; b++) {
        if (sb[b]->sb_BitMap->Depth < 8 || sb[b]->sb_BitMap->BytesPerRow != bpr)
            return FALSE;
        for (i = 0; i < 8; i++)
            planes[b][i] = sb[b]->sb_BitMap->Planes[i];
        c2p_full(frame, planes[b], bpr, 8, yofs, rows);
    }
    return TRUE;
}

static void close_display(void)
{
    if (sb[1])
        FreeScreenBuffer(scr, sb[1]);
    if (sb[0])
        FreeScreenBuffer(scr, sb[0]);
    if (win)
        CloseWindow(win);
    if (scr)
        CloseScreen(scr);
    if (blank)
        FreeVec(blank);
}

static struct Task *spawn(const char *name, LONG pri, void (*fn)(void), ULONG stack)
{
    return CreateTask((STRPTR)name, pri, (APTR)fn, stack);
}

static void run(void)
{
    BOOL done = FALSE, sound = TRUE;
    int pointer = 0, note = 0;
    place_texts();
    while (!done) {
        ULONG sig = Wait((1UL << win->UserPort->mp_SigBit) | SIGBREAKF_CTRL_C);
        struct IntuiMessage *m;
        if (sig & SIGBREAKF_CTRL_C)
            done = TRUE;
        while ((m = (struct IntuiMessage *)GetMsg(win->UserPort))) {
            switch (m->Class) {
            case IDCMP_RAWKEY:
                if (m->Code == 0x45 && scene_text[2]) {             /* Esc closes help */
                    scene_text[2] = NULL;
                } else if (m->Code == 0x45 || m->Code == 0x10) {    /* Esc, Q */
                    done = TRUE;
                } else if (m->Code == 0x25 && help.mask) {         /* H */
                    place_texts();
                    scene_text[2] = scene_text[2] ? NULL : &help;
                } else if (m->Code == 0x21) {                      /* S */
                    sound = !sound;
                    sound_mute(!sound);
                    note_text(sound ? &soundOn : &soundOff, &note);
                } else if (m->Code == 0x17 && info.mask) {         /* I */
                    scene_text[0] = scene_text[0] ? NULL : &info;
                    place_texts();
                } else {
                    /* 0-9, on the main keys or the keypad: how many koi */
                    static const UBYTE pad[10] = { 0x0f, 0x1d, 0x1e, 0x1f, 0x2d, 0x2e, 0x2f,
                                                   0x3d, 0x3e, 0x3f };
                    int n;
                    for (n = 0; n < 10; n++)
                        if (m->Code == pad[n] || m->Code == (n ? n : 0x0a)) {
                            if (!(m->Qualifier & IEQUALIFIER_CONTROL)) {
                                sim_want(n);
                                note_text(&count[n], &note);
                            } else if (n >= 1 && n <= DRAGONS) {
                                dragon_want(n);
                                note_text(&flies[n], &note);
                            }
                        }
                }
                break;
            case IDCMP_MOUSEBUTTONS:
                if (m->Code == SELECTDOWN)
                    sim_feed(m->MouseX, m->MouseY + yofs);
                else if (m->Code == MENUDOWN)
                    done = TRUE;
                break;
            case IDCMP_MOUSEMOVE:
                if (!pointer && blank)
                    ClearPointer(win);
                pointer = 25;
                break;
            case IDCMP_INTUITICKS:
                if (pointer && --pointer == 0 && blank)
                    SetPointer(win, blank, 1, 16, 0, 0);
                if (note && --note == 0)
                    scene_text[1] = NULL;
                break;
            }
            ReplyMsg((struct Message *)m);
        }
    }
}

/* called by launch.c's main once it has found an AGA machine */
int koi_main(int argc, char **argv)
{
    int rc = 20;
    ULONG waitfor = 0;
    stats = argc > 1 && (argv[1][0] | 0x20) == 's';

    IntuitionBase = (struct IntuitionBase *)OpenLibrary((STRPTR)"intuition.library", 39);
    GfxBase = (struct GfxBase *)OpenLibrary((STRPTR)"graphics.library", 39);
    if (!IntuitionBase || !GfxBase)
        goto out;
    /* booted straight from a disk, nothing has run SetPatch to switch an
     * AGA machine out of ECS mode yet: ask for the best chips there are */
    if (!(GfxBase->ChipRevBits0 & GFXF_AA_ALICE))
        SetChipRev(SETCHIPREV_BEST);
    if (!(GfxBase->ChipRevBits0 & GFXF_AA_ALICE)) {
        tell("Koi Pond paints with the AGA chipset:\nit needs an A1200, A4000 or CD32.");
        goto out;
    }
    mainTask = FindTask(NULL);
    if (OpenDevice((STRPTR)TIMERNAME, UNIT_ECLOCK, (struct IORequest *)&treq, 0) == 0)
        TimerBase = treq.tr_node.io_Device;
    if (TimerBase && stats)
        scene_clock = eclock;
    frame = (UBYTE *)AllocVec(POND_W * POND_H, MEMF_ANY);
    above = (UBYTE *)AllocVec(POND_W * POND_H, MEMF_ANY);
    worlds = (World *)AllocVec(2 * sizeof(World), MEMF_ANY | MEMF_CLEAR);  /* one filling, one being drawn */
    sigSim = AllocSignal(-1);
    sigPaint = AllocSignal(-1);
    sigLight = AllocSignal(-1);
    sigSound = AllocSignal(-1);
    if (!frame || !above || !worlds || sigSim < 0 || sigPaint < 0 || sigLight < 0 || sigSound < 0)
        goto out;
    InitSemaphore(&worldLock);
    InitSemaphore(&displayLock);

    {
        struct DateStamp ds;
        DateStamp(&ds);
        /* STATS runs the same pond every time, so runs compare */
        sim_init(stats ? 1234 : (ULONG)ds.ds_Tick * 7919 + ds.ds_Minute);
        /* four koi; STATS keeps all nine, as the README's figures were measured */
        sim_set_count(stats ? MAX_KOI : 4);
    }
    scene_init(frame, above);
    if (!open_display()) {
        tell("Koi Pond couldn't open its 256-colour screen.");
        goto out;
    }

    dfOk = make_sprites();
    {
        char line[ABOUT_LINES][40], text[ABOUT_LINES * 40];
        int n;
        about_lines(line);
        strcpy(text, line[0]);
        for (n = 1; n < ABOUT_LINES; n++) {
            strcat(text, "\n");
            strcat(text, line[n]);
        }
        make_text(&info, text, TRUE);
    }
    make_text(&soundOff, "Sound off", FALSE);
    make_text(&soundOn, "Sound on", FALSE);
    make_text(&help, helpText, FALSE);
    {
        static char line[10][8] = { "No koi", "1 koi" };
        int n;
        for (n = 2; n < 10; n++) {
            strcpy(line[n], "0 koi");
            line[n][0] = '0' + n;
        }
        for (n = 0; n < 10; n++)
            make_text(&count[n], line[n], FALSE);
    }
    {
        static char line[DRAGONS + 1][16] = { "", "1 dragonfly" };
        int n;
        for (n = 2; n <= DRAGONS; n++) {
            strcpy(line[n], "0 dragonflies");
            line[n][0] = '0' + n;
        }
        for (n = 1; n <= DRAGONS; n++)
            make_text(&flies[n], line[n], FALSE);
    }
    lightTask = spawn("koi.light", 5, light_task, 4096);
    paintTask = spawn("koi.paint", -1, paint_task, 16384);
    simTask = spawn("koi.sim", 1, sim_task, 8192);
    if (!lightTask || !paintTask || !simTask)
        goto stop;
    /* it makes its samples at the painter's priority, then plays above */
    soundTask = spawn("koi.sound", -1, sound_entry, 4096);
    rc = 0;
    run();

stop:
    /* fade to black, then stop the painter and the simulation */
    if (lightTask) {
        fadeOut = TRUE;
        Wait(1UL << sigLight);
    }
    if (simTask) {
        waitfor |= 1UL << sigSim;
        Signal(simTask, SIGBREAKF_CTRL_C);
    }
    if (paintTask) {
        waitfor |= 1UL << sigPaint;
        Signal(paintTask, SIGBREAKF_CTRL_C);
    }
    if (soundTask) {
        waitfor |= 1UL << sigSound;
        Signal(soundTask, SIGBREAKF_CTRL_C);
    }
    while (waitfor)
        waitfor &= ~Wait(waitfor);
    simTask = paintTask = lightTask = soundTask = NULL;

out:
    scene_text[0] = scene_text[1] = scene_text[2] = NULL;
    free_text(&help);
    {
        int n;
        for (n = 0; n < 10; n++)
            free_text(&count[n]);
        for (n = 1; n <= DRAGONS; n++)
            free_text(&flies[n]);
    }
    free_text(&info);
    free_text(&soundOff);
    free_text(&soundOn);
    free_sprites();
    close_display();
    if (stats && simTicks && frames)
        printf("%lu frames in %lu ticks: %lu.%lu fps; paint %lu us, c2p %lu us a frame; "
               "sim %lu us a tick\n",
               (unsigned long)frames, (unsigned long)simTicks,
               (unsigned long)(frames * 50 / simTicks), (unsigned long)(frames * 500 / simTicks % 10),
               (unsigned long)(efreq ? drawTime / frames * 1000 / (efreq / 1000) : 0),
               (unsigned long)(efreq ? c2pTime / frames * 1000 / (efreq / 1000) : 0),
               (unsigned long)(efreq ? simTime / simTicks * 1000 / (efreq / 1000) : 0));
    if (stats && frames && efreq)
        printf("mark %lu, restore %lu, shadows %lu, koi %lu, surface %lu us a frame\n",
               US(scene_prof[0]), US(scene_prof[1]), US(scene_prof[2]), US(scene_prof[3]),
               US(scene_prof[4]));
    if (TimerBase)
        CloseDevice((struct IORequest *)&treq);
    if (sigSound >= 0) FreeSignal(sigSound);
    if (sigLight >= 0) FreeSignal(sigLight);
    if (sigPaint >= 0) FreeSignal(sigPaint);
    if (sigSim >= 0) FreeSignal(sigSim);
    if (worlds) FreeVec(worlds);
    if (above) FreeVec(above);
    if (frame) FreeVec(frame);
    if (GfxBase) CloseLibrary((struct Library *)GfxBase);
    if (IntuitionBase) CloseLibrary((struct Library *)IntuitionBase);
    return rc;
}

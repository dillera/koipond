/* Koi Pond for OCS/ECS Amigas (A500 and up, Kickstart 1.3 or later).
 *
 * A lores Extra Half-Brite screen, 64 colours, with a copper list that
 * reloads 14 palette entries every 8 rows (sliced EHB) so the garden
 * gets far more colours than the chipset shows at once. The koi are
 * drawn by the CPU and the blitter together (draw_ecs.c). The same five
 * tasks as the AGA version share the work:
 *   main      screen, window, input        koi.sim    50 Hz simulation
 *   koi.paint draws, flips the bitmaps     koi.light  shimmer, sprites
 *   koi.sound Paula
 * Keys as on AGA: click feeds, 0-9 koi, S sound, I credits, H help, Esc. */
#include <string.h>
#include <stdio.h>
#include <exec/exec.h>
#include <exec/semaphores.h>
#include <intuition/intuition.h>
#include <graphics/gfxbase.h>
#include <graphics/gfxmacros.h>
#include <graphics/copper.h>
#include <graphics/sprite.h>
#include <graphics/text.h>
#include <hardware/custom.h>
#include <dos/dos.h>
#include <proto/exec.h>
#include <proto/intuition.h>
#include <proto/graphics.h>
#include <proto/dos.h>
#include <clib/alib_protos.h>
#include "../koi.h"
#include "../synth.h"
#include "pond_ecs.h"
#include "draw_ecs.h"

struct IntuitionBase *IntuitionBase;
struct GfxBase *GfxBase;
extern struct ExecBase *SysBase;
extern struct Custom custom;
void sound_task(void);

static const char version[] __attribute__((used)) = "$VER: KoiPondECS 1.0 (21.11.2026)";

static struct Screen *scr;
static struct Window *win;
static struct BitMap bm[2];
static UBYTE *planes[2][ECS_DEPTH];
static int rows, yofs;
static UWORD *blank;
static struct TextFont *topaz;

#define MAXRECT 80
static Box rects[2][MAXRECT];
static int nrects[2];

static struct SignalSemaphore worldLock, displayLock;
static World *worlds;
static volatile int latest = -1, reading = -1;
static struct Task *mainTask;
static struct Task *volatile simTask, *volatile paintTask, *volatile lightTask, *volatile soundTask;
static BYTE sigSim = -1, sigPaint = -1, sigLight = -1, sigSound = -1;
static volatile ULONG frames, simTicks;
static BOOL stats;

/* what the painter overlays, set from the input loop */
static volatile BOOL showInfo, showHelp;
static const char *volatile note;

static const char *helpLines[] = {
    "      Koi Pond keys", "", "click  scatter food", "0 - 9  how many koi",
    "S      sound on or off", "I      who made it", "H      this help", "Esc    leave",
};
#define HELP_LINES (sizeof helpLines / sizeof helpLines[0])

/* ------------------------------------------------------------ tasks */

static void task_done(BYTE sig)
{
    Forbid();
    Signal(mainTask, 1UL << sig);
}

static void sim_task(void)
{
    while (!(SetSignal(0, 0) & SIGBREAKF_CTRL_C)) {
        WaitTOF();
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
            Signal((struct Task *)paintTask, SIGBREAKF_CTRL_F);
        }
    }
    task_done(sigSim);
}

static void add_rect(int b, const Box *r)
{
    if (r->x1 > r->x0 && nrects[b] < MAXRECT)
        rects[b][nrects[b]++] = *r;
}

static void text_at(struct RastPort *rp, int b, int x, int y, const char *s)
{
    int len = strlen(s);
    Box r;
    if (!len)
        return;
    SetAPen(rp, C_SUMI);
    Move(rp, x + 1, y + 1 + topaz->tf_Baseline);
    Text(rp, (STRPTR)s, len);
    SetAPen(rp, C_CREAM);
    Move(rp, x, y + topaz->tf_Baseline);
    Text(rp, (STRPTR)s, len);
    r.x0 = x;
    r.y0 = y;
    r.x1 = x + TextLength(rp, (STRPTR)s, len) + 2;
    r.y1 = y + topaz->tf_YSize + 2;
    add_rect(b, &r);
}

static void paint(const World *w, int b)
{
    UBYTE *const *dst = planes[b];
    Box kb[MAX_KOI], r;
    int i, bottom = yofs + rows - 14;
    struct RastPort rp;

    OwnBlitter();
    for (i = 0; i < nrects[b]; i++)
        blit_restore(dst, &rects[b][i]);
    nrects[b] = 0;
    WaitBlit();

    for (i = 0; i < w->nkoi; i++) {
        kb[i].x0 = kb[i].x1 = 0;
        ecs_shadow(dst, &w->koi[i], &kb[i]);
    }
    for (i = 0; i < DRAGONS; i++) {
        r.x0 = r.x1 = 0;
        ecs_dragon_shadow(dst, &w->df[i], &r);
        add_rect(b, &r);
    }
    for (i = 0; i < w->nkoi; i++)
        ecs_koi(dst, &w->koi[w->order[i]], &kb[w->order[i]]);
    WaitBlit();
    for (i = 0; i < w->nkoi; i++)
        add_rect(b, &kb[i]);
    for (i = 0; i < w->nflt; i++) {
        r.x0 = r.x1 = 0;
        ecs_floater(dst, &w->flt[i], &r);
        add_rect(b, &r);
    }
    for (i = 0; i < w->nrip; i++) {
        r.x0 = r.x1 = 0;
        ecs_ripple(dst, &w->rip[i], &r);
        add_rect(b, &r);
    }
    if (showHelp) {
        r.x0 = 64;
        r.x1 = 256;
        r.y0 = yofs + rows / 2 - 52;
        r.y1 = r.y0 + HELP_LINES * 10 + 12;
        blit_fill(dst[5], &r);
        add_rect(b, &r);
    }
    WaitBlit();
    DisownBlitter();

    if (topaz && (showInfo || showHelp || note)) {
        InitRastPort(&rp);
        rp.BitMap = &bm[b];
        SetFont(&rp, topaz);
        SetDrMd(&rp, JAM1);
        if (showInfo)
            text_at(&rp, b, (POND_W - 34 * 8) / 2, bottom, "Koi Pond Amiga by Diller 2026 GPL3");
        if (note)
            text_at(&rp, b, (POND_W - strlen(note) * 8) / 2, showInfo ? bottom - 12 : bottom, note);
        if (showHelp) {
            int y = yofs + rows / 2 - 46;
            for (i = 0; i < (int)HELP_LINES; i++, y += 10)
                text_at(&rp, b, 76, y, helpLines[i]);
        }
    }
}

static void paint_task(void)
{
    int back = 1;
    while (!(Wait(SIGBREAKF_CTRL_F | SIGBREAKF_CTRL_C) & SIGBREAKF_CTRL_C)) {
        ObtainSemaphore(&worldLock);
        reading = latest;
        latest = -1;
        ReleaseSemaphore(&worldLock);
        if (reading < 0)
            continue;
        paint(&worlds[reading], back);
        ObtainSemaphore(&worldLock);
        reading = -1;
        ReleaseSemaphore(&worldLock);
        /* show it, and wait for the frame so the old one is free to draw */
        ObtainSemaphore(&displayLock);
        scr->ViewPort.RasInfo->BitMap = &bm[back];
        ScrollVPort(&scr->ViewPort);
        ReleaseSemaphore(&displayLock);
        WaitTOF();
        back ^= 1;
        frames++;
    }
    task_done(sigPaint);
}

/* ------------------------------------------------------------ sprites */

static struct SimpleSprite ss[DRAGONS][2];
static UWORD *sdata[DRAGONS][DF_ANGLES][DF_FRAMES][2];
static UWORD *spool;
static BOOL sprites;
#define SWORDS (2 + 16 * 2 + 2)

static BOOL make_sprites(void)
{
    int d, a, f, p, y, n = 0;
    dragon_images();
    spool = (UWORD *)AllocMem(DRAGONS * DF_ANGLES * DF_FRAMES * 2 * SWORDS * 2, MEMF_CHIP | MEMF_CLEAR);
    if (!spool)
        return FALSE;
    for (d = 0; d < DRAGONS; d++)
        for (a = 0; a < DF_ANGLES; a++)
            for (f = 0; f < DF_FRAMES; f++)
                for (p = 0; p < 2; p++) {
                    UWORD *s = sdata[d][a][f][p] = spool + SWORDS * n++;
                    for (y = 0; y < 16; y++) {
                        s[2 + y * 2] = df_img[a][f][p][y][0];
                        s[3 + y * 2] = df_img[a][f][p][y][1];
                    }
                }
    /* bodies on sprites 2 and 3 (colours 21-23), wings on 4 and 5 (25-27) */
    for (d = 0; d < DRAGONS; d++)
        for (p = 0; p < 2; p++) {
            ss[d][p].height = 16;
            if (GetSprite(&ss[d][p], 2 + d + p * 2) < 0)
                return FALSE;
            ChangeSprite(&scr->ViewPort, &ss[d][p], (APTR)sdata[d][0][0][p]);
        }
    return TRUE;
}

static void free_sprites(void)
{
    int d, p;
    for (d = 0; d < DRAGONS; d++)
        for (p = 0; p < 2; p++)
            if (ss[d][p].num)
                FreeSprite(ss[d][p].num);
    if (spool)
        FreeMem(spool, DRAGONS * DF_ANGLES * DF_FRAMES * 2 * SWORDS * 2);
}

/* ------------------------------------------------------------ light */

/* SetRGB4 on Kickstart 1.3 rebuilds the copper lists, far too slow to
 * call every frame with the slices in them. Instead, find the copper's
 * moves to the animated entries and change their values in place; look
 * again whenever the display has been rebuilt. */
static UWORD *cpoke[32];
static UBYTE cidx[32];
static int npoke;
static struct cprlist *cscanned;

static void find_colour_moves(void)
{
    struct cprlist *cl = GfxBase->ActiView ? GfxBase->ActiView->LOFCprList : NULL;
    UWORD *p;
    LONG i;
    npoke = 0;
    cscanned = cl;
    if (!cl)
        return;
    for (p = cl->start, i = 0; i < cl->MaxCount && npoke < 32; i++, p += 2) {
        if (p[0] & 1) {
            if (p[0] == 0xffff && p[1] == 0xfffe)
                break;
            continue;
        }
        if (p[0] >= 0x180 && p[0] < 0x1c0) {
            int c = (p[0] - 0x180) >> 1;
            if (c == C_GLINT0 || c == C_GLINT1 || c >= C_CAUSTIC) {
                cpoke[npoke] = p + 1;
                cidx[npoke++] = c;
            }
        }
    }
}

static UWORD mixc(UWORD a, UWORD b, int t)     /* 12-bit colours, t 0..16 */
{
    int r = ((a >> 8) & 15) + ((((b >> 8) & 15) - ((a >> 8) & 15)) * t >> 4);
    int g = ((a >> 4) & 15) + ((((b >> 4) & 15) - ((a >> 4) & 15)) * t >> 4);
    int bl = (a & 15) + (((b & 15) - (a & 15)) * t >> 4);
    return (UWORD)(r << 8 | g << 4 | bl);
}

static void light_task(void)
{
    ULONG t = 0, rs = 99;
    UBYTE glint[2] = { 0, 0 };
    UWORD col[32];
    int k, d;
    while (!(SetSignal(0, 0) & SIGBREAKF_CTRL_C)) {
        WaitTOF();
        t++;
        ObtainSemaphore(&displayLock);
        /* caustics: a bright band sweeping round three entries */
        for (k = 0; k < 3; k++) {
            LONG cs = COS((UWORD)(k * 21845 - t * 700)) >> 7;       /* +-128 */
            int b = cs > 0 ? (int)((WORD)cs * (WORD)cs >> 10) : 0;  /* 0..16 */
            col[C_CAUSTIC + k] = mixc(ecs_caustic[0], ecs_caustic[1], b);
        }
        for (k = 0; k < 2; k++) {
            rs = rs * 1103515245UL + 12345;
            if (glint[k])
                glint[k] = glint[k] > 4 ? glint[k] - 4 : 0;
            else if (((rs >> 16) & 255) < 2)
                glint[k] = 14;
            col[C_GLINT0 + k] = mixc(ecs_glint, 0xeee, glint[k]);
        }
        /* only while ours is the front screen, and the lists are the ones
         * we scanned */
        if (IntuitionBase->FirstScreen == scr) {
            if (GfxBase->ActiView && GfxBase->ActiView->LOFCprList != cscanned)
                find_colour_moves();
            for (k = 0; k < npoke; k++)
                *cpoke[k] = col[cidx[k]];
        }
        if (sprites)
            for (d = 0; d < DRAGONS; d++) {
                Dragonfly df = *(Dragonfly *)&dragon[d];
                for (k = 0; k < 2; k++) {
                    ChangeSprite(&scr->ViewPort, &ss[d][k], (APTR)sdata[d][df.angle][df.frame][k]);
                    MoveSprite(&scr->ViewPort, &ss[d][k], df.x, df.y - yofs);
                }
            }
        ReleaseSemaphore(&displayLock);
    }
    task_done(sigLight);
}

static void sound_entry(void)
{
    sound_task();
    task_done(sigSound);
}

/* ------------------------------------------------------------ setup */

static BOOL open_display(void)
{
    static struct TextAttr ta = { (STRPTR)"topaz.font", 8, 0, 0 };
    struct NewScreen ns;
    struct NewWindow nw;
    struct UCopList *ucl;
    int b, p, s, k;

    rows = (GfxBase->DisplayFlags & PAL) ? POND_H : 200;
    yofs = (POND_H - rows) / 2;
    for (b = 0; b < 2; b++) {
        InitBitMap(&bm[b], ECS_DEPTH, POND_W, POND_H);
        for (p = 0; p < ECS_DEPTH; p++) {
            planes[b][p] = bm[b].Planes[p] = (PLANEPTR)AllocRaster(POND_W, POND_H);
            if (!planes[b][p])
                return FALSE;
        }
    }
    memset(&ns, 0, sizeof ns);
    ns.Width = POND_W;
    ns.Height = rows;
    ns.Depth = ECS_DEPTH;
    ns.DetailPen = 0;
    ns.BlockPen = 1;
    ns.ViewModes = EXTRA_HALFBRITE;
    ns.Type = CUSTOMSCREEN | CUSTOMBITMAP | SCREENQUIET | SCREENBEHIND;
    ns.DefaultTitle = (UBYTE *)"Koi Pond";
    ns.CustomBitMap = &bm[0];
    if (!(scr = OpenScreen(&ns)))
        return FALSE;
    scr->ViewPort.RasInfo->RyOffset = yofs;
    LoadRGB4(&scr->ViewPort, (UWORD *)ecs_palette, 32);

    /* the sliced palette: 14 entries reloaded in the blank before every
     * eighth row */
    ucl = (struct UCopList *)AllocMem(sizeof(struct UCopList), MEMF_PUBLIC | MEMF_CLEAR);
    if (ucl) {
        CINIT(ucl, ECS_SLICES * (ECS_FREE + 1) + 2);
        for (s = 1; s < ECS_SLICES; s++) {
            int row = s * ECS_SLICE - yofs;
            if (row <= 0 || row >= rows)
                continue;
            CWAIT(ucl, row - 1, 0xe2);
            for (k = 0; k < ECS_FREE; k++)
                CMOVE(ucl, custom.color[1 + k], ecs_slices[s][k]);
        }
        CEND(ucl);
        Forbid();
        scr->ViewPort.UCopIns = ucl;
        Permit();
    }
    MakeScreen(scr);
    RethinkDisplay();

    memset(&nw, 0, sizeof nw);
    nw.Width = POND_W;
    nw.Height = rows;
    nw.DetailPen = nw.BlockPen = -1;
    nw.IDCMPFlags = RAWKEY | MOUSEBUTTONS | MOUSEMOVE | INTUITICKS;
    nw.Flags = BACKDROP | BORDERLESS | ACTIVATE | RMBTRAP | REPORTMOUSE | SIMPLE_REFRESH | NOCAREREFRESH;
    nw.Screen = scr;
    nw.Type = CUSTOMSCREEN;
    if (!(win = OpenWindow(&nw)))
        return FALSE;
    /* the garden goes in after the window: opening it clears its area */
    for (b = 0; b < 2; b++)
        for (p = 0; p < ECS_DEPTH; p++)
            CopyMem(ecs_bg + (LONG)p * ECS_PLANE, planes[b][p], ECS_PLANE);
    blank = (UWORD *)AllocMem(16, MEMF_CHIP | MEMF_CLEAR);
    if (blank)
        SetPointer(win, blank, 1, 16, 0, 0);
    topaz = OpenFont(&ta);
    return TRUE;
}

static void close_display(void)
{
    int b, p;
    if (topaz)
        CloseFont(topaz);
    if (win)
        CloseWindow(win);
    if (scr)
        CloseScreen(scr);
    if (blank)
        FreeMem(blank, 16);
    for (b = 0; b < 2; b++)
        for (p = 0; p < ECS_DEPTH; p++)
            if (planes[b][p])
                FreeRaster(planes[b][p], POND_W, POND_H);
}

static void run(void)
{
    static const UBYTE pad[10] = { 0x0f, 0x1d, 0x1e, 0x1f, 0x2d, 0x2e, 0x2f, 0x3d, 0x3e, 0x3f };
    static char count[12];
    BOOL done = FALSE, sound = TRUE;
    int pointer = 0, noteTicks = 0, n;
    while (!done) {
        ULONG sig = Wait((1UL << win->UserPort->mp_SigBit) | SIGBREAKF_CTRL_C);
        struct IntuiMessage *m;
        if (sig & SIGBREAKF_CTRL_C)
            done = TRUE;
        while ((m = (struct IntuiMessage *)GetMsg(win->UserPort))) {
            switch (m->Class) {
            case RAWKEY:
                if (m->Code == 0x45 && showHelp) {
                    showHelp = FALSE;
                } else if (m->Code == 0x45 || m->Code == 0x10) {
                    done = TRUE;
                } else if (m->Code == 0x25) {
                    showHelp = !showHelp;
                } else if (m->Code == 0x17) {
                    showInfo = !showInfo;
                } else if (m->Code == 0x21) {
                    sound = !sound;
                    sound_mute(!sound);
                    note = sound ? "Sound on" : "Sound off";
                    noteTicks = 20;
                } else {
                    for (n = 0; n < 10; n++)
                        if (m->Code == pad[n] || m->Code == (n ? n : 0x0a)) {
                            sim_want(n);
                            if (n == 0)
                                strcpy(count, "No koi");
                            else
                                sprintf(count, "%d koi", n);
                            note = count;
                            noteTicks = 20;
                        }
                }
                break;
            case MOUSEBUTTONS:
                if (m->Code == SELECTDOWN)
                    sim_feed(m->MouseX, m->MouseY + yofs);
                else if (m->Code == MENUDOWN)
                    done = TRUE;
                break;
            case MOUSEMOVE:
                if (!pointer && blank)
                    ClearPointer(win);
                pointer = 25;
                break;
            case INTUITICKS:
                if (pointer && --pointer == 0 && blank)
                    SetPointer(win, blank, 1, 16, 0, 0);
                if (noteTicks && --noteTicks == 0)
                    note = NULL;
                break;
            }
            ReplyMsg((struct Message *)m);
        }
    }
}

static struct Task *spawn(const char *name, LONG pri, void (*fn)(void), ULONG stack)
{
    return CreateTask((STRPTR)name, pri, (APTR)fn, stack);
}

int main(int argc, char **argv)
{
    int rc = 20;
    ULONG waitfor = 0;

    stats = argc > 1 && (argv[1][0] | 0x20) == 's';
    /* AUTO (the boot disk's Startup-Sequence): on Kickstart 3 with AGA
     * (Lisa's ID is $F8) hand over to the AGA version beside us */
    if (argc > 1 && (argv[1][0] | 0x20) == 'a' &&
        SysBase->LibNode.lib_Version >= 39 && (*(volatile UWORD *)0xdff07c & 0xff) == 0xf8) {
        Execute((UBYTE *)"KoiPond", 0, Output());
        return 0;
    }
    IntuitionBase = (struct IntuitionBase *)OpenLibrary((UBYTE *)"intuition.library", 33);
    GfxBase = (struct GfxBase *)OpenLibrary((UBYTE *)"graphics.library", 33);
    if (!IntuitionBase || !GfxBase)
        goto out;
    mainTask = FindTask(NULL);
    worlds = (World *)AllocMem(3 * sizeof(World), MEMF_CLEAR);
    ecs_scratch[0] = (UBYTE *)AllocMem(ECS_PLANE, MEMF_CHIP | MEMF_CLEAR);
    ecs_scratch[1] = (UBYTE *)AllocMem(ECS_PLANE, MEMF_CHIP | MEMF_CLEAR);
    /* the blitter reads the garden and the above-water mask: chip copies */
    ecs_bg = (UBYTE *)AllocMem(ECS_DEPTH * ECS_PLANE, MEMF_CHIP);
    ecs_above = (UBYTE *)AllocMem(ECS_PLANE, MEMF_CHIP);
    if (ecs_bg && ecs_above) {
        CopyMem((APTR)ecs_bg_data, ecs_bg, ECS_DEPTH * ECS_PLANE);
        CopyMem((APTR)ecs_above_data, ecs_above, ECS_PLANE);
    }
    sigSim = AllocSignal(-1);
    sigPaint = AllocSignal(-1);
    sigLight = AllocSignal(-1);
    sigSound = AllocSignal(-1);
    if (!worlds || !ecs_scratch[0] || !ecs_scratch[1] || !ecs_bg || !ecs_above || sigSim < 0 || sigPaint < 0 ||
        sigLight < 0 || sigSound < 0) {
        printf("Koi Pond: not enough memory.\n");
        goto out;
    }
    InitSemaphore(&worldLock);
    InitSemaphore(&displayLock);
    {
        struct DateStamp ds;
        ULONG seed;
        DateStamp(&ds);
        seed = stats ? 1234 : (ULONG)ds.ds_Tick * 7919 + ds.ds_Minute;
        sim_init(seed);
        ecs_looks(seed);
        sim_set_count(3);
    }
    if (!open_display()) {
        printf("Koi Pond couldn't open its screen (it needs 300K of chip RAM).\n");
        goto out;
    }
    sprites = make_sprites();

    lightTask = spawn("koi.light", 5, light_task, 4096);
    paintTask = spawn("koi.paint", -1, paint_task, 8192);
    /* on a 68000 the simulation can take most of a frame: below the input
     * loop, sharing time with the painter, so keys and clicks always win */
    simTask = spawn("koi.sim", -1, sim_task, 8192);
    /* the sound task makes its samples first; on a 68000 that is slow
     * work, so it only gets time nobody else wants */
    soundTask = spawn("koi.sound", -5, sound_entry, 4096);
    if (!lightTask || !paintTask || !simTask)
        goto stop;
    ScreenToFront(scr);
    /* Kickstart 1.3 leaves the boot shell active: take the keyboard */
    ActivateWindow(win);
    rc = 0;
    run();

stop:
    if (simTask) { waitfor |= 1UL << sigSim; Signal((struct Task *)simTask, SIGBREAKF_CTRL_C); }
    if (paintTask) { waitfor |= 1UL << sigPaint; Signal((struct Task *)paintTask, SIGBREAKF_CTRL_C); }
    if (lightTask) { waitfor |= 1UL << sigLight; Signal((struct Task *)lightTask, SIGBREAKF_CTRL_C); }
    if (soundTask) { waitfor |= 1UL << sigSound; Signal((struct Task *)soundTask, SIGBREAKF_CTRL_C); }
    while (waitfor)
        waitfor &= ~Wait(waitfor);

out:
    free_sprites();
    close_display();
    if (stats && simTicks && frames)
        printf("%lu frames in %lu ticks: %lu.%lu fps\n", (unsigned long)frames,
               (unsigned long)simTicks, (unsigned long)(frames * 50 / simTicks),
               (unsigned long)(frames * 500 / simTicks % 10));
    if (sigSound >= 0) FreeSignal(sigSound);
    if (sigLight >= 0) FreeSignal(sigLight);
    if (sigPaint >= 0) FreeSignal(sigPaint);
    if (sigSim >= 0) FreeSignal(sigSim);
    if (ecs_above) FreeMem(ecs_above, ECS_PLANE);
    if (ecs_bg) FreeMem(ecs_bg, ECS_DEPTH * ECS_PLANE);
    if (ecs_scratch[1]) FreeMem(ecs_scratch[1], ECS_PLANE);
    if (ecs_scratch[0]) FreeMem(ecs_scratch[0], ECS_PLANE);
    if (worlds) FreeMem(worlds, 3 * sizeof(World));
    if (GfxBase) CloseLibrary((struct Library *)GfxBase);
    if (IntuitionBase) CloseLibrary((struct Library *)IntuitionBase);
    return rc;
}

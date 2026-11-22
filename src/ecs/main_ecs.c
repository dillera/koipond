/* Koi Pond for OCS/ECS Amigas (A500 and up, Kickstart 1.3 or later).
 *
 * A lores Extra Half-Brite screen, 64 colours, with a copper list that
 * reloads 14 palette entries every 8 rows (sliced EHB) so the garden
 * gets far more colours than the chipset shows at once. The koi are
 * drawn by the blitter (draw_ecs.c). The same five tasks as the AGA
 * version share the work:
 *   main      screen, window, input        koi.sim    12.5 Hz simulation
 *   koi.paint draws, flips the bitmaps     koi.light  shimmer, sprites
 *   koi.sound Paula
 * Keys as on AGA: click feeds, 0-9 koi, S sound, I credits and versions,
 * H help, Esc. */
#include <string.h>
#include <stdio.h>
#include <stdlib.h>
#include <exec/exec.h>
#include <exec/semaphores.h>
#include <intuition/intuition.h>
#include <graphics/gfxbase.h>
#include <graphics/gfxmacros.h>
#include <graphics/copper.h>
#include <graphics/sprite.h>
#include <graphics/text.h>
#include <hardware/custom.h>
#include <hardware/intbits.h>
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

#define MAXRECT 96
static Box rects[2][MAXRECT];
static int nrects[2];

static struct SignalSemaphore worldLock, displayLock;
static World *worlds;
static volatile int latest = -1, reading = -1;
static struct Task *mainTask;
static struct Task *volatile simTask, *volatile paintTask, *volatile lightTask, *volatile soundTask;
static BYTE sigSim = -1, sigPaint = -1, sigLight = -1, sigSound = -1;
static volatile ULONG frames, simTicks;
static BOOL stats, prof;
static ULONG statsFor;                  /* STATS n: quit after n seconds */
static ULONG busy[3];                   /* STATS: lines spent: sim, paint, light */

/* a clock for STATS and PROF: frames since start, and the beam's line */
static volatile ULONG vbl;
static LONG vbl_server(void)
{
    vbl++;
    return 0;                   /* Z set: let the other servers run */
}
static struct Interrupt vbi = { { 0, 0, NT_INTERRUPT, 0, (char *)"koi.vbl" }, 0, (void (*)())vbl_server };

ULONG lines_now(void)           /* PAL lines since start */
{
    ULONG v, l;
    do {
        v = vbl;
        l = ((*(volatile UWORD *)0xdff004 & 1) << 8) | (*(volatile UWORD *)0xdff006 >> 8);
    } while (v != vbl);
    return v * 313 + l;
}

/* PROF: time spent in each stage, in lines */
enum { P_SIM, P_SNAP, P_RESTORE, P_SHADOW, P_KOI, P_FLOAT, P_RIPPLE, P_TEXT, P_FLIP, P_N };
static ULONG ptime[P_N], pmark;
static void mark(int k)
{
    if (prof) {
        ULONG t = lines_now();
        ptime[k] += t - pmark;
        pmark = t;
    }
}

/* what the painter overlays, set from the input loop */
static volatile BOOL showInfo, showHelp;
static const char *volatile note;
static char about[ABOUT_LINES][40];

static const char *helpLines[] = {
    "      Koi Pond keys", "", "click     scatter food", "0 - 9     how many koi",
    "Ctrl 1-4  dragonflies", "S         sound on or off", "I         app information",
    "H         this help", "Esc       leave",
};
#define HELP_LINES (sizeof helpLines / sizeof helpLines[0])

/* ------------------------------------------------------------ tasks */

static void task_done(BYTE sig)
{
    Forbid();
    Signal(mainTask, 1UL << sig);
}

/* a step every SIM_DT frames, by the frame count, so the pond keeps
 * time with the clock; one that ran long is made up at the next frame,
 * which always leaves the painter the rest of a frame */
static void sim_task(void)
{
    ULONG due = vbl;
    while (!(SetSignal(0, 0) & SIGBREAKF_CTRL_C)) {
        do
            WaitTOF();
        while ((LONG)(vbl - due) < 0);
        due += SIM_DT;
        if ((LONG)(vbl - due) > SIM_DT)
            due = vbl;          /* well behind: let it go */
        {
            ULONG t0 = lines_now();
            sim_step();
            busy[0] += lines_now() - t0;
        }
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
    mark(P_RESTORE);

    for (i = 0; i < w->nkoi; i++)
        kb[i].x0 = kb[i].x1 = 0;
    WaitBlit();
    for (i = 0; i < DRAGONS; i++)
        if (w->df[i].on) {
            r.x0 = r.x1 = 0;
            ecs_dragon_shadow(dst, &w->df[i], &r);
            add_rect(b, &r);
        }
    mark(P_SHADOW);
    /* deepest first, each with its shadow: one swimming over another
     * shades it */
    for (i = 0; i < w->nkoi; i++)
        ecs_koi(dst, &w->koi[w->order[i]], &kb[w->order[i]]);
    {
        ULONG t = prof ? lines_now() : 0;
        WaitBlit();
        if (prof)
            dtime[D_DRAIN] += lines_now() - t;
    }
    mark(P_KOI);
    for (i = 0; i < w->nkoi; i++)
        add_rect(b, &kb[i]);
    for (i = 0; i < w->nflt; i++) {
        r.x0 = r.x1 = 0;
        ecs_floater(dst, &w->flt[i], &r);
        add_rect(b, &r);
    }
    mark(P_FLOAT);
    for (i = 0; i < w->nrip; i++) {
        r.x0 = r.x1 = 0;
        ecs_ripple(dst, &w->rip[i], &r);
        add_rect(b, &r);
    }
    if (showHelp) {
        r.x0 = 48;
        r.x1 = 272;
        r.y0 = yofs + rows / 2 - 52;
        r.y1 = r.y0 + HELP_LINES * 10 + 12;
        blit_fill(dst[5], &r);
        add_rect(b, &r);
    }
    WaitBlit();
    DisownBlitter();
    mark(P_RIPPLE);

    if (topaz && (showInfo || showHelp || note)) {
        InitRastPort(&rp);
        rp.BitMap = &bm[b];
        SetFont(&rp, topaz);
        SetDrMd(&rp, JAM1);
        if (showInfo)
            for (i = 0; i < ABOUT_LINES; i++)
                text_at(&rp, b, (POND_W - strlen(about[i]) * 8) / 2,
                        bottom - (ABOUT_LINES - 1 - i) * 10, about[i]);
        if (note)
            text_at(&rp, b, (POND_W - strlen(note) * 8) / 2,
                    showInfo ? bottom - (ABOUT_LINES - 1) * 10 - 12 : bottom, note);
        if (showHelp) {
            int y = yofs + rows / 2 - 46;
            for (i = 0; i < (int)HELP_LINES; i++, y += 10)
                text_at(&rp, b, 60, y, helpLines[i]);
        }
    }
    mark(P_TEXT);
}

/* Flipping by ScrollVPort makes Kickstart 1.3 rebuild the copper list,
 * slices and all: a good part of a frame. Instead, find the list's moves
 * to the bitplane pointers and point them at the other bitmap; look again
 * whenever the display has been rebuilt (it is built from RasInfo, which
 * always names the bitmap on show). */
static UWORD *bplmove[ECS_DEPTH][2];    /* the high and low halves' moves */
static struct cprlist *bplscanned;
static int onshow;

static BOOL find_plane_moves(void)
{
    struct cprlist *cl = GfxBase->ActiView ? GfxBase->ActiView->LOFCprList : NULL;
    UWORD *p;
    LONG i;
    int n = 0;
    bplscanned = cl;
    memset(bplmove, 0, sizeof bplmove);
    if (!cl)
        return FALSE;
    for (p = cl->start, i = 0; i < cl->MaxCount; i++, p += 2) {
        if (p[0] & 1) {
            if (p[0] == 0xffff && p[1] == 0xfffe)
                break;
            continue;
        }
        if (p[0] >= 0xe0 && p[0] < 0xe0 + 4 * ECS_DEPTH && !bplmove[(p[0] - 0xe0) >> 2][(p[0] >> 1) & 1]) {
            bplmove[(p[0] - 0xe0) >> 2][(p[0] >> 1) & 1] = p;
            n++;
        }
    }
    return n == 2 * ECS_DEPTH;
}

static BOOL poke_planes(int b)
{
    int p;
    if (!GfxBase->ActiView)
        return FALSE;
    if (GfxBase->ActiView->LOFCprList != bplscanned && !find_plane_moves())
        return FALSE;
    for (p = 0; p < ECS_DEPTH; p++)
        if (!bplmove[p][0] || bplmove[p][0][0] != 0xe0 + 4 * p || bplmove[p][1][0] != 0xe2 + 4 * p)
            return FALSE;
    for (p = 0; p < ECS_DEPTH; p++) {
        ULONG v = ((ULONG)bplmove[p][0][1] << 16 | bplmove[p][1][1]) -
                  (ULONG)planes[onshow][p] + (ULONG)planes[b][p];
        bplmove[p][0][1] = (UWORD)(v >> 16);
        bplmove[p][1][1] = (UWORD)v;
    }
    return TRUE;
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
        {
            ULONG t0 = lines_now();
            paint(&worlds[reading], back);
            busy[1] += lines_now() - t0;
        }
        ObtainSemaphore(&worldLock);
        reading = -1;
        ReleaseSemaphore(&worldLock);
        /* show it, and wait for the frame so the old one is free to draw */
        ObtainSemaphore(&displayLock);
        scr->ViewPort.RasInfo->BitMap = &bm[back];
        if (IntuitionBase->FirstScreen != scr || !poke_planes(back))
            ScrollVPort(&scr->ViewPort);
        onshow = back;
        ReleaseSemaphore(&displayLock);
        WaitTOF();
        back ^= 1;
        frames++;
    }
    task_done(sigPaint);
}

/* ------------------------------------------------------------ sprites */

/* The dragonflies share two body sprites and two wing sprites, each with
 * one buffer in chip RAM (dragon_sprites). On Kickstart 1.3 MoveSprite
 * and ChangeSprite cost far too much to call every frame, so after one of
 * each the light task writes the buffers itself, the position words
 * worked out from where MoveSprite put a sprite at 0,0. A rebuilt display
 * forgets the buffers: the light task hands them over again then. */
static struct SimpleSprite ss[2][2];
static UWORD *live[2][2];
static UWORD *spool;
static WORD hstart0, vstart0;           /* hardware position of 0,0 */
static BOOL sprites;

static BOOL make_sprites(void)
{
    int c, p;
    spool = (UWORD *)AllocMem(4 * DF_SWORDS * 2, MEMF_CHIP | MEMF_CLEAR);
    if (!spool)
        return FALSE;
    /* bodies on sprites 2 and 3 (colours 21-23), wings on 4 and 5 (25-27) */
    for (c = 0; c < 2; c++)
        for (p = 0; p < 2; p++) {
            live[c][p] = spool + DF_SWORDS * (c * 2 + p);
            ss[c][p].height = 16;
            if (GetSprite(&ss[c][p], 2 + c + p * 2) < 0)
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

/* ------------------------------------------------------------ light */

/* SetRGB4 on Kickstart 1.3 rebuilds the copper lists, far too slow to
 * call every frame with the slices in them. Instead, find the copper's
 * moves to the animated entries and change their values in place; look
 * again whenever the display has been rebuilt.
 *
 * The glint entries are set again halfway down every slice, so they can
 * light in bands: GSLOTS slices make one wave, and each move's value is
 * col[32 + its slot].
 *
 * Graphics installs a new list before it has filled it in, so a list with
 * no end yet, or without all our moves, is looked at again next frame
 * (for a second at most). */
#define GSLOTS (GLINT_WAVE / ECS_SLICE)
#define MAXPOKE 96
#define MAXGLINT (ECS_SLICES + 8)
static UWORD *cpoke[MAXPOKE];
static UBYTE cidx[MAXPOKE];
static int npoke, ncaustic;                     /* the caustics' moves first */
static struct cprlist *cscanned;
static UBYTE glintSlice[ECS_SLICES + 1];        /* each of our glint moves' slice, top down */
static int nglint;
static UWORD *gmove[2][MAXGLINT];
static int ngmove[2];
static int rescans;

static void find_colour_moves(void)
{
    struct cprlist *cl = GfxBase->ActiView ? GfxBase->ActiView->LOFCprList : NULL;
    UWORD *p;
    LONG i;
    int e, j;
    BOOL ended = FALSE;
    npoke = ngmove[0] = ngmove[1] = 0;
    cscanned = cl;
    if (!cl)
        return;
    for (p = cl->start, i = 0; i < cl->MaxCount; i++, p += 2) {
        UWORD r = p[0];
        if (r & 1) {
            if (r == 0xffff && p[1] == 0xfffe) {
                ended = TRUE;
                break;
            }
        } else if (r == 0x180 + 2 * C_GLINT0 || r == 0x180 + 2 * C_GLINT1) {
            e = r != 0x180 + 2 * C_GLINT0;
            if (ngmove[e] < MAXGLINT)
                gmove[e][ngmove[e]++] = p + 1;
        } else if (r >= 0x180 + 2 * C_CAUSTIC && r < 0x1c0 && npoke < MAXPOKE) {
            cpoke[npoke] = p + 1;
            cidx[npoke++] = (r - 0x180) >> 1;
        }
    }
    ncaustic = npoke;
    if ((!ended || ngmove[0] < nglint || ngmove[1] < nglint) && rescans < 50) {
        rescans++;
        cscanned = NULL;
    } else {
        rescans = 0;
    }
    /* ours are the last nglint - 1 of each entry's moves; any before them
     * are the screen's palette, at the top. The second entry's band
     * trails a slice behind, to break it up. */
    for (e = 0; e < 2; e++) {
        int first = ngmove[e] - (nglint - 1);
        for (j = 0; j < ngmove[e] && npoke < MAXPOKE; j++) {
            int s = glintSlice[first >= 0 && j >= first ? j - first + 1 : 0] + e;
            cpoke[npoke] = gmove[e][j];
            cidx[npoke++] = 32 + s % GSLOTS;
        }
    }
}

static UWORD mixc(UWORD a, UWORD b, int t)     /* 12-bit colours, t 0..16 */
{
    int r = ((a >> 8) & 15) + (MULS16(((b >> 8) & 15) - ((a >> 8) & 15), t) >> 4);
    int g = ((a >> 4) & 15) + (MULS16(((b >> 4) & 15) - ((a >> 4) & 15), t) >> 4);
    int bl = (a & 15) + (MULS16((b & 15) - (a & 15), t) >> 4);
    return (UWORD)(r << 8 | g << 4 | bl);
}

static void light_task(void)
{
    ULONG t = 0;
    UWORD col[32 + GSLOTS], glow[13];
    static Dragonfly to[DRAGONS], shown[DRAGONS], at[DRAGONS];
    static WORD fromx[DRAGONS], fromy[DRAGONS], since[DRAGONS];
    int k, d, n;
    memset(to, 0xff, sizeof to);
    memset(shown, 0, sizeof shown);      /* none shown yet */
    for (k = 0; k <= 12; k++)
        glow[k] = mixc(ecs_glint, 0xeee, k);    /* at most 12/16 of the way */
    for (k = 0; k < GSLOTS; k++)
        col[32 + k] = ecs_glint;
    while (!(SetSignal(0, 0) & SIGBREAKF_CTRL_C)) {
        ULONG t0;
        BOOL glints;
        WaitTOF();
        t0 = lines_now();
        t++;
        ObtainSemaphore(&displayLock);
        /* caustics: a bright band sweeping round three entries */
        for (k = 0; k < 3; k++) {
            LONG cs = COS((UWORD)(k * 21845 - t * 700)) >> 7;       /* +-128 */
            int b = cs > 0 ? (int)((WORD)cs * (WORD)cs >> 10) : 0;  /* 0..16 */
            col[C_CAUSTIC + k] = mixc(ecs_caustic[0], ecs_caustic[1], b);
        }
        /* glint bands, every fourth frame: they drift slowly */
        glints = !(t & 3);
        if (glints) {
            WORD wind = breeze(t);
            for (k = 0; k < GSLOTS; k++)
                col[32 + k] = glow[MULS16(glint_level((UWORD)(k * (65536 / GSLOTS) - t * GLINT_DRIFT), wind), 12) >> 14];
        }
        /* only while ours is the front screen, and the lists are the ones
         * we scanned */
        if (IntuitionBase->FirstScreen == scr) {
            if (GfxBase->ActiView && GfxBase->ActiView->LOFCprList != cscanned) {
                find_colour_moves();
                glints = TRUE;
                for (d = 0; sprites && d < 4; d++)
                    ChangeSprite(&scr->ViewPort, &ss[d >> 1][d & 1], (APTR)live[d >> 1][d & 1]);
            }
            for (k = 0; k < (glints ? npoke : ncaustic); k++)
                *cpoke[k] = col[cidx[k]];
        }
        if (sprites) {
            for (d = n = 0; d < DRAGONS; d++) {
                Dragonfly df = *(Dragonfly *)&dragon[d];
                if (!df.on) {
                    shown[d].on = 0;    /* when it comes back, no glide from here */
                    continue;
                }
                /* the simulation moves them every SIM_DT frames: glide from
                 * where they were shown to where the step put them */
                if (df.x != to[d].x || df.y != to[d].y || df.angle != to[d].angle ||
                    df.frame != to[d].frame) {
                    fromx[d] = shown[d].on ? shown[d].x : df.x;
                    fromy[d] = shown[d].on ? shown[d].y : df.y;
                    to[d] = df;
                    since[d] = 0;
                }
                if (since[d] < SIM_DT)
                    since[d]++;
                df.x = fromx[d] + DIVS16(MULS16(to[d].x - fromx[d], since[d]), SIM_DT);
                df.y = fromy[d] + DIVS16(MULS16(to[d].y - fromy[d], since[d]), SIM_DT);
                shown[d] = df;
                at[n] = df;
                at[n++].y -= yofs;
            }
            dragon_sprites(at, n, live, hstart0, vstart0);
        }
        ReleaseSemaphore(&displayLock);
        busy[2] += lines_now() - t0;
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
     * eighth row, and the two glint entries halfway down each slice */
    nglint = 0;
    glintSlice[nglint++] = (UBYTE)(yofs / ECS_SLICE);
    ucl = (struct UCopList *)AllocMem(sizeof(struct UCopList), MEMF_PUBLIC | MEMF_CLEAR);
    if (ucl) {
        CINIT(ucl, ECS_SLICES * (ECS_FREE + 4) + 2);
        for (s = 0; s < ECS_SLICES; s++) {
            int row = s * ECS_SLICE - yofs;
            if (row > 0 && row < rows) {
                CWAIT(ucl, row - 1, 0xe2);
                for (k = 0; k < ECS_FREE; k++)
                    CMOVE(ucl, custom.color[1 + k], ecs_slices[s][k]);
            }
            row += ECS_SLICE / 2;
            if (row > 0 && row < rows) {
                CWAIT(ucl, row - 1, 0xe2);
                CMOVE(ucl, custom.color[C_GLINT0], ecs_glint);
                CMOVE(ucl, custom.color[C_GLINT1], ecs_glint);
                glintSlice[nglint++] = (UBYTE)s;
            }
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
    static char count[16];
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
                            if (m->Qualifier & IEQUALIFIER_CONTROL) {
                                if (n < 1 || n > DRAGONS)
                                    break;
                                dragon_want(n);
                                if (n == 1)
                                    strcpy(count, "1 dragonfly");
                                else
                                    sprintf(count, "%d dragonflies", n);
                            } else {
                                sim_want(n);
                                if (n == 0)
                                    strcpy(count, "No koi");
                                else
                                    sprintf(count, "%d koi", n);
                            }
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
                if (statsFor && vbl >= statsFor)
                    done = TRUE;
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

/* PROF: the simulation and the painter in turn, flat out, timed stage by
 * stage, for a few koi counts */
static void profile(void)
{
    static const char *names[P_N] = {
        "sim step", "snapshot", "restore", "shadows", "koi", "floaters", "ripples", "text", "flip"
    };
    static const int counts[3] = { 3, 6, 9 };
    static const char *dnames[D_N] = { "edges", "fill", "blits", "drain" };
    int c, f, k, back = 1;
    for (c = 0; c < 3; c++) {
        ULONG t0, total;
        sim_init(1234);
        ecs_looks(1234);
        sim_set_count(counts[c]);
        for (f = 0; f < 50; f++)
            sim_step();
        memset(ptime, 0, sizeof ptime);
        memset(dtime, 0, sizeof dtime);
        dprof = TRUE;
        t0 = lines_now();
        for (f = 0; f < 40; f++) {
            pmark = lines_now();
            sim_step();
            mark(P_SIM);
            sim_snapshot(&worlds[0]);
            mark(P_SNAP);
            paint(&worlds[0], back);
            scr->ViewPort.RasInfo->BitMap = &bm[back];
            if (!poke_planes(back))
                ScrollVPort(&scr->ViewPort);
            onshow = back;
            mark(P_FLIP);
            back ^= 1;
        }
        total = lines_now() - t0;
        /* 40 frames of lines of 64 us: lines * 64 / 40 us a frame */
        printf("%d koi: %lu us a frame\n", counts[c], (unsigned long)(total * 64 / 40));
        for (k = 0; k < P_N; k++)
            printf("  %-9s %7lu us\n", names[k], (unsigned long)(ptime[k] * 64 / 40));
        for (k = 0; k < D_N; k++)
            printf("    %-7s %7lu us\n", dnames[k], (unsigned long)(dtime[k] * 64 / 40));
        fflush(stdout);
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
    prof = argc > 1 && (argv[1][0] | 0x20) == 'p';
    if (stats && argc > 2)
        statsFor = (ULONG)atoi(argv[2]) * 50;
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
    worlds = (World *)AllocMem(2 * sizeof(World), MEMF_CLEAR);   /* one filling, one being drawn */
    ecs_scratch[0] = (UBYTE *)AllocMem(ECS_PLANE, MEMF_CHIP | MEMF_CLEAR);
    ecs_scratch[1] = (UBYTE *)AllocMem(ECS_PLANE, MEMF_CHIP | MEMF_CLEAR);
    /* the blitter reads the garden: the loader must have put it in chip */
    if (!(TypeOfMem(ecs_bg) & MEMF_CHIP)) {
        printf("Koi Pond: the garden didn't load into chip RAM.\n");
        goto out;
    }
    sigSim = AllocSignal(-1);
    sigPaint = AllocSignal(-1);
    sigLight = AllocSignal(-1);
    sigSound = AllocSignal(-1);
    if (!worlds || !ecs_scratch[0] || !ecs_scratch[1] || sigSim < 0 || sigPaint < 0 ||
        sigLight < 0 || sigSound < 0) {
        printf("Koi Pond: not enough memory.\n");
        goto out;
    }
    InitSemaphore(&worldLock);
    InitSemaphore(&displayLock);
    about_lines(about);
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
    AddIntServer(INTB_VERTB, &vbi);

    lightTask = spawn("koi.light", 5, light_task, 4096);
    if (prof) {
        ObtainSemaphore(&displayLock);
        ScreenToFront(scr);
        ReleaseSemaphore(&displayLock);
        profile();
        goto stop;
    }
    /* below the input loop, so keys and clicks always win; the
     * simulation above the painter, so the pond keeps time and the
     * painter draws as often as what's left allows */
    paintTask = spawn("koi.paint", -2, paint_task, 8192);
    simTask = spawn("koi.sim", -1, sim_task, 8192);
    soundTask = spawn("koi.sound", 3, sound_entry, 4096);
    if (!lightTask || !paintTask || !simTask)
        goto stop;
    /* with the lock held, so the light task doesn't read the new copper
     * list while graphics is still writing it */
    ObtainSemaphore(&displayLock);
    ScreenToFront(scr);
    ReleaseSemaphore(&displayLock);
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
    if (stats && vbl)
        printf("%lu frames and %lu steps in %lu s: %lu.%lu fps, %lu.%lu steps a second\n",
               (unsigned long)frames, (unsigned long)simTicks, (unsigned long)(vbl / 50),
               (unsigned long)(frames * 50 / vbl), (unsigned long)(frames * 500 / vbl % 10),
               (unsigned long)(simTicks * 50 / vbl), (unsigned long)(simTicks * 500 / vbl % 10));
    if (stats && vbl && frames && simTicks)
        printf("each step %lu ms, each frame painted %lu ms, light %lu ms a second\n",
               (unsigned long)(busy[0] * 64 / 1000 / simTicks), (unsigned long)(busy[1] * 64 / 1000 / frames),
               (unsigned long)(busy[2] * 64 / 20 / vbl));
    RemIntServer(INTB_VERTB, &vbi);

out:
    free_sprites();
    close_display();
    if (sigSound >= 0) FreeSignal(sigSound);
    if (sigLight >= 0) FreeSignal(sigLight);
    if (sigPaint >= 0) FreeSignal(sigPaint);
    if (sigSim >= 0) FreeSignal(sigSim);
    if (ecs_scratch[1]) FreeMem(ecs_scratch[1], ECS_PLANE);
    if (ecs_scratch[0]) FreeMem(ecs_scratch[0], ECS_PLANE);
    if (worlds) FreeMem(worlds, 2 * sizeof(World));
    if (GfxBase) CloseLibrary((struct Library *)GfxBase);
    if (IntuitionBase) CloseLibrary((struct Library *)IntuitionBase);
    return rc;
}

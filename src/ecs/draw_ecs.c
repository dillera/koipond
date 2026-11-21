/* Drawing the pond on OCS/ECS: the blitter draws and fills polygons into
 * one-plane masks (screen-aligned scratch planes in chip RAM), then stamps
 * them into the six bitplanes, never where something stands above the
 * water. The half-brite plane does the shading: a koi's shadow is its
 * body's mask set in plane 5 a little way off, its flanks a half-brite
 * rim, a deep koi all half-brite. 68000 maths: 16-bit multiplies and
 * divides only. */
#include <exec/types.h>
#include <hardware/custom.h>
#include <hardware/blit.h>
#include <hardware/dmabits.h>
#include <proto/graphics.h>
#include "../koi.h"
#include "pond_ecs.h"
#include "draw_ecs.h"

#ifndef CUSTOM                          /* the 68000 benchmark points it at RAM */
#define CUSTOM ((volatile struct Custom *)0xdff000)
#endif

/* wait for the blitter (owned): read once first, as early Agnus may not
 * show it busy straight after a start */
static inline void bwait(void)
{
    (void)CUSTOM->dmaconr;
    while (CUSTOM->dmaconr & DMAF_BLTDONE)
        ;
}

UBYTE *ecs_scratch[2];                  /* chip: [0] the body, [1] a layer */
#define ST_N (2 * NJ - 1)               /* body stations (below) */
ULONG dtime[D_N];
BOOL dprof;
#define DT0 ULONG dt0_ = dprof ? lines_now() : 0
#define DT1(k) do { if (dprof) dtime[k] += lines_now() - dt0_; } while (0)
static KoiLook looks[MAX_KOI];

static void box_add(Box *b, int x0, int y0, int x1, int y1)
{
    if (x0 < 0) x0 = 0;
    if (y0 < 0) y0 = 0;
    if (x1 > POND_W) x1 = POND_W;
    if (y1 > POND_H) y1 = POND_H;
    if (x0 >= x1 || y0 >= y1)
        return;
    if (b->x1 <= b->x0) {
        b->x0 = x0; b->y0 = y0; b->x1 = x1; b->y1 = y1;
        return;
    }
    if (x0 < b->x0) b->x0 = x0;
    if (y0 < b->y0) b->y0 = y0;
    if (x1 > b->x1) b->x1 = x1;
    if (y1 > b->y1) b->y1 = y1;
}

/* ------------------------------------------------------------ fill */

/* Polygons are filled by the blitter. Each edge is drawn top to bottom in
 * line mode, exclusive-or, one dot a row, into a clear mask plane; one
 * fill blit then fills between the dots along every row. The top dot of
 * each edge is cancelled first, so where one edge ends and the next goes
 * on down, the row toggles once. Overlapping polygons would cancel, so
 * only shapes that don't overlap share a fill. The CPU just works out
 * each line's registers, and clips polygons that leave the screen. */
#define POLY_MAX 40
#define CLIP_MAX (POLY_MAX + 8)          /* clipped corners, and one to close */

static void rect(const Box *b, LONG *off, UWORD *words, UWORD *rows);

/* keep the side of x (or y) = lim where in(v) holds */
static int clip_side(const WORD *in, int n, WORD *out, int axis, int lim, int below)
{
    int i, m = 0;
    for (i = 0; i < n; i++) {
        const WORD *a = in + 2 * i, *b = in + 2 * (i + 1 < n ? i + 1 : 0);
        int ain = below ? a[axis] <= lim : a[axis] >= lim;
        int bin = below ? b[axis] <= lim : b[axis] >= lim;
        if (ain) {
            out[m++] = a[0];
            out[m++] = a[1];
        }
        if (ain != bin && m < 2 * CLIP_MAX - 2) {
            int o = axis ^ 1;
            WORD d = b[axis] - a[axis];
            out[m + axis] = lim;
            out[m + o] = a[o] + DIVS16(MULS16(b[o] - a[o], lim - a[axis]), d);
            m += 2;
        }
        if (m >= 2 * CLIP_MAX - 2)
            break;
    }
    return m / 2;
}

/* draw a polygon's edges (1/16 px) into a mask, ready to fill; grows
 * box by what it covers */
void poly_edges(UBYTE *plane, const Pt *v, int n, Box *box)
{
    volatile struct Custom *const c = CUSTOM;
    WORD p[2 * CLIP_MAX], q[2 * CLIP_MAX];
    WORD x0 = 32767, y0 = 32767, x1 = -32768, y1 = -32768;
    WORD *e, *end;
    DT0;
    if (n > POLY_MAX)
        n = POLY_MAX;
    {
        const Pt *s = v, *last = v + n;
        WORD *d = p;
        for (; s < last; s++) {
            WORD x = (s->x + 8) >> 4, y = (s->y + 8) >> 4;
            *d++ = x;
            *d++ = y;
            if (x < x0) x0 = x;
            if (x > x1) x1 = x;
            if (y < y0) y0 = y;
            if (y > y1) y1 = y;
        }
    }
    if (x1 < 0 || y1 < 0 || x0 >= POND_W || y0 >= POND_H) {
        DT1(D_EDGES);
        return;
    }
    if (x0 < 0 || y0 < 0 || x1 >= POND_W || y1 >= POND_H) {
        n = clip_side(p, n, q, 0, 0, 0);
        n = clip_side(q, n, p, 0, POND_W - 1, 1);
        n = clip_side(p, n, q, 1, 0, 0);
        n = clip_side(q, n, p, 1, POND_H - 1, 1);
        if (x0 < 0) x0 = 0;
        if (y0 < 0) y0 = 0;
        if (x1 >= POND_W) x1 = POND_W - 1;
        if (y1 >= POND_H) y1 = POND_H - 1;
    }
    if (n < 3) {
        DT1(D_EDGES);
        return;
    }
    box_add(box, x0, y0, x1 + 1, y1 + 1);

    /* what every line shares */
    bwait();
    c->bltadat = 0x8000;
    c->bltbdat = 0xffff;
    c->bltafwm = 0xffff;
    c->bltalwm = 0xffff;
    c->bltcmod = ECS_BPR;
    c->bltdmod = ECS_BPR;
    p[2 * n] = p[0];                    /* close it */
    p[2 * n + 1] = p[1];
    for (e = p, end = p + 2 * n; e < end; e += 2) {
        WORD xa = e[0], ya = e[1], xb = e[2], yb = e[3], dx, dy, err;
        UWORD con1;
        UBYTE *at;
        if (ya == yb)
            continue;                   /* no rows: no toggles */
        if (ya > yb) {                  /* always top to bottom */
            WORD t = xa; xa = xb; xb = t;
            t = ya; ya = yb; yb = t;
        }
        dy = yb - ya;
        dx = xb - xa;
        /* octant (SUD, SUL, AUL) for down, and left if dx < 0 */
        con1 = LINEMODE | ONEDOT;
        if (dx < 0) {
            dx = -dx;
            con1 |= 0x08;
        }
        if (dx >= dy) {                 /* x major: SUD, AUL for left */
            WORD t = dx; dx = dy; dy = t;
            con1 = (con1 & 0x08 ? 0x14 : 0x10) | LINEMODE | ONEDOT;
        }
        /* now dx is the short delta, dy the long */
        err = (dx << 2) - (dy << 1);
        if (err < 0)
            con1 |= SIGNFLAG;
        at = plane + (ya << 5) + (ya << 3) + (xa >> 3);
        bwait();
        *at ^= 0x80 >> (xa & 7);        /* cancel the top dot */
        c->bltcon0 = ((xa & 15) << 12) | SRCA | SRCC | DEST | 0x4a;
        c->bltcon1 = con1;
        c->bltbmod = dx << 2;
        c->bltamod = (dx - dy) << 2;
        *(volatile WORD *)((volatile UBYTE *)c + 0x52) = err;         /* BLTAPTL */
        at = (UBYTE *)((ULONG)at & ~1UL);
        c->bltcpt = at;
        c->bltdpt = at;
        c->bltsize = ((dy + 1) << 6) | 2;
    }
    DT1(D_EDGES);
}

/* fill between the edges over a box: a descending blit, inclusive */
void poly_fill(UBYTE *plane, const Box *b)
{
    LONG off;
    UWORD words, rows, mod;
    DT0;
    if (b->x1 <= b->x0)
        return;
    rect(b, &off, &words, &rows);
    mod = ECS_BPR - words * 2;
    off += MULS16(rows - 1, ECS_BPR) + (words - 1) * 2;     /* the last word */
    bwait();
    CUSTOM->bltcon0 = SRCA | DEST | 0xf0;
    CUSTOM->bltcon1 = BLITREVERSE | FILL_OR;
    CUSTOM->bltafwm = 0xffff;
    CUSTOM->bltalwm = 0xffff;
    CUSTOM->bltamod = CUSTOM->bltdmod = mod;
    CUSTOM->bltapt = (APTR)(plane + off);
    CUSTOM->bltdpt = (APTR)(plane + off);
    CUSTOM->bltsize = (rows << 6) | words;
    DT1(D_FILL);
}

/* every other pixel of a mask, in a checker: even rows then odd ones */
void poly_stipple(UBYTE *plane, const Box *b)
{
    LONG off;
    UWORD words, rows, mod;
    int k;
    DT0;
    if (b->x1 <= b->x0)
        return;
    rect(b, &off, &words, &rows);
    mod = 2 * ECS_BPR - words * 2;
    for (k = 0; k < 2 && k < rows; k++) {
        int y = b->y0 + k;
        bwait();
        CUSTOM->bltcon0 = SRCA | DEST | 0xc0;           /* A and B: B fixed */
        CUSTOM->bltcon1 = 0;
        CUSTOM->bltbdat = (y & 1) ? 0xaaaa : 0x5555;
        CUSTOM->bltafwm = 0xffff;
        CUSTOM->bltalwm = 0xffff;
        CUSTOM->bltamod = CUSTOM->bltdmod = mod;
        CUSTOM->bltapt = (APTR)(plane + off + k * ECS_BPR);
        CUSTOM->bltdpt = (APTR)(plane + off + k * ECS_BPR);
        CUSTOM->bltsize = (((rows - k + 1) >> 1) << 6) | words;
    }
    DT1(D_FILL);
}

/* ------------------------------------------------------------ blitter */

static void rect(const Box *b, LONG *off, UWORD *words, UWORD *rows)
{
    int w0 = b->x0 >> 4, w1 = (b->x1 + 15) >> 4;
    *off = (LONG)b->y0 * ECS_BPR + w0 * 2;
    *words = w1 - w0;
    *rows = b->y1 - b->y0;
}

/* where the mask is set (and nothing stands above), paint colour 0..63 */
void blit_colour(UBYTE *const *dst, const UBYTE *mask, const Box *b, int colour, int p0, int p1)
{
    LONG off;
    UWORD words, rows, mod;
    int p;
    DT0;
    if (b->x1 <= b->x0)
        return;
    {
        volatile struct Custom *const c = CUSTOM;
        const UBYTE *a, *above;
        UWORD size;
        rect(b, &off, &words, &rows);
        mod = ECS_BPR - words * 2;
        a = mask + off;
        above = ecs_above + off;
        size = (rows << 6) | words;
        bwait();
        c->bltcon1 = 0;
        c->bltafwm = 0xffff;
        c->bltalwm = 0xffff;
        c->bltamod = mod;
        c->bltbmod = mod;
        c->bltcmod = mod;
        c->bltdmod = mod;
        colour >>= p0;
        for (p = p0; p <= p1; p++, colour >>= 1) {
            UBYTE *d = dst[p] + off;
            bwait();
            c->bltcon0 = SRCA | SRCB | SRCC | DEST | (colour & 1 ? 0xba : 0x8a);
            c->bltapt = (APTR)a;
            c->bltbpt = (APTR)above;
            c->bltcpt = d;
            c->bltdpt = d;
            c->bltsize = size;
        }
    }
    DT1(D_BLIT);
}

void blit_clear(UBYTE *plane, const Box *b)
{
    LONG off;
    UWORD words, rows;
    DT0;
    if (b->x1 <= b->x0)
        return;
    rect(b, &off, &words, &rows);
    bwait();
    CUSTOM->bltcon0 = DEST;
    CUSTOM->bltcon1 = 0;
    CUSTOM->bltdmod = ECS_BPR - words * 2;
    CUSTOM->bltdpt = (APTR)(plane + off);
    CUSTOM->bltsize = (rows << 6) | words;
    DT1(D_BLIT);
}

/* a shadow: plane 5 set under a mask moved right and down by sx, sy px
 * (not where anything stands above the water); out gets where */
void blit_shadow(UBYTE *plane, const UBYTE *mask, const Box *b, int sx, int sy, Box *out)
{
    LONG off, doff;
    UWORD words, rows, w0, dw0, width, alwm = 0;
    DT0;
    if (b->x1 <= b->x0)
        return;
    rect(b, &off, &words, &rows);
    w0 = b->x0 >> 4;
    dw0 = w0 + (sx >> 4);               /* then shifted on by sx & 15 */
    if (dw0 >= ECS_BPR / 2 || b->y0 + sy >= POND_H) {
        DT1(D_BLIT);
        return;
    }
    /* one more word for what the shift carries out, unless off the edge */
    width = words + 1;
    if (dw0 + width > ECS_BPR / 2) {
        width = ECS_BPR / 2 - dw0;
        alwm = 0xffff;
    }
    if (b->y0 + sy + rows > POND_H)
        rows = POND_H - (b->y0 + sy);
    doff = MULS16(b->y0 + sy, ECS_BPR) + dw0 * 2;
    bwait();
    CUSTOM->bltcon0 = ((sx & 15) << 12) | SRCA | SRCB | SRCC | DEST | 0xba;
    CUSTOM->bltcon1 = 0;
    CUSTOM->bltafwm = 0xffff;
    CUSTOM->bltalwm = alwm;
    CUSTOM->bltamod = ECS_BPR - width * 2;
    CUSTOM->bltbmod = CUSTOM->bltcmod = CUSTOM->bltdmod = ECS_BPR - width * 2;
    CUSTOM->bltapt = (APTR)(mask + off);
    CUSTOM->bltbpt = (APTR)(ecs_above + doff);
    CUSTOM->bltcpt = (APTR)(plane + doff);
    CUSTOM->bltdpt = (APTR)(plane + doff);
    CUSTOM->bltsize = (rows << 6) | width;
    box_add(out, b->x0 + sx, b->y0 + sy, b->x1 + sx + 1, b->y1 + sy);
    DT1(D_BLIT);
}

/* inner = the mask worn back d px all round (d 1..15): pixels whose
 * neighbours d up, down, left and right are all set. Rows first, out of
 * the mask; then columns, in place, which reads each word before it is
 * written. The box gains a word either side for the shifts. */
void blit_erode(UBYTE *inner, const UBYTE *mask, const Box *b, int d)
{
    LONG off;
    UWORD words, rows, mod;
    Box w = *b;
    DT0;
    if (b->x1 <= b->x0)
        return;
    w.x0 = w.x0 >= 16 ? w.x0 - 16 : 0;
    w.x1 = w.x1 <= POND_W - 16 ? w.x1 + 16 : POND_W;
    rect(&w, &off, &words, &rows);
    mod = ECS_BPR - words * 2;
    bwait();
    CUSTOM->bltcon0 = SRCA | SRCB | SRCC | DEST | 0x80;     /* A and B and C */
    CUSTOM->bltcon1 = 0;
    CUSTOM->bltafwm = 0xffff;
    CUSTOM->bltalwm = 0xffff;
    CUSTOM->bltamod = CUSTOM->bltbmod = CUSTOM->bltcmod = CUSTOM->bltdmod = mod;
    CUSTOM->bltapt = (APTR)(mask + off - d * ECS_BPR);
    CUSTOM->bltbpt = (APTR)(mask + off + d * ECS_BPR);
    CUSTOM->bltcpt = (APTR)(mask + off);
    CUSTOM->bltdpt = (APTR)(inner + off);
    CUSTOM->bltsize = (rows << 6) | words;
    /* A: a word on, shifted 16 - d (the row's pixels d to the right);
     * B: shifted d (those d to the left) */
    bwait();
    CUSTOM->bltcon0 = ((16 - d) << 12) | SRCA | SRCB | SRCC | DEST | 0x80;
    CUSTOM->bltcon1 = d << 12;
    CUSTOM->bltapt = (APTR)(inner + off + 2);
    CUSTOM->bltbpt = (APTR)(inner + off);
    CUSTOM->bltcpt = (APTR)(inner + off);
    CUSTOM->bltdpt = (APTR)(inner + off);
    CUSTOM->bltsize = (rows << 6) | words;
    DT1(D_BLIT);
}

/* keep = mask and not keep, over a box: what of a mask lies outside
 * another (the body less its middle, for the rim) */
void blit_andnot(UBYTE *keep, const UBYTE *mask, const Box *b)
{
    LONG off;
    UWORD words, rows, mod;
    DT0;
    if (b->x1 <= b->x0)
        return;
    rect(b, &off, &words, &rows);
    mod = ECS_BPR - words * 2;
    bwait();
    CUSTOM->bltcon0 = SRCA | SRCB | DEST | 0x30;
    CUSTOM->bltcon1 = 0;
    CUSTOM->bltafwm = 0xffff;
    CUSTOM->bltalwm = 0xffff;
    CUSTOM->bltamod = CUSTOM->bltbmod = CUSTOM->bltdmod = mod;
    CUSTOM->bltapt = (APTR)(mask + off);
    CUSTOM->bltbpt = (APTR)(keep + off);
    CUSTOM->bltdpt = (APTR)(keep + off);
    CUSTOM->bltsize = (rows << 6) | words;
    DT1(D_BLIT);
}

/* keep = keep and mask, over a box (patterns kept inside the body) */
void blit_and(UBYTE *keep, const UBYTE *mask, const Box *b)
{
    LONG off;
    UWORD words, rows, mod;
    DT0;
    if (b->x1 <= b->x0)
        return;
    rect(b, &off, &words, &rows);
    mod = ECS_BPR - words * 2;
    bwait();
    CUSTOM->bltcon0 = SRCA | SRCB | DEST | 0xc0;
    CUSTOM->bltcon1 = 0;
    CUSTOM->bltafwm = 0xffff;
    CUSTOM->bltalwm = 0xffff;
    CUSTOM->bltamod = CUSTOM->bltbmod = CUSTOM->bltdmod = mod;
    CUSTOM->bltapt = (APTR)(mask + off);
    CUSTOM->bltbpt = (APTR)(keep + off);
    CUSTOM->bltdpt = (APTR)(keep + off);
    CUSTOM->bltsize = (rows << 6) | words;
    DT1(D_BLIT);
}

/* set a plane over a box outright (the help panel's half-brite) */
void blit_fill(UBYTE *plane, const Box *b)
{
    LONG off;
    UWORD words, rows;
    if (b->x1 <= b->x0)
        return;
    rect(b, &off, &words, &rows);
    bwait();
    CUSTOM->bltcon0 = DEST | 0xff;
    CUSTOM->bltcon1 = 0;
    CUSTOM->bltdmod = ECS_BPR - words * 2;
    CUSTOM->bltdpt = (APTR)(plane + off);
    CUSTOM->bltsize = (rows << 6) | words;
}

/* put the garden back over a box, all six planes */
void blit_restore(UBYTE *const *dst, const Box *b)
{
    LONG off;
    UWORD words, rows, mod;
    int p;
    if (b->x1 <= b->x0)
        return;
    rect(b, &off, &words, &rows);
    mod = ECS_BPR - words * 2;
    for (p = 0; p < ECS_DEPTH; p++) {
        bwait();
        CUSTOM->bltcon0 = SRCA | DEST | 0xf0;
        CUSTOM->bltcon1 = 0;
        CUSTOM->bltafwm = 0xffff;
        CUSTOM->bltalwm = 0xffff;
        CUSTOM->bltamod = CUSTOM->bltdmod = mod;
        CUSTOM->bltapt = (APTR)(ecs_bg + (LONG)p * ECS_PLANE + off);
        CUSTOM->bltdpt = (APTR)(dst[p] + off);
        CUSTOM->bltsize = (rows << 6) | words;
    }
}

/* ------------------------------------------------------------ pixels */

void plot_ecs(UBYTE *const *dst, int x, int y, int colour, int masked)
{
    LONG o;
    UBYTE m;
    int p;
    if ((unsigned)x >= POND_W || (unsigned)y >= POND_H)
        return;
    o = (LONG)y * ECS_BPR + (x >> 3);
    m = 0x80 >> (x & 7);
    if (masked && (ecs_above[o] & m))
        return;
    for (p = 0; p < ECS_DEPTH; p++) {
        if ((colour >> p) & 1)
            dst[p][o] |= m;
        else
            dst[p][o] &= ~m;
    }
}

static void plot_half(UBYTE *const *dst, int x, int y)
{
    LONG o;
    UBYTE m;
    if ((unsigned)x >= POND_W || (unsigned)y >= POND_H)
        return;
    o = (LONG)y * ECS_BPR + (x >> 3);
    m = 0x80 >> (x & 7);
    if (!(ecs_above[o] & m))
        dst[5][o] |= m;
}

/* ------------------------------------------------------------ koi looks */

static ULONG lrs = 0x1234567;

static int lrnd(int n)
{
    lrs = lrs * 1103515245UL + 12345;
    return (int)((lrs >> 16) % (ULONG)n);
}

static void blob(KoiLook *k, UBYTE colour, int s0, int t0, int rs, int rt)
{
    Patch *p;
    int i;
    if (k->npatch == MAX_PATCH)
        return;
    p = &k->patch[k->npatch++];
    p->colour = colour;
    p->npts = rs < 12 ? 4 : PATCH_PTS;          /* a spot a few pixels across */
    for (i = 0; i < p->npts; i++) {
        UWORD a = (UWORD)((LONG)i * 65536 / p->npts);
        int wob = 210 + lrnd(90);
        int st = s0 + ((((LONG)COS(a) * rs) >> 14) * wob >> 8);
        st = st < 0 ? 0 : st > 255 ? 255 : st;
        p->s[i] = (WORD)((st * (ST_N - 1) + 127) / 255);        /* its station */
        p->t[i] = (WORD)(t0 + ((((LONG)SIN(a) * rt) >> 14) * wob >> 8));
    }
}

/* Patches of a colour that keep clear of each other (by a margin, in body
 * space) can share a fill and a stamp; overlapping ones would cancel. */
static void extent(const Patch *p, WORD *e)
{
    int i;
    e[0] = e[2] = p->s[0];
    e[1] = e[3] = p->t[0];
    for (i = 1; i < p->npts; i++) {
        if (p->s[i] < e[0]) e[0] = p->s[i];
        if (p->s[i] > e[2]) e[2] = p->s[i];
        if (p->t[i] < e[1]) e[1] = p->t[i];
        if (p->t[i] > e[3]) e[3] = p->t[i];
    }
}

static void join_patches(KoiLook *k)
{
    int c, g = 0, o;
    for (c = 0; c < k->npatch; c++) {
        WORD a[4], b[4];
        k->patch[c].join = 0;
        if (!c || k->patch[c].colour != k->patch[c - 1].colour) {
            g = c;
            continue;
        }
        extent(&k->patch[c], a);
        for (o = g; o < c; o++) {
            extent(&k->patch[o], b);
            if (a[0] <= b[2] + 1 && b[0] <= a[2] + 1 && a[1] <= b[3] + 12 && b[1] <= a[3] + 12)
                break;
        }
        if (o == c)
            k->patch[c].join = 1;
        else
            g = c;
    }
}

/* the varieties, as sim.c numbers them */
void ecs_looks(ULONG seed)
{
    int i, n;
    lrs = seed;
    for (i = 0; i < MAX_KOI; i++) {
        KoiLook *k = &looks[i];
        k->npatch = 0;
        k->fin = C_FIN;
        switch (sim_variety(i)) {
        case 0: case 1:                 /* kohaku, sanke: red on white */
            k->base = C_CREAM;
            for (n = 2 + lrnd(2); n > 0; n--)
                blob(k, C_RED, 60 + lrnd(150), lrnd(60) - 30, 22 + lrnd(20), 90 + lrnd(40));
            if (lrnd(10) < 7)
                blob(k, C_RED, 28, 0, 14, 70);
            if (sim_variety(i) == 1)
                for (n = 3 + lrnd(3); n > 0; n--)
                    blob(k, C_SUMI, 80 + lrnd(150), lrnd(140) - 70, 6 + lrnd(5), 16 + lrnd(12));
            break;
        case 2:                         /* showa: black with red and white */
            k->base = C_SUMI;
            for (n = 2; n > 0; n--)
                blob(k, C_RED, 50 + lrnd(160), lrnd(60) - 30, 26 + lrnd(18), 100);
            blob(k, C_CREAM, 120 + lrnd(80), lrnd(80) - 40, 18, 70);
            blob(k, C_CREAM, 8, 0, 10, 60);
            break;
        case 3:                         /* tancho: one red spot on the head */
            k->base = C_CREAM;
            blob(k, C_RED, 36, 0, 15, 46);
            break;
        case 4:
            k->base = C_GOLD;
            k->fin = C_GOLD;
            break;
        case 5:
            k->base = C_PLATINUM;
            break;
        case 6:                         /* asagi: blue back, orange flanks */
            k->base = C_ASAGI;
            k->fin = C_ORANGE;
            blob(k, C_ORANGE, 130, 150, 120, 60);
            blob(k, C_ORANGE, 130, -150, 120, 60);
            blob(k, C_PLATINUM, 0, 0, 22, 90);
            break;
        case 7:
            k->base = C_BRONZE;
            k->fin = C_BRONZE;
            break;
        default:                        /* kujaku: platinum and orange */
            k->base = C_PLATINUM;
            k->fin = C_ORANGE;
            for (n = 3; n > 0; n--)
                blob(k, C_ORANGE, 50 + lrnd(170), lrnd(100) - 50, 18 + lrnd(14), 70);
            break;
        }
        join_patches(k);
    }
}

/* Body space: s along the body, t across it (+-128 flank to flank). The
 * ribs, and the points halfway between them, are its stations, nose to
 * tail; a pattern's corners are kept as stations. */
static Pt stl[ST_N], str[ST_N];

static void stations(const KoiPose *p)
{
    int i;
    for (i = 0; i < NJ; i++) {
        stl[2 * i] = p->l[i];
        str[2 * i] = p->r[i];
    }
    for (i = 0; i + 1 < NJ; i++) {
        stl[2 * i + 1].x = (p->l[i].x + p->l[i + 1].x) >> 1;
        stl[2 * i + 1].y = (p->l[i].y + p->l[i + 1].y) >> 1;
        str[2 * i + 1].x = (p->r[i].x + p->r[i + 1].x) >> 1;
        str[2 * i + 1].y = (p->r[i].y + p->r[i + 1].y) >> 1;
    }
}

static Pt at_st(int k, int t)           /* station k, t +-128 */
{
    Pt q;
    t += 128;
    q.x = str[k].x + (WORD)(MULS16(stl[k].x - str[k].x, t) >> 8);
    q.y = str[k].y + (WORD)(MULS16(stl[k].y - str[k].y, t) >> 8);
    return q;
}

/* the body and tail fan, a rib in two along the flanks: plenty at this
 * size, and each corner is a line for the blitter */
static int outline(const KoiPose *p, Pt *v)
{
    int i, n = 0;
    v[n++] = p->nose;
    v[n++] = p->capl;
    for (i = 0; i < NJ - 1; i += 2)
        v[n++] = p->l[i];
    v[n++] = p->l[NJ - 1];
    for (i = 0; i < TAIL_K; i++)
        v[n++] = p->ttip[i];
    v[n++] = p->r[NJ - 1];
    for (i = (NJ - 2) & ~1; i >= 0; i -= 2)
        v[n++] = p->r[i];
    v[n++] = p->capr;
    return n;
}

/* ------------------------------------------------------------ a frame */

/* the painter holds the blitter while it calls these */

void ecs_koi(UBYTE *const *dst, const KoiPose *p, Box *dirty)
{
    const KoiLook *k = &looks[p->id];
    UBYTE *body = ecs_scratch[0], *layer = ecs_scratch[1];
    Pt v[POLY_MAX];
    Box bb = { 0, 0, 0, 0 }, lb = { 0, 0, 0, 0 };
    int i, n, c;

    /* the body's mask first: its shadow on the floor is the same shape */
    poly_edges(body, v, outline(p, v), &bb);
    poly_fill(body, &bb);
    blit_shadow(dst[5], body, &bb, (p->shx + 8) >> 4, (p->shy + 8) >> 4, dirty);

    /* the pectoral fins, stippled, then the body over their roots (its
     * outline takes in the tail, solid); a fin's middle root lies
     * between the others */
    for (i = 0; i < 2; i++) {
        n = 0;
        for (c = 0; c < FIN_K; c++)
            v[n++] = p->fin[i].tip[c];
        v[n++] = p->fin[i].base[FIN_K - 1];
        v[n++] = p->fin[i].base[0];
        poly_edges(layer, v, n, &lb);
    }
    poly_fill(layer, &lb);
    poly_stipple(layer, &lb);
    blit_colour(dst, layer, &lb, k->fin, 0, 5);
    blit_clear(layer, &lb);
    blit_colour(dst, body, &bb, k->base, 0, 5);

    /* patterns, kept inside the body, a fill for each run of patches
     * that keep apart. Every koi colour has plane 4 set and 5 clear, as
     * the body stamp left them: planes 0-3 will do */
    stations(p);
    for (c = 0; c < k->npatch; ) {
        int colour = k->patch[c].colour;
        Box pb = { 0, 0, 0, 0 };
        do {
            const Patch *pa = &k->patch[c++];
            for (i = 0; i < pa->npts; i++)
                v[i] = at_st(pa->s[i], pa->t[i]);
            poly_edges(layer, v, pa->npts, &pb);
        } while (c < k->npatch && k->patch[c].join);
        poly_fill(layer, &pb);
        blit_and(layer, body, &pb);
        blit_colour(dst, layer, &pb, colour, 0, 3);
        blit_clear(layer, &pb);
    }

    /* the half-brite rim round the edge (the body less itself worn back),
     * wider deeper down; or all of a deep koi */
    if (p->depth >= 3) {
        blit_colour(dst, body, &bb, C_HALF, 5, 5);
    } else {
        blit_erode(layer, body, &bb, p->depth >= 2 ? 3 : 2);
        blit_andnot(layer, body, &bb);
        blit_colour(dst, layer, &bb, C_HALF, 5, 5);
        blit_clear(layer, &bb);
    }
    bwait();
    for (i = 0; i < 2; i++)
        plot_ecs(dst, p->eye[i].x >> 4, p->eye[i].y >> 4, C_SUMI, 1);
    blit_clear(body, &bb);
    box_add(dirty, bb.x0, bb.y0, bb.x1, bb.y1);
    box_add(dirty, lb.x0, lb.y0, lb.x1, lb.y1);
}

/* a ripple: a dotted ring in the ripple colour, fainter as it spreads */
void ecs_ripple(UBYTE *const *dst, const Ripple *r, Box *dirty)
{
    int cx = r->x >> 4, cy = r->y >> 4, rad = r->r >> 4;
    int x = rad, y = 0, err = 1 - rad, step = r->strength == 0 ? 1 : 2, n = 0;
    if (rad < 1)
        return;
    while (x >= y) {
        if ((n++ & (step - 1)) == 0) {
            plot_ecs(dst, cx + x, cy + y, C_RIPPLE, 1);
            plot_ecs(dst, cx - x, cy + y, C_RIPPLE, 1);
            plot_ecs(dst, cx + x, cy - y, C_RIPPLE, 1);
            plot_ecs(dst, cx - x, cy - y, C_RIPPLE, 1);
            plot_ecs(dst, cx + y, cy + x, C_RIPPLE, 1);
            plot_ecs(dst, cx - y, cy + x, C_RIPPLE, 1);
            plot_ecs(dst, cx + y, cy - x, C_RIPPLE, 1);
            plot_ecs(dst, cx - y, cy - x, C_RIPPLE, 1);
        }
        y++;
        if (err < 0) {
            err += 2 * y + 1;
        } else {
            x--;
            err += 2 * (y - x) + 1;
        }
    }
    box_add(dirty, cx - rad - 1, cy - rad - 1, cx + rad + 2, cy + rad + 2);
}

void ecs_floater(UBYTE *const *dst, const Floater *f, Box *dirty)
{
    static const UBYTE leaf[4] = { C_RED, C_ORANGE, C_GOLD, C_CREAM };
    int x = f->x >> 4, y = f->y >> 4, h = f->h >> 4, c;
    if (f->kind == FL_PELLET) {
        plot_ecs(dst, x, y, C_BRONZE, 1);
        plot_ecs(dst, x + 1, y, C_BRONZE, 1);
        plot_ecs(dst, x, y + 1, C_BRONZE + C_HALF, 1);
        box_add(dirty, x - 1, y - 1, x + 3, y + 3);
        return;
    }
    c = leaf[f->tex & 3];
    if (h > 0) {
        /* falling: its shadow, then the leaf above it */
        int sx = x + h * 9 / 16, sy = y + h * 12 / 16;
        plot_half(dst, sx, sy);
        plot_half(dst, sx + 1, sy);
        plot_half(dst, sx, sy + 1);
        box_add(dirty, sx - 1, sy - 1, sx + 3, sy + 3);
    }
    plot_ecs(dst, x, y, c, h == 0);
    plot_ecs(dst, x + 1, y, c, h == 0);
    plot_ecs(dst, x, y + 1, c, h == 0);
    if (f->kind == FL_LEAF) {
        plot_ecs(dst, x - 1, y, c, h == 0);
        plot_ecs(dst, x, y - 1, c, h == 0);
        plot_ecs(dst, x + 1, y + 1, C_DARKRED, h == 0);
    }
    box_add(dirty, x - 2, y - 2, x + 3, y + 3);
}

void ecs_dragon_shadow(UBYTE *const *dst, const Dragonfly *d, Box *dirty)
{
    UWORD a = (UWORD)(d->angle * (65536 / DF_ANGLES));
    int cx = d->x + 8 + d->h * 9 / 16, cy = d->y + 8 + d->h * 12 / 16, k;
    WORD c = COS(a) >> 6, s = SIN(a) >> 6;      /* 1/256 */
    for (k = -5; k <= 4; k++)
        plot_half(dst, cx + (MULS16(k, c) >> 8), cy + (MULS16(k, s) >> 8));
    for (k = -5; k <= 5; k++)
        plot_half(dst, cx + (MULS16(k, -s) >> 8) + (c >> 7), cy + (MULS16(k, c) >> 8) + (s >> 7));
    box_add(dirty, cx - 7, cy - 7, cx + 8, cy + 8);
}

/* Drawing the pond on OCS/ECS: the CPU scan-fills polygons into one-plane
 * masks (screen-aligned scratch planes in chip RAM) and the blitter stamps
 * them into the six bitplanes, never where something stands above the
 * water. The half-brite plane does the shading: a koi's shadow is one
 * plane set beneath it, its flanks a half-brite rim, a deep koi all
 * half-brite. 68000 maths: 16-bit multiplies and divides only. */
#include <exec/types.h>
#include <hardware/custom.h>
#include <hardware/blit.h>
#include <proto/graphics.h>
#include "../koi.h"
#include "pond_ecs.h"
#include "draw_ecs.h"

#define CUSTOM ((volatile struct Custom *)0xdff000)

UBYTE *ecs_scratch[2];                  /* chip: [0] the body, [1] a layer */
UBYTE *ecs_bg, *ecs_above;
static KoiLook looks[MAX_KOI];

static WORD divs(LONG a, WORD b)        /* 32/16 divide, result clamped */
{
    LONG lim = (LONG)(b < 0 ? -b : b) << 15;
    if (a >= lim)
        return b < 0 ? -32767 : 32767;
    if (a <= -lim)
        return b < 0 ? 32767 : -32767;
    __asm__("divs.w %1,%0" : "+d"(a) : "d"(b));
    return (WORD)a;
}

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

/* Scan-fill a polygon (even-odd) of n points (1/16 px), offset by dx,dy,
 * into a one-plane mask. mode: F_OR sets the bits, F_NOTABOVE sets them
 * only where nothing stands above the water, F_CLIP only where clip has
 * bits (the body, for patterns); stipple sets every other pixel. */
#define POLY_MAX 40

void fill_poly(UBYTE *plane, const Pt *v, int n, int dx, int dy, int mode, int stipple,
               const UBYTE *clip, Box *box)
{
    struct { LONG x; WORD s, y0, y1; } e[POLY_MAX];
    UBYTE act[POLY_MAX], ord[POLY_MAX];
    LONG xs[POLY_MAX];
    int ne = 0, na = 0, i, j, next = 0, jmin = POND_H, jmax = 0;

    if (n > POLY_MAX)
        n = POLY_MAX;
    for (i = 0; i < n; i++) {
        WORD ax = v[i].x + dx, ay = v[i].y + dy;
        WORD bx = v[i + 1 < n ? i + 1 : 0].x + dx, by = v[i + 1 < n ? i + 1 : 0].y + dy;
        int j0, j1, k;
        WORD s;
        if (ay > by) {
            WORD t = ax; ax = bx; bx = t;
            t = ay; ay = by; by = t;
        }
        j0 = (ay + 7) >> 4;
        j1 = (by + 7) >> 4;
        if (j0 < 0) j0 = 0;
        if (j1 > POND_H) j1 = POND_H;
        if (j0 >= j1)
            continue;
        s = divs((LONG)(bx - ax) << 8, (WORD)(by - ay));      /* 1/256 px a row */
        for (k = ne; k > 0 && e[ord[k - 1]].y0 > j0; k--)
            ord[k] = ord[k - 1];
        ord[k] = ne;
        e[ne].s = s;
        e[ne].x = ((LONG)ax << 4) + (((WORD)(j0 * 16 + 8 - ay) * (LONG)s) >> 4);
        e[ne].y0 = j0;
        e[ne].y1 = j1;
        ne++;
        if (j0 < jmin) jmin = j0;
        if (j1 > jmax) jmax = j1;
    }
    for (j = jmin; j < jmax; j++) {
        int k, m = 0;
        UWORD pat = stipple ? ((j & 1) ? 0xaaaa : 0x5555) : 0xffff;
        UWORD *row = (UWORD *)(plane + j * ECS_BPR);
        const UWORD *crow = (const UWORD *)(clip + j * ECS_BPR);
        while (next < ne && e[ord[next]].y0 == j)
            act[na++] = ord[next++];
        for (k = 0; k < na; k++) {
            LONG x;
            int q;
            if (e[act[k]].y1 <= j) {
                act[k--] = act[--na];
                continue;
            }
            x = e[act[k]].x;
            for (q = m; q > 0 && xs[q - 1] > x; q--)
                xs[q] = xs[q - 1];
            xs[q] = x;
            m++;
        }
        for (k = 0; k + 1 < m; k += 2) {
            int a = (int)((xs[k] + 127) >> 8), b = (int)((xs[k + 1] + 127) >> 8), w, w1;
            if (a < 0) a = 0;
            if (b > POND_W) b = POND_W;
            if (a >= b)
                continue;
            if (box)
                box_add(box, a, j, b, j + 1);
            w = a >> 4;
            w1 = (b - 1) >> 4;
            for (; w <= w1; w++) {
                UWORD bits = pat;
                if (w == a >> 4)
                    bits &= 0xffff >> (a & 15);
                if (w == w1)
                    bits &= 0xffff << (15 - ((b - 1) & 15));
                if (mode == F_NOTABOVE)
                    bits &= ~crow[w];
                else if (mode == F_CLIP)
                    bits &= crow[w];
                row[w] |= bits;
            }
        }
        for (k = 0; k < na; k++)
            e[act[k]].x += e[act[k]].s;
    }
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
    if (b->x1 <= b->x0)
        return;
    rect(b, &off, &words, &rows);
    mod = ECS_BPR - words * 2;
    for (p = p0; p <= p1; p++) {
        WaitBlit();
        CUSTOM->bltcon0 = SRCA | SRCB | SRCC | DEST | ((colour >> p) & 1 ? 0xba : 0x8a);
        CUSTOM->bltcon1 = 0;
        CUSTOM->bltafwm = 0xffff;
        CUSTOM->bltalwm = 0xffff;
        CUSTOM->bltamod = CUSTOM->bltbmod = CUSTOM->bltcmod = CUSTOM->bltdmod = mod;
        CUSTOM->bltapt = (APTR)(mask + off);
        CUSTOM->bltbpt = (APTR)(ecs_above + off);
        CUSTOM->bltcpt = (APTR)(dst[p] + off);
        CUSTOM->bltdpt = (APTR)(dst[p] + off);
        CUSTOM->bltsize = (rows << 6) | words;
    }
}

void blit_clear(UBYTE *plane, const Box *b)
{
    LONG off;
    UWORD words, rows;
    if (b->x1 <= b->x0)
        return;
    rect(b, &off, &words, &rows);
    WaitBlit();
    CUSTOM->bltcon0 = DEST;
    CUSTOM->bltcon1 = 0;
    CUSTOM->bltdmod = ECS_BPR - words * 2;
    CUSTOM->bltdpt = (APTR)(plane + off);
    CUSTOM->bltsize = (rows << 6) | words;
}

/* set a plane over a box outright (the help panel's half-brite) */
void blit_fill(UBYTE *plane, const Box *b)
{
    LONG off;
    UWORD words, rows;
    if (b->x1 <= b->x0)
        return;
    rect(b, &off, &words, &rows);
    WaitBlit();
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
        WaitBlit();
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
    for (i = 0; i < PATCH_PTS; i++) {
        UWORD a = (UWORD)(i * (65536 / PATCH_PTS));
        int wob = 210 + lrnd(90);
        p->s[i] = (WORD)(s0 + ((((LONG)COS(a) * rs) >> 14) * wob >> 8));
        p->t[i] = (WORD)(t0 + ((((LONG)SIN(a) * rt) >> 14) * wob >> 8));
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
    }
}

/* body space (s 0..255 nose to tail, t +-128 flank to flank) to screen */
static Pt map_st(const KoiPose *p, int s, int t)
{
    int f, i, fr;
    Pt l, r, q;
    if (s < 0) s = 0;
    if (s > 255) s = 255;
    f = s * (NJ - 1);
    i = f >> 8;
    fr = f & 255;
    if (i >= NJ - 1) {
        i = NJ - 2;
        fr = 255;
    }
    l.x = p->l[i].x + (WORD)(((WORD)(p->l[i + 1].x - p->l[i].x) * (LONG)fr) >> 8);
    l.y = p->l[i].y + (WORD)(((WORD)(p->l[i + 1].y - p->l[i].y) * (LONG)fr) >> 8);
    r.x = p->r[i].x + (WORD)(((WORD)(p->r[i + 1].x - p->r[i].x) * (LONG)fr) >> 8);
    r.y = p->r[i].y + (WORD)(((WORD)(p->r[i + 1].y - p->r[i].y) * (LONG)fr) >> 8);
    t += 128;
    q.x = r.x + (WORD)(((WORD)(l.x - r.x) * (LONG)t) >> 8);
    q.y = r.y + (WORD)(((WORD)(l.y - r.y) * (LONG)t) >> 8);
    return q;
}

static int outline(const KoiPose *p, Pt *v)
{
    int i, n = 0;
    v[n++] = p->nose;
    v[n++] = p->capl;
    for (i = 0; i < NJ; i++)
        v[n++] = p->l[i];
    for (i = 0; i < TAIL_K; i++)
        v[n++] = p->ttip[i];
    for (i = NJ - 1; i >= 0; i--)
        v[n++] = p->r[i];
    v[n++] = p->capr;
    return n;
}

/* ------------------------------------------------------------ a frame */

void ecs_shadow(UBYTE *const *dst, const KoiPose *p, Box *dirty)
{
    Pt v[NJ * 2 + TAIL_K + 3];
    fill_poly(dst[5], v, outline(p, v), p->shx, p->shy, F_NOTABOVE, 0, ecs_above, dirty);
}

void ecs_koi(UBYTE *const *dst, const KoiPose *p, Box *dirty)
{
    const KoiLook *k = &looks[p->id];
    UBYTE *body = ecs_scratch[0], *layer = ecs_scratch[1];
    Pt v[POLY_MAX];
    Box bb = { 0, 0, 0, 0 }, lb = { 0, 0, 0, 0 };
    int i, n, c;
    int inner = p->depth >= 2 ? 100 : 158;      /* rim width: deeper, wider */

    /* fins first, stippled: the body covers their roots */
    for (i = 0; i < 2; i++) {
        n = 0;
        for (c = 0; c < FIN_K; c++)
            v[n++] = p->fin[i].tip[c];
        for (c = FIN_K - 1; c >= 0; c--)
            v[n++] = p->fin[i].base[c];
        fill_poly(layer, v, n, 0, 0, F_OR, 1, 0, &lb);
    }
    n = 0;
    for (c = 0; c < TAIL_K; c++)
        v[n++] = p->ttip[c];
    for (c = TAIL_K - 1; c >= 0; c--)
        v[n++] = p->tbase[c];
    fill_poly(layer, v, n, 0, 0, F_OR, 1, 0, &lb);
    blit_colour(dst, layer, &lb, k->fin, 0, 5);
    blit_clear(layer, &lb);

    n = outline(p, v);
    WaitBlit();
    fill_poly(body, v, n, 0, 0, F_OR, 0, 0, &bb);
    blit_colour(dst, body, &bb, k->base, 0, 5);

    /* patterns, a colour at a time, kept inside the body */
    for (c = 0; c < k->npatch; c++) {
        const Patch *pa = &k->patch[c];
        Box pb = { 0, 0, 0, 0 };
        for (i = 0; i < PATCH_PTS; i++)
            v[i] = map_st(p, pa->s[i], pa->t[i]);
        WaitBlit();
        fill_poly(layer, v, PATCH_PTS, 0, 0, F_CLIP, 0, body, &pb);
        blit_colour(dst, layer, &pb, pa->colour, 0, 5);
        blit_clear(layer, &pb);
    }

    /* the half-brite rim along the flanks, or all of a deep koi */
    if (p->depth >= 3) {
        blit_colour(dst, body, &bb, C_HALF, 5, 5);
    } else {
        Box ib = { 0, 0, 0, 0 };
        int y, w;
        static const UBYTE ss[9] = { 0, 32, 64, 96, 128, 160, 192, 224, 255 };
        int tin = inner / 2;
        n = 0;
        for (i = 0; i < 9; i++)
            v[n++] = map_st(p, ss[i], tin);
        for (i = 8; i >= 0; i--)
            v[n++] = map_st(p, ss[i], -tin);
        WaitBlit();
        fill_poly(layer, v, n, 0, 0, F_OR, 0, 0, &ib);
        for (y = bb.y0; y < bb.y1; y++) {
            UWORD *lr = (UWORD *)(layer + y * ECS_BPR), *br = (UWORD *)(body + y * ECS_BPR);
            for (w = bb.x0 >> 4; w < (bb.x1 + 15) >> 4; w++)
                lr[w] = br[w] & ~lr[w];
        }
        blit_colour(dst, layer, &bb, C_HALF, 5, 5);
        blit_clear(layer, &bb);
    }
    WaitBlit();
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
        if (n++ % step == 0) {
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
        plot_half(dst, cx + ((k * c) >> 8), cy + ((k * s) >> 8));
    for (k = -5; k <= 5; k++)
        plot_half(dst, cx + ((k * -s) >> 8) + (c >> 7), cy + ((k * c) >> 8) + (s >> 7));
    box_add(dirty, cx - 7, cy - 7, cx + 8, cy + 8);
}

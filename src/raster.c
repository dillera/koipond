/* Triangle rasteriser for the chunky frame. Positions are in 1/16 px,
 * texture coordinates in 1/256 texel; pixel centres sit at +0.5, so
 * neighbouring triangles neither overlap nor leave gaps. */
#include "raster.h"

UBYTE *r_frame;
const UBYTE *r_above;
UBYTE *r_dirty;

/* note the tiles a span of row j, columns [a, b), lands in */
#define DIRTY(j, a, b) do { UBYTE *d_ = r_dirty + ((j) / TILE_H) * TILES_X; \
                            int c_ = (a) >> 5, e_ = ((b) - 1) >> 5; \
                            for (; c_ <= e_; c_++) d_[c_] = 1; } while (0)
#define DIRTY1(x, y) (r_dirty[((y) / TILE_H) * TILES_X + ((x) >> 5)] = 1)
#ifdef HOST_STATS
long r_pixels, r_tris;
#define STAT(x) x
#else
#define STAT(x)
#endif

/* 1/dy for edge slopes, dy in 1/16 px: slope = dx * rcp[dy] >> 8 */
#define RCP_N 4096
static LONG rcp[RCP_N];

void raster_init(void)
{
    LONG i;
    rcp[0] = 0;
    for (i = 1; i < RCP_N; i++)
        rcp[i] = (1L << 24) / i;
}


static LONG slope(LONG dx, LONG dy)
{
    if (dy <= 0)
        return 0;
    if (dy < RCP_N)
        return MULSHR(dx, rcp[dy], 8);
    return (dx << 12) / (dy >> 4);
}

/* Per-mode spans. The texture widths are constants in the common cases
 * (body 64, fins and leaves 8, shadows 1) so the index is shifts and adds,
 * and unmasked spans skip the above-water test entirely. */
#define TEXEL(ul) tex[(((v) >> 16) << (ul)) + ((u) >> 16)]
#define STEP p++; u += du; v += dv

#define TEX_LOOP(ul) \
    if (ab) { while (n--) { if (!*ab++) *p = lut[TEXEL(ul)]; STEP; } } \
    else    { while (n--) { *p = lut[TEXEL(ul)]; STEP; } }

#define LUTTEX_LOOP(ul) \
    if (ab) { while (n--) { if (!*ab++) *p = luts[TEXEL(ul)][*p]; STEP; } } \
    else    { while (n--) { *p = luts[TEXEL(ul)][*p]; STEP; } }

static void span(UBYTE *p, const UBYTE *ab, int n, LONG u, LONG v, LONG du, LONG dv,
                 const Shader *sh)
{
    const UBYTE *tex = sh->tex, *lut = sh->lut;
    const UBYTE *const *luts = sh->luts;
    UBYTE c;

    switch (sh->mode) {
    case M_TEX:
        if (sh->texul == TEX_UL) {
            TEX_LOOP(TEX_UL)
        } else {
            int ul = sh->texul;
            TEX_LOOP(ul)
        }
        break;
    case M_LUTTEX:
        if (sh->texul == 0) {
            LUTTEX_LOOP(0)
        } else if (sh->texul == FTEX_UL) {
            LUTTEX_LOOP(FTEX_UL)
        } else {
            int ul = sh->texul;
            LUTTEX_LOOP(ul)
        }
        break;
    case M_TEXKEY:
        while (n--) {
            c = TEXEL(3);
            if (c && !(ab && *ab))
                *p = c;
            if (ab)
                ab++;
            STEP;
        }
        break;
    case M_LUTKEY:
        while (n--) {
            if (TEXEL(3) && !(ab && *ab))
                *p = lut[*p];
            if (ab)
                ab++;
            STEP;
        }
        break;
    case M_LUT:
        if (ab) {
            while (n--) {
                if (!*ab++)
                    *p = lut[*p];
                p++;
            }
        } else {
            while (n--) {
                *p = lut[*p];
                p++;
            }
        }
        break;
    default:
        c = sh->colour;
        while (n--) {
            if (!ab || !*ab)
                *p = c;
            if (ab)
                ab++;
            p++;
        }
        break;
    }
}

void tri(const Vtx *v0, const Vtx *v1, const Vtx *v2, const Shader *sh)
{
    const Vtx *t;
    LONG area, dudx = 0, dvdx = 0, dudy = 0, dvdy = 0;
    LONG xa, xb, sa, sb, ru = 0, rv = 0, yc;
    int j, jmid, jend, left_short;
    const UBYTE *mask = sh->masked ? r_above : 0;
    STAT(r_tris++);

    if (v1->y < v0->y) { t = v0; v0 = v1; v1 = t; }
    if (v2->y < v0->y) { t = v0; v0 = v2; v2 = t; }
    if (v2->y < v1->y) { t = v1; v1 = v2; v2 = t; }

    j = (v0->y + 7) >> 4;
    jmid = (v1->y + 7) >> 4;
    jend = (v2->y + 7) >> 4;
    if (jend <= 0 || j >= POND_H || j >= jend || v2->y - v0->y >= 160 * 16)
        return;
    {
        WORD mn = v0->x, mx = v0->x;
        if (v1->x < mn) mn = v1->x;
        if (v2->x < mn) mn = v2->x;
        if (v1->x > mx) mx = v1->x;
        if (v2->x > mx) mx = v2->x;
        if (mx - mn > 160 * 16 || mx < 0 || mn >= POND_W * 16)
            return;
    }

    {
        LONG dx1 = v1->x - v0->x, dy1 = v1->y - v0->y;
        LONG dx2 = v2->x - v0->x, dy2 = v2->y - v0->y;
        area = dx1 * dy2 - dx2 * dy1;
        if (area == 0)
            return;
        if (sh->mode != M_LUT && sh->mode != M_SOLID) {
            /* one divide: d/dx = num/area, scaled to 16.16 */
            LONG a = area < 0 ? -area : area, inv;
            LONG du1 = v1->u - v0->u, du2 = v2->u - v0->u;
            LONG dv1 = v1->v - v0->v, dv2 = v2->v - v0->v;
            int k = 0;
            while (a >= 16384) {
                a >>= 1;
                k++;
            }
            inv = (1L << 30) / a;
            if (area < 0)
                inv = -inv;
            dudx = MULSHR(du1 * dy2 - du2 * dy1, inv, 18) >> k;
            dudy = MULSHR(du2 * dx1 - du1 * dx2, inv, 18) >> k;
            dvdx = MULSHR(dv1 * dy2 - dv2 * dy1, inv, 18) >> k;
            dvdy = MULSHR(dv2 * dx1 - dv1 * dx2, inv, 18) >> k;
        }
    }
    left_short = area < 0;

    if (j < 0)
        j = 0;
    if (jend > POND_H)
        jend = POND_H;
    yc = j * 16 + 8;

    /* edges and texture coordinates step a row at a time */
    sa = slope(v2->x - v0->x, v2->y - v0->y);
    xa = ((LONG)v0->x << 12) + (((yc - v0->y) * sa) >> 4);
    if (j < jmid) {
        sb = slope(v1->x - v0->x, v1->y - v0->y);
        xb = ((LONG)v0->x << 12) + (((yc - v0->y) * sb) >> 4);
    } else {
        sb = slope(v2->x - v1->x, v2->y - v1->y);
        xb = ((LONG)v1->x << 12) + (((yc - v1->y) * sb) >> 4);
    }
    if (sh->mode != M_LUT && sh->mode != M_SOLID) {
        ru = (v0->u << 8) + MULSHR(yc - v0->y, dudy, 4) + MULSHR(8 - v0->x, dudx, 4);
        rv = (v0->v << 8) + MULSHR(yc - v0->y, dvdy, 4) + MULSHR(8 - v0->x, dvdx, 4);
    }

    for (; j < jend; j++, yc += 16) {
        LONG xl, xr, o;
        int xs, xe;
        if (j == jmid) {
            sb = slope(v2->x - v1->x, v2->y - v1->y);
            xb = ((LONG)v1->x << 12) + (((yc - v1->y) * sb) >> 4);
        }
        if (left_short) {
            xl = xb;
            xr = xa;
        } else {
            xl = xa;
            xr = xb;
        }
        xs = (xl + 0x7fff) >> 16;
        xe = (xr + 0x7fff) >> 16;
        xa += sa;
        xb += sb;
        if (xs < 0)
            xs = 0;
        if (xe > POND_W)
            xe = POND_W;
        if (xs < xe) {
            o = j * POND_W + xs;
            DIRTY(j, xs, xe);
            STAT(r_pixels += xe - xs);
            span(r_frame + o, mask ? mask + o : 0, xe - xs,
                 ru + xs * dudx, rv + xs * dvdx, dudx, dvdx, sh);
        }
        ru += dudy;
        rv += dvdy;
    }
}

void plot(int x, int y, UBYTE c, int masked)
{
    LONG o;
    if ((unsigned)x >= POND_W || (unsigned)y >= POND_H)
        return;
    o = y * POND_W + x;
    DIRTY1(x, y);
    if (!masked || !r_above[o])
        r_frame[o] = c;
}

static void plot_lut(int x, int y, const UBYTE *lut)
{
    LONG o;
    if ((unsigned)x >= POND_W || (unsigned)y >= POND_H)
        return;
    o = y * POND_W + x;
    DIRTY1(x, y);
    if (!r_above[o])
        r_frame[o] = lut[r_frame[o]];
}

/* A ripple: one pixel wide circle, tinted through lut. */
void ring(int cx, int cy, int r, const UBYTE *lut)
{
    int x = r, y = 0, err = 1 - r;
    if (r <= 0)
        return;
    while (x >= y) {
        /* each pixel once, or the tint would apply twice */
        if (y == 0) {
            plot_lut(cx + x, cy, lut);
            plot_lut(cx - x, cy, lut);
            plot_lut(cx, cy + x, lut);
            plot_lut(cx, cy - x, lut);
        } else {
            plot_lut(cx + x, cy + y, lut);
            plot_lut(cx - x, cy + y, lut);
            plot_lut(cx + x, cy - y, lut);
            plot_lut(cx - x, cy - y, lut);
            if (x != y) {
                plot_lut(cx + y, cy + x, lut);
                plot_lut(cx - y, cy + x, lut);
                plot_lut(cx + y, cy - x, lut);
                plot_lut(cx - y, cy - x, lut);
            }
        }
        y++;
        if (err < 0) {
            err += 2 * y + 1;
        } else {
            x--;
            err += 2 * (y - x) + 1;
        }
    }
}

/* ------------------------------------------------------------ polygons */

/* Fill a polygon (even-odd, any shape) through a lookup table: shadows
 * and fin membranes. One pass of scanlines with an active edge list, so
 * a koi's whole silhouette costs about what one of its triangles did. */
#define POLY_MAX 40

void poly_lut(const Pt *v, int n, int dx, int dy, const UBYTE *lut, int masked)
{
    struct { LONG x, s; WORD y0, y1; } e[POLY_MAX];
    UBYTE act[POLY_MAX], ord[POLY_MAX];
    LONG xs[POLY_MAX];
    int ne = 0, na = 0, i, j, next = 0, jmin = POND_H, jmax = 0;
    const UBYTE *mask = masked ? r_above : 0;

    if (n > POLY_MAX)
        n = POLY_MAX;
    for (i = 0; i < n; i++) {
        LONG ax = v[i].x + dx, ay = v[i].y + dy;
        LONG bx = v[i + 1 < n ? i + 1 : 0].x + dx, by = v[i + 1 < n ? i + 1 : 0].y + dy;
        LONG s;
        int j0, j1, k;
        if (ay > by) {
            LONG t = ax; ax = bx; bx = t;
            t = ay; ay = by; by = t;
        }
        j0 = (ay + 7) >> 4;
        j1 = (by + 7) >> 4;
        if (j0 < 0)
            j0 = 0;
        if (j1 > POND_H)
            j1 = POND_H;
        if (j0 >= j1)
            continue;
        s = slope(bx - ax, by - ay);
        /* edges stay put; their order by starting row is kept in ord[] */
        for (k = ne; k > 0 && e[ord[k - 1]].y0 > j0; k--)
            ord[k] = ord[k - 1];
        ord[k] = ne;
        k = ne;
        e[k].s = s;
        e[k].x = (ax << 12) + MULSHR(j0 * 16 + 8 - ay, s, 4);
        e[k].y0 = j0;
        e[k].y1 = j1;
        ne++;
        if (j0 < jmin) jmin = j0;
        if (j1 > jmax) jmax = j1;
    }
    for (j = jmin; j < jmax; j++) {
        int k, m = 0;
        LONG o = (LONG)j * POND_W;
        while (next < ne && e[ord[next]].y0 == j)
            act[na++] = ord[next++];
        for (k = 0; k < na; k++) {
            if (e[act[k]].y1 <= j) {
                act[k--] = act[--na];
                continue;
            }
            {
                LONG x = e[act[k]].x;
                int q;
                for (q = m; q > 0 && xs[q - 1] > x; q--)
                    xs[q] = xs[q - 1];
                xs[q] = x;
                m++;
            }
        }
        for (k = 0; k + 1 < m; k += 2) {
            int a = (xs[k] + 0x7fff) >> 16, b = (xs[k + 1] + 0x7fff) >> 16;
            UBYTE *p;
            if (a < 0) a = 0;
            if (b > POND_W) b = POND_W;
            if (a >= b)
                continue;
            DIRTY(j, a, b);
            p = r_frame + o + a;
            if (mask) {
                const UBYTE *ab = mask + o + a;
                for (; a < b; a++, p++)
                    if (!*ab++)
                        *p = lut[*p];
            } else {
                for (; a < b; a++, p++)
                    *p = lut[*p];
            }
        }
        for (k = 0; k < na; k++)
            e[act[k]].x += e[act[k]].s;
    }
}

/* a thin line tinted through a table: fin rays */
void line_lut(Pt a, Pt b, const UBYTE *lut, int masked)
{
    LONG dx = b.x - a.x, dy = b.y - a.y;
    LONG adx = dx < 0 ? -dx : dx, ady = dy < 0 ? -dy : dy;
    int n = (int)((adx > ady ? adx : ady) >> 4), i;
    LONG x = ((LONG)a.x << 12), y = ((LONG)a.y << 12), sx, sy;
    if (n <= 0)
        return;
    sx = (dx << 12) / n;
    sy = (dy << 12) / n;
    for (i = 0; i < n; i++, x += sx, y += sy) {
        int px = x >> 16, py = y >> 16;
        LONG o;
        if ((unsigned)px >= POND_W || (unsigned)py >= POND_H)
            continue;
        o = (LONG)py * POND_W + px;
        DIRTY1(px, py);
        if (!masked || !r_above[o])
            r_frame[o] = lut[r_frame[o]];
    }
}

/* A textured polygon: texture coordinates ride down the outline's edges
 * and are interpolated across each span. A koi's body is one of these,
 * so its cost is a few dozen spans rather than dozens of triangles. */
static LONG rcp16[POND_W + 1];

void poly_tex(const Vtx *v, int n, const Shader *sh)
{
    struct { LONG x, s, u, du, w, dw; WORD y0, y1; } e[POLY_MAX];
    struct { LONG x, u, w; } xs[POLY_MAX];
    UBYTE act[POLY_MAX], ord[POLY_MAX];
    int ne = 0, na = 0, i, j, next = 0, jmin = POND_H, jmax = 0;
    const UBYTE *mask = sh->masked ? r_above : 0;

    if (!rcp16[1])
        for (i = 1; i <= POND_W; i++)
            rcp16[i] = 65536L / i;
    if (n > POLY_MAX)
        n = POLY_MAX;
    for (i = 0; i < n; i++) {
        const Vtx *a = &v[i], *b = &v[i + 1 < n ? i + 1 : 0], *t;
        LONG dy;
        int j0, j1, k;
        if (a->y > b->y) {
            t = a; a = b; b = t;
        }
        j0 = (a->y + 7) >> 4;
        j1 = (b->y + 7) >> 4;
        if (j0 < 0)
            j0 = 0;
        if (j1 > POND_H)
            j1 = POND_H;
        if (j0 >= j1)
            continue;
        for (k = ne; k > 0 && e[ord[k - 1]].y0 > j0; k--)
            ord[k] = ord[k - 1];
        ord[k] = ne;
        k = ne;
        dy = b->y - a->y;
        e[k].s = slope(b->x - a->x, dy);
        e[k].du = slope(b->u - a->u, dy) >> 4;
        e[k].dw = slope(b->v - a->v, dy) >> 4;
        e[k].x = ((LONG)a->x << 12) + MULSHR(j0 * 16 + 8 - a->y, e[k].s, 4);
        e[k].u = (a->u << 8) + MULSHR(j0 * 16 + 8 - a->y, e[k].du, 4);
        e[k].w = (a->v << 8) + MULSHR(j0 * 16 + 8 - a->y, e[k].dw, 4);
        e[k].y0 = j0;
        e[k].y1 = j1;
        ne++;
        if (j0 < jmin) jmin = j0;
        if (j1 > jmax) jmax = j1;
    }
    for (j = jmin; j < jmax; j++) {
        int k, m = 0;
        LONG o = (LONG)j * POND_W;
        while (next < ne && e[ord[next]].y0 == j)
            act[na++] = ord[next++];
        for (k = 0; k < na; k++) {
            int ek = act[k], q;
            if (e[ek].y1 <= j) {
                act[k--] = act[--na];
                continue;
            }
            for (q = m; q > 0 && xs[q - 1].x > e[ek].x; q--)
                xs[q] = xs[q - 1];
            xs[q].x = e[ek].x;
            xs[q].u = e[ek].u;
            xs[q].w = e[ek].w;
            m++;
        }
        for (k = 0; k + 1 < m; k += 2) {
            int a = (xs[k].x + 0x7fff) >> 16, b = (xs[k + 1].x + 0x7fff) >> 16;
            int wpx = (int)((xs[k + 1].x - xs[k].x) >> 16);
            LONG du, dw, f;
            if (wpx < 1)
                wpx = 1;
            if (wpx > POND_W)
                wpx = POND_W;
            du = MULSHR(xs[k + 1].u - xs[k].u, rcp16[wpx], 16);
            dw = MULSHR(xs[k + 1].w - xs[k].w, rcp16[wpx], 16);
            if (a < 0)
                a = 0;
            if (b > POND_W)
                b = POND_W;
            if (a >= b)
                continue;
            DIRTY(j, a, b);
            f = ((LONG)a << 16) + 0x8000 - xs[k].x;
            span(r_frame + o + a, mask ? mask + o + a : 0, b - a,
                 xs[k].u + MULSHR(f, du, 16), xs[k].w + MULSHR(f, dw, 16), du, dw, sh);
        }
        for (k = 0; k < na; k++) {
            int ek = act[k];
            e[ek].x += e[ek].s;
            e[ek].u += e[ek].du;
            e[ek].w += e[ek].dw;
        }
    }
}

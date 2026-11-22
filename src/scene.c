/* Composing a frame in the chunky buffer: put the garden back wherever
 * something moved, then shadows on the pond floor, the koi deepest first,
 * and what floats on the surface. Only touched tiles are redrawn, and the
 * caller is told which tiles its display buffer must refresh. */
#include <string.h>
#include "raster.h"

#define NTILES (TILES_X * TILES_Y)

static UBYTE *frame;
static UBYTE now[NTILES], prev[NTILES], prev2[NTILES], out[NTILES];
static UBYTE tile_above[NTILES];

void scene_init(UBYTE *f, UBYTE *above)
{
    LONG i;
    frame = r_frame = f;
    r_above = above;
    memcpy(frame, pond_bg, POND_W * POND_H);
    for (i = 0; i < POND_W * POND_H; i++)
        above[i] = (pond_above[i >> 3] >> (7 - (i & 7))) & 1;
    memset(prev, 1, NTILES);
    r_dirty = now;
    memset(prev2, 1, NTILES);
    for (i = 0; i < POND_W * POND_H; i++)
        if (above[i])
            tile_above[(i / POND_W / TILE_H) * TILES_X + (i % POND_W) / TILE_W] = 1;
    raster_init();
}

static void restore(void)
{
    int t, y;
    for (t = 0; t < NTILES; t++) {
        if (prev[t]) {
            LONG o = (LONG)(t / TILES_X) * TILE_H * POND_W + (t % TILES_X) * TILE_W;
            ULONG *d = (ULONG *)(frame + o);
            const ULONG *s = (const ULONG *)(pond_bg + o);
            for (y = 0; y < TILE_H; y++) {
                d[0] = s[0]; d[1] = s[1]; d[2] = s[2]; d[3] = s[3];
                d[4] = s[4]; d[5] = s[5]; d[6] = s[6]; d[7] = s[7];
                d += POND_W / 4;
                s += POND_W / 4;
            }
        }
    }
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

/* ------------------------------------------------------------ koi */

static void vtx(Vtx *v, Pt p, int dx, int dy, LONG u, LONG vv)
{
    v->x = p.x + dx;
    v->y = p.y + dy;
    v->u = u;
    v->v = vv;
}

#define V_L  128
#define V_C  (TEX_V * 128)
#define V_R  (TEX_V * 256 - 128)

/* the body: one textured polygon round the outline. u runs nose to
 * tail along the texture, v across from the left flank to the right */
static void body(const KoiPose *p, const Shader *sh)
{
    Vtx v[NJ * 2 + 3];
    int i, n = 0;
    LONG ustep = 58L * 256 / (NJ - 1);
    vtx(&v[n++], p->nose, 0, 0, 128, V_C);
    vtx(&v[n++], p->capl, 0, 0, 384, 640);
    for (i = 0; i < NJ; i++)
        vtx(&v[n++], p->l[i], 0, 0, 4 * 256 + 128 + ustep * i, V_L);
    for (i = NJ - 1; i >= 0; i--)
        vtx(&v[n++], p->r[i], 0, 0, 4 * 256 + 128 + ustep * i, V_R);
    vtx(&v[n++], p->capr, 0, 0, 384, TEX_V * 256 - 640);
    poly_tex(v, n, sh);
}

/* does anything stand above the water in this box? */
static int near_above(const KoiPose *p)
{
    int tx, ty, x0 = p->x0, y0 = p->y0, x1 = p->x1, y1 = p->y1;
    if (x0 < 0) x0 = 0;
    if (y0 < 0) y0 = 0;
    if (x1 >= POND_W) x1 = POND_W - 1;
    if (y1 >= POND_H) y1 = POND_H - 1;
    for (ty = y0 / TILE_H; ty <= y1 / TILE_H; ty++)
        for (tx = x0 / TILE_W; tx <= x1 / TILE_W; tx++)
            if (tile_above[ty * TILES_X + tx])
                return 1;
    return 0;
}

/* the shadow: the whole silhouette, tail included, as one polygon */
static void koi_shadow(const KoiPose *p, int masked)
{
    Pt v[NJ * 2 + TAIL_K + 3];
    poly_lut(v, outline(p, v), p->shx, p->shy, lut_shadow[0], masked);
}

static Pt mid(Pt a, Pt b)
{
    Pt m;
    m.x = (a.x + b.x) >> 1;
    m.y = (a.y + b.y) >> 1;
    return m;
}

/* a fin: translucent membrane, then its rays drawn over it */
static void fin(const Pt *base, const Pt *tip, int k, const UBYTE *membrane, const UBYTE *ray,
                int rays, int masked)
{
    Pt v[2 * TAIL_K];
    int i, n = 0;
    for (i = 0; i < k; i++)
        v[n++] = tip[i];
    for (i = k - 1; i >= 0; i--)
        v[n++] = base[i];
    poly_lut(v, n, 0, 0, membrane, masked);
    if (!rays)
        return;
    for (i = 0; i < k; i++) {
        line_lut(base[i], tip[i], ray, masked);
        if (i + 1 < k && rays > 1)
            line_lut(mid(base[i], base[i + 1]), mid(tip[i], tip[i + 1]), ray, masked);
    }
}

static void koi_draw(const KoiPose *p, int masked)
{
    Shader sh;
    const UBYTE *fins = koi_fins[p->id];
    int n;
    /* pectorals only: from above, the pelvic fins hide under the belly */
    for (n = 1; n >= 0; n--)
        fin(p->fin[n].base, p->fin[n].tip, FIN_K, lut_fin[fins[0]], lut_fin[fins[1]], 1, masked);
    fin(p->tbase, p->ttip, TAIL_K, lut_fin[fins[2]], lut_fin[fins[3]], 2, masked);

    sh.mode = M_TEX;
    sh.masked = masked;
    sh.texul = TEX_UL;
    sh.tex = koi_tex[p->id];
    sh.lut = lut_depth[p->depth];
    body(p, &sh);
    for (n = 0; n < 2; n++)
        plot(p->eye[n].x >> 4, p->eye[n].y >> 4, pond_misc[MISC_EYE], 1);
}

/* ------------------------------------------------------------ surface */

static void quad(int cx, int cy, int half, UBYTE ang, const Shader *sh)   /* 1/16 px */
{
    Vtx v[4];
    LONG c = sintab[(ang * 4 + 256) & 1023], s = sintab[ang * 4 & 1023];
    static const BYTE corner[4][2] = { { -1, -1 }, { 1, -1 }, { 1, 1 }, { -1, 1 } };
    int k;
    for (k = 0; k < 4; k++) {
        LONG ox = corner[k][0] * half, oy = corner[k][1] * half;
        v[k].x = cx + (WORD)((ox * c - oy * s) >> 14);
        v[k].y = cy + (WORD)((ox * s + oy * c) >> 14);
        v[k].u = corner[k][0] > 0 ? 8 * 256 - 64 : 64;
        v[k].v = corner[k][1] > 0 ? 8 * 256 - 64 : 64;
    }
    tri(&v[0], &v[1], &v[2], sh);
    tri(&v[0], &v[2], &v[3], sh);
}

static void floater(const Floater *f)
{
    Shader sh;
    int x = f->x >> 4, y = f->y >> 4;
    if (f->kind == FL_PELLET) {
        if (f->h > 0) {
            plot(x + (f->h >> 5), y + (f->h >> 4), lut_shadow[1][pond_bg[y * POND_W + x]], 1);
            plot(x, y - (f->h >> 6), pond_misc[MISC_PELLET_HI], 0);
            return;
        }
        plot(x, y, pond_misc[MISC_PELLET], 1);
        plot(x + 1, y, pond_misc[MISC_PELLET], 1);
        plot(x, y + 1, pond_misc[MISC_PELLET], 1);
        plot(x + 1, y + 1, lut_shadow[0][pond_misc[MISC_PELLET]], 1);
        plot(x, y, pond_misc[MISC_PELLET_HI], 1);
        return;
    }
    sh.texul = 3;
    sh.tex = float_tex[f->tex];
    if (f->h > 0) {
        /* still falling: its shadow first, then the leaf, nearer and larger */
        sh.mode = M_LUTKEY;
        sh.masked = 1;
        sh.lut = lut_shadow[1];
        quad(f->x + (f->h * 9 >> 4), f->y + (f->h * 12 >> 4), 56, f->ang, &sh);
        sh.mode = M_TEXKEY;
        sh.masked = 0;
        quad(f->x, f->y, 56 + (f->h >> 4), f->ang, &sh);
        return;
    }
    sh.mode = M_TEXKEY;
    sh.masked = 1;
    quad(f->x, f->y, 56, f->ang, &sh);
}

static void ripples(const World *w)
{
    int i;
    for (i = 0; i < w->nrip; i++) {
        const Ripple *r = &w->rip[i];
        int x = r->x >> 4, y = r->y >> 4, rad = r->r >> 4;
        if (rad < 1)
            continue;
        if (r->strength == 0) {
            ring(x, y, rad, lut_ripple[0]);
            if (rad > 3)
                ring(x, y, rad - 3, lut_ripple[1]);
        } else {
            ring(x, y, rad, lut_ripple[1]);
        }
    }
}

/* optional phase timing: the platform sets scene_clock */
ULONG (*scene_clock)(void);
ULONG scene_prof[6];
#define PROF(k) do { if (scene_clock) { ULONG t_ = scene_clock(); scene_prof[k] += t_ - pt_; pt_ = t_; } } while (0)

/* text, with a soft shadow below and to the right so it reads over
 * grass, gravel or water alike */
const TextImg *volatile scene_text[3];

static int text_px(const TextImg *t, int x, int y)
{
    return (unsigned)x < (unsigned)t->w && (unsigned)y < (unsigned)t->h && t->mask[y * t->w + x];
}

static void text(const TextImg *t)
{
    UBYTE white = pigment_ramp[PIG_WHITE][SHADES - 1];
    int x, y;
    if (t->panel) {
        /* a see-through dark panel, so the help reads over anything */
        for (y = t->y - 6; y < t->y + t->h + 6; y++)
            for (x = t->x - 8; x < t->x + t->w + 8; x++)
                if ((unsigned)x < POND_W && (unsigned)y < POND_H)
                    plot(x, y, lut_shadow[0][frame[y * POND_W + x]], 0);
    }
    for (y = 0; y <= t->h; y++)
        for (x = 0; x <= t->w; x++) {
            int px = t->x + x, py = t->y + y;
            if ((unsigned)px >= POND_W || (unsigned)py >= POND_H)
                continue;
            if (text_px(t, x, y))
                plot(px, py, white, 0);
            else if (text_px(t, x - 1, y - 1) || text_px(t, x - 1, y) || text_px(t, x, y - 1))
                plot(px, py, lut_shadow[0][frame[py * POND_W + px]], 0);
        }
}

/* a dragonfly's shadow on the water: a body stroke and a wing stroke */
static void dragon_shadow(const Dragonfly *d)
{
    UWORD a = (UWORD)(d->angle * (65536 / DF_ANGLES));
    LONG cx = ((d->x + 8) << 4) + d->h * 9, cy = ((d->y + 8) << 4) + d->h * 12;
    LONG c = COS(a), s = SIN(a);
    Pt p, q;
    p.x = (WORD)(cx + (c * 72 >> 14));
    p.y = (WORD)(cy + (s * 72 >> 14));
    q.x = (WORD)(cx - (c * 100 >> 14));
    q.y = (WORD)(cy - (s * 100 >> 14));
    line_lut(p, q, lut_shadow[1], 1);
    p.x = (WORD)(cx + (c * 24 >> 14) - (s * 96 >> 14));
    p.y = (WORD)(cy + (s * 24 >> 14) + (c * 96 >> 14));
    q.x = (WORD)(cx + (c * 24 >> 14) + (s * 96 >> 14));
    q.y = (WORD)(cy + (s * 24 >> 14) - (c * 96 >> 14));
    line_lut(p, q, lut_shadow[1], 1);
}

const UBYTE *scene_render(const World *w)
{
    ULONG pt_ = scene_clock ? scene_clock() : 0;
    UBYTE masked[MAX_KOI];
    int i;
    /* the frame is the bare garden except where the last frame drew:
     * clear that, then draw, the rasteriser noting every tile it touches */
    PROF(0);
    restore();
    memset(now, 0, NTILES);
    PROF(1);

    for (i = 0; i < w->nkoi; i++)
        masked[i] = near_above(&w->koi[i]);
    for (i = 0; i < w->nkoi; i++)
        koi_shadow(&w->koi[w->order[i]], masked[w->order[i]]);
    PROF(2);
    for (i = 0; i < w->nkoi; i++)
        koi_draw(&w->koi[w->order[i]], masked[w->order[i]]);
    PROF(3);
    for (i = 0; i < w->nflt; i++)
        if (w->flt[i].h == 0)
            floater(&w->flt[i]);
    ripples(w);
    for (i = 0; i < w->nflt; i++)
        if (w->flt[i].h > 0)
            floater(&w->flt[i]);
    for (i = 0; i < DRAGONS; i++)
        if (w->df[i].on)
            dragon_shadow(&w->df[i]);
    for (i = 0; i < 3; i++) {
        const TextImg *t = scene_text[i];
        if (t)
            text(t);
    }

    PROF(4);
    for (i = 0; i < NTILES; i++) {
        out[i] = now[i] | prev2[i];
        prev2[i] = prev[i];
        prev[i] = now[i];
    }
    return out;
}

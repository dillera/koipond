/* The pond's life: koi bodies and brains, ripples, falling leaves, food.
 *
 * Each koi is a chain of NJ joints dragged by its head, so turns bend the
 * whole body. Drawn, the chain carries a travelling sine wave that grows
 * toward the tail, with the beat's strength following how hard the fish
 * is working: a koi gliding barely ripples, one bursting off thrashes. */
#include <string.h>
#include "koi.h"
#include "synth.h"

#define SPOUT_X 53
#define SPOUT_Y 58
#define WAVE_K  5400                    /* phase lag per joint: ~1 wave a body */

enum Variety {
    KOHAKU, SANKE, SHOWA, TANCHO, YAMABUKI, PLATINUM, ASAGI, CHAGOI, KUJAKU,
    NVARIETY
};

typedef struct {
    LONG x[NJ], y[NJ];      /* spine, 1/256 px */
    UWORD heading;          /* binary angle */
    WORD turn, wander;      /* binary angle per tick */
    LONG speed, cruise;     /* 1/256 px per tick */
    UWORD phase, finPhase;
    LONG amp;               /* tail beat, 1/256 px */
    WORD effort;            /* 0..256 */
    WORD depth, depthGoal;  /* 0 surface .. 256 floor */
    LONG seg;               /* joint spacing, 1/256 px */
    LONG invSeg2;           /* 2^40 / seg^2 */
    UWORD seg4sq;           /* (seg in 1/16 px)^2 */
    WORD len;               /* nose to tail tip, px */
    WORD w[NJ];             /* half widths, 1/16 px */
    WORD mood;              /* ticks to the next change of pace */
    WORD surface;           /* ticks left nosing the surface */
    WORD target;            /* pellet being chased, or -1 */
    WORD hunger;
    LONG gx, gy;            /* where it's idly heading, 1/256 px */
    WORD roam;              /* ticks until it picks somewhere else */
    UBYTE variety;
    UBYTE state, wp;        /* coming or going: where on the stream route */
} Koi;

/* Koi come and go by the stream that runs off the right edge under the
 * bridge: in from off-screen along its middle, or out the same way. */
enum { K_AWAY, K_IN, K_HOME, K_OUT };
static const WORD route[4][2] = { { 236, 182 }, { 268, 196 }, { 300, 206 }, { 380, 228 } };
static volatile int wantKoi = MAX_KOI;
static WORD nextMove;

typedef struct {
    WORD x, y, r, max;      /* 1/16 px */
} Rip;

static Koi koi[MAX_KOI];
static int nkoi;
static Rip rip[MAX_RIPPLES];
static int nrip;
static Floater flt[MAX_FLOATS];
static WORD fltLife[MAX_FLOATS];
static int nflt;
static ULONG tick;
static WORD nextLeaf, nextSpout, nextPetal;

UBYTE koi_tex[MAX_KOI][TEX_V * TEX_U];
UBYTE koi_fins[MAX_KOI][4];
UBYTE float_tex[4][8 * 8];

/* half width along the spine, 1/256 of the widest */
static const UWORD wprof[NJ] = { 160, 212, 244, 256, 252, 238, 216, 186, 152, 118, 90, 70 };
static UBYTE env[NJ];

/* clicks arrive from another task: a lock-free single-writer ring */
#define FEEDQ 8
static volatile WORD feedx[FEEDQ], feedy[FEEDQ];
static volatile UBYTE feedHead, feedTail;

/* ------------------------------------------------------------ field */

static int field_cell(int cx, int cy)
{
    if (cx < 0) cx = 0;
    if (cx >= FIELD_W) cx = FIELD_W - 1;
    if (cy < 0) cy = 0;
    if (cy >= FIELD_H) cy = FIELD_H - 1;
    return swim_field[cy][cx];
}

static int field_at(LONG x, LONG y)     /* 1/256 px */
{
    return field_cell((int)(x >> 8) / FIELD, (int)(y >> 8) / FIELD);
}

static UWORD field_away(LONG x, LONG y)
{
    int cx = (int)(x >> 8) / FIELD, cy = (int)(y >> 8) / FIELD;
    int gx = field_cell(cx + 1, cy) - field_cell(cx - 1, cy);
    int gy = field_cell(cx, cy + 1) - field_cell(cx, cy - 1);
    return iatan2(gy, gx);
}

static int depth_at(LONG x, LONG y)
{
    int cx = (int)(x >> 8) / FIELD, cy = (int)(y >> 8) / FIELD;
    if (cx < 0) cx = 0;
    if (cx >= FIELD_W) cx = FIELD_W - 1;
    if (cy < 0) cy = 0;
    if (cy >= FIELD_H) cy = FIELD_H - 1;
    return floor_depth[cy][cx];
}

/* ------------------------------------------------------------ events */

static void ripple(LONG x, LONG y, int maxpx)  /* 1/256 px */
{
    Rip *r;
    if (nrip == MAX_RIPPLES)
        return;
    r = &rip[nrip++];
    r->x = (WORD)(x >> 4);
    r->y = (WORD)(y >> 4);
    r->r = 16;
    r->max = maxpx * 16;
}

static Floater *add_float(int kind, LONG x, LONG y, int h, int life)
{
    Floater *f;
    if (nflt == MAX_FLOATS)
        return 0;
    f = &flt[nflt];
    fltLife[nflt] = life;
    nflt++;
    f->x = (WORD)(x >> 4);
    f->y = (WORD)(y >> 4);
    f->h = h;
    f->kind = kind;
    f->ang = RND(256);
    f->tex = kind == FL_PETAL ? 3 : RND(3);
    f->fade = 0;
    return f;
}

static void drop_float(int i)
{
    int k;
    nflt--;
    flt[i] = flt[nflt];
    fltLife[i] = fltLife[nflt];
    for (k = 0; k < nkoi; k++) {
        if (koi[k].target == i)
            koi[k].target = -1;
        else if (koi[k].target == nflt)
            koi[k].target = i;
    }
}

void sim_feed(WORD x, WORD y)
{
    UBYTE next = (feedHead + 1) % FEEDQ;
    if (next == feedTail)
        return;
    feedx[feedHead] = x;
    feedy[feedHead] = y;
    feedHead = next;
}

static void take_feed(void)
{
    while (feedTail != feedHead) {
        LONG x = (LONG)feedx[feedTail] << 8, y = (LONG)feedy[feedTail] << 8;
        int n, k;
        feedTail = (feedTail + 1) % FEEDQ;
        if (field_at(x, y) < 3)
            continue;
        ripple(x, y, 26);
        sound_event(SND_PLOP, (int)(x >> 8));
        n = 5 + RND(3);
        for (k = 0; k < n; k++)
            add_float(FL_PELLET, x + (RND(19) - 9) * 256, y + (RND(19) - 9) * 256,
                      90 + RND(80), 2600 + RND(600));
        for (k = 0; k < nkoi; k++)
            koi[k].hunger = 200 + RND(200);
    }
}

/* ------------------------------------------------------------ patterns */

static UBYTE hash3(int x, int y, ULONG s)
{
    ULONG h = (ULONG)x * 374761393UL + (ULONG)y * 668265263UL + s * 2246822519UL;
    h = (h ^ (h >> 13)) * 1274126177UL;
    return (UBYTE)(h >> 24);
}

/* smooth value noise, 0..255, over cells sx by sy texels */
static int vnoise(ULONG s, int x, int y, int sx, int sy)
{
    int cx = x / sx, cy = y / sy;
    LONG fx = (LONG)(x % sx) * 256 / sx, fy = (LONG)(y % sy) * 256 / sy;
    LONG a, b, c, d, top, bot;
    fx = fx * fx * (768 - 2 * fx) >> 16;
    fy = fy * fy * (768 - 2 * fy) >> 16;
    a = hash3(cx, cy, s);
    b = hash3(cx + 1, cy, s);
    c = hash3(cx, cy + 1, s);
    d = hash3(cx + 1, cy + 1, s);
    top = a + ((b - a) * fx >> 8);
    bot = c + ((d - c) * fx >> 8);
    return (int)(top + ((bot - top) * fy >> 8));
}

static int noise2(ULONG s, int x, int y, int sx, int sy)
{
    return (vnoise(s, x, y, sx, sy) * 3 + vnoise(s + 77, x, y, sx / 2 + 1, sy / 2 + 1)) >> 2;
}

/* lighting across the back: v 0 and 15 are the flanks, the light comes
 * from the upper left so the left flank catches a little more */
static const UBYTE shade_v[TEX_V] = { 0, 1, 2, 2, 3, 3, 4, 4, 4, 3, 3, 3, 2, 2, 1, 0 };

static void gen_koi(int i, int variety, ULONG s)
{
    UBYTE *tex = koi_tex[i];
    int u, v, fin = FIN_WHITE, tailfin, motoguro = 0, stripes = 0;
    int scaled = variety == YAMABUKI || variety == PLATINUM || variety == ASAGI ||
                 variety == CHAGOI || variety == KUJAKU;
    int metallic = variety == YAMABUKI || variety == PLATINUM || variety == KUJAKU;
    int headred = RND(10) < 7, thresh = 118 + RND(30);

#ifdef KOI_ECS
    /* the ECS build paints koi with its own patches (draw_ecs.c) */
    v = TEX_V;
#else
    v = 0;
#endif
    for (; v < TEX_V; v++) {
        for (u = 0; u < TEX_U; u++) {
            int t = v * 2 - 15, at = t < 0 ? -t : t;
            int shade = shade_v[v], pig = PIG_WHITE;
            int n1 = noise2(s, u, v * 2, 12, 12);
            int n2 = vnoise(s + 11, u, v * 2, 3, 4);
            int n3 = noise2(s + 23, u, v * 2, 8, 8);
            int scale_edge = 0, scale_mid = 0;

            if (scaled) {
                int su = (u + ((v >> 1) & 1) * 2) % 4;
                scale_edge = su == 0;
                scale_mid = su == 2;
            }
            switch (variety) {
            case KOHAKU:
            case SANKE:
                pig = PIG_WHITE;
                if (n1 - at * 3 > thresh && u > 5 && u < 58)
                    pig = PIG_RED;
                if (headred && u >= 5 && u < 15 && at < 10 && n3 > 90)
                    pig = PIG_RED;
                if (variety == SANKE && n2 > 214 && u > 16 && u < 56)
                    pig = PIG_BLACK;
                break;
            case SHOWA:
                pig = PIG_BLACK;
                if (n1 > 112 && u > 4)
                    pig = PIG_RED;
                if (n3 > 168 || u < 3)
                    pig = PIG_WHITE;
                if (u < 16 && n2 > 150)
                    pig = PIG_BLACK;
                motoguro = 1;
                break;
            case TANCHO:
                pig = PIG_WHITE;
                if ((u - 10) * (u - 10) + t * t / 3 < 13)
                    pig = PIG_RED;
                break;
            case YAMABUKI:
                pig = PIG_YELLOW;
                fin = FIN_GOLD;
                break;
            case PLATINUM:
                pig = PIG_PLATINUM;
                break;
            case ASAGI:
                pig = PIG_ASAGI;
                if (at > 10 || (u < 10 && at > 6))
                    pig = PIG_ORANGE;
                if (u < 6)
                    pig = PIG_PLATINUM;
                fin = FIN_ORANGE;
                break;
            case CHAGOI:
                pig = PIG_BRONZE;
                fin = FIN_BRONZE;
                break;
            case KUJAKU:
                pig = PIG_PLATINUM;
                if (n1 > 130 && u > 4)
                    pig = PIG_ORANGE;
                fin = FIN_ORANGE;
                break;
            }
            if (scale_edge && shade > 0)
                shade--;
            if (variety == ASAGI && scale_edge && pig == PIG_ASAGI && shade > 0)
                shade--;
            if (metallic && scale_mid && shade < SHADES - 1)
                shade++;
            if (u < 2 && shade > 1)
                shade--;
            tex[v * TEX_U + u] = pigment_ramp[pig][shade];
        }
    }
    /* showa's pectorals have black rays (motoguro), sanke's tail is striped */
    if (variety == SANKE)
        stripes = 1;
    tailfin = fin;
    koi_fins[i][0] = fin * 2;
    koi_fins[i][1] = (motoguro ? FIN_BLACK : fin) * 2 + 1;
    koi_fins[i][2] = tailfin * 2;
    koi_fins[i][3] = (stripes ? FIN_BLACK : tailfin) * 2 + 1;
}

static void gen_floats(void)
{
    static const UBYTE leafc[3] = { MISC_LEAF_RED, MISC_LEAF_ORANGE, MISC_LEAF_GOLD };
    /* palmate leaves, drawn by hand at this size */
    static const char *leaf[8] = {
        "...#....",
        ".#.#.#..",
        "..###...",
        "#.###.#.",
        ".#####..",
        "..###...",
        "...#....",
        "...#....",
    };
    static const char *petal[8] = {
        "........",
        "...##...",
        "..####..",
        "..#oo#..",
        "..####..",
        "...##...",
        "........",
        "........",
    };
    int k, x, y;
    for (k = 0; k < 3; k++)
        for (y = 0; y < 8; y++)
            for (x = 0; x < 8; x++)
                float_tex[k][y * 8 + x] = leaf[y][x] == '#' ?
                    (x == 3 && y > 1 ? pond_misc[MISC_LEAF_DARK] : pond_misc[leafc[k]]) : 0;
    for (y = 0; y < 8; y++)
        for (x = 0; x < 8; x++)
            float_tex[3][y * 8 + x] = petal[y][x] == '#' ? pond_misc[MISC_PETAL_PINK] :
                                      petal[y][x] == 'o' ? pond_misc[MISC_PETAL_WHITE] : 0;
}

/* ------------------------------------------------------------ koi */

static void place_koi(Koi *k)
{
    LONG x, y;
    int i, tries = 0;
    do {
        x = (LONG)(20 + RND(POND_W - 40)) << 8;
        y = (LONG)(20 + RND(POND_H - 40)) << 8;
    } while (field_at(x, y) < 26 && ++tries < 500);
    k->heading = rnd();
    for (i = 0; i < NJ; i++) {
        k->x[i] = x - ((COS(k->heading) * (k->seg * i >> 8)) >> 6);
        k->y[i] = y - ((SIN(k->heading) * (k->seg * i >> 8)) >> 6);
    }
}

static void init_koi(int i, int variety)
{
    Koi *k = &koi[i];
    int j, wmax;
    memset(k, 0, sizeof *k);
    k->variety = variety;
    k->len = 46 + RND(22);
    if (variety == CHAGOI)
        k->len = 74;
    if (variety == TANCHO)
        k->len = 50;
    k->seg = (LONG)k->len * 256 * 73 / 100 / (NJ - 1);
    k->invSeg2 = (LONG)((1LL << 40) / ((long long)k->seg * k->seg));
    k->seg4sq = (UWORD)((k->seg >> 4) * (k->seg >> 4));
    wmax = k->len * 16 * (108 + RND(18)) / 1000;
    for (j = 0; j < NJ; j++)
        k->w[j] = wmax * wprof[j] >> 8;
    k->cruise = k->speed = 80;
    k->depth = k->depthGoal = 60 + RND(180);
    k->phase = rnd();
    k->finPhase = rnd();
    k->target = -1;
    k->mood = RND(200);
    k->state = K_HOME;
    place_koi(k);
    gen_koi(i, variety, rnd());
}

static WORD clampw(LONG v, LONG lim)
{
    return (WORD)(v > lim ? lim : v < -lim ? -lim : v);
}

static void koi_step(int idx)
{
    Koi *k = &koi[idx];
    LONG hx = k->x[0], hy = k->y[0];
    LONG cs = COS(k->heading), sn = SIN(k->heading);
    LONG want = k->wander;
    int ahead = 13 + (int)(k->speed >> 5), fa, fh, j, i;

    /* on the stream: follow its middle from point to point */
    if (k->state != K_HOME) {
        int w = k->wp;
        LONG dx = (((LONG)route[w][0] << 8) - hx) >> 8, dy = (((LONG)route[w][1] << 8) - hy) >> 8;
        /* the stream runs west to east, so a point counts as passed once
         * the koi is level with it: no circling a point it can't hit */
        if (dx * dx + dy * dy < 20 * 20 || (k->state == K_OUT ? dx < 6 : dx > -6)) {
            if (k->state == K_OUT && w < 3)
                k->wp++;
            else if (k->state == K_IN && w > 0)
                k->wp--;
            else if (k->state == K_IN) {
                k->state = K_HOME;
                k->roam = 0;
                k->mood = 0;
            }
        }
        want = (WORD)(iatan2(dy, dx) - k->heading) / 3;
        k->target = -1;
        k->hunger = 0;
        k->surface = 0;
        k->depthGoal = 90;
        if (k->state == K_OUT && k->x[NJ - 1] > (340L << 8)) {
            k->state = K_AWAY;
            return;
        }
    }

    /* the bank: look ahead, turn toward open water (not on the stream,
     * where the screen's edge would turn travellers back) */
    fa = field_at(hx + ((cs * ahead) >> 6), hy + ((sn * ahead) >> 6));
    fh = field_at(hx, hy);
    if ((fa < 24 || fh < 14) && !(k->state != K_HOME && hx > (226L << 8))) {
        int f = fa < fh ? fa : fh;
        WORD diff = (WORD)(field_away(hx + ((cs * ahead) >> 6), hy + ((sn * ahead) >> 6)) - k->heading);
        LONG push = (LONG)(24 - f) * 46;
        LONG steer = diff / 5;
        if (push < 0)
            push = 0;
        want = want * (f > 0 ? f : 0) / 24 + clampw(steer, push);
        if (f < 6 && k->cruise > 70)
            k->cruise -= 4;
    }

    /* the others: give way, and sometimes fall in behind */
    for (j = 0; j < nkoi; j++) {
        Koi *o = &koi[j];
        int dz = o->depth - k->depth, jj;
        if (j == idx || o->state == K_AWAY || (o->state == K_HOME) != (k->state == K_HOME))
            continue;
        if (k->state != K_HOME)
            continue;           /* travellers keep to the stream, passing over or under */
        if (dz < 0)
            dz = -dz;
        for (jj = 0; jj < NJ; jj += 4) {
            LONG dx = (o->x[jj] - hx) >> 8, dy = (o->y[jj] - hy) >> 8;
            LONG R = (k->len + o->len) / 4 + 8, d2;
            if (dx > R || dx < -R || dy > R || dy < -R)
                continue;
            d2 = dx * dx + dy * dy;
            if (d2 < R * R) {
                WORD rel = (WORD)(iatan2(dy, dx) - k->heading);
                if (rel > -14000 && rel < 14000) {
                    /* at different depths they can pass over each other */
                    LONG d = isqrt(d2);
                    want += (rel > 0 ? -1 : 1) * (R - d) * (dz < 80 ? 40 : 14);
                    if (k->speed > 60)
                        k->speed -= 2;
                }
            }
        }
        if (k->state == K_HOME && k->target < 0 && (idx % 3) == 0 && ((tick + idx) & 3) == 0) {
            LONG dx = (o->x[0] - hx) >> 8, dy = (o->y[0] - hy) >> 8;
            if (dx < 70 && dx > -70 && dy < 70 && dy > -70 && dx * dx + dy * dy < 70 * 70) {
                WORD rel = (WORD)(iatan2(dy, dx) - k->heading);
                if (rel > -6000 && rel < 6000)
                    want += (WORD)(o->heading - k->heading) / 24;
            }
        }
    }

    /* somewhere to go: an open patch of water, changed now and then, so
     * the koi use the whole pond instead of trailing round its edge */
    if (--k->roam <= 0) {
        /* of a few open spots, the one furthest from the other koi */
        LONG best = -1;
        int tries;
        for (tries = 0; tries < 24; tries++) {
            LONG x = (LONG)(24 + RND(POND_W - 48)) << 8, y = (LONG)(24 + RND(POND_H - 48)) << 8;
            LONG near = 0x7fffffff;
            if (field_at(x, y) < 22)
                continue;
            for (j = 0; j < nkoi; j++) {
                LONG dx = (koi[j].x[0] - x) >> 8, dy = (koi[j].y[0] - y) >> 8;
                if (j != idx && koi[j].state != K_AWAY && dx * dx + dy * dy < near)
                    near = dx * dx + dy * dy;
            }
            if (near > best) {
                best = near;
                k->gx = x;
                k->gy = y;
            }
        }
        k->roam = 300 + RND(600);
    }
    if (k->target < 0 && k->state == K_HOME) {
        LONG dx = (k->gx - hx) >> 8, dy = (k->gy - hy) >> 8;
        if (dx * dx + dy * dy > 30 * 30)
            want += (WORD)(iatan2(dy, dx) - k->heading) / 20;
        else
            k->roam = 0;
    }

    /* food */
    if (k->hunger > 0)
        k->hunger--;
    if (k->target < 0 && k->hunger > 0 && (tick + idx) % 12 == 0) {
        LONG best = 170L * 170;
        for (i = 0; i < nflt; i++) {
            if (flt[i].kind == FL_PELLET && flt[i].h == 0) {
                LONG dx = ((LONG)flt[i].x >> 4) - (hx >> 8), dy = ((LONG)flt[i].y >> 4) - (hy >> 8);
                LONG d2 = dx * dx + dy * dy;
                if (d2 < best) {
                    best = d2;
                    k->target = i;
                }
            }
        }
    }
    if (k->target >= 0) {
        Floater *f = &flt[k->target];
        LONG nx = hx + ((cs * (k->w[0] >> 4)) >> 6), ny = hy + ((sn * (k->w[0] >> 4)) >> 6);
        LONG dx = ((LONG)f->x << 4) - nx, dy = ((LONG)f->y << 4) - ny;
        WORD diff = (WORD)(iatan2(dy, dx) - k->heading);
        LONG d = isqrt((ULONG)((dx >> 4) * (dx >> 4) + (dy >> 4) * (dy >> 4))) >> 4;
        want = diff / 3;
        k->cruise = d > 30 ? 190 : 90;
        k->depthGoal = 0;
        if (d < 3 && k->depth < 50) {
            ripple((LONG)f->x << 4, (LONG)f->y << 4, 12);
            sound_event(SND_GULP, f->x >> 4);
            drop_float(k->target);
            k->target = -1;
            k->hunger -= 40;
            if (k->hunger <= 0)
                k->depthGoal = 60 + RND(160);
        }
    }

    /* steering and pace */
    k->wander += RND(81) - 40;
    k->wander -= k->wander >> 6;
    k->wander = clampw(k->wander, 380);
    /* a koi can't turn tighter than about a third of its length */
    {
        LONG lim = 110 + k->speed * 2 + (fh < 6 ? 300 : 0) + (k->state != K_HOME ? 200 : 0);
        k->turn += (WORD)((clampw(want, lim) - k->turn) >> 3);
        k->turn = clampw(k->turn, lim);
    }
    k->heading += k->turn;

    if (k->state != K_HOME) {
        k->cruise = 240;        /* a quick dash along the stream */
    } else if (--k->mood <= 0 && k->target < 0) {
        int r = RND(100);
        if (r < 45) {
            k->cruise = 36 + RND(40);
            k->mood = 200 + RND(400);
        } else if (r < 94) {
            k->cruise = 90 + RND(70);
            k->mood = 150 + RND(400);
        } else {
            k->cruise = 230 + RND(80);
            k->mood = 35 + RND(30);
        }
    }
    k->speed += (k->cruise - k->speed) / 24;

    {
        LONG e = k->cruise * 256 / 300 + (k->cruise > k->speed ? (k->cruise - k->speed) * 5 : 0) +
                 (k->turn < 0 ? -k->turn : k->turn) / 6;
        LONG goal;
        if (e > 256)
            e = 256;
        k->effort = (WORD)e;
        goal = (LONG)k->len * (7 + 22 * e / 256);
        k->amp += (goal - k->amp) / 14;
    }
    k->phase += 560 + (k->speed * 9) + k->effort * 2;
    k->finPhase += k->speed < 150 ? 1500 - k->speed * 5 : 750;

    /* depth: drift between levels, sometimes nose the surface */
    if (k->depth != k->depthGoal && (k->target >= 0 || (tick & 1))) {
        int step = k->target >= 0 ? 3 : 1, dd = k->depthGoal - k->depth;
        k->depth += dd > step ? step : dd < -step ? -step : dd;
    }
    if (k->surface > 0) {
        if (--k->surface % 34 == 0) {
            ripple(hx + ((cs * (k->w[0] >> 4)) >> 6), hy + ((sn * (k->w[0] >> 4)) >> 6), 9 + RND(5));
            if (RND(3) == 0)
                sound_event(SND_PLOP, (int)(hx >> 8));
        }
        if (k->surface == 0)
            k->depthGoal = 70 + RND(170);
    } else if (k->depth < 10 && k->depthGoal == 0 && k->target < 0 && k->hunger <= 0) {
        k->surface = 90 + RND(140);
    } else if (k->depth == k->depthGoal && RND(1600) == 0) {
        k->depthGoal = RND(4) == 0 ? 0 : 50 + RND(200);
    }

    /* the head swims; the body follows at fixed spacing */
    k->x[0] += ((LONG)(WORD)cs * (WORD)k->speed) >> 14;
    k->y[0] += ((LONG)(WORD)sn * (WORD)k->speed) >> 14;
    for (i = 1; i < NJ; i++) {
        LONG dx = k->x[i] - k->x[i - 1], dy = k->y[i] - k->y[i - 1];
        WORD dx4 = (WORD)(dx >> 4), dy4 = (WORD)(dy >> 4);
        ULONG d2 = (LONG)dx4 * dx4 + (LONG)dy4 * dy4;
        if (d2 < (ULONG)k->seg4sq * 2 && d2 > (ULONG)k->seg4sq / 2) {
            /* the joint is nearly at its spacing: one Newton step for
             * seg/d, in 16-bit sums a 68000 does natively */
            WORD r = (WORD)UDIV16(d2 << 8, k->seg4sq);       /* (d/seg)^2, 1/256 */
            WORD f = (WORD)((768 - r) >> 1);
            k->x[i] = k->x[i - 1] + (((LONG)(WORD)dx * f) >> 8);
            k->y[i] = k->y[i - 1] + (((LONG)(WORD)dy * f) >> 8);
        } else {
            LONG d = isqrt((ULONG)(dx * dx + dy * dy));
            if (d > 0) {
                k->x[i] = k->x[i - 1] + dx * k->seg / d;
                k->y[i] = k->y[i - 1] + dy * k->seg / d;
            }
        }
    }
}

/* ------------------------------------------------------------ world */

static void floats_step(void)
{
    int i;
    for (i = 0; i < nflt; i++) {
        Floater *f = &flt[i];
        LONG x = (LONG)f->x << 4, y = (LONG)f->y << 4;
        if (f->h > 0) {
            /* falling: sway and spin down to the water */
            f->h -= f->kind == FL_PELLET ? 6 : 3;
            if (f->kind != FL_PELLET) {
                f->x += SIN((UWORD)(tick * 900 + i * 7000)) >> 13;
                f->ang += 3;
            }
            if (f->h <= 0) {
                f->h = 0;
                if (field_at(x, y) < 1) {
                    fltLife[i] = 0;
                } else {
                    ripple(x, y, f->kind == FL_PELLET ? 6 : 15);
                    if (f->kind != FL_PELLET)
                        sound_event(SND_PLOP, (int)(x >> 8));
                }
            }
        } else {
            /* afloat: a slow circulation round the pond, pushed off the
             * spout's corner */
            LONG cx = x - (150L << 8), cy = y - (126L << 8);
            LONG d = isqrt((ULONG)((cx >> 8) * (cx >> 8) + (cy >> 8) * (cy >> 8))) + 1;
            LONG vx = -cy / d, vy = cx / d;             /* unit, 1/256 */
            if (field_at(x + vx * 12, y + vy * 12) > 3) {
                /* ~0.04 px a tick, dithered onto the 1/16 px grid */
                f->x += (WORD)((vx * 164 + (LONG)(rnd() & 0xffff)) >> 16);
                f->y += (WORD)((vy * 164 + (LONG)(rnd() & 0xffff)) >> 16);
            }
            if ((tick + i) % 97 == 0)
                f->ang += RND(3) - 1;
        }
        if (fltLife[i] > 0 && --fltLife[i] < 60)
            f->fade = 1;
        if (fltLife[i] <= 0) {
            drop_float(i);
            i--;
        }
    }
}

static void spawn(void)
{
    if (--nextLeaf <= 0) {
        int tries;
        nextLeaf = 260 + RND(500);
        for (tries = 0; tries < 10; tries++) {
            LONG x = (LONG)(230 + RND(90)) << 8, y = (LONG)RND(90) << 8;
            if (field_at(x, y) > 6) {
                add_float(FL_LEAF, x, y, 380 + RND(200), 2200 + RND(1800));
                break;
            }
        }
    }
    if (--nextPetal <= 0) {
        static const WORD from[4][2] = { { 22, 150 }, { 100, 22 }, { 190, 236 }, { 290, 132 } };
        int b = RND(4);
        LONG x = (LONG)(from[b][0] + RND(13) - 6) << 8, y = (LONG)(from[b][1] + RND(13) - 6) << 8;
        nextPetal = 600 + RND(900);
        if (field_at(x, y) > 2)
            add_float(FL_PETAL, x, y, 110, 1800 + RND(1200));
    }
    /* a drop from the bamboo spout every few seconds, now and then a
     * second close behind it */
    if (--nextSpout <= 0) {
        static UBYTE twice;
        twice = !twice && RND(4) == 0;
        nextSpout = twice ? 9 + RND(8) : 125 + RND(225);
        ripple(((LONG)SPOUT_X << 8) + RND(256) - 128, ((LONG)SPOUT_Y << 8) + RND(256) - 128,
               9 + RND(6));
        sound_event(SND_DRIP, SPOUT_X);
    }
}

void dragon_dipped(LONG x, LONG y)
{
    ripple(x, y, 8);
}

void sim_init(ULONG seed)
{
    static const UBYTE cast[MAX_KOI] = {
        KOHAKU, SANKE, SHOWA, YAMABUKI, CHAGOI, ASAGI, TANCHO, PLATINUM, KUJAKU
    };
    int i;
    rnd_seed(seed);
    for (i = 0; i < NJ; i++)
        env[i] = 24 + 232 * i * i / ((NJ - 1) * (NJ - 1));
    nkoi = MAX_KOI;
    for (i = 0; i < nkoi; i++)
        init_koi(i, cast[i]);
    gen_floats();
    dragon_init();
    nrip = nflt = 0;
    nextLeaf = 100;
    nextPetal = 400;
    nextSpout = 10;
}

void sim_set_count(int n)
{
    int i;
    for (i = n; i < nkoi; i++)
        koi[i].state = K_AWAY;
    wantKoi = n;
}

int sim_variety(int i)
{
    return koi[i].variety;
}

void sim_census(int *home, int *coming, int *going)
{
    int i;
    *home = *coming = *going = 0;
    for (i = 0; i < nkoi; i++) {
        if (koi[i].state == K_HOME) (*home)++;
        if (koi[i].state == K_IN) (*coming)++;
        if (koi[i].state == K_OUT) (*going)++;
    }
}

void sim_want(int n)
{
    wantKoi = n < 0 ? 0 : n > MAX_KOI ? MAX_KOI : n;
    nextMove = 0;
}

/* lay a koi just off the right edge, nosing up the stream */
static void arrive(Koi *k)
{
    LONG x = (LONG)(324 + RND(4)) << 8, y = (LONG)(214 + RND(4)) << 8;
    int i;
    k->heading = iatan2(route[2][1] - (y >> 8), route[2][0] - (x >> 8));
    for (i = 0; i < NJ; i++) {
        k->x[i] = x - ((COS(k->heading) * (k->seg * i >> 8)) >> 6);
        k->y[i] = y - ((SIN(k->heading) * (k->seg * i >> 8)) >> 6);
    }
    k->state = K_IN;
    k->wp = 2;
    k->speed = k->cruise = 240;
    k->depth = k->depthGoal = 90;
    k->turn = k->wander = 0;
    k->target = -1;
    k->hunger = k->surface = 0;
}

/* a koi at a time, a fraction of a second apart, until the count is
 * right: someone leaves by the stream (whoever is nearest it), or someone
 * comes in at the edge (or turns back) */
static void traffic(void)
{
    int i, home = 0, away = 0, pick = -1;
    if (--nextMove > 0)
        return;
    for (i = 0; i < nkoi; i++) {
        if (koi[i].state == K_HOME || koi[i].state == K_IN)
            home++;
        else if (koi[i].state == K_AWAY)
            away++;
    }
    if (home < wantKoi) {
        for (i = 0; i < nkoi && pick < 0; i++)
            if (koi[i].state == K_OUT)
                pick = i;
        if (pick >= 0) {
            koi[pick].state = K_IN;
            if (koi[pick].wp > 0)
                koi[pick].wp--;
        } else if (away) {
            int n = RND(away);
            for (i = 0; i < nkoi; i++)
                if (koi[i].state == K_AWAY && n-- == 0)
                    arrive(&koi[i]);
        }
        nextMove = 10 + RND(8);
    } else if (home > wantKoi) {
        LONG best = 0x7fffffff;
        for (i = 0; i < nkoi; i++)
            if (koi[i].state == K_HOME || koi[i].state == K_IN) {
                LONG dx = (koi[i].x[0] >> 8) - route[0][0], dy = (koi[i].y[0] >> 8) - route[0][1];
                if (dx * dx + dy * dy < best) {
                    best = dx * dx + dy * dy;
                    pick = i;
                }
            }
        if (pick >= 0) {
            koi[pick].state = K_OUT;
            koi[pick].wp = koi[pick].x[0] > ((LONG)route[1][0] << 8) ? 2 : 0;
        }
        nextMove = 6 + RND(6);
    }
}

void sim_step(void)
{
    int i;
    tick++;
    take_feed();
    traffic();
    for (i = 0; i < nkoi; i++)
        if (koi[i].state != K_AWAY)
            koi_step(i);
    for (i = 0; i < nrip; i++) {
        Rip *r = &rip[i];
        r->r += 9;
        if (r->r > r->max) {
            rip[i--] = rip[--nrip];
        }
    }
    floats_step();
    spawn();
    dragon_step(tick);
}

/* ------------------------------------------------------------ poses */

static Pt pt(LONG x, LONG y)            /* 1/256 px to 1/16 px */
{
    Pt p;
    p.x = (WORD)(x >> 4);
    p.y = (WORD)(y >> 4);
    return p;
}

static void unit(LONG dx, LONG dy, LONG *ux, LONG *uy)   /* to 1/256 */
{
    UWORD a = iatan2(dy, dx);
    *ux = COS(a) >> 6;
    *uy = SIN(a) >> 6;
}

/* a point at binary angle a and distance r (1/16 px) from p (1/256 px) */
static Pt polar(LONG px, LONG py, UWORD a, LONG r)
{
    return pt(px + ((COS(a) * r) >> 10), py + ((SIN(a) * r) >> 10));
}

static void fan(Fan *f, LONG f0x, LONG f0y, LONG f1x, LONG f1y, UWORD dir, int side,
                WORD step, LONG len, const UWORD *shape)
{
    int k;
    LONG mx = (f0x + f1x) / 2, my = (f0y + f1y) / 2;
    for (k = 0; k < FIN_K; k++) {
        f->base[k] = pt(f0x + (f1x - f0x) * k / (FIN_K - 1), f0y + (f1y - f0y) * k / (FIN_K - 1));
        f->tip[k] = polar(mx, my, (UWORD)(dir + side * (FIN_K - 1 - 2 * k) * step / 2), len * shape[k] >> 8);
    }
}

static void build_pose(int idx, KoiPose *p)
{
    static const UWORD pec_shape[FIN_K] = { 244, 256, 196 };
    static const UWORD pel_shape[FIN_K] = { 240, 256, 180 };
    static const UWORD tail_shape[TAIL_K] = { 256, 208, 208, 256 };
    Koi *k = &koi[idx];
    LONG px[NJ], py[NJ], tx[NJ], ty[NJ];
    LONG ux, uy;
    int i, s, n;
    WORD minx, miny, maxx, maxy;

    /* the swimming wave across the dragged spine */
    for (i = 0; i < NJ; i++) {
        int a = i == 0 ? 0 : i - 1, b = i == NJ - 1 ? NJ - 1 : i + 1;
        LONG off;
        unit(k->x[a] - k->x[b], k->y[a] - k->y[b], &ux, &uy);
        off = ((k->amp * env[i]) >> 8) * SIN((UWORD)(k->phase - i * WAVE_K)) >> 14;
        px[i] = k->x[i] + (uy * off >> 8);
        py[i] = k->y[i] - (ux * off >> 8);
    }
    for (i = 0; i < NJ; i++) {
        int a = i == 0 ? 0 : i - 1, b = i == NJ - 1 ? NJ - 1 : i + 1;
        LONG nx, ny, w = k->w[i];
        unit(px[a] - px[b], py[a] - py[b], &tx[i], &ty[i]);
        nx = ty[i];
        ny = -tx[i];
        p->c[i] = pt(px[i], py[i]);
        p->l[i].x = p->c[i].x + (WORD)(nx * w >> 8);
        p->l[i].y = p->c[i].y + (WORD)(ny * w >> 8);
        p->r[i].x = p->c[i].x - (WORD)(nx * w >> 8);
        p->r[i].y = p->c[i].y - (WORD)(ny * w >> 8);
    }

    /* snout and eyes */
    {
        LONG w0 = k->w[0], nx = ty[0], ny = -tx[0];
        p->nose.x = p->c[0].x + (WORD)(tx[0] * w0 * 230 >> 16);
        p->nose.y = p->c[0].y + (WORD)(ty[0] * w0 * 230 >> 16);
        p->capl.x = p->c[0].x + (WORD)((tx[0] * 160 + nx * 196) * w0 >> 16);
        p->capl.y = p->c[0].y + (WORD)((ty[0] * 160 + ny * 196) * w0 >> 16);
        p->capr.x = p->c[0].x + (WORD)((tx[0] * 160 - nx * 196) * w0 >> 16);
        p->capr.y = p->c[0].y + (WORD)((ty[0] * 160 - ny * 196) * w0 >> 16);
        for (s = 0; s < 2; s++) {
            LONG sg = s ? -1 : 1;
            p->eye[s].x = p->c[0].x + (WORD)((tx[0] * 60 + sg * nx * 168) * w0 >> 16);
            p->eye[s].y = p->c[0].y + (WORD)((ty[0] * 60 + sg * ny * 168) * w0 >> 16);
        }
    }

    /* the tail fans out behind the peduncle, lagging the wave */
    {
        int e = NJ - 1;
        UWORD back = iatan2(-ty[e], -tx[e]);
        LONG lag = (LONG)COS((UWORD)(k->phase - NJ * WAVE_K)) * (k->amp * 150 / k->len) >> 14;
        LONG spread = 3600 + (256 - k->effort) * 7;
        LONG tl = (LONG)k->len * 16 * 24 / 100;
        spread += (spread * SIN((UWORD)(k->phase * 2))) >> 17;
        back += (WORD)lag;
        for (i = 0; i < TAIL_K; i++) {
            LONG bx = ((LONG)p->l[e].x * (TAIL_K - 1 - i) + (LONG)p->r[e].x * i) / (TAIL_K - 1);
            LONG by = ((LONG)p->l[e].y * (TAIL_K - 1 - i) + (LONG)p->r[e].y * i) / (TAIL_K - 1);
            p->tbase[i].x = (WORD)bx + (WORD)(tx[e] * k->w[e] >> 9);
            p->tbase[i].y = (WORD)by + (WORD)(ty[e] * k->w[e] >> 9);
            p->ttip[i] = polar(px[e], py[e], (UWORD)(back + (TAIL_K - 1 - 2 * i) * spread / (TAIL_K - 1)),
                               tl * tail_shape[i] >> 8);
        }
    }

    /* pectoral fins paddle, spread wide when slow and fold when fast; the
     * inside fin of a turn opens; pelvic fins trail */
    {
        LONG slow = k->speed < 200 ? 200 - k->speed : 0;   /* 0..200 */
        LONG base = 4200 + slow * 34, paddle = 700 + slow * 15;
        LONG fl = (LONG)k->len * 16 * 17 / 100, pl = (LONG)k->len * 16 * 9 / 100;
        for (s = 0; s < 2; s++) {
            int side = s ? -1 : 1, a = 2, b = 3;
            LONG alpha = base + side * -k->turn * 3 +
                         (paddle * SIN((UWORD)(k->finPhase + s * 16384)) >> 14);
            UWORD back = iatan2(-ty[a], -tx[a]);
            Pt e0 = side > 0 ? p->l[a] : p->r[a], e1 = side > 0 ? p->l[b] : p->r[b];
            LONG f0x = ((LONG)e0.x * 13 + p->c[a].x * 3) / 16 << 4;
            LONG f0y = ((LONG)e0.y * 13 + p->c[a].y * 3) / 16 << 4;
            LONG f1x = ((LONG)e0.x * 6 + (LONG)e1.x * 6 + p->c[a].x * 4) / 16 << 4;
            LONG f1y = ((LONG)e0.y * 6 + (LONG)e1.y * 6 + p->c[a].y * 4) / 16 << 4;
            if (alpha < 1500)
                alpha = 1500;
            fan(&p->fin[s], f0x, f0y, f1x, f1y, (UWORD)(back + side * alpha), side, 3400, fl,
                pec_shape);
            a = 6;
            b = 7;
            back = iatan2(-ty[a], -tx[a]);
            e0 = side > 0 ? p->l[a] : p->r[a];
            e1 = side > 0 ? p->l[b] : p->r[b];
            f0x = ((LONG)e0.x * 12 + p->c[a].x * 4) / 16 << 4;
            f0y = ((LONG)e0.y * 12 + p->c[a].y * 4) / 16 << 4;
            f1x = ((LONG)e1.x * 12 + p->c[b].x * 4) / 16 << 4;
            f1y = ((LONG)e1.y * 12 + p->c[b].y * 4) / 16 << 4;
            alpha = 5200 + (500 * SIN((UWORD)(k->finPhase * 2 + s * 20000)) >> 14);
            fan(&p->fin[2 + s], f0x, f0y, f1x, f1y, (UWORD)(back + side * alpha), side, 2400, pl,
                pel_shape);
        }
    }

    /* shadow on the floor: further off the deeper the water under the
     * fish and the nearer it swims to the surface */
    {
        LONG h = (LONG)depth_at(k->x[3], k->y[3]) * (256 - k->depth) >> 8;
        p->shx = (WORD)(16 + (h * 118 >> 8));
        p->shy = (WORD)(22 + (h * 160 >> 8));
    }
    p->depth = (UBYTE)(k->depth < 36 ? 0 : k->depth * DEPTH_LEVELS / 257);
    p->id = idx;

    /* bounds of everything drawn, and the shadow */
    minx = maxx = p->nose.x;
    miny = maxy = p->nose.y;
#define GROW(q) do { if ((q).x < minx) minx = (q).x; if ((q).x > maxx) maxx = (q).x; \
                     if ((q).y < miny) miny = (q).y; if ((q).y > maxy) maxy = (q).y; } while (0)
    for (i = 0; i < NJ; i++) {
        GROW(p->l[i]);
        GROW(p->r[i]);
    }
    for (i = 0; i < TAIL_K; i++)
        GROW(p->ttip[i]);
    for (n = 0; n < 4; n++)
        for (i = 0; i < FIN_K; i++)
            GROW(p->fin[n].tip[i]);
#undef GROW
    p->x0 = (minx >> 4) - 1;
    p->y0 = (miny >> 4) - 1;
    p->x1 = ((maxx + p->shx) >> 4) + 2;
    p->y1 = ((maxy + p->shy) >> 4) + 2;
}

void sim_snapshot(World *w)
{
    int i, j;
    WORD depth[MAX_KOI];
    int n = 0;
    w->tick = tick;
    for (i = 0; i < nkoi; i++) {
        if (koi[i].state == K_AWAY)
            continue;
        build_pose(i, &w->koi[n]);
        depth[n] = koi[i].depth;
        w->order[n] = n;
        n++;
    }
    w->nkoi = n;
    for (i = 1; i < n; i++)
        for (j = i; j > 0 && depth[w->order[j]] > depth[w->order[j - 1]]; j--) {
            UBYTE t = w->order[j];
            w->order[j] = w->order[j - 1];
            w->order[j - 1] = t;
        }
    w->nrip = nrip;
    for (i = 0; i < nrip; i++) {
        w->rip[i].x = rip[i].x;
        w->rip[i].y = rip[i].y;
        w->rip[i].r = rip[i].r;
        w->rip[i].strength = rip[i].r * 3 < rip[i].max ? 0 : rip[i].r * 3 < rip[i].max * 2 ? 1 : 2;
    }
    w->nflt = nflt;
    memcpy(w->flt, flt, nflt * sizeof(Floater));
    for (i = 0; i < DRAGONS; i++)
        w->df[i] = dragon[i];
}

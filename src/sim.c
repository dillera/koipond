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
#define WANDER_STEP (SIM_DT == 1 ? 40 : SIM_DT == 2 ? 57 : 80)   /* 40 sqrt(SIM_DT) */

enum Variety {
    KOHAKU, SANKE, SHOWA, TANCHO, YAMABUKI, PLATINUM, ASAGI, CHAGOI, KUJAKU,
    NVARIETY
};

typedef struct {
    LONG x[NJ], y[NJ];      /* spine, 1/256 px */
    UWORD heading;          /* binary angle */
    WORD turn, wander;      /* binary angle per tick */
    WORD speed, cruise;     /* 1/256 px per tick */
    UWORD phase, finPhase;
    WORD amp;               /* tail beat, 1/256 px */
    WORD effort;            /* 0..256 */
    WORD depth, depthGoal;  /* 0 surface .. 256 floor */
    LONG seg;               /* joint spacing, 1/256 px */
    UWORD seg4sq;           /* (seg in 1/16 px)^2 */
    WORD invSeg;            /* 2^22 / seg4sq */
    WORD invSpan;           /* 2^23 / seg: dx * this >> 16 = dx / 2seg, 1/256 */
    WORD len;               /* nose to tail tip, px */
    WORD tailLen, finLen;   /* 1/16 px */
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
static WORD env[NJ];
/* 1/sqrt(r) at the middle of each 4/256 of r (r and result 1/256), to
 * 0.4% near 1: the spine's spacing, for joints up to twice it off */
static WORD rsq[256];

/* clicks arrive from another task: a lock-free single-writer ring */
#define FEEDQ 8
static volatile WORD feedx[FEEDQ], feedy[FEEDQ];
static volatile UBYTE feedHead, feedTail;

/* ------------------------------------------------------------ field */

/* off the screen the bank carries on, so its slope still points back in */
static int field_cell(int cx, int cy)
{
    int out = 0;
    if (cx < 0) out -= cx, cx = 0;
    if (cx >= FIELD_W) out += cx - (FIELD_W - 1), cx = FIELD_W - 1;
    if (cy < 0) out -= cy, cy = 0;
    if (cy >= FIELD_H) out += cy - (FIELD_H - 1), cy = FIELD_H - 1;
    return swim_field[cy][cx] - out * FIELD;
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
    k->seg4sq = (UWORD)((k->seg >> 4) * (k->seg >> 4));
    k->invSeg = (WORD)((1L << 22) / k->seg4sq);
    k->invSpan = (WORD)((1L << 23) / k->seg);
    k->tailLen = k->len * 16 * 24 / 100;
    k->finLen = k->len * 16 * 17 / 100;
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
    WORD cs = COS(k->heading), sn = SIN(k->heading);
    WORD ahead = 13 + (k->speed >> 5);
    LONG want = k->wander;
    int fa, fh, j, i;
    BOOL leader = UMOD16(idx, 3) == 0;

    /* one that has strayed down the stream to the screen's edge comes
     * back up it as a newcomer does */
    if (k->state == K_HOME && hx > ((LONG)route[2][0] << 8)) {
        k->state = K_IN;
        k->wp = 2;
    }

    /* on the stream: follow its middle from point to point */
    if (k->state != K_HOME) {
        int w = k->wp;
        WORD dx = (WORD)((((LONG)route[w][0] << 8) - hx) >> 8);
        WORD dy = (WORD)((((LONG)route[w][1] << 8) - hy) >> 8);
        /* the stream runs west to east, so a point counts as passed once
         * the koi is level with it: no circling a point it can't hit */
        if (MULS16(dx, dx) + MULS16(dy, dy) < 20 * 20 || (k->state == K_OUT ? dx < 6 : dx > -6)) {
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
        want = DIVS16((WORD)(iatan2(dy, dx) - k->heading), 3);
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
    {
        LONG ax = hx + ((MULS16(cs, ahead)) >> 6), ay = hy + ((MULS16(sn, ahead)) >> 6);
        fa = field_at(ax, ay);
        fh = field_at(hx, hy);
        if ((fa < 24 || fh < 14) && !(k->state != K_HOME && hx > (226L << 8))) {
            WORD f = fa < fh ? fa : fh;
            WORD diff = (WORD)(field_away(ax, ay) - k->heading);
            LONG push = (LONG)(24 - f) * 46;
            /* head on, the way out flips side to side from tick to tick
             * and the pushes cancel: keep turning the way it already is */
            if (diff > 27000 || diff < -27000)
                diff = k->turn < 0 ? -27000 : 27000;
            if (push < 0)
                push = 0;
            /* want is no more than a steer to the next waypoint here */
            want = DIVS16(MULS16(want, f > 0 ? f : 0), 24) + clampw(DIVS16(diff, 5), push);
            if (f < 6 && k->cruise > 70)
                k->cruise -= 4 * SIM_DT;
        }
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
            WORD dx = (WORD)((o->x[jj] - hx) >> 8), dy = (WORD)((o->y[jj] - hy) >> 8);
            WORD R = ((k->len + o->len) >> 2) + 8;
            LONG d2;
            if (dx > R || dx < -R || dy > R || dy < -R)
                continue;
            d2 = MULS16(dx, dx) + MULS16(dy, dy);
            if (d2 < MULS16(R, R)) {
                WORD rel = (WORD)(iatan2(dy, dx) - k->heading);
                if (rel > -14000 && rel < 14000) {
                    /* at different depths they can pass over each other */
                    WORD gap = R - (WORD)isqrt(d2);
                    LONG push = dz < 80 ? gap * 40 : gap * 14;
                    want += rel > 0 ? -push : push;
                    if (k->speed > 60)
                        k->speed -= 2 * SIM_DT;
                }
            }
        }
        if (k->state == K_HOME && k->target < 0 && leader && ((tick + idx) & (4 / SIM_DT - 1)) == 0) {
            WORD dx = (WORD)((o->x[0] - hx) >> 8), dy = (WORD)((o->y[0] - hy) >> 8);
            if (dx < 70 && dx > -70 && dy < 70 && dy > -70 && MULS16(dx, dx) + MULS16(dy, dy) < 70 * 70) {
                WORD rel = (WORD)(iatan2(dy, dx) - k->heading);
                if (rel > -6000 && rel < 6000)
                    want += DIVS16((WORD)(o->heading - k->heading), 24);
            }
        }
    }

    /* somewhere to go: an open patch of water, changed now and then, so
     * the koi use the whole pond instead of trailing round its edge */
    if ((k->roam -= SIM_DT) <= 0) {
        /* of a few open spots, the one furthest from the other koi */
        LONG best = -1;
        int tries;
        for (tries = 0; tries < 24; tries++) {
            LONG x = (LONG)(24 + RND(POND_W - 48)) << 8, y = (LONG)(24 + RND(POND_H - 48)) << 8;
            LONG near = 0x7fffffff;
            if (field_at(x, y) < 22)
                continue;
            if (x > ((LONG)route[0][0] << 8) && y > ((LONG)(route[0][1] - 8) << 8))
                continue;       /* the stream under the bridge leads off the screen */
            for (j = 0; j < nkoi; j++) {
                WORD dx = (WORD)((koi[j].x[0] - x) >> 8), dy = (WORD)((koi[j].y[0] - y) >> 8);
                LONG d2 = MULS16(dx, dx) + MULS16(dy, dy);
                if (j != idx && koi[j].state != K_AWAY && d2 < near)
                    near = d2;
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
        WORD dx = (WORD)((k->gx - hx) >> 8), dy = (WORD)((k->gy - hy) >> 8);
        if (MULS16(dx, dx) + MULS16(dy, dy) > 30 * 30)
            want += DIVS16((WORD)(iatan2(dy, dx) - k->heading), 20);
        else
            k->roam = 0;
    }

    /* food */
    if (k->hunger > 0)
        k->hunger -= SIM_DT;
    if (k->target < 0 && k->hunger > 0 && UMOD16((UWORD)tick + idx, 12 / SIM_DT) == 0) {
        LONG best = 170L * 170;
        for (i = 0; i < nflt; i++) {
            if (flt[i].kind == FL_PELLET && flt[i].h == 0) {
                WORD dx = (flt[i].x >> 4) - (WORD)(hx >> 8), dy = (flt[i].y >> 4) - (WORD)(hy >> 8);
                LONG d2 = MULS16(dx, dx) + MULS16(dy, dy);
                if (d2 < best) {
                    best = d2;
                    k->target = i;
                }
            }
        }
    }
    if (k->target >= 0) {
        Floater *f = &flt[k->target];
        WORD snout = k->w[0] >> 4;
        LONG nx = hx + ((MULS16(cs, snout)) >> 6), ny = hy + ((MULS16(sn, snout)) >> 6);
        LONG dx = ((LONG)f->x << 4) - nx, dy = ((LONG)f->y << 4) - ny;
        WORD diff = (WORD)(iatan2(dy, dx) - k->heading);
        WORD dx4 = (WORD)(dx >> 4), dy4 = (WORD)(dy >> 4);
        LONG d = isqrt((ULONG)(MULS16(dx4, dx4) + MULS16(dy4, dy4))) >> 4;
        want = DIVS16(diff, 3);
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
    /* a random walk: two ticks' steps add up to sqrt 2 of one */
    k->wander += RND(2 * WANDER_STEP + 1) - WANDER_STEP;
    k->wander -= (k->wander * SIM_DT) >> 6;
    k->wander = clampw(k->wander, 380);
    /* a koi can't turn tighter than about a third of its length */
    {
        LONG lim = 110 + k->speed * 2 + (fh < 6 ? 300 : 0) + (k->state != K_HOME ? 200 : 0);
        k->turn += (WORD)(((clampw(want, lim) - k->turn) * SIM_DT) >> 3);
        k->turn = clampw(k->turn, lim);
    }
    k->heading += k->turn * SIM_DT;

    if (k->state != K_HOME) {
        k->cruise = 240;        /* a quick dash along the stream */
    } else if ((k->mood -= SIM_DT) <= 0 && k->target < 0) {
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
    k->speed += DIVS16((k->cruise - k->speed) * SIM_DT, 24);

    {
        LONG e = DIVS16((LONG)k->cruise << 8, 300) +
                 (k->cruise > k->speed ? (k->cruise - k->speed) * 5 : 0) +
                 DIVS16(k->turn < 0 ? -k->turn : k->turn, 6);
        WORD goal;
        if (e > 256)
            e = 256;
        k->effort = (WORD)e;
        goal = (WORD)((LONG)k->len * (WORD)(7 + ((22 * (WORD)e) >> 8)));
        k->amp += DIVS16((goal - k->amp) * SIM_DT, 14);
    }
    k->phase += (560 + k->speed * 9 + k->effort * 2) * SIM_DT;
    k->finPhase += (k->speed < 150 ? 1500 - k->speed * 5 : 750) * SIM_DT;

    /* depth: drift between levels, sometimes nose the surface */
    /* a level every other tick, or three a tick when food calls */
    if (k->depth != k->depthGoal && (k->target >= 0 || SIM_DT > 1 || (tick & 1))) {
        int step = k->target >= 0 ? 3 * SIM_DT : (SIM_DT + 1) / 2, dd = k->depthGoal - k->depth;
        k->depth += dd > step ? step : dd < -step ? -step : dd;
    }
    if (k->surface > 0) {
        k->surface -= SIM_DT;
        if (k->surface < 0)
            k->surface = 0;
        if (UMOD16(k->surface, 34) < SIM_DT) {
            WORD snout = k->w[0] >> 4;
            ripple(hx + ((MULS16(cs, snout)) >> 6), hy + ((MULS16(sn, snout)) >> 6), 9 + RND(5));
            if (RND(3) == 0)
                sound_event(SND_PLOP, (int)(hx >> 8));
        }
        if (k->surface == 0)
            k->depthGoal = 70 + RND(170);
    } else if (k->depth < 10 && k->depthGoal == 0 && k->target < 0 && k->hunger <= 0) {
        k->surface = 90 + RND(140);
    } else if (k->depth == k->depthGoal && RND(1600 / SIM_DT) == 0) {
        k->depthGoal = RND(4) == 0 ? 0 : 50 + RND(200);
    }

    /* the head swims; the body follows at fixed spacing */
    {
        WORD step = k->speed * SIM_DT;
        k->x[0] += (MULS16(cs, step)) >> 14;
        k->y[0] += (MULS16(sn, step)) >> 14;
    }
    for (i = 1; i < NJ; i++) {
        LONG dx = k->x[i] - k->x[i - 1], dy = k->y[i] - k->y[i - 1];
        WORD dx4 = (WORD)(dx >> 4), dy4 = (WORD)(dy >> 4);
        ULONG d2 = MULS16(dx4, dx4) + MULS16(dy4, dy4);
        if (d2 < (ULONG)k->seg4sq * 4 && d2 > (ULONG)k->seg4sq / 16) {
            /* r = (d/seg)^2, and seg/d from the table, in 16-bit
             * products a 68000 does natively */
            WORD r = (WORD)(MULS16(d2, k->invSeg) >> 14);
            WORD f = rsq[r >> 2];
            k->x[i] = k->x[i - 1] + (MULS16(dx, f) >> 8);
            k->y[i] = k->y[i - 1] + (MULS16(dy, f) >> 8);
        } else {
            /* well off its spacing: the long way */
            WORD d = (WORD)isqrt(d2);
            if (d > 0) {
                k->x[i] = k->x[i - 1] + DIVS16(MULS16(dx4, k->seg), d);
                k->y[i] = k->y[i - 1] + DIVS16(MULS16(dy4, k->seg), d);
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
            f->h -= (f->kind == FL_PELLET ? 6 : 3) * SIM_DT;
            if (f->kind != FL_PELLET) {
                f->x += (SIN((UWORD)(MULS16(tick, 900 * SIM_DT) + MULS16(i, 7000))) >> 13) * SIM_DT;
                f->ang += 3 * SIM_DT;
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
            UWORD a = iatan2(y - (126L << 8), x - (150L << 8));
            LONG vx = -(SIN(a) >> 6), vy = COS(a) >> 6;     /* unit, 1/256 */
            if (field_at(x + vx * 12, y + vy * 12) > 3) {
                /* ~0.04 px a tick, dithered onto the 1/16 px grid */
                f->x += (WORD)((MULS16(vx, 164 * SIM_DT) + (LONG)(rnd() & 0xffff)) >> 16);
                f->y += (WORD)((MULS16(vy, 164 * SIM_DT) + (LONG)(rnd() & 0xffff)) >> 16);
            }
            if (UMOD16((UWORD)tick + i, 97 / SIM_DT) == 0)
                f->ang += RND(3) - 1;
        }
        if (fltLife[i] > 0 && (fltLife[i] -= SIM_DT) < 60)
            f->fade = 1;
        if (fltLife[i] <= 0) {
            drop_float(i);
            i--;
        }
    }
}

static void spawn(void)
{
    if ((nextLeaf -= SIM_DT) <= 0) {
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
    if ((nextPetal -= SIM_DT) <= 0) {
        static const WORD from[4][2] = { { 22, 150 }, { 100, 22 }, { 190, 236 }, { 290, 132 } };
        int b = RND(4);
        LONG x = (LONG)(from[b][0] + RND(13) - 6) << 8, y = (LONG)(from[b][1] + RND(13) - 6) << 8;
        nextPetal = 600 + RND(900);
        if (field_at(x, y) > 2)
            add_float(FL_PETAL, x, y, 110, 1800 + RND(1200));
    }
    /* a drop from the bamboo spout every few seconds, now and then a
     * second close behind it */
    if ((nextSpout -= SIM_DT) <= 0) {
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
    for (i = 0; i < 256; i++)
        rsq[i] = (WORD)(65536L / (LONG)isqrt((ULONG)(i * 4 + 2) << 8));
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
    if ((nextMove -= SIM_DT) > 0)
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
                WORD dx = (WORD)(koi[i].x[0] >> 8) - route[0][0], dy = (WORD)(koi[i].y[0] >> 8) - route[0][1];
                LONG d2 = MULS16(dx, dx) + MULS16(dy, dy);
                if (d2 < best) {
                    best = d2;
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
        r->r += 9 * SIM_DT;
        if (r->r > r->max) {
            rip[i--] = rip[--nrip];
        }
    }
    floats_step();
    spawn();
    dragon_step(tick);
}

/* ------------------------------------------------------------ poses
 *
 * A pose is built for every frame drawn, so its sums keep to products of
 * two 16-bit numbers: one muls.w each on a 68000. */

static Pt pt(LONG x, LONG y)            /* 1/256 px to 1/16 px */
{
    Pt p;
    p.x = (WORD)(x >> 4);
    p.y = (WORD)(y >> 4);
    return p;
}

/* a point at binary angle a and distance r (1/16 px) from p (1/256 px) */
static Pt polar(LONG px, LONG py, UWORD a, WORD r)
{
    return pt(px + (MULS16(COS(a), r) >> 10), py + (MULS16(SIN(a), r) >> 10));
}

/* a fin from its root f0-f1, its rays fanned 'step' either side of 'dir' */
static void fan(Fan *f, LONG f0x, LONG f0y, LONG f1x, LONG f1y, UWORD dir, WORD step,
                WORD len, const WORD *shape)
{
    LONG mx = (f0x + f1x) >> 1, my = (f0y + f1y) >> 1;
    f->base[0] = pt(f0x, f0y);
    f->base[1] = pt(mx, my);
    f->base[2] = pt(f1x, f1y);
    f->tip[0] = polar(mx, my, (UWORD)(dir + step), (WORD)((len * shape[0]) >> 8));
    f->tip[1] = polar(mx, my, dir, (WORD)((len * shape[1]) >> 8));
    f->tip[2] = polar(mx, my, (UWORD)(dir - step), (WORD)((len * shape[2]) >> 8));
}

static void build_pose(int idx, KoiPose *p)
{
    static const WORD pec_shape[FIN_K] = { 244, 256, 196 };
    static const WORD tail_shape[TAIL_K] = { 256, 208, 208, 256 };
    static const WORD third[TAIL_K] = { 0, 85, 171, 256 };     /* i / 3, 1/256 */
    Koi *k = &koi[idx];
    LONG px[NJ], py[NJ];
    WORD tx[NJ], ty[NJ], ux, uy, amp = k->amp;
    UWORD ph = k->phase;
    int i, s;
#ifndef KOI_ECS
    int n;
    WORD minx, miny, maxx, maxy;
#endif

    /* the swimming wave across the dragged spine. The chain keeps its
     * joints seg apart, so a tangent spanning two of them is near 2seg
     * long, one at an end seg: scaled by that, it is a unit vector,
     * short only by the cosine of half a bend */
    for (i = 0; i < NJ; i++, ph -= WAVE_K) {
        int a = i == 0 ? 0 : i - 1, b = i == NJ - 1 ? NJ - 1 : i + 1;
        WORD e = (WORD)(MULS16(amp, env[i]) >> 8);
        WORD off = (WORD)(MULS16(e, SIN(ph)) >> 14);
        WORD inv = b - a == 2 ? k->invSpan : k->invSpan * 2;
        ux = (WORD)(MULS16(k->x[a] - k->x[b], inv) >> 16);
        uy = (WORD)(MULS16(k->y[a] - k->y[b], inv) >> 16);
        px[i] = k->x[i] + (MULS16(uy, off) >> 8);
        py[i] = k->y[i] - (MULS16(ux, off) >> 8);
    }
    /* the waved spine's tangents the same way, with one Newton step for
     * the length the wave's slope adds */
    for (i = 0; i < NJ; i++) {
        int a = i == 0 ? 0 : i - 1, b = i == NJ - 1 ? NJ - 1 : i + 1;
        WORD nx, ny, mtx, r, f;
        WORD inv = b - a == 2 ? k->invSpan : k->invSpan * 2;
        ux = (WORD)(MULS16(px[a] - px[b], inv) >> 16);
        uy = (WORD)(MULS16(py[a] - py[b], inv) >> 16);
        r = (WORD)((MULS16(ux, ux) + MULS16(uy, uy)) >> 8);
        f = (768 - (r < 640 ? r : 640)) >> 1;
        tx[i] = (WORD)(MULS16(ux, f) >> 8);
        ty[i] = (WORD)(MULS16(uy, f) >> 8);
        mtx = -tx[i];
        nx = (WORD)(MULS16(ty[i], k->w[i]) >> 8);
        ny = (WORD)(MULS16(mtx, k->w[i]) >> 8);
        p->c[i] = pt(px[i], py[i]);
        p->l[i].x = p->c[i].x + nx;
        p->l[i].y = p->c[i].y + ny;
        p->r[i].x = p->c[i].x - nx;
        p->r[i].y = p->c[i].y - ny;
    }

    /* snout and eyes */
    {
        WORD w0 = k->w[0], tx0 = tx[0], ty0 = ty[0], nx = ty0, ny = -tx0;
        WORD w230 = (WORD)((w0 * 230) >> 8), w160 = (WORD)((w0 * 160) >> 8);
        WORD w196 = (WORD)((w0 * 196) >> 8), w60 = (WORD)((w0 * 60) >> 8);
        WORD w168 = (WORD)((w0 * 168) >> 8);
        Pt c = p->c[0];
        p->nose.x = c.x + (WORD)(MULS16(tx0, w230) >> 8);
        p->nose.y = c.y + (WORD)(MULS16(ty0, w230) >> 8);
        p->capl.x = c.x + (WORD)((MULS16(tx0, w160) + MULS16(nx, w196)) >> 8);
        p->capl.y = c.y + (WORD)((MULS16(ty0, w160) + MULS16(ny, w196)) >> 8);
        p->capr.x = c.x + (WORD)((MULS16(tx0, w160) - MULS16(nx, w196)) >> 8);
        p->capr.y = c.y + (WORD)((MULS16(ty0, w160) - MULS16(ny, w196)) >> 8);
        for (s = 0; s < 2; s++) {
            WORD e = s ? -w168 : w168;
            p->eye[s].x = c.x + (WORD)((MULS16(tx0, w60) + MULS16(nx, e)) >> 8);
            p->eye[s].y = c.y + (WORD)((MULS16(ty0, w60) + MULS16(ny, e)) >> 8);
        }
    }

    /* the tail fans out behind the peduncle, lagging the wave */
    {
        int e = NJ - 1;
        UWORD back = iatan2(-ty[e], -tx[e]);
        WORD lag = (WORD)(MULS16(COS((UWORD)(k->phase - NJ * WAVE_K)),
                                 UDIV16(MULS16(amp, 150), k->len)) >> 14);
        WORD spread = 3600 + (256 - k->effort) * 7, sp3, ang[TAIL_K];
        WORD ox = (WORD)(MULS16(tx[e], k->w[e]) >> 9), oy = (WORD)(MULS16(ty[e], k->w[e]) >> 9);
        Pt L = p->l[e], R = p->r[e];
        spread += (WORD)(MULS16(spread, SIN((UWORD)(k->phase * 2))) >> 17);
        sp3 = (WORD)(MULS16(spread, 85) >> 8);
        ang[0] = spread;
        ang[1] = sp3;
        ang[2] = -sp3;
        ang[3] = -spread;
        back += lag;
        for (i = 0; i < TAIL_K; i++) {
            p->tbase[i].x = L.x + (WORD)(MULS16(R.x - L.x, third[i]) >> 8) + ox;
            p->tbase[i].y = L.y + (WORD)(MULS16(R.y - L.y, third[i]) >> 8) + oy;
            p->ttip[i] = polar(px[e], py[e], (UWORD)(back + ang[i]),
                               (WORD)(MULS16(k->tailLen, tail_shape[i]) >> 8));
        }
    }

    /* pectoral fins paddle, spread wide when slow and fold when fast; the
     * inside fin of a turn opens. (From above, the pelvic fins hide under
     * the belly.) */
    {
        WORD slow = k->speed < 200 ? 200 - k->speed : 0;      /* 0..200 */
        WORD base = 4200 + slow * 34, paddle = 700 + slow * 15, tw = k->turn * 3;
        for (s = 0; s < 2; s++) {
            const int a = 2, b = 3;
            WORD alpha = base + (s ? tw : -tw) +
                         (WORD)(MULS16(paddle, SIN((UWORD)(k->finPhase + s * 16384))) >> 14);
            UWORD back = iatan2(-ty[a], -tx[a]);
            Pt e0 = s ? p->r[a] : p->l[a], e1 = s ? p->r[b] : p->l[b];
            LONG f0x = ((LONG)e0.x * 13 + p->c[a].x * 3) / 16 << 4;
            LONG f0y = ((LONG)e0.y * 13 + p->c[a].y * 3) / 16 << 4;
            LONG f1x = ((LONG)e0.x * 6 + (LONG)e1.x * 6 + p->c[a].x * 4) / 16 << 4;
            LONG f1y = ((LONG)e0.y * 6 + (LONG)e1.y * 6 + p->c[a].y * 4) / 16 << 4;
            if (alpha < 1500)
                alpha = 1500;
            fan(&p->fin[s], f0x, f0y, f1x, f1y, (UWORD)(back + (s ? -alpha : alpha)),
                s ? -3400 : 3400, k->finLen, pec_shape);
        }
    }

    /* shadow on the floor: further off the deeper the water under the
     * fish and the nearer it swims to the surface */
    {
        WORD h = (WORD)(MULS16(depth_at(k->x[3], k->y[3]), 256 - k->depth) >> 8);
        p->shx = 16 + (WORD)(MULS16(h, 118) >> 8);
        p->shy = 22 + (WORD)(MULS16(h, 160) >> 8);
    }
    /* depth * DEPTH_LEVELS / 257, without the divide */
    p->depth = (UBYTE)(k->depth < 36 ? 0 : MULS16(k->depth, DEPTH_LEVELS * 255) >> 16);
    p->id = idx;

#ifndef KOI_ECS
    /* bounds of everything drawn, and the shadow (the ECS painter's
     * blitter fills find their own) */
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
    for (n = 0; n < 2; n++)
        for (i = 0; i < FIN_K; i++)
            GROW(p->fin[n].tip[i]);
#undef GROW
    p->x0 = (minx >> 4) - 1;
    p->y0 = (miny >> 4) - 1;
    p->x1 = ((maxx + p->shx) >> 4) + 2;
    p->y1 = ((maxy + p->shy) >> 4) + 2;
#endif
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

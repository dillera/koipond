/* Red dragonflies (akatombo) on hardware sprites, two unless Ctrl+1 to
 * Ctrl+4 asks for another number: the extra ones fly off, or in from off
 * the screen. They dart between
 * spots over the pond, hover, dip to the water now and then, and settle
 * on the bamboo spout, the lantern or a lily flower. The simulation moves
 * them; the light task puts the sprites where they are every frame.
 *
 * Each dragonfly is two plain sprites laid over each other: the body in
 * one pair's three reds, the wings in another's pale amber and black.
 * Two can share them, one under the other (dragon_sprites). */
#include "koi.h"
#include "synth.h"

/* DF_FRAMES wing frames: spread, swept, blurred */

/* sprite images: [angle][frame][body/wings][row] = plane 0, plane 1. The
 * ECS build has them made beforehand (host/mkecsdata.c). */
#ifndef KOI_ECS
UWORD df_img[DF_ANGLES][DF_FRAMES][2][16][2];
#endif
volatile Dragonfly dragon[DRAGONS];

typedef struct {
    LONG x, y, h;                       /* 1/256 px; h above the water */
    LONG tx, ty, th;
    LONG vx, vy;
    UWORD heading;
    WORD wait, mode;
    UBYTE on;
} Fly;

enum { HOVER, DART, PERCH, DIP };
#define GONE (-3)                       /* wait: off the screen, then away */

static Fly fly[DRAGONS];
static volatile int want = 2;
static const WORD perch[][3] = {        /* x, y, height: spout tip, lantern, flowers, bridge */
    { 50, 51, 10 }, { 206, 12, 18 }, { 255, 166, 4 }, { 273, 196, 4 }, { 22, 220, 12 },
};

/* how many of the others are bound for within a sprite's height of y:
 * three at one height can't all be shown, so they rest at different
 * heights and one crossing between them meets one at a time */
static int crowd(int i, LONG y)
{
    int j, n = 0;
    for (j = 0; j < DRAGONS; j++)
        if (j != i && fly[j].on && fly[j].ty < y + (20L << 8) && fly[j].ty > y - (20L << 8))
            n++;
    return n;
}

static void pick(Fly *f, int i)
{
    int r = RND(10), tries = 0;
    if (r < 3) {
        int p = RND(sizeof perch / sizeof perch[0]);
        if (!crowd(i, (LONG)perch[p][1] << 8)) {
            f->tx = (LONG)perch[p][0] << 8;
            f->ty = (LONG)perch[p][1] << 8;
            f->th = (LONG)perch[p][2] << 8;
            f->mode = DART;
            f->wait = -1;               /* perch on arrival */
            return;
        }
    }
    do {
        int chase = (i & 1) && want <= 2 && fly[i - 1].on && RND(3) == 0;
        f->tx = (LONG)(40 + RND(220)) << 8;
        f->ty = (LONG)(30 + RND(190)) << 8;
        /* the other one sometimes gives chase (not with more about:
         * a third crossing the pair's height would have to sit out) */
        if (chase) {
            f->tx = fly[i - 1].x + ((LONG)(RND(31) - 15) << 8);
            f->ty = fly[i - 1].y + ((LONG)(RND(31) - 15) << 8);
        }
        if (crowd(i, f->ty) <= chase)
            break;
    } while (++tries < 12);
    f->th = (LONG)(14 + RND(24)) << 8;
    f->mode = DART;
    f->wait = r == 9 ? -2 : 40 + RND(140);     /* -2: dip to the water */
}

/* in from off one side, or away off the nearer one */
static void arrive(Fly *f, int i)
{
    f->x = (RND(2) ? -24L : POND_W + 24L) * 256;
    f->y = (LONG)(40 + RND(170)) << 8;
    f->h = 30L << 8;
    f->on = 1;
    pick(f, i);
}

static void leave(Fly *f)
{
    f->tx = (f->x < (LONG)POND_W << 7 ? -24L : POND_W + 24L) * 256;
    f->ty = f->y;
    f->th = 30L << 8;
    f->mode = DART;
    f->wait = GONE;
}

void dragon_want(int n)
{
    want = n < 1 ? 1 : n > DRAGONS ? DRAGONS : n;
}

void dragon_init(void)
{
    int i;
    for (i = 0; i < DRAGONS; i++) {
        fly[i].x = (LONG)(60 + (i & 1) * 150 + (i >> 1) * 60) << 8;
        fly[i].y = (LONG)(70 + (i & 1) * 60 + (i >> 1) * 80) << 8;
        fly[i].h = 30L << 8;
        fly[i].mode = HOVER;
        fly[i].wait = 60 + i * 50;
        fly[i].on = i < want;
    }
}

void dragon_step(ULONG tick)
{
    int i;
    for (i = 0; i < DRAGONS; i++) {
        Fly *f = &fly[i];
        LONG dx, dy;
        if (i < want && !f->on)
            arrive(f, i);
        else if (i < want && f->wait == GONE)
            pick(f, i);                 /* called back on its way out */
        else if (i >= want && f->on && f->wait != GONE)
            leave(f);
        if (!f->on) {
            dragon[i].on = 0;
            continue;
        }
        dx = f->tx - f->x;
        dy = f->ty - f->y;
        switch (f->mode) {
        case DART: {
            /* fast and straight, braking hard at the end */
            WORD dx4 = (WORD)(dx >> 4), dy4 = (WORD)(dy >> 4);
            LONG d = isqrt((ULONG)((LONG)dx4 * dx4 + (LONG)dy4 * dy4)) << 4;
            WORD sp = d > (24L << 8) ? 3 << 8 : (WORD)(d >> 3) + 40;
            if (d > 64 && d > (LONG)sp * SIM_DT) {
                f->heading = iatan2(dy, dx);
                f->vx = ((LONG)COS(f->heading) * sp) >> 14;
                f->vy = ((LONG)SIN(f->heading) * sp) >> 14;
            } else {
                /* arrived: at SIM_DT 4 another step would overshoot, and
                 * the next one back, for ever */
                f->x = f->tx;
                f->y = f->ty;
                f->vx = f->vy = 0;
                if (f->wait == GONE) {
                    f->on = 0;
                } else if (f->wait == -1) {
                    f->mode = PERCH;
                    f->wait = 150 + RND(300);
                } else if (f->wait == -2) {
                    f->mode = DIP;
                    f->wait = 0;
                } else {
                    f->mode = HOVER;
                }
            }
            f->h += DIVS16((f->th - f->h) * SIM_DT, 12);
            break;
        }
        case HOVER:
            /* hold still, with the small sideways slips of a hovering fly */
            f->vx = (LONG)SIN((UWORD)((UWORD)tick * (1500 * SIM_DT) + i * 9000)) >> 7;
            f->vy = (LONG)SIN((UWORD)((UWORD)tick * (1100 * SIM_DT) + i * 4000)) >> 7;
            if ((f->wait -= SIM_DT) <= 0)
                pick(f, i);
            break;
        case PERCH:
            f->vx = f->vy = 0;
            f->h += DIVS16((f->th - f->h) * SIM_DT, 6);
            if ((f->wait -= SIM_DT) <= 0)
                pick(f, i);
            break;
        case DIP:
            /* drop to touch the water, then away */
            f->vx = f->vy = 0;
            if (f->h > 128) {
                f->h -= 96 * SIM_DT;
            } else {
                dragon_dipped(f->x, f->y);
                sound_event(SND_PLOP, (int)(f->x >> 8));
                f->h = 160;
                f->mode = HOVER;
                f->wait = 10;
                f->th = 20L << 8;
                pick(f, i);
            }
            break;
        }
        f->x += f->vx * SIM_DT;
        f->y += f->vy * SIM_DT;
        {
            volatile Dragonfly *d = &dragon[i];
            /* the sprite rises off its shadow with height */
            d->x = (WORD)(f->x >> 8) - 8;
            d->y = (WORD)(f->y >> 8) - 8;
            d->h = (WORD)(f->h >> 8);
            d->angle = (UBYTE)(((f->heading + 2048) >> 12) & (DF_ANGLES - 1));
            d->frame = f->mode == PERCH ? 0 : (tick & 1) ? 2 : 1;
            d->on = f->on;
            d->darting = f->mode == DART;
        }
    }
}

/* Two body sprites and two wing sprites carry them: the hardware reads a
 * sprite's next position words on the line after its image ends, so a
 * second image can follow on the same sprite lower down. Taken top to
 * bottom they alternate between the pairs. Where three are within a
 * sprite's height of each other one sits the frame out: one off the
 * screen if there is one, else one in flight, else the last. buf[pair][body, wings] each hold
 * DF_SWORDS words; h0, v0 are the hardware position of 0,0. */
#define RANK(df, i) (((df)[i].x < -16 || (df)[i].x >= POND_W ? 16 : (df)[i].darting ? 8 : 0) + (i))
void dragon_sprites(const Dragonfly *df, int n, UWORD *const buf[2][2], WORD h0, WORD v0)
{
    static UWORD has[2][2] = { { 0xffff, 0xffff }, { 0xffff, 0xffff } };   /* image in each place */
    static UBYTE ord[DRAGONS];          /* static: bebbo's gcc misplaces small local arrays */
    int i, j, k, c, s, p;
    for (i = 0; i < n; i++) {
        for (j = i; j > 0 && df[ord[j - 1]].y > df[i].y; j--)
            ord[j] = ord[j - 1];
        ord[j] = (UBYTE)i;
    }
    for (i = 2; i < n; i++)
        if (df[ord[i]].y <= df[ord[i - 2]].y + 16) {
            int drop = i;
            for (k = i - 2; k < i; k++)
                if (RANK(df, ord[k]) > RANK(df, ord[drop]))
                    drop = k;
            for (k = drop; k < n - 1; k++)
                ord[k] = ord[k + 1];
            n--;
            i = 1;                      /* those below change pairs: again */
        }
    for (c = 0; c < 2; c++)
        for (s = 0; s < 2; s++) {
            UWORD *b0 = buf[c][0] + s * (2 + 32), *b1 = buf[c][1] + s * (2 + 32);
            const Dragonfly *d;
            WORD h, v, e;
            UWORD key;
            if (c + 2 * s >= n) {
                b0[0] = b0[1] = b1[0] = b1[1] = 0;      /* the end */
                break;
            }
            d = &df[ord[c + 2 * s]];
            h = h0 + d->x;
            v = v0 + d->y;
            e = v + 16;
            key = (UWORD)(d->angle << 8 | d->frame);
            if (has[c][s] != key) {
                /* a long at a time: the rows start on even addresses */
                const ULONG *body = (const ULONG *)&df_img[d->angle][d->frame][0][0][0];
                const ULONG *wings = (const ULONG *)&df_img[d->angle][d->frame][1][0][0];
                ULONG *o0 = (ULONG *)(b0 + 2), *o1 = (ULONG *)(b1 + 2);
                for (p = 0; p < 16; p++) {
                    o0[p] = body[p];
                    o1[p] = wings[p];
                }
                has[c][s] = key;
            }
            b0[0] = b1[0] = (UWORD)((v & 0xff) << 8 | ((h >> 1) & 0xff));
            b0[1] = b1[1] = (UWORD)((e & 0xff) << 8 | (v & 0x100) >> 6 | (e & 0x100) >> 7 | (h & 1));
        }
}

/* ------------------------------------------------------------ images */
#ifndef KOI_ECS

/* colour (0..3) of one pixel of the dragonfly, body or wings, in its
 * own frame: u forward along the body, v across, both in 1/16 px */
static int body_px(LONG u, LONG v)
{
    LONG av = v < 0 ? -v : v;
    if ((u - 72) * (u - 72) + v * v < 28 * 28)                   /* head */
        return av > 14 && u > 70 ? 1 : 3;
    if (u > 8 && u < 56 && av < 22)                             /* thorax */
        return av > 14 ? 1 : 2;
    if (u > -150 && u <= 8 && av < 9 + (u + 150) / 40)          /* abdomen */
        return ((-u) / 24) & 1 ? 2 : 3;
    return 0;
}

static int wing_px(LONG u, LONG v, int frame)
{
    static const WORD sweep[DF_FRAMES] = { 0, 2200, -1800 };
    int w;
    for (w = 0; w < 4; w++) {
        LONG side = w & 1 ? -1 : 1, root = w < 2 ? 40 : 14;
        UWORD a = (UWORD)((w < 2 ? 15000 : 19000) * side + sweep[frame] * side);
        LONG cu = u - root, cv = v;
        /* into the wing's frame: along its length, then across */
        LONG along = (cu * COS(a) + cv * SIN(a)) >> 14;
        LONG across = (-cu * SIN(a) + cv * COS(a)) >> 14;
        LONG len = w < 2 ? 112 : 104;
        if (along > 0 && along < len) {
            LONG half = 20 - (along - len / 2) * (along - len / 2) / (len * len / 80 + 1);
            if (across < half && across > -half) {
                if (frame == 2 && ((along >> 4) & 1))
                    return 0;           /* blurred: see-through */
                return along > len - 22 ? 2 : (across > half - 6 || along < 16) ? 3 : 1;
            }
        }
    }
    return 0;
}

void dragon_images(void)
{
    int a, f, y, x, part;
    for (a = 0; a < DF_ANGLES; a++) {
        UWORD ang = (UWORD)(a * (65536 / DF_ANGLES));
        LONG c = COS(ang), s = SIN(ang);
        for (f = 0; f < DF_FRAMES; f++)
            for (part = 0; part < 2; part++)
                for (y = 0; y < 16; y++) {
                    UWORD p0 = 0, p1 = 0;
                    for (x = 0; x < 16; x++) {
                        LONG px = (x - 8) * 16 + 8, py = (y - 8) * 16 + 8;
                        LONG u = (px * c + py * s) >> 14, v = (-px * s + py * c) >> 14;
                        int col = part ? wing_px(u, v, f) : body_px(u, v);
                        p0 = (p0 << 1) | (col & 1);
                        p1 = (p1 << 1) | (col >> 1);
                    }
                    df_img[a][f][part][y][0] = p0;
                    df_img[a][f][part][y][1] = p1;
                }
    }
}
#endif

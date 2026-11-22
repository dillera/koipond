/* Two red dragonflies (akatombo) on hardware sprites. They dart between
 * spots over the pond, hover, dip to the water now and then, and settle
 * on the bamboo spout, the lantern or a lily flower. The simulation moves
 * them; the light task puts the sprites where they are every frame.
 *
 * Each dragonfly is two plain sprites laid over each other: the body in
 * one pair's three reds, the wings in another's pale amber and black. */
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
} Fly;

enum { HOVER, DART, PERCH, DIP };

static Fly fly[DRAGONS];
static const WORD perch[][3] = {        /* x, y, height: spout tip, lantern, flowers, bridge */
    { 50, 51, 10 }, { 206, 12, 18 }, { 255, 166, 4 }, { 273, 196, 4 }, { 22, 220, 12 },
};

static void pick(Fly *f, int i)
{
    int r = RND(10);
    if (r < 3) {
        int p = RND(sizeof perch / sizeof perch[0]);
        f->tx = (LONG)perch[p][0] << 8;
        f->ty = (LONG)perch[p][1] << 8;
        f->th = (LONG)perch[p][2] << 8;
        f->mode = DART;
        f->wait = -1;                   /* perch on arrival */
    } else {
        f->tx = (LONG)(40 + RND(220)) << 8;
        f->ty = (LONG)(30 + RND(190)) << 8;
        /* the other one sometimes gives chase */
        if (i == 1 && RND(3) == 0) {
            f->tx = fly[0].x + ((LONG)(RND(31) - 15) << 8);
            f->ty = fly[0].y + ((LONG)(RND(31) - 15) << 8);
        }
        f->th = (LONG)(14 + RND(24)) << 8;
        f->mode = DART;
        f->wait = r == 9 ? -2 : 40 + RND(140);     /* -2: dip to the water */
    }
}

void dragon_init(void)
{
    int i;
    for (i = 0; i < DRAGONS; i++) {
        fly[i].x = (LONG)(60 + i * 150) << 8;
        fly[i].y = (LONG)(70 + i * 60) << 8;
        fly[i].h = 30L << 8;
        fly[i].mode = HOVER;
        fly[i].wait = 60 + i * 50;
    }
}

void dragon_step(ULONG tick)
{
    int i;
    for (i = 0; i < DRAGONS; i++) {
        Fly *f = &fly[i];
        LONG dx = f->tx - f->x, dy = f->ty - f->y;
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
                if (f->wait == -1) {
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
        }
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

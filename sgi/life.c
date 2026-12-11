/* The pond's life: the Amiga's simulation, src/sim.c, compiled in here as
 * it stands so that the drawing can see its koi from the inside. It runs
 * at 50 Hz; drawing asks for a moment between two ticks. */
#include "../src/sim.c"
#include "koigl.h"

void tables_init(void);

static Koi3 was[KOIS], is[KOIS];
static UBYTE here[KOIS];

#define RAD(a) ((a) * (2 * PI / 65536))

static void look(int i, Koi3 *o, const Koi3 *last)
{
    const Koi *k = &koi[i];
    float top, bottom, deep = k->depth / 256.0f, want;
    int j;
    float girth = k->w[3] / 16.0f;
    o->id = i;
    o->variety = k->variety;
    o->len = k->len;
    o->heading = RAD((UWORD)k->heading);
    o->phase = RAD((UWORD)k->phase);
    o->finphase = RAD((UWORD)k->finPhase);
    o->amp = k->amp / 256.0f;
    o->speed = k->speed / 256.0f;
    o->turn = RAD(k->turn);
    o->effort = k->effort / 256.0f;
    o->depth = deep;
    for (j = 0; j < NJ; j++) {
        o->x[j] = k->x[j] / 256.0f;
        o->z[j] = k->y[j] / 256.0f;
        o->w[j] = k->w[j] / 16.0f;
    }
    /* how deep it swims, between just under the surface and just over the
     * floor; the body follows the head up and down */
    top = -girth - 1.5f;
    bottom = terrain_y(o->x[3], o->z[3]) + girth + 3;
    if (bottom > top)
        bottom = top;
    want = lerpf(top, bottom, deep);
    if (last) {
        float y = last->y[2] + (want - last->y[2]) * 0.06f, nose = y;
        if (k->surface > 0 || (k->target >= 0 && deep < 0.12f))
            nose += girth * 0.75f;      /* nosing the surface */
        o->y[0] = last->y[0] + (nose - last->y[0]) * 0.10f;
        o->y[1] = (o->y[0] + y) * 0.5f;
        o->y[2] = y;
        for (j = 3; j < NJ; j++)
            o->y[j] = last->y[j] + (o->y[j - 1] - last->y[j]) * (0.05f + o->speed * 0.22f);
    } else {
        for (j = 0; j < NJ; j++)
            o->y[j] = want;
    }
}

void life_init(unsigned seed, int n)
{
    int i;
    tables_init();
    sim_init(seed);
    sim_set_count(n);
    for (i = 0; i < nkoi; i++) {
        here[i] = koi[i].state != K_AWAY;
        look(i, &is[i], 0);
        was[i] = is[i];
    }
}

void life_tick(void)
{
    int i;
    sim_step();
    for (i = 0; i < nkoi; i++) {
        int in = koi[i].state != K_AWAY;
        was[i] = is[i];
        look(i, &is[i], in && here[i] ? &was[i] : 0);
        if (in && !here[i])
            was[i] = is[i];             /* just arrived */
        here[i] = in;
        /* a koi near the top pushes the water about, the more the faster */
        if (in) {
            float up = clampf(1 - (-is[i].y[0] - is[i].w[3]) / 16, 0, 1);
            float go = is[i].speed * up;
            if (go > 0.03f) {
                water_poke(is[i].x[0], is[i].z[0], 4, go * 0.055f);
                water_poke(is[i].x[5], is[i].z[5], 5, -go * 0.03f);
                water_poke(is[i].x[11] + sinf(is[i].phase) * 4, is[i].z[11], 3, -go * 0.05f);
            }
        }
    }
    /* each of the Amiga's ripples starts as a push on the water */
    for (i = 0; i < nrip; i++)
        if (rip[i].r == 16 + 9 * SIM_DT)
            water_poke(rip[i].x / 16.0f, rip[i].y / 16.0f, 2.6f + rip[i].max / 160.0f, -0.45f - rip[i].max / 420.0f);
}

int life_koi(int i, float a, Koi3 *k)
{
    const Koi3 *p = &was[i], *q = &is[i];
    int j;
    if (i >= nkoi || !here[i])
        return 0;
    *k = *q;
    for (j = 0; j < NJ; j++) {
        k->x[j] = lerpf(p->x[j], q->x[j], a);
        k->y[j] = lerpf(p->y[j], q->y[j], a);
        k->z[j] = lerpf(p->z[j], q->z[j], a);
    }
#define TURN(f) do { float d = q->f - p->f; if (d > PI) d -= 2 * PI; if (d < -PI) d += 2 * PI; \
                     k->f = p->f + d * a; } while (0)
    TURN(heading);
    TURN(phase);
    TURN(finphase);
#undef TURN
    k->amp = lerpf(p->amp, q->amp, a);
    k->turn = lerpf(p->turn, q->turn, a);
    k->speed = lerpf(p->speed, q->speed, a);
    k->effort = lerpf(p->effort, q->effort, a);
    return 1;
}

int life_pigment(int i, int u, int v)
{
    u = u < 0 ? 0 : u > TEX_U - 1 ? TEX_U - 1 : u;
    v = v < 0 ? 0 : v > TEX_V - 1 ? TEX_V - 1 : v;
    return koi_tex[i][v * TEX_U + u] / SHADES;
}

const unsigned char *life_fins(int i)
{
    return koi_fins[i];
}

int life_floats(Float3 *f, int max)
{
    int i;
    for (i = 0; i < nflt && i < max; i++) {
        f[i].x = flt[i].x / 16.0f;
        f[i].z = flt[i].y / 16.0f;
        f[i].y = flt[i].h / 16.0f;
        f[i].ang = flt[i].ang * (2 * PI / 256);
        f[i].kind = flt[i].kind == FL_LEAF ? LEAF : flt[i].kind == FL_PETAL ? PETAL : PELLET;
        f[i].tex = flt[i].tex;
        f[i].fade = flt[i].fade;
    }
    return i;
}

void life_feed(float x, float z)
{
    if (x > 0 && x < POND_W && z > 0 && z < POND_H)
        sim_feed((WORD)x, (WORD)z);
}

/* ticks until the spout's next drop lands */
int life_drip(void)
{
    return nextSpout;
}

void life_want(int n)
{
    sim_want(n);
}

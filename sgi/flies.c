/* The dragonflies: src/dragon.c, compiled in here as it stands. */
#include "../src/dragon.c"
#include "koigl.h"

static Fly3 was[DRAGONS], is[DRAGONS];
static UBYTE here[DRAGONS];

void flies_tick(void)
{
    int i;
    for (i = 0; i < DRAGONS; i++) {
        float lx, lz;
        was[i] = is[i];
        is[i].x = fly[i].x / 256.0f;
        is[i].z = fly[i].y / 256.0f;
        is[i].y = fly[i].h / 256.0f + 2;
        /* things stand taller here: lift over the lantern and the bridge */
        lx = is[i].x - LANTERN_X;
        lz = is[i].z - LANTERN_Z;
        is[i].y += 23 * expf(-(lx * lx + lz * lz) / 400);
        lx = is[i].x - 257;
        lz = is[i].z - 192;
        is[i].y += 5 * expf(-(lx * lx / 300 + lz * lz / 1500));
        is[i].heading = fly[i].heading * (2 * PI / 65536);
        is[i].perched = fly[i].mode == PERCH;
        is[i].darting = fly[i].mode == DART;
        if (!here[i])
            was[i] = is[i];
        here[i] = fly[i].on;
    }
}

int flies_get(int i, float a, Fly3 *f)
{
    float d;
    if (!here[i])
        return 0;
    *f = is[i];
    f->x = lerpf(was[i].x, is[i].x, a);
    f->y = lerpf(was[i].y, is[i].y, a);
    f->z = lerpf(was[i].z, is[i].z, a);
    d = is[i].heading - was[i].heading;
    if (d > PI) d -= 2 * PI;
    if (d < -PI) d += 2 * PI;
    f->heading = was[i].heading + d * a;
    return 1;
}

void flies_want(int n)
{
    dragon_want(n);
}

/* The tables src/sim.c and src/fixmath.c expect from support/mkpond.py,
 * worked out at startup instead. (Types spelt out: src/pond.h declares
 * these const, and here they aren't.) */
#include <math.h>
#include "shape.h"

short sintab[1024];
unsigned short atantab[257];
signed char swim_field[64][80];
unsigned char floor_depth[64][80];
unsigned char pigment_ramp[9][5];
unsigned char pond_misc[16];

static float least(float a, float b)
{
    return a < b ? a : b;
}

void tables_init(void)
{
    int i, j;
    for (i = 0; i < 1024; i++)
        sintab[i] = (short)floorf(16384 * sinf(i * 2 * PI / 1024) + 0.5f);
    for (i = 0; i < 257; i++)
        atantab[i] = (unsigned short)(atanf(i / 256.0f) * 65536 / (2 * PI) + 0.5f);
    for (j = 0; j < 64; j++)
        for (i = 0; i < 80; i++) {
            float x = i * 4 + 2, z = j * 4 + 2, s = pond_sdf(x, z);
            s = least(s, least(least(x - 4, 315 - x), least(z - 4, 251 - z)));
            swim_field[j][i] = (signed char)clampf(floorf(s + 0.5f), -127, 127);
            floor_depth[j][i] = (unsigned char)(pond_depth01(x, z) * 255);
        }
    /* a texel's colour is its pigment and shade, to be taken apart again */
    for (i = 0; i < 9; i++)
        for (j = 0; j < 5; j++)
            pigment_ramp[i][j] = (unsigned char)(i * 5 + j);
}

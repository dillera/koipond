/* Sunlight: the palette entries that move. Caustics on the pond floor
 * cycle through CAUSTIC_PHASES entries per depth zone, so bands of light
 * sweep along the network; glints are single entries that flare and fade
 * at random, like sun catching wavelets. */
#include "koi.h"

static UBYTE glint[GLINTS];
static ULONG seed = 12345;

static UBYTE lrand(void)
{
    seed = seed * 1103515245UL + 12345;
    return (UBYTE)(seed >> 16);
}

static void animated(ULONG t, UBYTE *rgb)       /* entries 1 .. GLINT_BASE+GLINTS-1 */
{
    int z, k, c, g;
    UBYTE *o = rgb;
    for (z = 0; z < CAUSTIC_ZONES; z++) {
        /* each zone breathes a little out of step with the others */
        LONG s = 200 + (SIN((UWORD)(t * 211 + z * 17000)) >> 8);   /* ~0.75..1 of 256 */
        for (k = 0; k < CAUSTIC_PHASES; k++) {
            LONG cs = COS((UWORD)(k * (65536 / CAUSTIC_PHASES) - t * 520 - z * 9000));
            LONG b = cs > 0 ? (cs * cs) >> 14 : 0;                   /* Q14 */
            b = b * s >> 8;
            for (c = 0; c < 3; c++) {
                LONG lo = caustic_rgb[z][0][c], hi = caustic_rgb[z][1][c];
                *o++ = (UBYTE)(lo + ((hi - lo) * b >> 14));
            }
        }
    }
    for (g = 0; g < GLINTS; g++) {
        if (glint[g] > 0)
            glint[g] = glint[g] > 60 ? glint[g] - 60 : 0;
        else if (lrand() < 2 && (lrand() & 1))
            glint[g] = 255;
        for (c = 0; c < 3; c++) {
            LONG lo = glint_rgb[c];
            *o++ = (UBYTE)(lo + ((220 - lo) * glint[g] * 3 >> 10));
        }
    }
}

int light_compute(ULONG t, int fade, UBYTE *rgb, int *first)
{
    int i;
    if (fade >= 256) {
        *first = CAUSTIC_BASE;
        animated(t, rgb);
        return GLINT_BASE + GLINTS - CAUSTIC_BASE;
    }
    *first = 0;
    for (i = 0; i < 256 * 3; i++)
        rgb[i] = pond_palette[i];
    animated(t, rgb + 3 * CAUSTIC_BASE);
    for (i = 0; i < 256 * 3; i++)
        rgb[i] = (UBYTE)(rgb[i] * fade >> 8);
    return 256;
}

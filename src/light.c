/* Sunlight: the palette entries that move. Caustics on the pond floor
 * cycle through CAUSTIC_PHASES entries per depth zone, so bands of light
 * sweep along the network. Glint entries are numbered by where their
 * pixels lie along the breeze, so they light in bands that drift with it. */
#include "koi.h"

static void animated(ULONG t, UBYTE *rgb)       /* entries 1 .. GLINT_BASE+GLINTS-1 */
{
    int z, k, c, g;
    UBYTE *o = rgb;
    WORD wind = breeze(t);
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
        LONG b = glint_level((UWORD)(g * (65536 / GLINTS) - t * GLINT_DRIFT), wind);
        for (c = 0; c < 3; c++) {
            LONG lo = glint_rgb[c];
            *o++ = (UBYTE)(lo + ((220 - lo) * b * 11 >> 18));     /* at most 11/16 of the way */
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

/* Checks c2p.c's merge passes and plane order against a plain c2p.
 * Longs are built big-endian by value, as the 68k would load them. */
#include <stdio.h>
#include <stdlib.h>
#include "../src/c2p.c"

int main(void)
{
    UBYTE px[32];
    ULONG src[8], out[8][1], want[8];
    UBYTE *planes[8];
    int i, p, trial, bad = 0;
    for (p = 0; p < 8; p++)
        planes[p] = (UBYTE *)out[p];
    for (trial = 0; trial < 1000; trial++) {
        for (i = 0; i < 32; i++)
            px[i] = rand();
        for (i = 0; i < 8; i++)
            src[i] = (ULONG)px[4 * i] << 24 | (ULONG)px[4 * i + 1] << 16 |
                     (ULONG)px[4 * i + 2] << 8 | px[4 * i + 3];
        for (p = 0; p < 8; p++) {
            want[p] = 0;
            for (i = 0; i < 32; i++)
                want[p] |= (ULONG)((px[i] >> p) & 1) << (31 - i);
        }
        c2p_run(src, planes, 0, 1, 8);
        for (p = 0; p < 8; p++)
            if (out[p][0] != want[p]) {
                if (!bad)
                    for (int q = 0; q < 8; q++)
                        for (int r = 0; r < 8; r++)
                            if (out[q][0] == want[r])
                                printf("plane slot %d holds plane %d\n", q, r);
                bad++;
                break;
            }
    }
    printf(bad ? "c2p: %d bad\n" : "c2p ok\n", bad);
    return bad != 0;
}

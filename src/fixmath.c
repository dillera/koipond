/* Integer maths for the 68000 family: no FPU is assumed. */
#include "koi.h"

extern const UWORD atantab[257];

ULONG isqrt(ULONG v)
{
    ULONG r = 0, bit = 1UL << 30;
    while (bit > v)
        bit >>= 2;
    while (bit) {
        if (v >= r + bit) {
            v -= r + bit;
            r = (r >> 1) + bit;
        } else {
            r >>= 1;
        }
        bit >>= 2;
    }
    return r;
}

/* Binary angle (65536 a turn) of the vector (x, y), y pointing down the
 * screen, so angle 0 is +x and 16384 is +y. */
UWORD iatan2(LONG y, LONG x)
{
    ULONG ax = x < 0 ? -x : x, ay = y < 0 ? -y : y;
    UWORD a;
    if (ax == 0 && ay == 0)
        return 0;
    while ((ax | ay) >= 0x8000) {        /* keep the divisor to 16 bits */
        ax >>= 1;
        ay >>= 1;
    }
    if (ax == 0 && ay == 0)
        return 0;
    if (ax >= ay)
        a = atantab[UDIV16(ay << 8, ax)];
    else
        a = 16384 - atantab[UDIV16(ax << 8, ay)];
    if (x < 0)
        a = 32768 - a;
    if (y < 0)
        a = (UWORD)(0 - a);
    return a;
}

static ULONG rs = 0x2545F491;

ULONG rnd(void)
{
    rs ^= rs << 13;
    rs ^= rs >> 17;
    rs ^= rs << 5;
    return rs;
}

void rnd_seed(ULONG s)
{
    rs = s ? s : 0x2545F491;
}

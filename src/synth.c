/* The garden's sounds, synthesised at startup into 8-bit samples:
 * the bamboo spout's trickle (a loop per side), the shishi-odoshi's
 * knock, a bush warbler, sparrows, and small plops. Integer maths only. */
#include "koi.h"
#include "synth.h"

static ULONG srs = 0x9E3779B9;

static LONG noise(void)                 /* -32768..32767 */
{
    srs ^= srs << 13;
    srs ^= srs >> 17;
    srs ^= srs << 5;
    return (LONG)(WORD)(srs >> 8);
}

/* sine of a 32-bit phase, Q14 */
#define SINP(p) ((LONG)sintab[(ULONG)(p) >> 22])
#define INC1 ((ULONG)(4294967296.0 / SND_RATE))   /* phase step for 1 Hz */
#define INC(hz) (INC1 * (ULONG)(hz))
/* an exponential decay factor per sample, Q16, for a time constant in ms */
static LONG decay(LONG ms)
{
    /* 1 - 1/(tau * rate), close enough for these lengths */
    LONG n = ms * SND_RATE / 1000;
    return 65536 - 65536 / (n > 1 ? n : 1);
}

/* scale a mix buffer to signed bytes, peak at 'peak' */
static void finish(const LONG *mix, BYTE *out, LONG n, int peak)
{
    LONG i, m = 1;
    for (i = 0; i < n; i++) {
        LONG a = mix[i] < 0 ? -mix[i] : mix[i];
        if (a > m)
            m = a;
    }
    for (i = 0; i < n; i++)
        out[i] = (BYTE)(mix[i] * peak / m);
}

/* one bubble: a sine that rises in pitch as it rings down */
static void bubble(LONG *mix, LONG n, LONG at, LONG hz, LONG ms, LONG amp, int wrap)
{
    ULONG ph = 0, inc = INC(hz);
    LONG env = amp << 8, k = decay(ms), len = ms * SND_RATE / 250, i;
    ULONG rise = inc / (ULONG)(len > 0 ? len : 1) / 2;
    for (i = 0; i < len; i++) {
        LONG p = at + i;
        if (p >= n) {
            if (!wrap)
                break;
            p -= n;
        }
        mix[p] += (SINP(ph) * (env >> 8)) >> 14;
        ph += inc;
        inc += rise;
        env = (env >> 8) * k >> 8;
    }
}

void synth_water(LONG *mix, BYTE *out, LONG n, ULONG seed)
{
    LONG i, lp = 0, count = n / 260;
    srs = seed;
    for (i = 0; i < n; i++) {
        /* a soft hiss under the bubbles */
        lp += (noise() - lp) >> 3;
        mix[i] = lp >> 5;
    }
    for (i = 0; i < count; i++) {
        LONG at = (LONG)((ULONG)noise() & 0x7fff) * n / 32768;
        LONG hz = 380 + ((ULONG)noise() & 0x7ff) * 3 / 2;
        LONG ms = 6 + ((ULONG)noise() & 31);
        bubble(mix, n, at, hz, ms, 900 + ((ULONG)noise() & 1023), 1);
    }
    finish(mix, out, n, 100);
}

void synth_tock(LONG *mix, BYTE *out, LONG n)
{
    static const LONG hz[3] = { 410, 1130, 2320 }, ms[3] = { 160, 70, 28 }, amp[3] = { 900, 520, 300 };
    LONG i, j;
    srs = 4242;
    for (i = 0; i < n; i++)
        mix[i] = 0;
    for (j = 0; j < 3; j++) {
        ULONG ph = 0, inc = INC(hz[j]);
        LONG env = amp[j] << 8, k = decay(ms[j]);
        for (i = 0; i < n; i++) {
            mix[i] += (SINP(ph) * (env >> 8)) >> 14;
            ph += inc;
            env = (env >> 8) * k >> 8;
        }
    }
    /* the knock's click, then the spill of water from the tipped bamboo */
    for (i = 0; i < SND_RATE / 300; i++)
        mix[i] += noise() / 40;
    {
        LONG start = SND_RATE / 8, env = 0, lp = 0;
        for (i = start; i < n; i++) {
            LONG t = i - start;
            env = t < SND_RATE / 20 ? t * 256 / (SND_RATE / 20) : env * 65400 >> 16;
            lp += (noise() - lp) >> 2;
            mix[i] += (lp >> 7) * env >> 8;
        }
    }
    finish(mix, out, n, 118);
}

/* a whistled note gliding from f0 to f1 Hz, with a touch of vibrato and
 * a second harmonic, shaped by quick attack and release */
static LONG note(LONG *mix, LONG at, LONG len, LONG f0, LONG f1, LONG amp)
{
    ULONG ph = 0, vib = 0;
    LONG i, att = SND_RATE / 60;
    for (i = 0; i < len; i++) {
        LONG f = f0 + (f1 - f0) * i / len;
        LONG e = i < att ? i * 256 / att : len - i < att ? (len - i) * 256 / att : 256;
        LONG s = SINP(ph) + (SINP(ph * 2) >> 3);
        mix[at + i] += (s * e >> 8) * amp >> 14;
        ph += INC(f + (SINP(vib) * 12 >> 14));
        vib += INC(7);
    }
    return at + len;
}

LONG synth_warbler(LONG *mix, BYTE *out, LONG n)
{
    LONG i, at = 0;
    for (i = 0; i < n; i++)
        mix[i] = 0;
    /* hooo ... ho-ke-kyo */
    at = note(mix, at, SND_RATE * 85 / 100, 880, 1010, 900);
    at += SND_RATE * 8 / 100;
    at = note(mix, at, SND_RATE * 12 / 100, 1650, 1700, 1000);
    at += SND_RATE / 50;
    at = note(mix, at, SND_RATE * 9 / 100, 2500, 2050, 1000);
    at += SND_RATE / 60;
    at = note(mix, at, SND_RATE * 7 / 100, 1900, 2600, 1000);
    at = note(mix, at, SND_RATE * 18 / 100, 2600, 2250, 900);
    if (at > n)
        at = n;
    finish(mix, out, at, 110);
    return at;
}

LONG synth_sparrow(LONG *mix, BYTE *out, LONG n)
{
    LONG i, at = 0, k;
    for (i = 0; i < n; i++)
        mix[i] = 0;
    for (k = 0; k < 3; k++) {
        at = note(mix, at, SND_RATE * 5 / 100, 4300 - k * 150, 2900, 900);
        at += SND_RATE * 7 / 100;
    }
    finish(mix, out, at, 90);
    return at;
}

void synth_plop(LONG *mix, BYTE *out, LONG n)
{
    LONG i;
    for (i = 0; i < n; i++)
        mix[i] = 0;
    srs = 777;
    bubble(mix, n, 0, 330, 38, 1000, 0);
    for (i = 0; i < n / 6; i++)
        mix[i] += noise() / (60 + i);
    finish(mix, out, n, 110);
}

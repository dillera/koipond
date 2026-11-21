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

/* ------------------------------------------------------------ water
 *
 * The spout's trickle, built to loop without seams: a soft band of rushing
 * noise whose level gurgles and swells, many small quiet bubbles (most
 * barely there, a few nearer), surface patter, and now and then a deeper
 * glug. Everything wraps round the loop's end. Its own, lower rate keeps
 * it warm rather than hissy. */
#define WINC1 ((ULONG)(4294967296.0 / WATER_RATE))

/* a smooth random level round the loop: M control points eased between,
 * the last easing back into the first; Q15 */
static LONG env_at(const WORD *pt, int m, LONG step, LONG i)
{
    LONG pos = i * step;                /* in 1/65536 control points */
    int j = (int)(pos >> 16) % m;
    LONG f = (pos >> 8) & 255, a = pt[j], b = pt[(j + 1) % m];
    f = f * f * (768 - 2 * f) >> 16;
    return a + ((b - a) * f >> 8);
}

static void wbubble(LONG *mix, LONG n, LONG at, LONG hz, LONG tau, LONG amp, int risepct)
{
    ULONG ph = 0, inc = WINC1 * (ULONG)hz;
    LONG len = tau * 4, k = 65536 - 65536 / tau, env = amp << 8, i;
    ULONG rise = inc / 100 * (ULONG)risepct / (ULONG)len;
    for (i = 0; i < len; i++) {
        LONG p = at + i, e = env >> 8;
        if (p >= n)
            p -= n;
        if (i < 6)
            e = e * (i + 1) / 6;        /* no click at the start */
        mix[p] += SINP(ph) * e >> 14;
        ph += inc;
        inc += rise;
        env = (env >> 8) * k >> 8;
    }
}

void synth_water(LONG *mix, BYTE *out, LONG n, ULONG seed)
{
    static WORD gurgle[512], swell[64];
    int mg = (int)(n / 380), ms = (int)(n / 9000), pass, j;
    LONG sg, sw, i, y1 = 0, y1b = 0, y2 = 0, sum = 0, scale;

    if (mg > 512) mg = 512;
    if (ms > 64) ms = 64;
    if (ms < 2) ms = 2;
    srs = seed * 2654435761UL + 1;
    for (j = 0; j < mg; j++) {
        LONG u = noise() & 0x7fff;
        gurgle[j] = (WORD)(6000 + (u * u >> 15) * 25000 / 32768 + (noise() & 1023));
    }
    for (j = 0; j < ms; j++)
        swell[j] = (WORD)(19000 + ((noise() & 0x7fff) * 13000 >> 15));
    sg = ((LONG)mg << 16) / n;
    sw = ((LONG)ms << 16) / n;

    /* the rush: noise band-passed between ~300 Hz and ~1.4 kHz (two
     * low-poles less a slow one), run round the loop twice so the filters
     * arrive at the seam settled */
    for (pass = 0; pass < 2; pass++) {
        srs = seed;
        for (i = 0; i < n; i++) {
            LONG x = noise() >> 3;
            y1 += (x - y1) * 18500 >> 15;
            y1b += (y1 - y1b) * 18500 >> 15;
            y2 += (x - y2) * 5300 >> 15;
            if (pass) {
                LONG g = env_at(gurgle, mg, sg, i), w = env_at(swell, ms, sw, i);
                LONG bed = (y1b - y2) * (11000 + (g * 21000 >> 15)) >> 15;
                mix[i] = bed * w >> 15;
            }
        }
    }

    srs = seed * 7 + 3;
    for (i = 0; i < n; i += 8) {
        LONG g = env_at(gurgle, mg, sg, i), u, a;
        /* bubbles, ~170 a second at full flow: mostly small and faint */
        if ((noise() & 0xffff) < g * 8 * 170 * 2 / WATER_RATE) {
            u = noise() & 0x7fff;
            a = noise() & 0x7fff;
            {
                LONG hz = 550 + ((u * u >> 15) * 2000 >> 15);
                LONG amp = (((a * a >> 15) * a >> 15) * 1700 >> 15) * g >> 15;
                wbubble(mix, n, i, hz, 15 + 26460 / hz, amp + 60, 8 + (noise() & 15));
            }
        }
        /* a deeper glug, a couple of times a second */
        if ((noise() & 0xffff) < 80) {
            u = noise() & 0x7fff;
            wbubble(mix, n, i, 170 + (u * 160 >> 15), 150 + (u * 170 >> 15),
                    260 + ((noise() & 0x7fff) * 420 >> 15), 20);
        }
        /* patter: the odd small splash where the stream meets the surface */
        if ((noise() & 0xffff) < g * 8 * 50 * 2 / WATER_RATE) {
            LONG amp = 60 + ((noise() & 0x7fff) * 180 >> 15), k;
            for (k = 0; k < 10; k++) {
                LONG p = i + k;
                if (p >= n)
                    p -= n;
                mix[p] += (noise() >> 6) * amp >> 9;
                amp = amp * 12 >> 4;
            }
        }
    }

    /* soften the top end of everything, round the loop twice again */
    {
        LONG y = 0;
        for (pass = 0; pass < 2; pass++)
            for (i = 0; i < n; i++) {
                y += (mix[i] - y) * 21000 >> 15;
                if (pass)
                    mix[i] = y;
            }
    }

    /* level by the average, not the peak, and round off the few loud
     * moments instead of letting them set the volume */
    for (i = 0; i < n; i++)
        sum += (mix[i] < 0 ? -mix[i] : mix[i]) >> 4;
    sum = (sum << 4) / n;
    scale = sum > 0 ? (19L << 16) / sum : 1;
    for (i = 0; i < n; i++) {
        LONG y = mix[i] * scale >> 16, a = y < 0 ? -y : y;
        if (a > 56)
            a = 56 + (a - 56) / 3;
        if (a > 118)
            a = 118;
        out[i] = (BYTE)(y < 0 ? -a : a);
    }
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

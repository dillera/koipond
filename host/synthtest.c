/* Writes the synthesised sounds as WAV files, and pond-30s.wav: half a
 * minute of the pond as the sound task schedules it, to audition. */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "../src/synth.h"

void sound_event(int kind, int x) { (void)kind; (void)x; }
void sound_mute(int on) { (void)on; }

static void wav(const char *path, const BYTE *s, long n)
{
    FILE *f = fopen(path, "wb");
    unsigned hdr[11] = { 0x46464952, 36 + n, 0x45564157, 0x20746d66, 16, 0x00010001,
                         SND_RATE, SND_RATE, 0x00080001, 0x61746164, n };
    long i;
    int mx = 0;
    fwrite(hdr, 4, 11, f);
    for (i = 0; i < n; i++) {
        fputc((unsigned char)(s[i] + 128), f);
        if (abs(s[i]) > mx)
            mx = abs(s[i]);
    }
    fclose(f);
    printf("%s: %.2f s, peak %d\n", path, (double)n / SND_RATE, mx);
}

enum { DRIP0, DRIP1, DRIP2, LAP0, LAP1, TOCK, WARBLER, SPARROW, PLOP, N };
static BYTE *smp[N];
static long len[N];

static long *mixl, *mixr, total;

/* as Paula would: volume 0..64, period nudged by percent */
static void put(double at, int s, int vol, int right, int pct)
{
    long start = (long)(at * SND_RATE), i;
    double step = 1.0 / (1.0 + pct / 100.0), p = 0;
    long *m = right ? mixr : mixl;
    for (i = start; i < total && p < len[s]; i++, p += step)
        m[i] += smp[s][(long)p] * vol;
}

static double rnd01(void) { return rand() / (RAND_MAX + 1.0); }

int main(int argc, char **argv)
{
    static const long ms[N] = { 90, 110, 110, 650, 800, 500, 1600, 500, 170 };
    const char *d = argc > 1 ? argv[1] : ".";
    static const char *names[N] = { "drip0", "drip1", "drip2", "lap0", "lap1", "tock",
                                    "warbler", "sparrow", "plop" };
    LONG *mix = malloc(SND_RATE * 2 * sizeof(LONG));
    char p[256];
    double t;
    int i;
    for (i = 0; i < N; i++) {
        len[i] = SND_RATE * ms[i] / 1000 & ~1L;
        smp[i] = calloc(len[i], 1);
    }
    for (i = 0; i < 3; i++)
        synth_drip(mix, smp[DRIP0 + i], len[DRIP0 + i], i);
    synth_lap(mix, smp[LAP0], len[LAP0], 0);
    synth_lap(mix, smp[LAP1], len[LAP1], 1);
    synth_tock(mix, smp[TOCK], len[TOCK]);
    len[WARBLER] = synth_warbler(mix, smp[WARBLER], len[WARBLER]) & ~1L;
    len[SPARROW] = synth_sparrow(mix, smp[SPARROW], len[SPARROW]) & ~1L;
    synth_plop(mix, smp[PLOP], len[PLOP]);
    for (i = 0; i < N; i++) {
        snprintf(p, sizeof p, "%s/%s.wav", d, names[i]);
        wav(p, smp[i], len[i]);
    }

    /* half a minute of the pond, with the sound task's timings */
    total = SND_RATE * 30;
    mixl = calloc(total, sizeof(long));
    mixr = calloc(total, sizeof(long));
    srand(7);
    for (t = 1.0; t < 30; t += 2.5 + rnd01() * 4.5) {           /* the spout, left */
        put(t, DRIP0 + rand() % 3, 11 + rand() % 8, 0, rand() % 13 - 6);
        if (rand() % 4 == 0)
            put(t + 0.18 + rnd01() * 0.15, DRIP0 + rand() % 3, 11 + rand() % 8, 0, rand() % 13 - 6);
    }
    for (t = 4.0; t < 30; t += 4 + rnd01() * 7)                  /* laps */
        put(t, LAP0 + rand() % 2, 8 + rand() % 4, rand() & 1, rand() % 21 - 10);
    for (t = 14.0; t < 30; t += 10 + rnd01() * 15) {            /* tinkles */
        int k, n = 2 + rand() % 3, side = rand() & 1;
        double u = t;
        for (k = 0; k < n; k++, u += 0.08 + rnd01() * 0.25)
            put(u, DRIP2, 5 + rand() % 4, side, rand() % 25 - 12);
    }
    put(12.0, SPARROW, 12, 1, 4);
    put(22.0, PLOP, 14, 1, 3);
    put(25.0, TOCK, 34, 0, 0);
    {
        FILE *f;
        unsigned hdr[11] = { 0x46464952, 36 + 2 * total, 0x45564157, 0x20746d66, 16, 0x00020001,
                             SND_RATE, SND_RATE * 2, 0x00080002, 0x61746164, 2 * total };
        long j;
        snprintf(p, sizeof p, "%s/pond-30s.wav", d);
        f = fopen(p, "wb");
        fwrite(hdr, 4, 11, f);
        for (j = 0; j < total; j++) {
            /* Paula adds two channels a side at full scale; this keeps
             * the same proportions */
            long l = mixl[j] / 128, r = mixr[j] / 128;
            if (l > 127) l = 127;
            if (l < -128) l = -128;
            if (r > 127) r = 127;
            if (r < -128) r = -128;
            fputc((unsigned char)(l + 128), f);
            fputc((unsigned char)(r + 128), f);
        }
        fclose(f);
        printf("%s: 30 s of the pond\n", p);
    }
    return 0;
}

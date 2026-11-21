/* Writes the synthesised sounds as WAV files to look at (or listen to). */
#include <stdio.h>
#include <stdlib.h>
#include "../src/synth.h"

void sound_event(int kind, int x) { (void)kind; (void)x; }

static void wavr(const char *path, const BYTE *s, long n, unsigned rate)
{
    FILE *f = fopen(path, "wb");
    unsigned hdr[11] = { 0x46464952, 36 + n, 0x45564157, 0x20746d66, 16, 0x00010001,
                         rate, rate, 0x00080001, 0x61746164, n };
    long i;
    fwrite(hdr, 4, 11, f);
    for (i = 0; i < n; i++)
        fputc((unsigned char)(s[i] + 128), f);
    fclose(f);
    {
        int mx = 0;
        for (i = 0; i < n; i++)
            if (abs(s[i]) > mx) mx = abs(s[i]);
        printf("%s: %ld samples, %.2f s, peak %d\n", path, n, (double)n / rate, mx);
    }
}

#define wav(p, s, n) wavr(p, s, n, SND_RATE)

/* both trickle loops side by side for 30 s, as Paula plays them */
static void stereo(const char *path, const BYTE *l, long nl, const BYTE *r, long nr)
{
    long n = WATER_RATE * 30, i;
    FILE *f = fopen(path, "wb");
    unsigned hdr[11] = { 0x46464952, 36 + 2 * n, 0x45564157, 0x20746d66, 16, 0x00020001,
                         WATER_RATE, WATER_RATE * 2, 0x00080002, 0x61746164, 2 * n };
    fwrite(hdr, 4, 11, f);
    for (i = 0; i < n; i++) {
        fputc((unsigned char)(l[i % nl] / 2 + 128), f);
        fputc((unsigned char)(r[i % nr] / 2 + 128), f);
    }
    fclose(f);
    printf("%s: 30 s stereo\n", path);
}

int main(int argc, char **argv)
{
    long n = SND_RATE * 2, nl = (WATER_RATE * 5) & ~1L, nr = (WATER_RATE * 630 / 100) & ~1L;
    LONG *mix = malloc(nr * sizeof(LONG));
    BYTE *out = malloc(nr), *wl = malloc(nl), *wr = malloc(nr);
    char p[256];
    const char *d = argc > 1 ? argv[1] : ".";
    synth_water(mix, wl, nl, 11);
    synth_water(mix, wr, nr, 29);
    snprintf(p, sizeof p, "%s/water.wav", d); wavr(p, wl, nl, WATER_RATE);
    snprintf(p, sizeof p, "%s/water-stereo.wav", d); stereo(p, wl, nl, wr, nr);
    synth_tock(mix, out, SND_RATE / 2);
    snprintf(p, sizeof p, "%s/tock.wav", d); wav(p, out, SND_RATE / 2);
    snprintf(p, sizeof p, "%s/warbler.wav", d); wav(p, out, synth_warbler(mix, out, n));
    snprintf(p, sizeof p, "%s/sparrow.wav", d); wav(p, out, synth_sparrow(mix, out, n));
    synth_plop(mix, out, SND_RATE / 6);
    snprintf(p, sizeof p, "%s/plop.wav", d); wav(p, out, SND_RATE / 6);
    return 0;
}

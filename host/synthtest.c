/* Writes the synthesised sounds as WAV files to look at (or listen to). */
#include <stdio.h>
#include <stdlib.h>
#include "../src/synth.h"

void sound_event(int kind, int x) { (void)kind; (void)x; }

static void wav(const char *path, const BYTE *s, long n)
{
    FILE *f = fopen(path, "wb");
    unsigned hdr[11] = { 0x46464952, 36 + n, 0x45564157, 0x20746d66, 16, 0x00010001,
                         SND_RATE, SND_RATE, 0x00080001, 0x61746164, n };
    long i;
    fwrite(hdr, 4, 11, f);
    for (i = 0; i < n; i++)
        fputc((unsigned char)(s[i] + 128), f);
    fclose(f);
    {
        int mx = 0;
        for (i = 0; i < n; i++)
            if (abs(s[i]) > mx) mx = abs(s[i]);
        printf("%s: %ld samples, %.2f s, peak %d\n", path, n, (double)n / SND_RATE, mx);
    }
}

int main(int argc, char **argv)
{
    long n = SND_RATE * 2;
    LONG *mix = malloc(n * sizeof(LONG));
    BYTE *out = malloc(n);
    char p[256];
    const char *d = argc > 1 ? argv[1] : ".";
    synth_water(mix, out, SND_RATE * 3 / 2, 1);
    snprintf(p, sizeof p, "%s/water.wav", d); wav(p, out, SND_RATE * 3 / 2);
    synth_tock(mix, out, SND_RATE / 2);
    snprintf(p, sizeof p, "%s/tock.wav", d); wav(p, out, SND_RATE / 2);
    snprintf(p, sizeof p, "%s/warbler.wav", d); wav(p, out, synth_warbler(mix, out, n));
    snprintf(p, sizeof p, "%s/sparrow.wav", d); wav(p, out, synth_sparrow(mix, out, n));
    synth_plop(mix, out, SND_RATE / 6);
    snprintf(p, sizeof p, "%s/plop.wav", d); wav(p, out, SND_RATE / 6);
    return 0;
}

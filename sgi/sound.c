/* The garden's sounds, through IRIX's audio library. The samples are the
 * Amiga's, from src/synth.c, and they happen as src/sound.c has them
 * happen; here they're placed left to right where they come from, and
 * given the pond's air to ring in. There's also rain, crickets at night,
 * and, if it's asked for, a koto. */
#include <stdlib.h>
#include <string.h>
#include <stdio.h>
#include "koi.h"
#include "synth.h"
#include "koigl.h"
#ifdef __sgi
#include <dmedia/audio.h>
#endif

enum { S_DRIP0, S_DRIP1, S_DRIP2, S_LAP0, S_LAP1, S_TOCK, S_WARBLER, S_SPARROW, S_PLOP, S_N };

float snd_rain, snd_night;

static BYTE *smp[S_N];
static LONG slen[S_N];
static int rate = 44100, muted, music;

#define VOICES 14
static struct { const BYTE *s; float at, step, l, r; LONG n; } voice[VOICES];

/* plucked strings: Karplus and Strong's */
#define STRINGS 6
#define STRMAX 1024
static struct { float buf[STRMAX]; int n, at; float l, r, frac; LONG left; } str[STRINGS];

#define ECHO 8192
static float el[ECHO], er[ECHO];
static int ep;

static ULONG rs = 0x51F15EED;
static ULONG chance(void)
{
    rs ^= rs << 13;
    rs ^= rs >> 17;
    rs ^= rs << 5;
    return rs;
}

static int anywhere(void)
{
    return chance() & 1 ? 20 : POND_W - 20;
}

static void play(int x, int s, int vol, int spread)
{
    int i, per = 0;
    float pan = clampf(x / (float)POND_W, 0.05f, 0.95f), v = vol / 64.0f / 128 * 0.9f;
    if (muted || !smp[s])
        return;
    for (i = 0; i < VOICES && voice[i].s; i++)
        ;
    if (i == VOICES)
        return;
    if (spread > 0)
        per = (int)(chance() % (2 * spread + 1)) - spread;
    voice[i].n = slen[s];
    voice[i].at = 0;
    voice[i].step = (float)SND_RATE / rate / (spread < 0 ? 1.2f : 1 + per / 100.0f);
    voice[i].l = v * (1 - pan) * 1.4f;
    voice[i].r = v * pan * 1.4f;
    voice[i].s = smp[s];
}

/* src/sim.c and src/dragon.c say what's happened, and where */
void sound_event(int kind, int x)
{
    if (kind == SND_DRIP)
        play(x, S_DRIP0 + chance() % 3, 11 + (chance() & 7), 6);
    else
        play(x, S_PLOP, kind == SND_GULP ? 24 : 14, kind == SND_GULP ? -1 : 8);
}

void sound_mute(int on)
{
    snd_mute(on);
}

static void pluck(int midi, float vol, float pan)
{
    static int next;
    int i, k = next++ % STRINGS, n;
    float f = 440 * powf(2, (midi - 69) / 12.0f), p = 0;
    float len = rate / f - 0.5f;
    n = (int)len;
    if (n >= STRMAX)
        n = STRMAX - 1;
    str[k].n = n;
    str[k].at = 0;
    str[k].frac = len - n;
    str[k].l = vol * (1 - pan);
    str[k].r = vol * pan;
    str[k].left = rate * 6;
    for (i = 0; i < n; i++) {           /* a hard, bright ivory pick */
        float w = (float)(WORD)chance() / 32768;
        p = p * 0.35f + w * 0.65f;
        str[k].buf[i] = p;
    }
}

void snd_tick(void)
{
    static LONG tock = 50 * 25, warbler = 50 * 60, sparrow = 50 * 25, lap = 50 * 4, tinkle = 50 * 14;
    static LONG rest = 60;
    static int tinkles, tinklex, at = 9, phrase;
    int day = snd_night < 0.5f && snd_rain < 0.5f;
    if (--lap <= 0) {
        lap = 50 * 4 + chance() % (50 * 7);
        play(anywhere(), S_LAP0 + (chance() & 1), 8 + (chance() & 3), 10);
    }
    if (--tinkle <= 0) {
        tinkle = 50 * 10 + chance() % (50 * 15);
        tinkles = 2 + chance() % 3;
        tinklex = anywhere();
    }
    if (tinkles && (chance() & 7) == 0) {
        tinkles--;
        play(tinklex, S_DRIP2, 5 + (chance() & 3), 12);
    }
    if (--tock <= 0) {
        tock = 50 * 45 + chance() % (50 * 50);
        play(anywhere(), S_TOCK, 34, 3);
    }
    if (--warbler <= 0) {
        warbler = 50 * 120 + chance() % (50 * 240);
        if (day)
            play(anywhere(), S_WARBLER, 18 + (chance() & 7), 3);
    }
    if (--sparrow <= 0) {
        sparrow = 50 * 45 + chance() % (50 * 90);
        if (day)
            play(anywhere(), S_SPARROW, 10 + (chance() & 7), 8);
    }
    if (snd_rain > 0.3f && chance() % 14 == 0)
        play(chance() % POND_W, S_DRIP0 + chance() % 3, 3 + (chance() & 3), 20);
    if (music && !muted && --rest <= 0) {
        /* the in scale (D Eb G A Bb), wandering, mostly by step */
        static const signed char in[5] = { 0, 1, 5, 7, 8 };
        int note;
        if (phrase <= 0)
            phrase = 3 + chance() % 5;
        at += (int)(chance() % 5) - 2;
        if (at < 2)
            at = 4;
        if (at > 15)
            at = 12;
        note = 50 + (at / 5) * 12 + in[at % 5];
        pluck(note, 0.22f, 0.35f + (chance() & 63) / 210.0f);
        if (chance() % 5 == 0)
            pluck(note - 12, 0.16f, 0.5f);
        phrase--;
        rest = phrase > 0 ? (chance() % 3 ? 19 : 38) + chance() % 3 : 110 + chance() % 190;
    }
}

/* ------------------------------------------------------------ mixing */

static void mix(short *out, int frames)
{
    static float rl, rr, r2l, r2r, crick, hush;
    int f, i;
    for (f = 0; f < frames; f++) {
        float l = 0, r = 0, dl, dr;
        for (i = 0; i < VOICES; i++)
            if (voice[i].s) {
                int p = (int)voice[i].at;
                float t = voice[i].at - p, s;
                if (p + 1 >= voice[i].n) {
                    voice[i].s = 0;
                    continue;
                }
                s = voice[i].s[p] + (voice[i].s[p + 1] - voice[i].s[p]) * t;
                voice[i].at += voice[i].step;
                l += s * voice[i].l;
                r += s * voice[i].r;
            }
        for (i = 0; i < STRINGS; i++)
            if (str[i].left > 0) {
                int p = str[i].at, q = p + 1 == str[i].n ? 0 : p + 1;
                float s = str[i].buf[p];
                str[i].buf[p] = (s * (0.5f + 0.5f * (1 - str[i].frac)) + str[i].buf[q] * (0.5f - 0.5f * (1 - str[i].frac))) * 0.5f +
                                (s + str[i].buf[q]) * 0.2485f;
                str[i].at = q;
                str[i].left--;
                l += s * str[i].l;
                r += s * str[i].r;
            }
        if (snd_rain > 0.01f) {
            float w = (float)(WORD)chance() / 32768, v = (float)(WORD)chance() / 32768;
            rl += (w - rl) * 0.32f;
            rr += (v - rr) * 0.32f;
            r2l += (rl - r2l) * 0.05f;
            r2r += (rr - r2r) * 0.05f;
            l += (rl - r2l * 0.7f) * 0.11f * snd_rain;
            r += (rr - r2r * 0.7f) * 0.11f * snd_rain;
        }
        if (snd_night > 0.01f && snd_rain < 0.9f) {
            /* bell crickets: riiin, riiin, one either side */
            static ULONG pa, pb;
            float t = crick, a, b;
            crick += 1.0f / rate;
            if (crick > 1000)
                crick = 0;
            a = t * 0.55f;
            a -= floorf(a);
            b = t * 0.47f + 0.4f;
            b -= floorf(b);
            a = a < 0.62f ? sinf(a / 0.62f * PI) * (0.6f + 0.4f * sinf(t * 2 * PI * 27)) : 0;
            b = b < 0.60f ? sinf(b / 0.60f * PI) * (0.6f + 0.4f * sinf(t * 2 * PI * 30)) : 0;
            pa += (ULONG)(4150.0f / rate * 4294967296.0f);
            pb += (ULONG)(4420.0f / rate * 4294967296.0f);
            a *= SIN((UWORD)(pa >> 16)) * (1 / 16384.0f);
            b *= SIN((UWORD)(pb >> 16)) * (1 / 16384.0f);
            t = 0.011f * snd_night * (1 - snd_rain);
            l += (a * 0.8f + b * 0.25f) * t;
            r += (b * 0.8f + a * 0.25f) * t;
        }
        /* a little air: two echoes, each to the other side */
        dl = el[(ep - rate / 11) & (ECHO - 1)];
        dr = er[(ep - rate / 13) & (ECHO - 1)];
        el[ep] = (l + dr * 0.42f) * 0.6f + el[(ep - 1) & (ECHO - 1)] * 0.4f;
        er[ep] = (r + dl * 0.42f) * 0.6f + er[(ep - 1) & (ECHO - 1)] * 0.4f;
        ep = (ep + 1) & (ECHO - 1);
        hush += ((muted ? 0 : 1) - hush) * 0.0005f;
        l = (l + dl * 0.30f) * hush * 30000;
        r = (r + dr * 0.30f) * hush * 30000;
        out[f * 2] = (short)(l > 32000 ? 32000 : l < -32000 ? -32000 : l);
        out[f * 2 + 1] = (short)(r > 32000 ? 32000 : r < -32000 ? -32000 : r);
    }
}

static void make_samples(void)
{
    static const LONG ms[S_N] = { 90, 110, 110, 650, 800, 500, 1600, 500, 170 };
    LONG *m = (LONG *)malloc((SND_RATE * 2) * sizeof(LONG));
    int i;
    for (i = 0; i < S_N; i++) {
        slen[i] = SND_RATE * ms[i] / 1000;
        smp[i] = (BYTE *)calloc(slen[i] + 2, 1);
    }
    for (i = 0; i < 3; i++)
        synth_drip(m, smp[S_DRIP0 + i], slen[S_DRIP0 + i], i);
    synth_lap(m, smp[S_LAP0], slen[S_LAP0], 0);
    synth_lap(m, smp[S_LAP1], slen[S_LAP1], 1);
    synth_tock(m, smp[S_TOCK], slen[S_TOCK]);
    slen[S_WARBLER] = synth_warbler(m, smp[S_WARBLER], slen[S_WARBLER]);
    slen[S_SPARROW] = synth_sparrow(m, smp[S_SPARROW], slen[S_SPARROW]);
    synth_plop(m, smp[S_PLOP], slen[S_PLOP]);
    free(m);
}

/* to listen to without a speaker: 16-bit stereo, into a file */
void snd_record(const char *path, int secs)
{
    static short buf[4096 * 2];
    FILE *f = fopen(path, "wb");
    int i;
    if (!f)
        return;
    for (i = 0; i < secs * 50; i++) {
        sim_step();
        snd_tick();
        mix(buf, rate / 50);
        fwrite(buf, 4, rate / 50, f);
    }
    fclose(f);
}

#ifdef __sgi
static ALport port;
#define QUEUE 11025                     /* a quarter of a second: no thread feeds it */

void snd_init(void)
{
    ALconfig c;
    ALpv pv;
    make_samples();
    pv.param = AL_RATE;
    if (alGetParams(AL_DEFAULT_OUTPUT, &pv, 1) >= 0 && pv.sizeOut >= 0)
        rate = (int)alFixedToDouble(pv.value.ll);
    if (rate < 8000 || rate > 96000)
        rate = 44100;
    if (!(c = alNewConfig()))
        return;
    alSetSampFmt(c, AL_SAMPFMT_TWOSCOMP);
    alSetWidth(c, AL_SAMPLE_16);
    alSetChannels(c, AL_STEREO);
    alSetQueueSize(c, QUEUE);
    port = alOpenPort("Koi Pond", "w", c);
    alFreeConfig(c);
    if (!port)
        fprintf(stderr, "koipond: no sound\n");
}

void snd_pump(void)
{
    static short buf[2048 * 2];
    int room;
    if (!port)
        return;
    while ((room = alGetFillable(port)) > 0) {
        if (room > 2048)
            room = 2048;
        mix(buf, room);
        alWriteFrames(port, buf, room);
    }
}

void snd_close(void)
{
    if (port)
        alClosePort(port);
    port = 0;
}
#else
void snd_init(void)
{
    make_samples();
}

void snd_pump(void)
{
    if (0)
        mix(0, 0);
}

void snd_close(void)
{
}
#endif

void snd_mute(int on)
{
    muted = on;
}

void snd_music(int on)
{
    music = on;
}

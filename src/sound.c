/* koi.sound: Paula's four channels through audio.device, two a side
 * (0 and 3 left, 1 and 2 right). A small still pond is mostly quiet:
 * the sounds come now and then, placed where they happen. Drops fall from
 * the bamboo spout (the simulation sends them with the spout's ripples),
 * little waves lap the stones, a few drips tinkle, koi plop at the
 * surface; beyond the frame, a shishi-odoshi knocks, a bush warbler sings
 * and sparrows chirp. Every sound plays at a slightly different pitch. */
#include <string.h>
#include <exec/exec.h>
#include <devices/audio.h>
#include <dos/dos.h>
#include <graphics/gfxbase.h>
#include <proto/exec.h>
#include <proto/graphics.h>
#include <clib/alib_protos.h>
#include "koi.h"
#include "synth.h"
#ifdef KOI_ECS
#include "ecs/compat13.h"
#endif

enum {
    S_DRIP0, S_DRIP1, S_DRIP2, S_LAP0, S_LAP1, S_TOCK, S_WARBLER, S_SPARROW, S_PLOP, S_N
};

static BYTE *smp[S_N];
static LONG slen[S_N];

#define EVQ 8
static volatile UBYTE evHead, evTail;
static volatile UBYTE evKind[EVQ];
static volatile WORD evX[EVQ];

void sound_event(int kind, int x)
{
    UBYTE next = (evHead + 1) % EVQ;
    if (next == evTail)
        return;
    evKind[evHead] = kind;
    evX[evHead] = x;
    evHead = next;
}

static volatile BOOL muted;

void sound_mute(int on)
{
    muted = on;
}

static ULONG rs = 0x51F15EED;

static ULONG srand32(void)
{
    rs ^= rs << 13;
    rs ^= rs >> 17;
    rs ^= rs << 5;
    return rs;
}

#ifdef KOI_ECS
/* made on the build machine (host/mkecsdata.c), loaded into chip RAM */
extern const LONG snd_len[S_N], snd_off[S_N];
extern BYTE snd_data[];

static BOOL make_samples(void)
{
    int i;
    if (!(TypeOfMem(snd_data) & MEMF_CHIP))
        return FALSE;
    for (i = 0; i < S_N; i++) {
        smp[i] = snd_data + snd_off[i];
        slen[i] = snd_len[i];
    }
    return TRUE;
}

static void free_samples(void)
{
}
#else
static BOOL make_samples(void)
{
    static const LONG ms[S_N] = { 90, 110, 110, 650, 800, 500, 1600, 500, 170 };
    LONG most = SND_RATE * 1600 / 1000, i;
    LONG *mix = (LONG *)AllocVec(most * sizeof(LONG), MEMF_ANY);
    BOOL ok = mix != NULL;
    for (i = 0; ok && i < S_N; i++) {
        slen[i] = (SND_RATE * ms[i] / 1000) & ~1L;
        smp[i] = (BYTE *)AllocVec(slen[i], MEMF_CHIP | MEMF_CLEAR);
        if (!smp[i])
            ok = FALSE;
    }
    if (ok) {
        for (i = 0; i < 3; i++)
            synth_drip(mix, smp[S_DRIP0 + i], slen[S_DRIP0 + i], (int)i);
        synth_lap(mix, smp[S_LAP0], slen[S_LAP0], 0);
        synth_lap(mix, smp[S_LAP1], slen[S_LAP1], 1);
        synth_tock(mix, smp[S_TOCK], slen[S_TOCK]);
        slen[S_WARBLER] = synth_warbler(mix, smp[S_WARBLER], slen[S_WARBLER]) & ~1L;
        slen[S_SPARROW] = synth_sparrow(mix, smp[S_SPARROW], slen[S_SPARROW]) & ~1L;
        synth_plop(mix, smp[S_PLOP], slen[S_PLOP]);
    }
    if (mix)
        FreeVec(mix);
    return ok;
}

static void free_samples(void)
{
    int i;
    for (i = 0; i < S_N; i++)
        if (smp[i]) {
            FreeVec(smp[i]);
            smp[i] = NULL;
        }
}
#endif

static struct IOAudio *io[4];
static BOOL busy[4];
static UWORD period;

static BOOL idle(int ch)
{
    if (busy[ch] && CheckIO((struct IORequest *)io[ch])) {
        WaitIO((struct IORequest *)io[ch]);
        busy[ch] = FALSE;
    }
    return !busy[ch];
}

/* play on a free channel on the side of x (pixels), with the pitch nudged
 * by up to 'spread' percent either way; dropped if both are busy */
static void play(int x, int s, int vol, int spread)
{
    static const UBYTE left[2] = { 3, 0 }, right[2] = { 2, 1 };
    const UBYTE *pair = x < POND_W / 2 ? left : right;
    struct IOAudio *a;
    int ch = idle(pair[0]) ? pair[0] : idle(pair[1]) ? pair[1] : -1;
    LONG per = period;
    if (ch < 0)
        return;
    if (spread > 0)
        per += per * ((LONG)(srand32() % (2 * spread + 1)) - spread) / 100;
    else if (spread < 0)
        per -= per * spread / 5;        /* a gulp: lower, deeper */
    a = io[ch];
    a->ioa_Request.io_Command = CMD_WRITE;
    a->ioa_Request.io_Flags = ADIOF_PERVOL;
    a->ioa_Data = (UBYTE *)smp[s];
    a->ioa_Length = slen[s];
    a->ioa_Period = (UWORD)per;
    a->ioa_Volume = vol;
    a->ioa_Cycles = 1;
    BeginIO((struct IORequest *)a);
    busy[ch] = TRUE;
}

static int anywhere(void)
{
    return srand32() & 1 ? 0 : POND_W;
}

void sound_task(void)
{
    static UBYTE all[] = { 15 };
    struct MsgPort *port = NULL;
    struct IOAudio *alloc = NULL;
    BOOL open = FALSE;
    LONG tock = 50 * 25, warbler = 50 * 60, sparrow = 50 * 25, lap = 50 * 4, tinkle = 50 * 14;
    int ch, tinkles = 0, tinkleX = 0;

    /* synthesise sharing time with the painter (it never idles on a slow
     * machine, so anything lower would starve), then play above it */
    SetTaskPri(FindTask(NULL), -1);
    if (!make_samples())
        goto out;
    SetTaskPri(FindTask(NULL), 3);
    period = (GfxBase->DisplayFlags & PAL) ? 3546895 / SND_RATE : 3579545 / SND_RATE;

    port = CreateMsgPort();
    alloc = port ? (struct IOAudio *)CreateIORequest(port, sizeof(struct IOAudio)) : NULL;
    if (!alloc)
        goto out;
    alloc->ioa_Request.io_Message.mn_Node.ln_Pri = 0;
    alloc->ioa_Request.io_Command = ADCMD_ALLOCATE;
    alloc->ioa_Request.io_Flags = ADIOF_NOWAIT;
    alloc->ioa_Data = all;
    alloc->ioa_Length = sizeof all;
    if (OpenDevice((STRPTR)AUDIONAME, 0, (struct IORequest *)alloc, 0))
        goto out;
    open = TRUE;
    for (ch = 0; ch < 4; ch++) {
        io[ch] = (struct IOAudio *)CreateIORequest(port, sizeof(struct IOAudio));
        if (!io[ch])
            goto out;
        io[ch]->ioa_Request.io_Device = alloc->ioa_Request.io_Device;
        io[ch]->ioa_Request.io_Unit = (struct Unit *)(1UL << ch);
        io[ch]->ioa_AllocKey = alloc->ioa_AllocKey;
    }

    while (!(SetSignal(0, 0) & SIGBREAKF_CTRL_C)) {
        WaitTOF();
        if (muted) {
            /* cut anything playing; forget what happens meanwhile */
            for (ch = 0; ch < 4; ch++)
                if (busy[ch]) {
                    AbortIO((struct IORequest *)io[ch]);
                    WaitIO((struct IORequest *)io[ch]);
                    busy[ch] = FALSE;
                }
            evTail = evHead;
            continue;
        }
        while (evTail != evHead) {
            int kind = evKind[evTail], x = evX[evTail];
            evTail = (evTail + 1) % EVQ;
            if (kind == SND_DRIP)
                play(x, S_DRIP0 + srand32() % 3, 11 + (srand32() & 7), 6);
            else
                play(x, S_PLOP, kind == SND_GULP ? 24 : 14, kind == SND_GULP ? -1 : 8);
        }
        if (--lap <= 0) {
            lap = 50 * 4 + srand32() % (50 * 7);
            play(anywhere(), S_LAP0 + (srand32() & 1), 8 + (srand32() & 3), 10);
        }
        /* a few tiny drips in quick succession, as from a wet leaf */
        if (--tinkle <= 0) {
            tinkle = 50 * 10 + srand32() % (50 * 15);
            tinkles = 2 + srand32() % 3;
            tinkleX = anywhere();
        }
        if (tinkles && (srand32() & 7) == 0) {
            tinkles--;
            play(tinkleX, S_DRIP2, 5 + (srand32() & 3), 12);
        }
        if (--tock <= 0) {
            tock = 50 * 45 + srand32() % (50 * 50);
            play(anywhere(), S_TOCK, 34, 3);
        }
        /* the birds now and then, not so often that they grow tiresome */
        if (--warbler <= 0) {
            warbler = 50 * 120 + srand32() % (50 * 240);
            play(anywhere(), S_WARBLER, 18 + (srand32() & 7), 3);
        }
        if (--sparrow <= 0) {
            sparrow = 50 * 45 + srand32() % (50 * 90);
            play(anywhere(), S_SPARROW, 10 + (srand32() & 7), 8);
        }
    }

out:
    for (ch = 0; ch < 4; ch++) {
        if (io[ch]) {
            if (busy[ch]) {
                AbortIO((struct IORequest *)io[ch]);
                WaitIO((struct IORequest *)io[ch]);
            }
            DeleteIORequest((struct IORequest *)io[ch]);
            io[ch] = NULL;
        }
    }
    if (open)
        CloseDevice((struct IORequest *)alloc);
    if (alloc)
        DeleteIORequest((struct IORequest *)alloc);
    if (port)
        DeleteMsgPort(port);
    free_samples();
}

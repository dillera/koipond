/* koi.sound: Paula's four channels through audio.device. The trickle
 * from the bamboo spout loops forever on channels 0 (left) and 1 (right),
 * each its own recording, so the stereo field breathes. Channels 2 (right)
 * and 3 (left) take the occasional sounds: the shishi-odoshi's knock
 * somewhere beyond the frame, a bush warbler, sparrows, and plops from
 * the pond itself, placed by where they happen. */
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

extern volatile BOOL fadeOut;           /* main.c: leaving */

enum { S_WATER_L, S_WATER_R, S_TOCK, S_WARBLER, S_SPARROW, S_PLOP, S_N };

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

static ULONG rs = 0x51F15EED;

static ULONG srand32(void)
{
    rs ^= rs << 13;
    rs ^= rs >> 17;
    rs ^= rs << 5;
    return rs;
}

static BOOL make_samples(void)
{
    /* the two trickle loops differ in length, so their repeats never line up */
    static const LONG secs100[S_N] = { 500, 630, 50, 160, 50, 17 };
    LONG most = WATER_RATE * 630 / 100, i;
    LONG *mix = (LONG *)AllocVec(most * sizeof(LONG), MEMF_ANY);
    BOOL ok = mix != NULL;
    for (i = 0; ok && i < S_N; i++) {
        slen[i] = ((i <= S_WATER_R ? WATER_RATE : SND_RATE) * secs100[i] / 100) & ~1L;
        smp[i] = (BYTE *)AllocVec(slen[i], MEMF_CHIP | MEMF_CLEAR);
        if (!smp[i])
            ok = FALSE;
    }
    if (ok) {
        synth_water(mix, smp[S_WATER_L], slen[S_WATER_L], 11);
        synth_water(mix, smp[S_WATER_R], slen[S_WATER_R], 29);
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

static struct IOAudio *io[4], *pervol[2];
static BOOL busy[4];
static UWORD period, wperiod;

/* the trickle's level, nudged while it plays */
static void water_volume(int ch, int vol)
{
    pervol[ch]->ioa_Request.io_Command = ADCMD_PERVOL;
    pervol[ch]->ioa_Request.io_Flags = 0;
    pervol[ch]->ioa_Period = wperiod;
    pervol[ch]->ioa_Volume = vol;
    DoIO((struct IORequest *)pervol[ch]);
}

static void play(int ch, int s, int vol, UWORD per, UWORD cycles)
{
    struct IOAudio *a = io[ch];
    if (busy[ch])
        return;
    a->ioa_Request.io_Command = CMD_WRITE;
    a->ioa_Request.io_Flags = ADIOF_PERVOL;
    a->ioa_Data = (UBYTE *)smp[s];
    a->ioa_Length = slen[s];
    a->ioa_Period = per;
    a->ioa_Volume = vol;
    a->ioa_Cycles = cycles;
    BeginIO((struct IORequest *)a);
    busy[ch] = TRUE;
}

/* the left (3) or right (2) one-shot channel, if it's free */
static int side(int x)
{
    int ch = x < POND_W / 2 ? 3 : 2;
    if (busy[ch] && CheckIO((struct IORequest *)io[ch])) {
        WaitIO((struct IORequest *)io[ch]);
        busy[ch] = FALSE;
    }
    return busy[ch] ? -1 : ch;
}

void sound_task(void)
{
    static UBYTE all[] = { 15 };
    struct MsgPort *port = NULL;
    struct IOAudio *alloc = NULL;
    BOOL open = FALSE;
    LONG tock = 50 * 20, warbler = 50 * 9, sparrow = 50 * 4;
    ULONG frame = 0;
    int ch, wvol[2] = { 0, 0 }, wgoal[2] = { 8, 8 };

    /* synthesise sharing time with the painter (it never idles on a slow
     * machine, so anything lower would starve), then play above it */
    SetTaskPri(FindTask(NULL), -1);
    if (!make_samples())
        goto out;
    SetTaskPri(FindTask(NULL), 3);
    period = (GfxBase->DisplayFlags & PAL) ? 3546895 / SND_RATE : 3579545 / SND_RATE;
    wperiod = (GfxBase->DisplayFlags & PAL) ? 3546895 / WATER_RATE : 3579545 / WATER_RATE;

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
    for (ch = 0; ch < 6; ch++) {
        struct IOAudio *a = (struct IOAudio *)CreateIORequest(port, sizeof(struct IOAudio));
        if (!a)
            goto out;
        a->ioa_Request.io_Device = alloc->ioa_Request.io_Device;
        a->ioa_Request.io_Unit = (struct Unit *)(1UL << (ch & 3));
        a->ioa_AllocKey = alloc->ioa_AllocKey;
        if (ch < 4)
            io[ch] = a;
        else
            pervol[ch - 4] = a;
    }

    /* the trickle starts silent and comes up with the picture, then each
     * side wanders a little in level, as running water does */
    play(0, S_WATER_L, 0, wperiod, 0);
    play(1, S_WATER_R, 0, wperiod, 0);

    while (!(SetSignal(0, 0) & SIGBREAKF_CTRL_C)) {
        WaitTOF();
        frame++;
        for (ch = 0; ch < 2; ch++) {
            int want = fadeOut ? 0 : frame < 300 ? wgoal[ch] * (int)frame / 300 : wgoal[ch];
            if (!fadeOut && frame >= 300 && (srand32() & 255) == 0)
                wgoal[ch] = 6 + (srand32() % 5);
            if (want != wvol[ch] && (fadeOut || (frame & 15) == ch * 8 || frame < 300)) {
                wvol[ch] += want > wvol[ch] ? 1 : -1;
                water_volume(ch, wvol[ch]);
            }
        }
        while (evTail != evHead) {
            int kind = evKind[evTail], x = evX[evTail];
            evTail = (evTail + 1) % EVQ;
            if ((ch = side(x)) >= 0)
                play(ch, S_PLOP, kind == SND_GULP ? 30 : 18,
                     kind == SND_GULP ? period + 70 : period - 20 + (srand32() & 31), 1);
        }
        if (--tock <= 0) {
            tock = 50 * (45 + (srand32() % 50));
            if ((ch = side(srand32() & 1 ? 0 : POND_W)) >= 0)
                play(ch, S_TOCK, 40, period, 1);
        }
        if (--warbler <= 0) {
            warbler = 50 * (25 + (srand32() % 50));
            if ((ch = side(srand32() & 1 ? 0 : POND_W)) >= 0)
                play(ch, S_WARBLER, 20 + (srand32() & 7), period - 8 + (srand32() & 15), 1);
        }
        if (--sparrow <= 0) {
            sparrow = 50 * (8 + (srand32() % 20));
            if ((ch = side(srand32() & 1 ? 0 : POND_W)) >= 0)
                play(ch, S_SPARROW, 12 + (srand32() & 7), period - 10 + (srand32() & 31),
                     1 + (srand32() & 1));
        }
    }

out:
    for (ch = 0; ch < 2; ch++)
        if (pervol[ch]) {
            DeleteIORequest((struct IORequest *)pervol[ch]);
            pervol[ch] = NULL;
        }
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

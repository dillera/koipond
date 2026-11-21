/* Sample synthesis (synth.c) and the sound task's events (sound.c). */
#ifndef SYNTH_H
#define SYNTH_H

#include <exec/types.h>

#define SND_RATE 16574          /* Paula period 214 on PAL */

void synth_drip(LONG *mix, BYTE *out, LONG n, int variant);
void synth_lap(LONG *mix, BYTE *out, LONG n, int variant);
void synth_tock(LONG *mix, BYTE *out, LONG n);
LONG synth_warbler(LONG *mix, BYTE *out, LONG n);
LONG synth_sparrow(LONG *mix, BYTE *out, LONG n);
void synth_plop(LONG *mix, BYTE *out, LONG n);

enum SoundEvent { SND_PLOP, SND_GULP, SND_DRIP };
void sound_event(int kind, int x);      /* any task; dropped if busy */
void sound_mute(int on);                /* silence, or not */

#endif

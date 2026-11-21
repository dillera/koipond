/* Sample synthesis (synth.c) and the sound task's events (sound.c). */
#ifndef SYNTH_H
#define SYNTH_H

#include <exec/types.h>

#define SND_RATE 16574          /* Paula period 214 on PAL */
#define WATER_RATE 11025        /* the trickle: warmer, and longer loops */

void synth_water(LONG *mix, BYTE *out, LONG n, ULONG seed);
void synth_tock(LONG *mix, BYTE *out, LONG n);
LONG synth_warbler(LONG *mix, BYTE *out, LONG n);
LONG synth_sparrow(LONG *mix, BYTE *out, LONG n);
void synth_plop(LONG *mix, BYTE *out, LONG n);

enum SoundEvent { SND_PLOP, SND_GULP };
void sound_event(int kind, int x);      /* any task; dropped if busy */

#endif

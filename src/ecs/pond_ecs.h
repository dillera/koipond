/* The ECS garden (support/mkpond_ecs.py): sliced Extra Half-Brite. Entries
 * 1-14 are reloaded by the copper every ECS_SLICE rows; the rest are fixed. */
#ifndef POND_ECS_H
#define POND_ECS_H

#include "../pond.h"

#define ECS_SLICE  8
#define ECS_SLICES (POND_H / ECS_SLICE)
#define ECS_FREE   14
#define ECS_DEPTH  6
#define ECS_BPR    (POND_W / 8)
#define ECS_PLANE  (ECS_BPR * POND_H)

/* fixed entries */
enum {
    C_GLINT0 = 15, C_GLINT1 = 16, C_CREAM = 17, C_SUMI = 18, C_PLATINUM = 19,
    C_GOLD = 20, C_DARKRED = 21, C_RED = 22, C_ORANGE = 23, C_YELLOW = 24,
    C_FIN = 25, C_BRONZE = 26, C_ASAGI = 27, C_RIPPLE = 28, C_CAUSTIC = 29
};
#define C_HALF 32               /* + this: the half-brite of an entry */

extern const UWORD ecs_palette[32];
extern const UWORD ecs_slices[ECS_SLICES][ECS_FREE];
extern const UBYTE ecs_bg_data[ECS_DEPTH * ECS_PLANE];
extern const UBYTE ecs_above_data[ECS_PLANE];
extern UBYTE *ecs_bg, *ecs_above;       /* chip copies, for the blitter */
extern const UWORD ecs_caustic[2];
extern const UWORD ecs_glint;

#endif

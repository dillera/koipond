/* OCS/ECS drawing: CPU-filled masks, blitter compositing (draw_ecs.c). */
#ifndef DRAW_ECS_H
#define DRAW_ECS_H

#include "../koi.h"

typedef struct { WORD x0, y0, x1, y1; } Box;   /* pixels; empty if x1 <= x0 */

#define MAX_PATCH 8
#define PATCH_PTS 8
typedef struct {
    UBYTE colour;
    WORD s[PATCH_PTS], t[PATCH_PTS];            /* body space */
} Patch;
typedef struct {
    UBYTE base, fin, npatch;
    Patch patch[MAX_PATCH];
} KoiLook;

enum { F_OR, F_NOTABOVE, F_CLIP };

extern UBYTE *ecs_scratch[2];

void fill_poly(UBYTE *plane, const Pt *v, int n, int dx, int dy, int mode, int stipple,
               const UBYTE *clip, Box *box);
void blit_colour(UBYTE *const *dst, const UBYTE *mask, const Box *b, int colour, int p0, int p1);
void blit_clear(UBYTE *plane, const Box *b);
void blit_fill(UBYTE *plane, const Box *b);
void blit_restore(UBYTE *const *dst, const Box *b);
void plot_ecs(UBYTE *const *dst, int x, int y, int colour, int masked);

void ecs_looks(ULONG seed);
void ecs_shadow(UBYTE *const *dst, const KoiPose *p, Box *dirty);
void ecs_koi(UBYTE *const *dst, const KoiPose *p, Box *dirty);
void ecs_ripple(UBYTE *const *dst, const Ripple *r, Box *dirty);
void ecs_floater(UBYTE *const *dst, const Floater *f, Box *dirty);
void ecs_dragon_shadow(UBYTE *const *dst, const Dragonfly *d, Box *dirty);

#endif

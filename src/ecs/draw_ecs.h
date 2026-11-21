/* OCS/ECS drawing: CPU-filled masks, blitter compositing (draw_ecs.c). */
#ifndef DRAW_ECS_H
#define DRAW_ECS_H

#include "../koi.h"

typedef struct { WORD x0, y0, x1, y1; } Box;   /* pixels; empty if x1 <= x0 */

#define MAX_PATCH 8
#define PATCH_PTS 6
typedef struct {
    UBYTE colour;
    UBYTE join;                                 /* filled along with the one before */
    UBYTE npts;                                 /* corners: fewer for a small spot */
    WORD s[PATCH_PTS], t[PATCH_PTS];            /* body station, across */
} Patch;
typedef struct {
    UBYTE base, fin, npatch;
    Patch patch[MAX_PATCH];
} KoiLook;

extern UBYTE *ecs_scratch[2];

/* PROF: where the drawing's time goes, in PAL lines (main_ecs.c's clock) */
enum { D_EDGES, D_FILL, D_BLIT, D_DRAIN, D_N };
extern ULONG dtime[D_N];
extern BOOL dprof;
ULONG lines_now(void);

void poly_edges(UBYTE *plane, const Pt *v, int n, Box *box);
void poly_fill(UBYTE *plane, const Box *b);
void poly_stipple(UBYTE *plane, const Box *b);
void blit_colour(UBYTE *const *dst, const UBYTE *mask, const Box *b, int colour, int p0, int p1);
void blit_clear(UBYTE *plane, const Box *b);
void blit_shadow(UBYTE *plane, const UBYTE *mask, const Box *b, int sx, int sy, Box *out);
void blit_erode(UBYTE *inner, const UBYTE *mask, const Box *b, int d);
void blit_andnot(UBYTE *keep, const UBYTE *mask, const Box *b);
void blit_and(UBYTE *keep, const UBYTE *mask, const Box *b);
void blit_fill(UBYTE *plane, const Box *b);
void blit_restore(UBYTE *const *dst, const Box *b);
void plot_ecs(UBYTE *const *dst, int x, int y, int colour, int masked);

void ecs_looks(ULONG seed);
void ecs_koi(UBYTE *const *dst, const KoiPose *p, Box *dirty);
void ecs_ripple(UBYTE *const *dst, const Ripple *r, Box *dirty);
void ecs_floater(UBYTE *const *dst, const Floater *f, Box *dirty);
void ecs_dragon_shadow(UBYTE *const *dst, const Dragonfly *d, Box *dirty);

#endif

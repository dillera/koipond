/* Chunky-buffer drawing: affine-textured triangles and a few shapes. */
#ifndef RASTER_H
#define RASTER_H

#include "koi.h"

typedef struct {
    WORD x, y;          /* 1/16 px */
    LONG u, v;          /* 1/256 texel */
} Vtx;

enum {
    M_TEX,              /* out = lut[tex]          (koi body) */
    M_TEXKEY,           /* out = tex, unless 0     (leaves) */
    M_LUTTEX,           /* out = luts[tex][under]  (fins, soft shadows) */
    M_LUT,              /* out = lut[under]        (shadows) */
    M_LUTKEY,           /* out = lut[under] where tex != 0 */
    M_SOLID
};

typedef struct {
    UBYTE mode, masked, colour, texul;
    const UBYTE *tex;
    const UBYTE *lut;
    const UBYTE *const *luts;
} Shader;

extern UBYTE *r_frame;
extern const UBYTE *r_above;
extern UBYTE *r_dirty;          /* TILES_X x TILES_Y: set where anything is drawn */

void raster_init(void);
void tri(const Vtx *a, const Vtx *b, const Vtx *c, const Shader *sh);
void poly_lut(const Pt *v, int n, int dx, int dy, const UBYTE *lut, int masked);
void line_lut(Pt a, Pt b, const UBYTE *lut, int masked);
void poly_tex(const Vtx *v, int n, const Shader *sh);
void ring(int cx, int cy, int r, const UBYTE *lut);
void plot(int x, int y, UBYTE c, int masked);

#endif

/* The garden's shape: the pond's outline, the lie of the land, and where
 * things stand. Shared by the pond itself and mkgarden, which paints it.
 *
 * World units are the Amiga's pixels: x east (0..320), z south (0..256,
 * the Amiga's y), y up, with the water at 0. */
#ifndef SHAPE_H
#define SHAPE_H

#define PI 3.14159265f

#define WX0 (-100.0f)           /* the ground's square */
#define WZ0 (-80.0f)
#define WSIZE 520.0f
#define POND_DEEP 46.0f         /* how deep the middle is */

/* toward the sun (upper left on the Amiga), unit */
#define SUN_X (-0.451f)
#define SUN_Y (0.702f)
#define SUN_Z (-0.551f)

typedef struct { float x, z, r; } Spot;
extern const Spot rocks[], pads[], bushes[], irises[], stones[];
extern const int nrocks, npads, nbushes, nirises, nstones;
#define LANTERN_X 206.0f
#define LANTERN_Z 12.0f
#define MAPLE_X 336.0f
#define MAPLE_Z (-12.0f)
#define PINE_X (-38.0f)
#define PINE_Z (4.0f)
#define WALL_N (-66.0f)         /* the garden wall: north, west, east */
#define WALL_W (-88.0f)
#define WALL_E 408.0f
#define WALL_H 30.0f

#define PLANKS 4

float noise2d(int seed, float x, float y);              /* 0..1 */
float fbm2d(int seed, float x, float y, int octaves);   /* 0..1 */
float pond_sdf(float x, float z);       /* px to the bank, + in water */
float pond_depth01(float x, float z);   /* 0 bank .. 1 deep */
float gravel_sdf(float x, float z);     /* the dry garden, + inside */
float terrain_y(float x, float z);
void bridge_plank(int i, float *x0, float *z0, float *x1, float *z1);

float frnd(void);                       /* 0..1, its own sequence */
unsigned frnd_seed(unsigned s);        /* returns the old state, to put back */

static inline float clampf(float v, float a, float b) { return v < a ? a : v > b ? b : v; }
static inline float lerpf(float a, float b, float t) { return a + (b - a) * t; }
static inline float smoothf(float t) { t = clampf(t, 0, 1); return t * t * (3 - 2 * t); }

#endif

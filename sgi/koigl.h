/* Koi Pond for SGI: what the pieces share. */
#ifndef KOIGL_H
#define KOIGL_H

#include <math.h>
#include <GL/gl.h>
#include "shape.h"

#define TICK 0.02f              /* the simulation's step: 50 a second */

/* ------------------------------------------------------ life.c, flies.c
 * src/sim.c and src/dragon.c, as they are on the Amiga, seen as floats */

#define JOINTS 12
#define KOIS 9

typedef struct {
    float x[JOINTS], y[JOINTS], z[JOINTS];      /* spine, head first */
    float w[JOINTS];                            /* half widths */
    float heading;                              /* radians */
    float phase, finphase;                      /* radians */
    float amp, len, speed, turn, effort, depth; /* px; px a tick; rad a tick; 0..1; 0..1 */
    int id, variety;
} Koi3;

enum { LEAF, PETAL, PELLET };
typedef struct { float x, y, z, ang; int kind, tex, fade; } Float3;
typedef struct { float x, y, z, heading; int perched, darting; } Fly3;

void life_init(unsigned seed, int koi);
void life_tick(void);
int life_koi(int i, float a, Koi3 *k);          /* 0 if it's away */
int life_pigment(int koi, int u, int v);        /* 64 x 16, enum Pigment */
const unsigned char *life_fins(int koi);
int life_floats(Float3 *f, int max);
void life_feed(float x, float z);
void life_want(int koi);
int life_drip(void);
int flies_get(int i, float a, Fly3 *f);
void flies_tick(void);
void flies_want(int n);
#define FLIES 4
#define FLOATS 28

/* ------------------------------------------------------------ water.c */
void water_init(void);
void water_tick(float rain);
void water_poke(float x, float z, float radius, float amount);
float water_y(float x, float z);
void water_slope(float x, float z, float *sx, float *sz);
float floor_y(float x, float z);               /* as drawn */
void floor_draw(void);                          /* pond floor, refracted */
void floor_caustics(float strength);
void land_draw(void);
void water_draw(void);                          /* from above */
void water_below(void);                         /* from under it */

/* ------------------------------------------------------------ koi3d.c */
void koi_init(void);
void koi_pose(float a);                         /* build every koi's mesh */
void koi_shadows(void);
void koi_draw(float caustics);
int koi_count(void);
const Koi3 *koi_get(int i);

/* ------------------------------------------------------------ garden.c */
void garden_init(void);
void garden_draw(int mirrored);
void pads_draw(void);
void weeds_draw(void);

/* ------------------------------------------------------------ sky.c
 * The light: day, dusk, night, and rain over any of them */
enum { DAY, DUSK, NIGHT, TIMES };
typedef struct {
    float sun[3], amb[3];               /* on things */
    float ground[3];                    /* on the painted ground */
    float zenith[3], horizon[3];        /* sky */
    float cloud[4];
    float under[3];                     /* looking into the water */
    float caustic, glint, stars, moon, sunny, glow;
} Mood;
extern Mood mood;
extern float rain;                      /* 0..1 */
void sky_init(void);
void sky_set(int time, int rainy, int at_once);
int sky_time(void);
void sky_tick(float dt);
void sky_draw(void);

/* ------------------------------------------------------------ fx.c */
void fx_init(void);
void fx_tick(void);
void fx_floats(float a);                /* leaves, petals, food */
void fx_flies(float a);
void fx_night(int mirrored);            /* paper lanterns, fireflies, glows */
void fx_glows_on_water(void);
void fx_rain(void);
void fx_rays(void);                     /* sunbeams under water */

/* ------------------------------------------------------------ tex.c */
enum {
    T_GROUND, T_CAUSTIC, T_MIRROR, T_STONE, T_BUSH, T_LEAVES, T_LEAF, T_BAMBOO, T_STALK, T_WOOD, T_ROOF,
    T_PLASTER, T_PAD, T_FIN, T_GLOW, T_CLOUD, T_HILLS, T_GRASS, T_PAPER, T_WING, T_SOFT, T_NEEDLES, T_RAY,
    T_KOI, T_N = T_KOI + KOIS
};
extern GLuint tex[T_N];
int tex_init(const char *dir);
void tex_upload(int t, const unsigned char *rgba, int w, int h, int repeat);
#define MIRROR 512                      /* the reflection, pixels a side */

/* ------------------------------------------------------------ sound.c */
void snd_init(void);
void snd_tick(void);                    /* 50 a second: what happens */
void snd_pump(void);                    /* every frame: keep the port fed */
void snd_mute(int on);
void snd_music(int on);
void snd_close(void);
void snd_record(const char *path, int secs);
extern float snd_rain, snd_night;       /* 0..1 */

/* ------------------------------------------------------------ main.c */
extern float now;                       /* seconds */
extern float eye[3], eyedir[3], eyeright[3], eyeup[3];
extern float clip[16];                  /* projection x view */
extern int submerged;

#define BIND(t) glBindTexture(GL_TEXTURE_2D, tex[t])

#endif

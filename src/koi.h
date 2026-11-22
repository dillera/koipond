/* Koi Pond: what the simulation hands the painter each tick, and the
 * portable pieces both the Amiga build and the host preview share. */
#ifndef KOI_H
#define KOI_H

#include <exec/types.h>
#include "pond.h"

/* 50 Hz ticks a simulation step covers: on a 68000 the pond moves on at
 * 12.5 steps a second, still more often than it can be drawn. Speeds,
 * rates and timers are all per 50 Hz tick. */
#ifdef KOI_ECS
#define SIM_DT    4
#else
#define SIM_DT    1
#endif

#define NJ        12        /* spine joints, head first */
#define MAX_KOI   9
#define MAX_RIPPLES 28
#define MAX_FLOATS  28
#define TAIL_K    4         /* tail fan: base and tip points */
#define FIN_K     3         /* pectoral fan points */

#define TEX_U  64           /* body texture: along the body */
#define TEX_V  16           /* across it */
#define TEX_UL 6
#define FTEX_U 8            /* fin texture: along the rays */
#define FTEX_V 16           /* across the fan */
#define FTEX_UL 3

#define TILE_W 32
#define TILE_H 4
#define TILES_X (POND_W / TILE_W)
#define TILES_Y (POND_H / TILE_H)

typedef struct { WORD x, y; } Pt;       /* 1/16 pixel */

typedef struct {
    Pt base[FIN_K], tip[FIN_K];
} Fan;

typedef struct {
    Pt l[NJ], r[NJ], c[NJ];             /* body ribs */
    Pt nose, capl, capr;                /* rounded snout */
    Pt tbase[TAIL_K], ttip[TAIL_K];     /* tail fan */
    Fan fin[2];                         /* pectorals, left and right */
    Pt eye[2];
    WORD shx, shy;                      /* shadow offset, 1/16 px */
    UBYTE depth;                        /* 0 (surface) .. DEPTH_LEVELS-1 */
    UBYTE id;                           /* which koi: its textures */
    WORD x0, y0, x1, y1;                /* pixel bounds incl. shadow */
} KoiPose;

enum FloatKind { FL_LEAF, FL_PETAL, FL_PELLET };

typedef struct {
    WORD x, y;          /* 1/16 px */
    WORD h;             /* height above the water, 1/16 px; 0 = afloat */
    UBYTE kind, ang;    /* ang: 0..255 a turn */
    UBYTE tex, fade;
} Floater;

typedef struct {
    WORD x, y, r;       /* 1/16 px */
    UBYTE strength;     /* 0 strong .. 2 gone */
    UBYTE pad;
} Ripple;

#define DRAGONS 4           /* at most: Ctrl+1 to Ctrl+4 choose how many */
#define DF_ANGLES 16
#define DF_FRAMES 3

typedef struct {
    WORD x, y, h;       /* sprite top left, px; height above the water */
    UBYTE angle, frame;
    UBYTE on;           /* 0: away */
    UBYTE darting;
} Dragonfly;

typedef struct {
    ULONG tick;
    WORD nkoi, nrip, nflt;
    UBYTE order[MAX_KOI];               /* deepest first */
    KoiPose koi[MAX_KOI];
    Ripple rip[MAX_RIPPLES];
    Floater flt[MAX_FLOATS];
    Dragonfly df[DRAGONS];
} World;

/* sim.c */
void sim_init(ULONG seed);
void sim_step(void);
void sim_snapshot(World *w);
void sim_feed(WORD x, WORD y);          /* pixel coordinates */
void sim_set_count(int n);              /* fewer koi for slow machines, at once */
void sim_want(int n);                   /* koi come and go by the stream */
void sim_census(int *home, int *coming, int *going);
int sim_variety(int i);                 /* 0 kohaku .. 8 kujaku */
extern UBYTE koi_tex[MAX_KOI][TEX_V * TEX_U];
extern UBYTE koi_fins[MAX_KOI][4];     /* lut_fin rows: pectoral membrane, ray; tail membrane, ray */
extern UBYTE float_tex[4][8 * 8];

/* dragon.c: hardware sprite dragonflies */
extern volatile Dragonfly dragon[DRAGONS];
extern UWORD df_img[DF_ANGLES][DF_FRAMES][2][16][2];
void dragon_init(void);
void dragon_step(ULONG tick);
void dragon_want(int n);                /* 1..DRAGONS: they fly in or away */
void dragon_images(void);
/* the sprite data: two dragonflies, one under the other, then the end */
#define DF_SWORDS (2 * (2 + 16 * 2) + 2)
void dragon_sprites(const Dragonfly *df, int n, UWORD *const buf[2][2], WORD h0, WORD v0);
void dragon_dipped(LONG x, LONG y);     /* sim.c: 1/256 px */

/* scene.c: draw a world into the chunky frame; returns the tiles the
 * display buffer two frames back needs refreshed */
void scene_init(UBYTE *frame, UBYTE *above);
const UBYTE *scene_render(const World *w);

/* a line of white text over everything, from a mask of w x h (0 or 1) */
typedef struct {
    UBYTE *mask;
    WORD w, h, x, y;
    UBYTE panel;        /* darken a box behind it */
} TextImg;
extern const TextImg *volatile scene_text[3];   /* info line, brief note, help */

/* about.c: the info panel's lines (credits, Kickstart, Workbench, build) */
#define ABOUT_LINES 4
#define KOI_VERSION "1.0"
#define KOI_DATE    "22.11.2026"        /* the release's, as the Version command shows it */
void about_lines(char line[ABOUT_LINES][40]);

/* c2p.c */
void c2p_tiles(const UBYTE *chunky, UBYTE *const *planes, LONG bpr, int depth,
               const UBYTE *tiles, int yofs, int rows);
void c2p_full(const UBYTE *chunky, UBYTE *const *planes, LONG bpr, int depth,
              int yofs, int rows);

/* light.c: the palette at a moment; returns how many RGB triples it wrote
 * from 'first' */
int light_compute(ULONG t, int fade, UBYTE *rgb, int *first);

/* fixmath.c */
#define ANG_BITS 16                     /* binary angle: 65536 a turn */
extern const WORD sintab[1024];         /* Q14 */
#define SIN(a) (sintab[((UWORD)(a)) >> 6])
#define COS(a) (sintab[((UWORD)((a) + 16384)) >> 6])
ULONG isqrt(ULONG v);
/* 32x32 to 64-bit multiply, shifted: one muls.l on a 68020 */
#define MULSHR(a, b, s) ((LONG)(((long long)(a) * (b)) >> (s)))
/* 32/16 divides whose quotient fits 16 bits: one divu.w or divs.w on a
 * 68000, where a 32-bit divide is a slow library call. DIVS16 truncates
 * toward zero; UMOD16 gives the remainder. */
#if defined(__mc68000__) && !defined(__mc68020__)
#define UDIV16(a, b) ({ ULONG a_ = (a); __asm__("divu.w %1,%0" : "+d"(a_) : "d"((UWORD)(b))); (UWORD)a_; })
#define DIVS16(a, b) ({ LONG a_ = (a); __asm__("divs.w %1,%0" : "+d"(a_) : "d"((WORD)(b))); (WORD)a_; })
#define UMOD16(a, b) ({ ULONG a_ = (a); __asm__("divu.w %1,%0" : "+d"(a_) : "d"((UWORD)(b))); (UWORD)(a_ >> 16); })
#else
#define UDIV16(a, b) ((UWORD)((ULONG)(a) / (UWORD)(b)))
#define DIVS16(a, b) ((WORD)((LONG)(a) / (WORD)(b)))
#define UMOD16(a, b) ((UWORD)((ULONG)(a) % (UWORD)(b)))
#endif
/* a 16x16 to 32-bit signed product: one muls.w, spelt out because gcc
 * often loses track of 16-bit values and calls its 32-bit routine */
#if defined(__mc68000__)
#define MULS16(a, b) ({ LONG m_ = (WORD)(a); __asm__("muls.w %1,%0" : "+d"(m_) : "dmi"((WORD)(b))); m_; })
#else
#define MULS16(a, b) ((LONG)(WORD)(a) * (WORD)(b))
#endif
UWORD iatan2(LONG y, LONG x);
ULONG rnd(void);
void rnd_seed(ULONG s);
/* 0..n-1 (n below 65536) from one 16x16 multiply, no divide */
#define RND(n) ((WORD)(((ULONG)(UWORD)rnd() * (UWORD)(n)) >> 16))

/* Glints: while a breeze blows, soft bands of them drift down the pond,
 * GLINT_WAVE px apart. A band's place in the wave is a binary angle that
 * moves on GLINT_DRIFT a frame (about 11 px a second). */
#define GLINT_WAVE  96
#define GLINT_DRIFT 150

/* the breeze, Q14 at frame t: two slow swells, and calm between them */
static inline WORD breeze(ULONG t)
{
    LONG g = ((MULS16(SIN((UWORD)(t * 32)), 9) + MULS16(SIN((UWORD)(t * 77)), 7)) >> 4) + 4000;
    return (WORD)(g < 0 ? 0 : g > 16384 ? 16384 : g);
}

/* how lit the glints at wave angle a are, Q14: a cos^4 band */
static inline WORD glint_level(UWORD a, WORD wind)
{
    WORD c = COS(a), c4;
    if (c <= 0)
        return 0;
    c4 = (WORD)(MULS16(c, c) >> 14);
    c4 = (WORD)(MULS16(c4, c4) >> 14);
    return (WORD)(MULS16(c4, wind) >> 14);
}

#endif

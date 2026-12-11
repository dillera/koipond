/* mkgarden: paints what's too slow to paint at startup, into SGI image
 * files (any IRIX viewer opens them):
 *
 *   ground.rgb   the whole garden floor, under water and above, with the
 *                sunlight and shadows on it
 *   caustic.bw   CAUSTIC_N frames of sunlight focused by rippling water,
 *                one above another, looping in time and tiling in space
 *
 * The recipes for moss, gravel and the pond floor are support/mkpond.py's.
 *
 * Usage: mkgarden <dir> [size] */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <math.h>
#include "shape.h"

#define CAUSTIC_S 128
#define CAUSTIC_N 32

typedef struct { float r, g, b; } C3;

static C3 rgb(float r, float g, float b)
{
    C3 c;
    c.r = r; c.g = g; c.b = b;
    return c;
}

static C3 mix3(C3 a, C3 b, float t)
{
    t = clampf(t, 0, 1);
    return rgb(a.r + (b.r - a.r) * t, a.g + (b.g - a.g) * t, a.b + (b.b - a.b) * t);
}

static C3 mul(C3 a, float k)
{
    return rgb(a.r * k, a.g * k, a.b * k);
}

/* an SGI image, verbatim: planes of rows, bottom row first */
static void save(const char *path, const unsigned char *px, int w, int h, int z)
{
    unsigned char hd[512];
    FILE *f = fopen(path, "wb");
    unsigned char *row = (unsigned char *)malloc(w);
    int c, x, y;
    if (!f) {
        perror(path);
        exit(1);
    }
    memset(hd, 0, sizeof hd);
    hd[0] = 1; hd[1] = 0xda;            /* magic */
    hd[3] = 1;                          /* bytes a channel */
    hd[5] = z == 1 ? 2 : 3;
    hd[6] = w >> 8; hd[7] = w;
    hd[8] = h >> 8; hd[9] = h;
    hd[11] = z;
    hd[19] = 255;                       /* brightest */
    fwrite(hd, 1, 512, f);
    for (c = 0; c < z; c++)
        for (y = h - 1; y >= 0; y--) {
            for (x = 0; x < w; x++)
                row[x] = px[((size_t)y * w + x) * z + c];
            fwrite(row, 1, w, f);
        }
    fclose(f);
    free(row);
    fprintf(stderr, "%s: %dx%d\n", path, w, h);
}

/* ------------------------------------------------------------ sunlight
 *
 * A map of how much of each spot of the plane y = 0 is in shade. Each
 * thing's shadow is the smear of its outline along the sun's slant, from
 * its foot to its top; a spot under water looks up its own sunbeam. */

#define SM 1024
static float *shade;
#define SLANT_X (-SUN_X / SUN_Y)
#define SLANT_Z (-SUN_Z / SUN_Y)

static void smear(float x, float z, float r, float y0, float y1, float dark, float soft)
{
    float k = SM / WSIZE;
    float ax = x + SLANT_X * y0, az = z + SLANT_Z * y0, bx = x + SLANT_X * y1, bz = z + SLANT_Z * y1;
    int i0 = (int)(((ax < bx ? ax : bx) - r - soft - WX0) * k), i1 = (int)(((ax > bx ? ax : bx) + r + soft - WX0) * k) + 1;
    int j0 = (int)(((az < bz ? az : bz) - r - soft - WZ0) * k), j1 = (int)(((az > bz ? az : bz) + r + soft - WZ0) * k) + 1;
    float dx = bx - ax, dz = bz - az, l2 = dx * dx + dz * dz + 1e-6f;
    int i, j;
    for (j = j0 < 0 ? 0 : j0; j <= j1 && j < SM; j++)
        for (i = i0 < 0 ? 0 : i0; i <= i1 && i < SM; i++) {
            float px = i / k + WX0 - ax, pz = j / k + WZ0 - az;
            float t = clampf((px * dx + pz * dz) / l2, 0, 1);
            float d = hypotf(px - dx * t, pz - dz * t);
            float s = dark * smoothf((r + soft - d) / (2 * soft));
            float *o = &shade[j * SM + i];
            *o = 1 - (1 - *o) * (1 - s);
            if (*o > 0.80f)
                *o = 0.80f;
        }
}

static void hold(float x, float z, float r, float y0, float y1, float dark, float soft)
{
    /* like smear, but overlapping bits of one thing don't add up */
    float k = SM / WSIZE, dx = SLANT_X * (y1 - y0), dz = SLANT_Z * (y1 - y0), l2 = dx * dx + dz * dz + 1e-6f;
    float ax = x + SLANT_X * y0, az = z + SLANT_Z * y0;
    int i, j, n = (int)((r + soft + sqrtf(l2)) * k) + 2, ci = (int)((ax - WX0) * k), cj = (int)((az - WZ0) * k);
    for (j = cj - n; j <= cj + n; j++)
        for (i = ci - n; i <= ci + n; i++) {
            float px, pz, t, d, s;
            if (i < 0 || j < 0 || i >= SM || j >= SM)
                continue;
            px = i / k + WX0 - ax;
            pz = j / k + WZ0 - az;
            t = clampf((px * dx + pz * dz) / l2, 0, 1);
            d = hypotf(px - dx * t, pz - dz * t);
            s = dark * smoothf((r + soft - d) / (2 * soft));
            if (s > shade[j * SM + i])
                shade[j * SM + i] = s;
        }
}

static void cast_shadows(void)
{
    int i, k;
    shade = (float *)calloc(SM * SM, sizeof(float));
    frnd_seed(4711);
    for (i = 0; i < nrocks; i++)
        hold(rocks[i].x, rocks[i].z, rocks[i].r * 0.85f, 0, rocks[i].r * 0.6f, 0.58f, 1.6f);
    for (i = 0; i < nstones; i++)
        hold(stones[i].x, stones[i].z, stones[i].r * 0.85f, 0, 2, 0.5f, 1.2f);
    for (i = 0; i < nbushes; i++)
        hold(bushes[i].x, bushes[i].z, bushes[i].r * 0.8f, 2, bushes[i].r * 0.9f, 0.56f, 2.5f);
    for (i = 0; i < npads; i++)
        hold(pads[i].x, pads[i].z, pads[i].r * 0.92f, 0, 0.5f, 0.55f, 1.5f);
    for (i = 0; i < PLANKS; i++) {
        float x0, z0, x1, z1;
        bridge_plank(i, &x0, &z0, &x1, &z1);
        for (k = 0; k <= 12; k++)
            hold(lerpf(x0, x1, k / 12.0f), lerpf(z0, z1, k / 12.0f), 5.6f, 6, 7, 0.55f, 1.3f);
    }
    hold(LANTERN_X, LANTERN_Z, 4, 0, 28, 0.55f, 1.5f);
    hold(LANTERN_X, LANTERN_Z, 10, 27, 33, 0.55f, 2);
    for (k = 0; k <= 30; k++)                   /* the spout */
        hold(lerpf(-6, 50, k / 30.0f), lerpf(30, 52, k / 30.0f), 1.8f, lerpf(17, 10, k / 30.0f),
             lerpf(17, 10, k / 30.0f), 0.5f, 1);
    for (k = 0; k <= 110; k++) {                /* the walls */
        hold(WX0 + WSIZE * k / 110, WALL_N, 4, 0, WALL_H, 0.5f, 2);
        hold(WALL_W, WZ0 + WSIZE * k / 110, 4, 0, WALL_H, 0.5f, 2);
    }
    for (k = 0; k < 5; k++)                     /* the pine's clouds */
        hold(PINE_X + (frnd() - 0.5f) * 44, PINE_Z + (frnd() - 0.5f) * 30, 15, 34 + k * 12, 36 + k * 12, 0.42f, 5);
    /* the maple, leaf by leaf, so the sun comes through it in spots */
    smear(MAPLE_X, MAPLE_Z, 5, 0, 60, 0.5f, 2);
    for (k = 0; k < 1500; k++) {
        float a = frnd() * 2 * PI, r = 84 * sqrtf(frnd());
        smear(MAPLE_X + cosf(a) * r, MAPLE_Z + sinf(a) * r, 2 + frnd() * 3.5f, 66 + frnd() * 30, 66 + frnd() * 30,
              0.10f, 2.2f);
    }
    /* the bamboo beyond the wall */
    for (k = 0; k < 700; k++)
        smear(WX0 + frnd() * WSIZE, -70 - frnd() * 60, 1 + frnd() * 3, 40 + frnd() * 70, 60 + frnd() * 70, 0.09f, 2);
}

static float shade_at(float x, float z)
{
    float k = SM / WSIZE, fx = clampf((x - WX0) * k, 0, SM - 1.01f), fz = clampf((z - WZ0) * k, 0, SM - 1.01f);
    int i = (int)fx, j = (int)fz;
    const float *p = shade + j * SM + i;
    fx -= i;
    fz -= j;
    return lerpf(lerpf(p[0], p[1], fx), lerpf(p[SM], p[SM + 1], fx), fz);
}

/* ------------------------------------------------------------ the ground */

static C3 moss_at(float x, float z, float fine)
{
    float big = fbm2d(21, x / 26, z / 26, 4), grain = noise2d(22, x * 2.7f, z * 2.7f);
    float tuft = noise2d(23, x * 0.9f, z * 0.9f);
    C3 c = mix3(rgb(0.17f, 0.29f, 0.09f), rgb(0.40f, 0.52f, 0.17f), big * 1.7f - 0.35f);
    c = mul(c, 0.70f + 0.36f * fine + 0.26f * tuft);
    c = mix3(c, rgb(0.55f, 0.64f, 0.26f), clampf((grain - 0.80f) * 6, 0, 1) * 0.55f);
    return mix3(c, rgb(0.10f, 0.17f, 0.07f), clampf((0.20f - grain) * 6, 0, 1) * 0.5f);
}

static C3 gravel_at(float x, float z)
{
    float gx = 36, gz = 226, dr = hypotf(x - gx, z - gz), rake, b;
    float lines = sinf(2 * PI * (x * 0.42f - z * 0.91f) / 3.4f), ring = sinf(2 * PI * dr / 3.4f);
    b = clampf((dr - 27) / 4, 0, 1);
    rake = ring * (1 - b) + lines * b;
    return mul(rgb(0.79f, 0.77f, 0.71f), (0.90f + 0.18f * noise2d(24, x * 3.7f, z * 3.7f)) * (0.92f + 0.10f * rake));
}

static C3 floor_at(float x, float z, float d)
{
    float n = fbm2d(31, x / 14, z / 14, 4), alg = fbm2d(35, x / 7, z / 7, 3);
    C3 sand = mul(rgb(0.74f, 0.66f, 0.48f), 0.88f + 0.24f * n);
    C3 silt = mix3(rgb(0.46f, 0.45f, 0.31f), rgb(0.31f, 0.35f, 0.24f), n);
    C3 deep = mul(rgb(0.24f, 0.29f, 0.21f), 0.80f + 0.4f * n);
    C3 c = mix3(sand, silt, d * 2.6f - 0.15f + (n - 0.5f) * 0.6f);
    c = mix3(c, deep, d * 1.8f - 0.8f);
    return mix3(c, rgb(0.24f, 0.33f, 0.14f), clampf((alg - 0.55f) * 4, 0, 1) * clampf(d * 3, 0, 1) * 0.7f);
}

static float maple_leaf(float dx, float dz, float s, float ang)
{
    float r = hypotf(dx, dz), th = atan2f(dz, dx) - ang;
    float lobe = 0.45f + 0.55f * powf(fabsf(cosf(th * 2.5f)), 0.7f), c = cosf(th - PI);
    return s * lobe * (0.75f + 0.25f * c * c) - r;
}

static int S;                           /* pixels a side */
static C3 *img;

/* stamp a pebble or a leaf onto the picture */
static void blob(float x, float z, float r, float alpha, C3 col, int leaf, float ang)
{
    float k = S / WSIZE;
    int i, j, i0 = (int)((x - r - WX0) * k), i1 = (int)((x + r - WX0) * k) + 1;
    int j0 = (int)((z - r - WZ0) * k), j1 = (int)((z + r - WZ0) * k) + 1;
    for (j = j0; j <= j1; j++)
        for (i = i0; i <= i1; i++) {
            float dx, dz, q, a, l = 1;
            if (i < 0 || j < 0 || i >= S || j >= S)
                continue;
            dx = (i + 0.5f) / k + WX0 - x;
            dz = (j + 0.5f) / k + WZ0 - z;
            if (leaf) {
                a = clampf(maple_leaf(dx, dz, r, ang) * k + 0.5f, 0, 1);
            } else {
                float c = cosf(ang), s = sinf(ang), u = (dx * c + dz * s) / r, v = (dz * c - dx * s) / (r * 0.8f);
                q = u * u + v * v;
                a = clampf((1 - sqrtf(q)) * r * k + 0.5f, 0, 1);
                q = sqrtf(q < 1 ? 1 - q : 0);
                l = 0.35f + 0.8f * clampf((dx / r * SUN_X + dz / r * SUN_Z + q * SUN_Y) * 0.9f + 0.1f, 0, 1);
            }
            if (a > 0)
                img[j * S + i] = mix3(img[j * S + i], mul(col, l), a * alpha);
        }
}

static void paint_ground(void)
{
    static const float pc[7][3] = {
        { 0.62f, 0.60f, 0.55f }, { 0.48f, 0.45f, 0.40f }, { 0.72f, 0.62f, 0.48f }, { 0.58f, 0.38f, 0.26f },
        { 0.85f, 0.83f, 0.78f }, { 0.35f, 0.34f, 0.33f }, { 0.66f, 0.52f, 0.36f },
    };
    const C3 water = rgb(0.045f, 0.22f, 0.20f), sky = rgb(0.02f, 0.04f, 0.05f);
    float *dep = (float *)malloc(sizeof(float) * S * S);
    int i, j, n;
    img = (C3 *)malloc(sizeof(C3) * S * S);
    for (j = 0; j < S; j++) {
        float z = (j + 0.5f) * WSIZE / S + WZ0;
        for (i = 0; i < S; i++) {
            float x = (i + 0.5f) * WSIZE / S + WX0, d = pond_sdf(x, z), dd = pond_depth01(x, z);
            C3 c;
            if (d > 0) {
                c = floor_at(x, z, dd);
            } else {
                float fine = fbm2d(25, x / 2.2f, z / 2.2f, 2);
                float g = gravel_sdf(x, z), wet = clampf(1 + d / 4, 0, 1);
                c = moss_at(x, z, fine);
                if (g > -0.6f)
                    c = mix3(c, gravel_at(x, z), g + 0.6f);
                c = mul(c, 1 - 0.45f * wet);
            }
            img[j * S + i] = c;
            dep[j * S + i] = d > 0 ? dd : 0;
        }
    }
    frnd_seed(1988);
    /* a pebble beach all round, thinning into the deep */
    for (n = 0; n < 9000; n++) {
        float x = frnd() * 320, z = frnd() * 256, d = pond_sdf(x, z), dd, r, v;
        const float *c = pc[(int)(frnd() * 6.99f)];
        if (d < -3.5f)
            continue;
        dd = d > 0 ? pond_depth01(x, z) : 0;
        if (dd > 0.5f || frnd() > (1 - dd * 1.9f) * (1 - dd * 1.9f))
            continue;
        r = 0.6f + frnd() * 1.7f * (1.2f - dd);
        v = 0.85f + 0.3f * frnd();
        blob(x, z, r, 1, rgb(c[0] * v, c[1] * v, c[2] * v), 0, frnd() * PI);
    }
    /* maple leaves, sunk and fallen */
    for (n = 0; n < 420; n++) {
        float a = frnd() * 2 * PI, q = 150 * sqrtf(frnd());
        float x = MAPLE_X - 14 + cosf(a) * q, z = MAPLE_Z + 34 + sinf(a) * q;
        float d = pond_sdf(x, z), t = frnd();
        if (d > 0)
            blob(x, z, 1.8f + frnd() * 1.6f, 0.8f, mix3(rgb(0.42f, 0.16f, 0.10f), rgb(0.55f, 0.36f, 0.14f), t), 1, frnd() * 6);
        else
            blob(x, z, 1.6f + frnd() * 1.4f, 1, mix3(rgb(0.66f, 0.10f, 0.06f), rgb(0.88f, 0.42f, 0.10f), t), 1, frnd() * 6);
    }
    /* little white and yellow flowers in the moss */
    for (n = 0; n < 500; n++) {
        float x = WX0 + frnd() * WSIZE, z = WZ0 + frnd() * WSIZE;
        if (pond_sdf(x, z) < -8 && gravel_sdf(x, z) < -3 && noise2d(27, x / 30, z / 30) > 0.55f)
            blob(x, z, 0.5f + frnd() * 0.35f, 1, frnd() < 0.6f ? rgb(0.95f, 0.95f, 0.9f) : rgb(0.95f, 0.85f, 0.3f), 0, 0);
    }
    /* sunlight, and the water's colour over what's under it */
    for (j = 0; j < S; j++) {
        float z = (j + 0.5f) * WSIZE / S + WZ0;
        for (i = 0; i < S; i++) {
            float x = (i + 0.5f) * WSIZE / S + WX0, dd = dep[j * S + i], sun;
            C3 c = img[j * S + i];
            if (dd > 0) {
                float y = POND_DEEP * 0.7f * dd, T = expf(-1.45f * dd);
                sun = 1 - shade_at(x - SLANT_X * y, z - SLANT_Z * y);
                /* red goes first */
                c.r = c.r * sun * T * lerpf(1, 0.62f, dd) + water.r * (1 - T) * (0.5f + 0.5f * sun) + sky.r * dd;
                c.g = c.g * sun * T + water.g * (1 - T) * (0.5f + 0.5f * sun) + sky.g * dd;
                c.b = c.b * sun * T + water.b * (1 - T) * (0.5f + 0.5f * sun) + sky.b * dd;
            } else {
                float e = 3, y = terrain_y(x, z);
                float sx = terrain_y(x + e, z) - y, sz = terrain_y(x, z + e) - y;
                sun = 1 - shade_at(x, z);
                sun *= clampf(0.96f - (sx * SUN_X + sz * SUN_Z) / e * 1.1f, 0.5f, 1.25f);
                c = mul(c, sun);
            }
            img[j * S + i] = c;
        }
    }
    free(dep);
}

/* ------------------------------------------------------------ caustics */

static void paint_caustics(unsigned char *out)
{
    enum { P = 384, NW = 14 };
    float kx[NW], kz[NW], w[NW], am[NW], ph[NW];
    float *acc = (float *)malloc(sizeof(float) * CAUSTIC_S * CAUSTIC_S);
    float *blur = (float *)malloc(sizeof(float) * CAUSTIC_S * CAUSTIC_S);
    int f, i, j, n;
    frnd_seed(60);
    for (n = 0; n < NW; n++) {
        float a = frnd() * 2 * PI, k = 2 + 4.5f * n / NW;
        kx[n] = floorf(cosf(a) * k + 0.5f);
        kz[n] = floorf(sinf(a) * k + 0.5f);
        if (kx[n] == 0 && kz[n] == 0)
            kx[n] = 2;
        k = hypotf(kx[n], kz[n]);
        w[n] = k < 3 ? 1 : k < 5 ? 2 : 3;       /* whole turns a loop */
        am[n] = 1 / k;
        ph[n] = frnd() * 2 * PI;
    }
    for (f = 0; f < CAUSTIC_N; f++) {
        float t = 2 * PI * f / CAUSTIC_N;
        memset(acc, 0, sizeof(float) * CAUSTIC_S * CAUSTIC_S);
        /* drop a grid of sunbeams through the surface and see where they
         * land on the floor */
        for (j = 0; j < P; j++)
            for (i = 0; i < P; i++) {
                float u = (float)i / P, v = (float)j / P, gx = 0, gz = 0, px, pz, fx, fz;
                int ix, iz, ix1, iz1;
                for (n = 0; n < NW; n++) {
                    float c = cosf(2 * PI * (kx[n] * u + kz[n] * v) + w[n] * t + ph[n]) * am[n];
                    gx += kx[n] * c;
                    gz += kz[n] * c;
                }
                px = (u + gx * 0.0135f) * CAUSTIC_S + CAUSTIC_S * 4;
                pz = (v + gz * 0.0135f) * CAUSTIC_S + CAUSTIC_S * 4;
                ix = (int)px; iz = (int)pz;
                fx = px - ix; fz = pz - iz;
                ix &= CAUSTIC_S - 1; iz &= CAUSTIC_S - 1;
                ix1 = (ix + 1) & (CAUSTIC_S - 1); iz1 = (iz + 1) & (CAUSTIC_S - 1);
                acc[iz * CAUSTIC_S + ix] += (1 - fx) * (1 - fz);
                acc[iz * CAUSTIC_S + ix1] += fx * (1 - fz);
                acc[iz1 * CAUSTIC_S + ix] += (1 - fx) * fz;
                acc[iz1 * CAUSTIC_S + ix1] += fx * fz;
            }
        for (j = 0; j < CAUSTIC_S; j++)
            for (i = 0; i < CAUSTIC_S; i++) {
                float s = 0;
                int a, b;
                for (b = -1; b <= 1; b++)
                    for (a = -1; a <= 1; a++)
                        s += acc[((j + b) & (CAUSTIC_S - 1)) * CAUSTIC_S + ((i + a) & (CAUSTIC_S - 1))] *
                             (a ? 1 : 2) * (b ? 1 : 2);
                blur[j * CAUSTIC_S + i] = s / 16 / ((float)P * P / (CAUSTIC_S * CAUSTIC_S));
            }
        for (i = 0; i < CAUSTIC_S * CAUSTIC_S; i++) {
            float b = (blur[i] - 0.75f) * 0.42f;
            *out++ = (unsigned char)(255 * clampf(b > 0 ? powf(b, 0.8f) : 0, 0, 1));
        }
    }
    free(acc);
    free(blur);
}

int main(int argc, char **argv)
{
    const char *dir = argc > 1 ? argv[1] : ".";
    char path[1024];
    unsigned char *px;
    int i;
    S = argc > 2 ? atoi(argv[2]) : 2048;
    cast_shadows();
    paint_ground();
    px = (unsigned char *)malloc((size_t)S * S * 3);
    for (i = 0; i < S * S; i++) {
        px[i * 3] = (unsigned char)(255 * clampf(img[i].r, 0, 1));
        px[i * 3 + 1] = (unsigned char)(255 * clampf(img[i].g, 0, 1));
        px[i * 3 + 2] = (unsigned char)(255 * clampf(img[i].b, 0, 1));
    }
    sprintf(path, "%s/ground.rgb", dir);
    save(path, px, S, S, 3);
    paint_caustics(px);
    sprintf(path, "%s/caustic.bw", dir);
    save(path, px, CAUSTIC_S, CAUSTIC_S * CAUSTIC_N, 1);
    return 0;
}

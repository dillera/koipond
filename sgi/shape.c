/* The garden's shape; see shape.h. The outline follows pond_sdf in
 * support/mkpond.py, and the things in it stand where the Amiga's do. */
#include <math.h>
#include "shape.h"
#include "wobble.h"

const Spot rocks[] = {
    { 274, 146, 6 }, { 67, 202, 9.1f }, { 22, 152, 10.2f }, { 100, 217, 10 }, { 231, 205, 9.5f },
    { 163, 224, 3.8f }, { 28, 165, 4.4f }, { 110, 33, 12 }, { 221, 41, 8.1f }, { 279, 130, 3.3f },
    { 22, 119, 4.3f }, { 279, 116, 11.2f }, { 86, 212, 4.2f }, { 141, 224, 4 }, { 127, 224, 9.8f },
    { 210, 209, 6 }, { 41, 182, 5.6f }, { 52, 190, 7.3f }, { 189, 32, 5.5f }, { 176, 222, 5.8f },
    { 269, 78, 7.8f }, { 20, 137, 3.9f }, { 137, 27, 3.5f }, { 151, 225, 6.4f }, { 278, 101, 3.7f },
    { 24, 105, 4.4f }, { 208, 38, 3.3f }, { 175, 30, 3.3f }, { 113, 222, 3.3f }, { 128, 29, 4.2f },
    { 261, 68, 5.2f }, { 192, 217, 10.9f }, { 19, 129, 3.6f }, { 276, 94, 3.8f }, { 200, 36, 5 },
    { 276, 136, 3.8f }, { 77, 208, 3.4f }, { 219, 206, 3.3f },
    /* the dry garden's two, and the stones the stream goes in under */
    { 36, 226, 12 }, { 56, 244, 5 },
    { 318, 178, 8 }, { 324, 188, 11 }, { 327, 203, 13 }, { 328, 219, 12 }, { 323, 232, 9 },
    { 315, 240, 6 }, { 312, 170, 5 },
    /* beyond the Amiga's frame */
    { 372, 150, 15 }, { 388, 166, 8 }, { -58, 96, 13 }, { -46, 112, 7 }, { 240, 330, 10 },
};
const int nrocks = sizeof rocks / sizeof rocks[0];

const Spot pads[] = {
    { 98.4f, 90.4f, 10.6f }, { 83, 81.2f, 6.2f }, { 98.3f, 71, 6.9f }, { 114.2f, 82.8f, 6.3f },
    { 198.1f, 147.7f, 6.1f }, { 206.3f, 165, 7.5f }, { 216.6f, 157.8f, 6.4f }, { 191.7f, 169.6f, 8.1f },
    { 215.2f, 143.4f, 7.9f }, { 68.1f, 166.9f, 12.5f }, { 74.3f, 187.1f, 9.9f }, { 47.7f, 166.5f, 6.6f },
    { 222.8f, 61, 12.3f }, { 242.8f, 71.6f, 7.8f }, { 159.9f, 199.2f, 11.2f }, { 146.9f, 187.6f, 7.4f },
    { 140, 45.6f, 10.1f }, { 117.2f, 48.2f, 8 },
};
const int npads = sizeof pads / sizeof pads[0];

const Spot bushes[] = {
    { 8, 150, 17 }, { 98, 2, 15 }, { 196, 258, 14 }, { -2, 92, 12 }, { 304, 128, 16 },
    { 330, 262, 15 }, { 84, 262, 12 },
    { -50, 180, 22 }, { -62, 214, 17 }, { 366, 206, 20 }, { 384, 236, 25 }, { 356, 60, 16 },
    { 150, -38, 19 }, { 122, -46, 15 }, { 250, -40, 17 }, { 20, -36, 20 }, { 282, -34, 13 },
    { 300, 330, 17 }, { -40, 300, 22 }, { 372, 92, 20 },
};
const int nbushes = sizeof bushes / sizeof bushes[0];

const Spot irises[] = {
    { 238, 246, 1 }, { 250, 150, 1 }, { 16, 112, 1 }, { 118, 18, 1 }, { 70, 30, 1 }, { 300, 168, 1 },
    { 292, 108, 1 }, { 160, 18, 1 }, { 8, 172, 1 }, { 290, 246, 1 },
};
const int nirises = sizeof irises / sizeof irises[0];

const Spot stones[] = {
    { 132, 248, 8 }, { 152, 253, 7 }, { 174, 249, 7.5f }, { 196, 246, 7 }, { 218, 248, 7.5f },
    { 158, 276, 8 }, { 146, 298, 8.5f }, { 160, 322, 9 }, { 148, 348, 9.5f }, { 162, 376, 10 },
};
const int nstones = sizeof stones / sizeof stones[0];

/* ------------------------------------------------------------ noise */

static float hash(int x, int y, int s)
{
    unsigned h = (unsigned)x * 374761393u + (unsigned)y * 668265263u + (unsigned)s * 2246822519u;
    h = (h ^ (h >> 13)) * 1274126177u;
    h ^= h >> 16;
    return (h & 0xffffff) * (1.0f / 16777216.0f);
}

float noise2d(int s, float x, float y)
{
    float fx = floorf(x), fy = floorf(y), a, b;
    int ix = (int)fx, iy = (int)fy;
    fx = x - fx;
    fy = y - fy;
    fx = fx * fx * (3 - 2 * fx);
    fy = fy * fy * (3 - 2 * fy);
    a = lerpf(hash(ix, iy, s), hash(ix + 1, iy, s), fx);
    b = lerpf(hash(ix, iy + 1, s), hash(ix + 1, iy + 1, s), fx);
    return lerpf(a, b, fy);
}

float fbm2d(int s, float x, float y, int octaves)
{
    float t = 0, amp = 1, norm = 0;
    int i;
    for (i = 0; i < octaves; i++) {
        t += amp * noise2d(s + i, x, y);
        norm += amp;
        amp *= 0.5f;
        x = x * 2.03f + 31.7f;
        y = y * 2.03f + 17.3f;
    }
    return t / norm;
}

static unsigned rs = 88172645;

unsigned frnd_seed(unsigned s)
{
    unsigned old = rs;
    rs = s ? s : 88172645;
    return old;
}

float frnd(void)
{
    rs ^= rs << 13;
    rs ^= rs >> 17;
    rs ^= rs << 5;
    return (rs >> 8) * (1.0f / 16777216.0f);
}

/* ------------------------------------------------------------ the pond */

static float smin(float a, float b, float k)
{
    float h = clampf(0.5f + 0.5f * (b - a) / k, 0, 1);
    return b + (a - b) * h - k * h * (1 - h);
}

static float ellipse(float x, float z, float cx, float cz, float rx, float rz, float ang)
{
    float c = cosf(ang), s = sinf(ang), dx = x - cx, dz = z - cz;
    float u = (dx * c + dz * s) / rx, v = (dz * c - dx * s) / rz;
    float k = sqrtf(u * u + v * v) + 1e-6f;
    float g = sqrtf(u * u / (rx * rx) + v * v / (rz * rz)) / k + 1e-6f;
    float d = (1 - k) / g, m = rx < rz ? rx : rz;
    return d < m ? d : m;
}

static float wobble(float x, float z)
{
    float fx = clampf((x + 40) / 8, 0, WOB_W - 1.01f), fz = clampf((z + 40) / 8, 0, WOB_H - 1.01f);
    int i = (int)fx, j = (int)fz;
    fx -= i;
    fz -= j;
    return lerpf(lerpf(wob[j][i], wob[j][i + 1], fx), lerpf(wob[j + 1][i], wob[j + 1][i + 1], fx), fz) / 16;
}

static float open_sdf(float x, float z)         /* with the stream running on */
{
    float d = -smin(-ellipse(x, z, 150, 126, 130, 98, -0.06f), -ellipse(x, z, 300, 206, 82, 26, 0.28f), 22);
    d = smin(d, hypotf(x - 334, z + 18) - 92, 16);      /* the maple's bank */
    d = smin(d, hypotf(x + 20, z - 276) - 84, 14);      /* the dry garden */
    d = smin(d, hypotf(x - 18, z - 36) - 34, 10);       /* the spout's corner */
    return d + wobble(x, z);
}

/* the stream runs off the Amiga's screen at the right edge; here it goes
 * in under the stones there, and the koi with it */
#define CULVERT 319.0f

float pond_sdf(float x, float z)
{
    float d = open_sdf(x, z);
    return d < CULVERT - x ? d : CULVERT - x;
}

static float depth_of(float d)
{
    return d <= 0 ? 0 : d >= 42 ? 1 : powf(d / 42, 0.85f);
}

float pond_depth01(float x, float z)
{
    return x < CULVERT ? depth_of(open_sdf(x, z)) : 0;
}

float gravel_sdf(float x, float z)
{
    return 104 - hypotf(x + 14, z - 270) - (fbm2d(21, x / 9, z / 9, 2) - 0.5f) * 8;
}

float terrain_y(float x, float z)
{
    float d = pond_sdf(x, z), y, g;
    if (d > 0 || (x < CULVERT && open_sdf(x, z) > 0))
        return -POND_DEEP * pond_depth01(x, z) + (fbm2d(51, x / 12, z / 12, 2) - 0.5f) * clampf(d * 0.2f, 0, 2);
    d = -d;
    y = d < 4 ? d * 0.3f : 1.2f + 3.8f * (1 - expf((4 - d) / 28));
    y += smoothf((d - 12) / 40) * fbm2d(52, x / 55, z / 55, 2) * 9;
    g = gravel_sdf(x, z);
    return lerpf(y, 2.0f, smoothf((g + 6) / 10));
}

/* a zig-zag of planks (yatsuhashi): from the bank, then the Amiga's three */
void bridge_plank(int i, float *x0, float *z0, float *x1, float *z1)
{
    static const float pt[PLANKS + 1][2] = {
        { 286, 126 }, { 249, 144 }, { 261.9f, 175.4f }, { 250.9f, 207.6f }, { 263.8f, 241 },
    };
    *x0 = pt[i][0];
    *z0 = pt[i][1];
    *x1 = pt[i + 1][0];
    *z1 = pt[i + 1][1];
}

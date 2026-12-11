/* What stands in the garden: stones, walls, the bridge, the lantern, the
 * spout, azaleas, irises, bamboo, a pine and the maple, compiled once into
 * display lists; and what floats or waves, drawn every frame. */
#include <stdio.h>
#include <stdlib.h>
#include "koigl.h"

static GLuint flower;

static void col(float r, float g, float b, float k)
{
    glColor3f(r * k, g * k, b * k);
}

static float ground(float x, float z)
{
    float y = terrain_y(x, z);
    return y;
}

/* a four-cornered face, lit by its own slope */
static void face(const float *a, const float *b, const float *c, const float *d, float su, float sv)
{
    float u[3], v[3], n[3], l;
    int i;
    for (i = 0; i < 3; i++) {
        u[i] = b[i] - a[i];
        v[i] = d[i] - a[i];
    }
    n[0] = u[1] * v[2] - u[2] * v[1];
    n[1] = u[2] * v[0] - u[0] * v[2];
    n[2] = u[0] * v[1] - u[1] * v[0];
    l = sqrtf(n[0] * n[0] + n[1] * n[1] + n[2] * n[2]) + 1e-6f;
    glNormal3f(n[0] / l, n[1] / l, n[2] / l);
    glTexCoord2f(0, 0);
    glVertex3fv(a);
    glTexCoord2f(su, 0);
    glVertex3fv(b);
    glTexCoord2f(su, sv);
    glVertex3fv(c);
    glTexCoord2f(0, sv);
    glVertex3fv(d);
}

/* a box from (x0,z0) to (x1,z1) along the ground, 'w' wide */
static void beam(float x0, float z0, float x1, float z1, float w, float y0, float y1, float reps)
{
    float dx = x1 - x0, dz = z1 - z0, l = hypotf(dx, dz), nx = -dz / l * w / 2, nz = dx / l * w / 2;
    float p[8][3];
    int i;
    for (i = 0; i < 8; i++) {
        int e = i & 1, s = i & 2;
        p[i][0] = (e ? x1 : x0) + (s ? nx : -nx);
        p[i][2] = (e ? z1 : z0) + (s ? nz : -nz);
        p[i][1] = i & 4 ? y1 : y0;
    }
    glBegin(GL_QUADS);
    face(p[6], p[7], p[5], p[4], reps, 1);              /* top */
    face(p[2], p[3], p[7], p[6], reps, 0.2f);           /* sides */
    face(p[1], p[0], p[4], p[5], reps, 0.2f);
    face(p[0], p[2], p[6], p[4], 0.3f, 0.3f);           /* ends */
    face(p[3], p[1], p[5], p[7], 0.3f, 0.3f);
    glEnd();
}

/* Many small strips are slow on the V12, each glBegin costing it as much as
 * a hundred vertices; so a part's are stitched into one. */
static int batch, first, some;
static float stitch[3];

static void strip_begin(void)
{
    if (!batch) {
        glBegin(GL_TRIANGLE_STRIP);
        some = 0;
    }
    first = 1;
}

static void strip_vertex(float x, float y, float z)
{
    if (first && some) {
        glVertex3fv(stitch);
        glVertex3f(x, y, z);
    }
    glVertex3f(x, y, z);
    stitch[0] = x;
    stitch[1] = y;
    stitch[2] = z;
    first = 0;
    some = 1;
}

static void strip_end(void)
{
    if (!batch)
        glEnd();
}

static void batch_begin(void)
{
    glBegin(GL_TRIANGLE_STRIP);
    batch = 1;
    some = 0;
}

static void batch_end(void)
{
    batch = 0;
    glEnd();
}

static void tube(const float *a, const float *b, float ra, float rb, int sides, float su, float sv)
{
    float d[3], u[3], v[3], l;
    int i, k;
    for (i = 0; i < 3; i++)
        d[i] = b[i] - a[i];
    l = sqrtf(d[0] * d[0] + d[1] * d[1] + d[2] * d[2]) + 1e-6f;
    for (i = 0; i < 3; i++)
        d[i] /= l;
    if (fabsf(d[1]) < 0.9f) {
        u[0] = -d[2]; u[1] = 0; u[2] = d[0];
    } else {
        u[0] = 0; u[1] = d[2]; u[2] = -d[1];
    }
    l = sqrtf(u[0] * u[0] + u[1] * u[1] + u[2] * u[2]);
    for (i = 0; i < 3; i++)
        u[i] /= l;
    v[0] = d[1] * u[2] - d[2] * u[1];
    v[1] = d[2] * u[0] - d[0] * u[2];
    v[2] = d[0] * u[1] - d[1] * u[0];
    strip_begin();
    for (i = 0; i <= sides; i++) {
        float c = cosf(i * 2 * PI / sides), s = sinf(i * 2 * PI / sides), n[3];
        for (k = 0; k < 3; k++)
            n[k] = u[k] * c + v[k] * s;
        glNormal3fv(n);
        glTexCoord2f(i * su / sides, 0);
        strip_vertex(a[0] + n[0] * ra, a[1] + n[1] * ra, a[2] + n[2] * ra);
        glTexCoord2f(i * su / sides, sv);
        strip_vertex(b[0] + n[0] * rb, b[1] + n[1] * rb, b[2] + n[2] * rb);
    }
    strip_end();
}

static void tube6(float x0, float y0, float z0, float x1, float y1, float z1, float ra, float rb, int sides, float sv)
{
    float a[3], b[3];
    a[0] = x0; a[1] = y0; a[2] = z0;
    b[0] = x1; b[1] = y1; b[2] = z1;
    tube(a, b, ra, rb, sides, 1, sv);
}

/* a lumpy ball; moss: 0 none .. 1 lots; tint colours the rest */
static void lump(float x, float y, float z, float rx, float ry, float rz, float rough, int seed, float r, float g,
                 float b, float moss, float uv, int across, int up)
{
    int i, j, k;
    for (j = 0; j < up; j++) {
        strip_begin();
        for (i = 0; i <= across; i++)
            for (k = 1; k >= 0; k--) {
                float th = (i % across) * 2 * PI / across, ph = (j + k) * PI / up - PI / 2;
                float cx = cosf(ph) * cosf(th), cy = sinf(ph), cz = cosf(ph) * sinf(th);
                float q = 1 + rough * (fbm2d(seed, cx * 1.4f + cy * 0.7f + 9, cz * 1.4f - cy * 0.7f + 9, 2) - 0.5f) * 2;
                float n[3], l, m, wy, kk;
                n[0] = cx / rx; n[1] = cy / ry; n[2] = cz / rz;
                l = sqrtf(n[0] * n[0] + n[1] * n[1] + n[2] * n[2]);
                wy = y + cy * ry * q;
                m = clampf((n[1] / l - 0.45f) * 2.2f + (noise2d(seed + 3, cx * 3 + 5, cz * 3 + 5) - 0.6f) * 2, 0, 1) * moss;
                kk = wy < 1.2f ? 0.62f : 1;     /* wet */
                glColor3f(lerpf(r, 0.36f, m) * kk, lerpf(g, 0.50f, m) * kk, lerpf(b, 0.16f, m) * kk);
                glNormal3f(n[0] / l, n[1] / l, n[2] / l);
                glTexCoord2f(i * uv / across, (j + k) * uv * 0.5f / up);
                strip_vertex(x + cx * rx * q, wy, z + cz * rz * q);
            }
        strip_end();
    }
}

/* a leafy card facing 'n', spun by 'a': one quad of a batch that's open */
static void card(const float *p, const float *n, float a, float size, float v0)
{
    float u[3], v[3], l, c = cosf(a), s = sinf(a);
    int i, k;
    if (fabsf(n[1]) < 0.9f) {
        u[0] = -n[2]; u[1] = 0; u[2] = n[0];
    } else {
        u[0] = 1; u[1] = 0; u[2] = 0;
    }
    l = sqrtf(u[0] * u[0] + u[1] * u[1] + u[2] * u[2]);
    for (i = 0; i < 3; i++)
        u[i] /= l;
    v[0] = n[1] * u[2] - n[2] * u[1];
    v[1] = n[2] * u[0] - n[0] * u[2];
    v[2] = n[0] * u[1] - n[1] * u[0];
    for (i = 0; i < 4; i++) {
        float x = (i == 1 || i == 2) ? size : -size, y = i > 1 ? size : -size, q[3];
        for (k = 0; k < 3; k++)
            q[k] = p[k] + u[k] * (x * c - y * s) + v[k] * (x * s + y * c);
        glTexCoord2f(x > 0, y > 0 ? 1 : v0);
        glVertex3fv(q);
    }
}

/* an upright tuft: two crossed cards */
static void tuft(float x, float y, float z, float w, float h, float a)
{
    int i;
    for (i = 0; i < 2; i++) {
        float dx = cosf(a + i * 1.57f) * w, dz = sinf(a + i * 1.57f) * w;
        glTexCoord2f(0, 0);
        glVertex3f(x - dx, y, z - dz);
        glTexCoord2f(1, 0);
        glVertex3f(x + dx, y, z + dz);
        glTexCoord2f(1, 1);
        glVertex3f(x + dx, y + h, z + dz);
        glTexCoord2f(0, 1);
        glVertex3f(x - dx, y + h, z - dz);
    }
}

/* ------------------------------------------------------------ the parts */

static void all_rocks(int arg)
{
    static const float base[6][3] = {
        { 0.82f, 0.80f, 0.76f }, { 0.76f, 0.70f, 0.62f }, { 0.68f, 0.70f, 0.74f },
        { 0.86f, 0.77f, 0.66f }, { 0.64f, 0.63f, 0.60f }, { 0.78f, 0.74f, 0.69f },
    };
    int i;
    BIND(T_STONE);
    batch_begin();
    for (i = 0; i < nrocks; i++) {
        const Spot *s = &rocks[i];
        const float *c = base[i % 6];
        float y = ground(s->x, s->z), k = 1.0f + 0.12f * (frnd() - 0.5f);
        int big = s->r > 5.5f;
        if (y < -2)
            y = -2;
        lump(s->x, y + s->r * 0.16f, s->z, s->r, s->r * (0.62f + 0.22f * frnd()), s->r * (0.82f + 0.2f * frnd()),
             0.24f, 100 + i * 7, c[0] * k, c[1] * k, c[2] * k, frnd() * 0.9f, s->r * 0.22f + 1, big ? 12 : 8, big ? 6 : 4);
    }
    for (i = 0; i < nstones; i++) {
        const Spot *s = &stones[i];
        lump(s->x, ground(s->x, s->z) - 0.4f, s->z, s->r, 2.1f, s->r * 0.8f, 0.12f, 700 + i * 5, 0.80f, 0.79f, 0.75f, 0.3f, 2.5f,
             9, 4);
    }
    batch_end();
}

static void wall(float x0, float z0, float x1, float z1, float inx, float inz)
{
    float l = hypotf(x1 - x0, z1 - z0), p[4][3];
    int i, n = (int)(l / 130) + 1;
    float ox = inx * 3, oz = inz * 3;
    for (i = 0; i < n; i++) {
        float a = (float)i / n, b = (float)(i + 1) / n;
        float ax = lerpf(x0, x1, a), az = lerpf(z0, z1, a), bx = lerpf(x0, x1, b), bz = lerpf(z0, z1, b);
        float u = (b - a) * l / 56;
        BIND(T_PLASTER);
        col(1, 1, 1, 1);
#define P(k, X, Y, Z) (p[k][0] = (X), p[k][1] = (Y), p[k][2] = (Z))
        P(0, ax + ox, -3, az + oz); P(1, bx + ox, -3, bz + oz); P(2, bx + ox, WALL_H, bz + oz); P(3, ax + ox, WALL_H, az + oz);
        glBegin(GL_QUADS);
        face(p[0], p[1], p[2], p[3], u, 1);
        glEnd();
        BIND(T_ROOF);
        glBegin(GL_QUADS);
        col(1.0f, 1.0f, 1.05f, 1);
        P(0, ax + ox * 3.2f, WALL_H - 1, az + oz * 3.2f); P(1, bx + ox * 3.2f, WALL_H - 1, bz + oz * 3.2f);
        P(2, bx, WALL_H + 7, bz); P(3, ax, WALL_H + 7, az);
        face(p[0], p[1], p[2], p[3], u * 5, 1);
        P(0, bx - ox * 3.2f, WALL_H - 1, bz - oz * 3.2f); P(1, ax - ox * 3.2f, WALL_H - 1, az - oz * 3.2f);
        P(2, ax, WALL_H + 7, az); P(3, bx, WALL_H + 7, bz);
        face(p[0], p[1], p[2], p[3], u * 5, 1);
        /* under the eaves, and the ridge */
        col(0.3f, 0.3f, 0.32f, 1);
        P(0, ax + ox * 3.2f, WALL_H - 3, az + oz * 3.2f); P(1, bx + ox * 3.2f, WALL_H - 3, bz + oz * 3.2f);
        P(2, bx + ox * 3.2f, WALL_H - 1, bz + oz * 3.2f); P(3, ax + ox * 3.2f, WALL_H - 1, az + oz * 3.2f);
        face(p[0], p[1], p[2], p[3], u * 5, 0.2f);
        glEnd();
        BIND(T_STONE);
        col(0.42f, 0.44f, 0.48f, 1);
        tube6(ax, WALL_H + 7, az, bx, WALL_H + 7, bz, 1.7f, 1.7f, 6, 4);
    }
}

static void lathe(float x, float y, float z, const float (*prof)[2], int n, int sides, float spin)
{
    int i, j;
    glBegin(GL_QUADS);
    for (j = 0; j + 1 < n; j++)
        for (i = 0; i < sides; i++) {
            float a = (i + spin) * 2 * PI / sides, b = (i + 1 + spin) * 2 * PI / sides, p[4][3];
            float r0 = prof[j][0], r1 = prof[j + 1][0], y0 = y + prof[j][1], y1 = y + prof[j + 1][1];
            P(0, x + cosf(b) * r0, y0, z + sinf(b) * r0); P(1, x + cosf(a) * r0, y0, z + sinf(a) * r0);
            P(2, x + cosf(a) * r1, y1, z + sinf(a) * r1); P(3, x + cosf(b) * r1, y1, z + sinf(b) * r1);
            if (r1 < 0.01f || r0 < 0.01f) {     /* a point: lit as if it weren't quite */
                P(2, x + cosf(a) * 0.05f, y1, z + sinf(a) * 0.05f); P(3, x + cosf(b) * 0.05f, y1, z + sinf(b) * 0.05f);
            }
            face(p[0], p[1], p[2], p[3], 0.6f, 0.5f);
        }
    glEnd();
}

static void stone_lantern(int arg)
{
    static const float prof[][2] = {
        { 10, -2 }, { 10, 3 }, { 8, 4.5f }, { 4.2f, 6 }, { 3.5f, 8 }, { 3.3f, 16 }, { 3.9f, 17.5f }, { 8.2f, 20 }, { 8.2f, 22 },
        { 5.4f, 22 }, { 5.4f, 29.5f }, { 13.2f, 29 }, { 13.4f, 30.5f }, { 9, 33 }, { 4, 37 }, { 2, 38 }, { 1.6f, 39 },
        { 2.7f, 41 }, { 2.2f, 43 }, { 0, 46 },
    };
    BIND(T_STONE);
    col(0.86f, 0.85f, 0.80f, 1);
    lathe(LANTERN_X, ground(LANTERN_X, LANTERN_Z), LANTERN_Z, prof, sizeof prof / sizeof prof[0], 6, 0);
}

static void the_bridge(int arg)
{
    int i;
    BIND(T_WOOD);
    for (i = 0; i < PLANKS; i++) {
        float x0, z0, x1, z1, l, ux, uz, y = 5.8f + (i & 1) * 0.5f;
        bridge_plank(i, &x0, &z0, &x1, &z1);
        l = hypotf(x1 - x0, z1 - z0);
        ux = (x1 - x0) / l * 3.5f;
        uz = (z1 - z0) / l * 3.5f;
        col(1, 1, 1, 1);
        beam(x0 - ux, z0 - uz, x1 + ux, z1 + uz, 12, y, y + 1.7f, 2);
        col(0.62f, 0.55f, 0.48f, 1);
        tube6(x1 - uz * 1.2f, -34, z1 + ux * 1.2f, x1 - uz * 1.2f, y + 3.4f, z1 + ux * 1.2f, 1.3f, 1.2f, 6, 1);
        tube6(x1 + uz * 1.2f, -34, z1 - ux * 1.2f, x1 + uz * 1.2f, y + 3.4f, z1 - ux * 1.2f, 1.3f, 1.2f, 6, 1);
    }
}

static void the_spout(int arg)
{
    BIND(T_STALK);
    col(1.1f, 1.1f, 1.0f, 0.9f);
    tube6(-8, 19, 29, 50, 10.4f, 52, 2.6f, 2.4f, 8, 1.6f);
    col(0.06f, 0.07f, 0.03f, 1);
    tube6(49.6f, 10.5f, 51.8f, 50.3f, 10.3f, 52.1f, 1.8f, 0.1f, 8, 0.1f);
    col(0.85f, 0.75f, 0.55f, 1);
    tube6(18, ground(18, 36), 36, 29, 20, 47, 1.3f, 1.2f, 6, 0.5f);
    tube6(31, ground(31, 36), 36, 20, 20, 43, 1.3f, 1.2f, 6, 0.5f);
    tube6(-8, 0, 29, -8, 27, 29, 2, 1.8f, 6, 0.6f);
}

static void grove(int leaves)
{
    int i, k;
    unsigned s0 = 9001;
    frnd_seed(s0);
    if (leaves)
        glBegin(GL_QUADS);
    else
        batch_begin();
    for (i = 0; i < 76; i++) {
        float x = -150 + frnd() * 620, z = WALL_N - 12 - frnd() * 84, h = 92 + frnd() * 62, r = 1.8f + frnd() * 1.3f;
        float lx = (frnd() - 0.5f) * 22, lz = (frnd() - 0.3f) * 18, sh = 0.62f + 0.4f * frnd();
        if (!leaves) {
            col(0.90f, 1.0f, 0.75f, sh);
            for (k = 0; k < 2; k++) {
                float a = k / 2.0f, b = (k + 1) / 2.0f;
                tube6(x + lx * a * a, h * a - 2, z + lz * a * a, x + lx * b * b, h * b - 2, z + lz * b * b, r * (1 - a * 0.5f),
                      r * (1 - b * 0.5f), 4, 1.8f);
            }
            for (k = 0; k < 5 * 4; k++)
                frnd();
        } else {
            for (k = 0; k < 5; k++) {
                float a = 0.45f + 0.6f * frnd(), p[3], n[3], q = frnd() * 6.28f, l, t;
                p[0] = x + lx * a * a + cosf(q) * 13;
                p[1] = h * a;
                p[2] = z + lz * a * a + sinf(q) * 13;
                n[0] = cosf(q) * 0.6f; n[1] = 0.5f; n[2] = sinf(q) * 0.4f + 0.5f;
                l = sqrtf(n[0] * n[0] + n[1] * n[1] + n[2] * n[2]);
                n[0] /= l; n[1] /= l; n[2] /= l;
                t = frnd();
                l = 0.75f + 0.45f * frnd();
                frnd();
                glNormal3f(0.1f, 0.8f, 0.5f);
                col(lerpf(0.80f, 1.1f, t), 1.0f, lerpf(0.8f, 0.6f, t), l);
                card(p, n, (q - PI) * 0.15f, 15 + t * 7, 0);
            }
        }
    }
    if (leaves)
        glEnd();
    else
        batch_end();
}

static void maple(int leaves)
{
    int i;
    frnd_seed(5150);
    if (!leaves) {
        float y = ground(MAPLE_X, MAPLE_Z);
        BIND(T_WOOD);
        batch_begin();
        col(0.50f, 0.40f, 0.34f, 1);
        tube6(MAPLE_X + 2, y - 4, MAPLE_Z, MAPLE_X - 4, 24, MAPLE_Z + 3, 7, 4.6f, 9, 1);
        tube6(MAPLE_X - 4, 23, MAPLE_Z + 3, MAPLE_X - 16, 52, MAPLE_Z + 2, 4.6f, 3, 8, 1);
        tube6(MAPLE_X - 4, 23, MAPLE_Z + 3, MAPLE_X + 14, 56, MAPLE_Z + 8, 4, 2.4f, 8, 1);
        for (i = 0; i < 11; i++) {
            float a = i * 2 * PI / 11, r = 34 + 26 * frnd(), sx = i & 1 ? -16 : 14;
            tube6(MAPLE_X + sx, 50, MAPLE_Z + 4, MAPLE_X + cosf(a) * r, 64 + 22 * frnd(), MAPLE_Z + 6 + sinf(a) * r, 2, 0.6f, 5, 1);
        }
        batch_end();
        return;
    }
    glBegin(GL_QUADS);
    for (i = 0; i < 360; i++) {
        float a = frnd() * 2 * PI, s = frnd() * 1.5f - 0.35f, c, p[3], n[3], l, t, lit;
        float tier = 0.86f + 0.14f * sinf(a * 5 + 1);
        s = clampf(s, -0.35f, 1);
        c = sqrtf(1 - (s > 0 ? s * s : 0)) * (0.55f + 0.45f * sqrtf(frnd())) * tier;
        n[0] = cosf(a) * c; n[1] = s * 0.8f + 0.25f; n[2] = sinf(a) * c;
        p[0] = MAPLE_X - 6 + cosf(a) * c * 82;
        p[1] = 70 + s * 34 + 5 * sinf(a * 3);
        p[2] = MAPLE_Z + 8 + sinf(a) * c * 74;
        l = sqrtf(n[0] * n[0] + n[1] * n[1] + n[2] * n[2]);
        n[0] /= l; n[1] /= l; n[2] /= l;
        t = noise2d(88, p[0] / 22, p[2] / 22 + p[1] / 30) + 0.25f * (frnd() - 0.5f);
        lit = 0.62f + 0.45f * clampf(s + 0.3f, 0, 1) + 0.15f * frnd();
        glNormal3f(n[0] * 0.5f, 0.75f, n[2] * 0.5f);
        if (t < 0.36f)
            col(0.72f, 0.07f, 0.06f, lit);
        else if (t < 0.62f)
            col(0.92f, 0.20f, 0.07f, lit);
        else if (t < 0.80f)
            col(1.0f, 0.42f, 0.10f, lit);
        else
            col(1.0f, 0.66f, 0.18f, lit);
        n[1] += 0.5f;
        card(p, n, frnd() * 6.28f, 10.5f + frnd() * 5, 0);
    }
    glEnd();
}

static void pine(int leaves)
{
    static const float at[8][4] = {     /* dx, y, dz, radius */
        { -2, 92, 4, 17 }, { 22, 78, 12, 19 }, { -22, 72, 6, 18 }, { 6, 66, -14, 16 }, { 34, 54, 22, 17 },
        { -28, 50, 24, 17 }, { 12, 46, 34, 15 }, { -14, 86, -8, 14 },
    };
    float y = ground(PINE_X, PINE_Z);
    int i, k;
    frnd_seed(777);
    if (!leaves) {
        static const float tr[5][3] = { { 0, -3, 0 }, { 9, 22, 4 }, { 1, 44, 8 }, { 6, 68, 0 }, { -2, 90, 4 } };
        BIND(T_WOOD);
        batch_begin();
        col(0.52f, 0.36f, 0.28f, 1);
        for (i = 0; i < 4; i++)
            tube6(PINE_X + tr[i][0], y + tr[i][1], PINE_Z + tr[i][2], PINE_X + tr[i + 1][0], y + tr[i + 1][1], PINE_Z + tr[i + 1][2],
                  6 - i * 1.2f, 4.8f - i * 1.2f, 8, 1);
        for (i = 1; i < 8; i++)
            tube6(PINE_X + 4, y + at[i][1] * 0.80f, PINE_Z + 5, PINE_X + at[i][0], y + at[i][1] - 2, PINE_Z + at[i][2], 2, 0.8f, 5, 1);
        batch_end();
        return;
    }
    glBegin(GL_QUADS);
    for (i = 0; i < 8; i++)
        for (k = 0; k < 34; k++) {
            float a = frnd() * 2 * PI, r = sqrtf(frnd()), p[3], n[3], h = (1 - r * r) * 0.42f, l;
            p[0] = PINE_X + at[i][0] + cosf(a) * r * at[i][3];
            p[2] = PINE_Z + at[i][2] + sinf(a) * r * at[i][3];
            p[1] = y + at[i][1] + h * at[i][3];
            n[0] = cosf(a) * r * 0.7f; n[1] = 0.9f; n[2] = sinf(a) * r * 0.7f + 0.25f;
            l = sqrtf(n[0] * n[0] + n[1] * n[1] + n[2] * n[2]);
            n[0] /= l; n[1] /= l; n[2] /= l;
            glNormal3fv(n);
            col(0.80f, 1.0f, 0.80f, 0.55f + 0.5f * h + 0.15f * frnd());
            card(p, n, frnd() * 6.28f, 5.5f + frnd() * 2.5f, 0);
        }
    glEnd();
}

static void azaleas(int leaves)
{
    static const float bloom[4][3] = { { 0.92f, 0.20f, 0.52f }, { 1.0f, 0.55f, 0.70f }, { 0.98f, 0.36f, 0.30f }, { 1, 0.96f, 0.96f } };
    int i, j, k, b;
    batch_begin();
    for (b = 0; b < nbushes; b++) {
        const Spot *s = &bushes[b];
        float y = ground(s->x, s->z);
        const float *f = bloom[b % 4];
        int green = b % 3 == 2;
        if (!leaves) {
            lump(s->x, y, s->z, s->r * 0.86f, s->r * 0.66f, s->r * 0.86f, 0.1f, 500 + b, 0.10f, 0.20f, 0.07f, 0, 1, 8, 4);
            continue;
        }
        for (j = 3; j < 8; j++) {
            strip_begin();
            for (i = 0; i <= 18; i++)
                for (k = 1; k >= 0; k--) {
                    float th = (i % 18) * 2 * PI / 18, ph = (j + k) * PI / 16 - PI / 4 + (j + k) * 0.02f;
                    float cx, cy, cz, q, t, l;
                    if (j + k == 8)
                        ph = PI / 2;
                    cx = cosf(ph) * cosf(th); cy = sinf(ph); cz = cosf(ph) * sinf(th);
                    q = 1 + 0.20f * (fbm2d(540 + b, cx * 2.2f + 7, cz * 2.2f + cy + 7, 2) - 0.5f) * 2;
                    t = green ? 0 : clampf((noise2d(560 + b, cx * 5 + 20, cz * 5 + cy * 3 + 20) - 0.42f) * 5, 0, 1);
                    l = 0.66f + 0.4f * cy;
                    glColor3f(lerpf(0.42f, f[0], t) * l, lerpf(0.66f, f[1], t) * l, lerpf(0.24f, f[2], t) * l);
                    glNormal3f(cx * 0.8f, cy * 0.8f + 0.3f, cz * 0.8f);
                    glTexCoord2f(i / 18.0f * 3, (j + k) / 8.0f * 1.4f);
                    strip_vertex(s->x + cx * s->r * q, y + cy * s->r * 0.78f * q, s->z + cz * s->r * q);
                }
            strip_end();
        }
    }
    batch_end();
}

static void small_plants(int arg)
{
    int i, k, n;
    frnd_seed(2468);
    BIND(T_GRASS);
    glBegin(GL_QUADS);
    glNormal3f(0, 1, 0);
    for (n = 0, k = 0; n < 300 && k < 9000; k++) {
        float x = WX0 + 20 + frnd() * (WSIZE - 40), z = WZ0 + 30 + frnd() * (WSIZE - 60), d = pond_sdf(x, z), l;
        int bank = d > -20;
        if (d > -2.5f || gravel_sdf(x, z) > -3 || (!bank && frnd() > 0.12f))
            continue;
        l = 0.62f + 0.35f * frnd();
        col(l, l, l * 0.9f, 1);
        tuft(x, ground(x, z) - 0.4f, z, 3.5f + frnd() * 2.5f, 3.5f + frnd() * (bank ? 6 : 4), frnd() * 3);
        n++;
    }
    glEnd();
    for (i = 0; i < nirises; i++) {     /* blades, then flowers */
        float x = irises[i].x, z = irises[i].z, y = ground(x, z);
        if (y < -3)
            y = -3;
        BIND(T_GRASS);
        glBegin(GL_QUADS);
        for (k = 0; k < 4; k++) {
            col(0.75f, 1.0f, 0.95f, 0.9f);
            tuft(x + (frnd() - 0.5f) * 7, y, z + (frnd() - 0.5f) * 7, 5, 15 + frnd() * 6, frnd() * 3);
        }
        glEnd();
        BIND(T_LEAF);
        glBegin(GL_QUADS);
        for (k = 0; k < 5; k++) {
            float p[3], nn[3], q = frnd() * 6.28f;
            p[0] = x + cosf(q) * 4.5f;
            p[1] = y + 14 + frnd() * 6;
            p[2] = z + sinf(q) * 4.5f;
            nn[0] = cosf(q) * 0.4f; nn[1] = 0.8f; nn[2] = sinf(q) * 0.4f + 0.2f;
            col(0.50f, 0.30f, 0.90f, 1);
            card(p, nn, q, 3.0f, 0);
            p[1] += 0.4f;
            col(1.0f, 0.86f, 0.25f, 1);
            card(p, nn, q, 0.8f, 0);
        }
        glEnd();
    }
}

static void beyond(int arg)
{
    int i;
    float p[4][3];
    /* the dark between the bamboo */
    BIND(T_BUSH);
    col(0.07f, 0.12f, 0.06f, 1);
    glNormal3f(0, 1, 0.3f);
    P(0, -420, -4, WALL_N - 104); P(1, 740, -4, WALL_N - 104); P(2, 740, 92, WALL_N - 104); P(3, -420, 92, WALL_N - 104);
    glDisable(GL_TEXTURE_2D);
    glBegin(GL_QUADS);
    glNormal3f(0, 1, 0);
    col(0.05f, 0.09f, 0.04f, 1);
    glVertex3fv(p[0]);
    glVertex3fv(p[1]);
    col(0.16f, 0.26f, 0.10f, 1);
    glVertex3fv(p[2]);
    glVertex3fv(p[3]);
    glEnd();
    /* the ground outside */
    col(0.13f, 0.20f, 0.08f, 1);
    glBegin(GL_QUADS);
    glVertex3f(-900, -2.5f, -900); glVertex3f(-900, -2.5f, WALL_N + 2); glVertex3f(1200, -2.5f, WALL_N + 2); glVertex3f(1200, -2.5f, -900);
    glVertex3f(-900, -2.5f, WALL_N); glVertex3f(-900, -2.5f, 900); glVertex3f(WX0 + 4, -2.5f, 900); glVertex3f(WX0 + 4, -2.5f, WALL_N);
    glVertex3f(WX0 + WSIZE - 4, -2.5f, WALL_N); glVertex3f(WX0 + WSIZE - 4, -2.5f, 900); glVertex3f(1200, -2.5f, 900); glVertex3f(1200, -2.5f, WALL_N);
    glVertex3f(WX0, -2.5f, WZ0 + WSIZE - 4); glVertex3f(WX0, -2.5f, 900); glVertex3f(WX0 + WSIZE, -2.5f, 900); glVertex3f(WX0 + WSIZE, -2.5f, WZ0 + WSIZE - 4);
    glEnd();
    glEnable(GL_TEXTURE_2D);
    /* trees over the side walls */
    BIND(T_STONE);
    batch_begin();
    for (i = 0; i < 14; i++) {
        int e = i & 1;
        float z = -110 + (i / 2) * 85, x = e ? WALL_E + 50 : WALL_W - 50, r = 44 + 16 * noise2d(5, i * 1.3f, 0);
        lump(x, 34, z, r, 52, r, 0.35f, 40 + i, 0.20f + 0.06f * e, 0.36f, 0.12f, 0.5f, 3, 12, 8);
    }
    batch_end();
    /* where the stream goes under the stones */
    glDisable(GL_TEXTURE_2D);
    glDisable(GL_LIGHTING);
    glColor3f(0.012f, 0.03f, 0.03f);
    glBegin(GL_QUADS);
    glVertex3f(317, -40, 232); glVertex3f(317, -40, 184); glVertex3f(317, 1.2f, 186); glVertex3f(317, 1.2f, 230);
    glEnd();
    glEnable(GL_LIGHTING);
    glEnable(GL_TEXTURE_2D);
}

static void walls(int arg)
{
    (void)arg;
    wall(WALL_W, WALL_N, WALL_E, WALL_N, 0, 1);
    wall(WALL_W, 440, WALL_W, WALL_N, 1, 0);
    wall(WALL_E, WALL_N, WALL_E, 440, -1, 0);
}

/* roughly from the front to the back */
enum { MIRRORED = 1, LEAVES = 2, WET = 4 };       /* WET: to be seen from under water */
static struct { void (*make)(int); int arg, tex, how; const char *name; GLuint list; } part[] = {
    { the_bridge, 0, T_WOOD, MIRRORED | WET, "bridge" },
    { all_rocks, 0, T_STONE, MIRRORED | WET, "rocks" },
    { stone_lantern, 0, T_STONE, MIRRORED, "lantern" },
    { the_spout, 0, T_STALK, MIRRORED, "spout" },
    { azaleas, 0, T_STONE, 0, "azalea hearts" },
    { maple, 0, T_WOOD, MIRRORED, "maple" },
    { pine, 0, T_WOOD, MIRRORED, "pine" },
    { walls, 0, T_PLASTER, MIRRORED, "walls" },
    { grove, 0, T_STALK, MIRRORED, "bamboo" },
    { beyond, 0, T_STONE, MIRRORED | WET, "beyond" },
    { azaleas, 1, T_BUSH, MIRRORED | LEAVES, "azaleas" },
    { maple, 1, T_LEAVES, MIRRORED | LEAVES, "maple leaves" },
    { pine, 1, T_NEEDLES, MIRRORED | LEAVES, "needles" },
    { small_plants, 0, T_GRASS, LEAVES, "small plants" },
    { grove, 1, T_BAMBOO, MIRRORED | LEAVES, "bamboo leaves" },
};
#define PARTS ((int)(sizeof part / sizeof part[0]))

void garden_init(void)
{
    int i, j;
    for (i = 0; i < PARTS; i++) {
        part[i].list = glGenLists(1);
        glNewList(part[i].list, GL_COMPILE);
        frnd_seed(1122);
        if (part[i].tex)
            BIND(part[i].tex);
        part[i].make(part[i].arg);
        glEndList();
    }

    flower = glGenLists(1);             /* a water lily, one unit across */
    glNewList(flower, GL_COMPILE);
    for (j = 0; j < 3; j++) {
        int n = 10 - j * 2;
        float len = 1 - j * 0.24f, up = 0.16f + j * 0.28f, w = 0.24f;
        for (i = 0; i < n; i++) {
            float a = (i + j * 0.5f) * 2 * PI / n, c = cosf(a), s = sinf(a), k = 0.82f + 0.09f * j;
            glBegin(GL_TRIANGLE_FAN);
            glColor3f(1.0f * k, 0.50f * k, 0.66f * k);
            glVertex3f(0, 0.05f + j * 0.06f, 0);
            glColor3f(1.0f * k, 0.72f * k, 0.82f * k);
            glVertex3f((c * 0.55f - s * w) * len, up * 0.6f, (s * 0.55f + c * w) * len);
            glColor3f(1, 0.95f, 0.97f);
            glVertex3f(c * len, up, s * len);
            glColor3f(1.0f * k, 0.72f * k, 0.82f * k);
            glVertex3f((c * 0.55f + s * w) * len, up * 0.6f, (s * 0.55f - c * w) * len);
            glEnd();
        }
    }
    glColor3f(1.0f, 0.82f, 0.25f);
    glBegin(GL_TRIANGLE_FAN);
    glVertex3f(0, 0.42f, 0);
    for (i = 0; i <= 8; i++)
        glVertex3f(cosf(i * PI / 4) * 0.20f, 0.36f, -sinf(i * PI / 4) * 0.20f);
    glEnd();
    glEndList();
}

/* lit by GL_LIGHT0, which main.c has set to the sun */
void garden_draw(int mirrored)
{
    int i;
    glEnable(GL_LIGHTING);
    glEnable(GL_COLOR_MATERIAL);
    glDisable(GL_CULL_FACE);
    glAlphaFunc(GL_GREATER, 0.5f);
    for (i = 0; i < PARTS; i++) {
        if ((mirrored && !(part[i].how & MIRRORED)) || (submerged && !(part[i].how & WET)))
            continue;
        if (part[i].how & LEAVES)
            glEnable(GL_ALPHA_TEST);
        glCallList(part[i].list);
#ifdef PROF
        {
            extern double prof_clock(void);
            static double sum[2][32], last;
            static int n[2][32];
            double t;
            glFinish();
            t = prof_clock();
            if (i)
                sum[mirrored][i] += t - last;
            last = t;
            if (++n[mirrored][i] == 60)
                fprintf(stderr, "    %6.2f %s\n", sum[mirrored][i] / 60 * 1000, part[i].name);
        }
#endif
    }
    glDisable(GL_ALPHA_TEST);
    glEnable(GL_CULL_FACE);
    glDisable(GL_LIGHTING);
    glDisable(GL_COLOR_MATERIAL);
}

/* ------------------------------------------------------------ afloat */

static void light3(float r, float g, float b, float k)
{
    glColor3f(clampf(r * k * (mood.amb[0] * 0.7f + mood.sun[0] * 0.6f), 0, 1),
              clampf(g * k * (mood.amb[1] * 0.7f + mood.sun[1] * 0.6f), 0, 1),
              clampf(b * k * (mood.amb[2] * 0.7f + mood.sun[2] * 0.6f), 0, 1));
}

void pads_draw(void)
{
    static const float tint[4][3] = { { 0.46f, 0.66f, 0.20f }, { 0.30f, 0.56f, 0.24f }, { 0.58f, 0.62f, 0.18f }, { 0.58f, 0.38f, 0.22f } };
    int i, k;
    glDisable(GL_CULL_FACE);
    glEnable(GL_ALPHA_TEST);
    glAlphaFunc(GL_GREATER, 0.5f);
    BIND(T_PAD);
    for (i = 0; i < npads; i++) {
        const Spot *p = &pads[i];
        const float *t = tint[i % 7 == 0 ? 3 : i % 4];
        float a = i * 2.4f + 0.06f * sinf(now * 0.3f + i), sx, sz, y = water_y(p->x, p->z) + 0.7f + (i % 3) * 0.15f;
        float x = p->x + 0.8f * sinf(now * 0.21f + i * 2), z = p->z + 0.8f * cosf(now * 0.17f + i), r = p->r * 1.06f;
        water_slope(x, z, &sx, &sz);
        light3(t[0], t[1], t[2], submerged ? 0.5f : 1.05f);
        glBegin(GL_TRIANGLE_FAN);
        glTexCoord2f(0.5f, 0.5f);
        glVertex3f(x, y - 0.2f, z);
        for (k = 0; k <= 8; k++) {      /* dished a little, tilting with the ripples */
            float c = cosf(k * PI / 4), s = sinf(k * PI / 4), ca = cosf(k * PI / 4 + a), sa = sinf(k * PI / 4 + a);
            float q = 1.0824f;
            glTexCoord2f(0.5f + c * 0.5f * q * 0.985f, 0.5f + s * 0.5f * q * 0.985f);
            glVertex3f(x + ca * r * q, y + 0.35f + (sx * ca + sz * sa) * r * 0.8f, z + sa * r * q);
        }
        glEnd();
    }
    glDisable(GL_ALPHA_TEST);
    if (!submerged) {
        static const int on[5] = { 1, 6, 9, 13, 16 };
        glDisable(GL_TEXTURE_2D);
        for (k = 0; k < 5; k++) {
            const Spot *p = &pads[on[k]];
            float l = clampf(mood.amb[1] * 0.8f + mood.sun[1] * 0.55f, 0, 1);
            glPushMatrix();
            glTranslatef(p->x + p->r * 0.25f, water_y(p->x, p->z) + 1.1f, p->z - p->r * 0.2f);
            glScalef(5.2f, 5.2f, 5.2f);
            glEnable(GL_COLOR_MATERIAL);
            /* night closes in on their colours too */
            {
                float a[4], z[4] = { 0, 0, 0, 1 };
                a[0] = l; a[1] = l; a[2] = clampf(mood.amb[2] * 0.8f + mood.sun[2] * 0.55f, 0, 1); a[3] = 1;
                glEnable(GL_LIGHTING);
                glLightfv(GL_LIGHT0, GL_DIFFUSE, z);
                glLightModelfv(GL_LIGHT_MODEL_AMBIENT, a);
            }
            glCallList(flower);
            glDisable(GL_LIGHTING);
            glDisable(GL_COLOR_MATERIAL);
            glPopMatrix();
        }
        glEnable(GL_TEXTURE_2D);
    }
    glEnable(GL_CULL_FACE);
}

void weeds_draw(void)
{
    static const float clump[6][3] = { { 118, 190, 9 }, { 212, 96, 8 }, { 64, 120, 7 }, { 250, 178, 5 }, { 168, 60, 7 }, { 150, 150, 6 } };
    int i, j, k;
    unsigned chance = frnd_seed(31);
    glDisable(GL_TEXTURE_2D);
    glDisable(GL_CULL_FACE);
    for (i = 0; i < 6; i++)
        for (j = 0; j < (int)clump[i][2]; j++) {
            float x = clump[i][0] + (frnd() - 0.5f) * 13, z = clump[i][1] + (frnd() - 0.5f) * 13, y = floor_y(x, z);
            float h = (6 - y) * (0.45f + 0.30f * frnd()), ph = frnd() * 6.28f, w = 0.8f + frnd() * 0.5f;
            glBegin(GL_TRIANGLE_STRIP);
            for (k = 0; k <= 6; k++) {
                float t = k / 6.0f, s = t * t * 7, a = now * 0.8f + ph + t * 2.5f;
                float px = x + sinf(a) * s, pz = z + cosf(a * 0.8f) * s, ww = w * (1 - t * 0.85f) * (1 + 0.5f * (k & 1));
                float d = clampf(-(y + h * t) / POND_DEEP, 0, 1), l = expf(-0.8f * d);
                light3(0.20f * l, (0.30f + 0.26f * t) * l, 0.14f * l, 1);
                glVertex3f(px - ww, y + h * t, pz);
                glVertex3f(px + ww, y + h * t, pz + 0.5f);
            }
            glEnd();
        }
    frnd_seed(chance);
    glEnable(GL_CULL_FACE);
    glEnable(GL_TEXTURE_2D);
}

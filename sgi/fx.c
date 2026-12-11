/* Small things that move: leaves and petals, food, dragonflies, the
 * spout's drops, rain; at night paper lanterns and fireflies; and under
 * water, sunbeams. */
#include <stdlib.h>
#include "koigl.h"

/* ------------------------------------------------------------ paper lanterns */

#define NLAMP 5
static struct { float x, z, ang, vx, vz; } lamp[NLAMP];
#define NFIRE 42
static struct { float x, y, z, a, ph, rate; } fire[NFIRE];

void fx_init(void)
{
    static const float at[NLAMP][2] = { { 110, 120 }, { 170, 96 }, { 196, 190 }, { 140, 165 }, { 78, 140 } };
    int i;
    for (i = 0; i < NLAMP; i++) {
        lamp[i].x = at[i][0];
        lamp[i].z = at[i][1];
        lamp[i].ang = frnd() * 6;
    }
    for (i = 0; i < NFIRE; i++) {
        fire[i].x = frnd() * 340 - 10;
        fire[i].z = frnd() * 320 - 30;
        fire[i].y = 6 + frnd() * 30;
        fire[i].a = frnd() * 6.28f;
        fire[i].ph = frnd() * 6.28f;
        fire[i].rate = 0.7f + frnd() * 0.9f;
    }
}

void fx_tick(void)
{
    int i, j;
    if (mood.glow < 0.02f)
        return;
    for (i = 0; i < NLAMP; i++) {
        /* round the pond with the leaves, off the banks and each other */
        float dx = lamp[i].x - 150, dz = lamp[i].z - 126, r = hypotf(dx, dz) + 1, sx, sz, d;
        water_slope(lamp[i].x, lamp[i].z, &sx, &sz);
        lamp[i].vx = lamp[i].vx * 0.97f + (-dz / r * 0.0013f) - sx * 0.02f;
        lamp[i].vz = lamp[i].vz * 0.97f + (dx / r * 0.0013f) - sz * 0.02f;
        d = pond_sdf(lamp[i].x, lamp[i].z);
        if (d < 26) {
            float gx = pond_sdf(lamp[i].x + 3, lamp[i].z) - d, gz = pond_sdf(lamp[i].x, lamp[i].z + 3) - d;
            lamp[i].vx += gx * 0.0016f;
            lamp[i].vz += gz * 0.0016f;
        }
        for (j = 0; j < NLAMP; j++)
            if (j != i) {
                float ax = lamp[i].x - lamp[j].x, az = lamp[i].z - lamp[j].z, q = ax * ax + az * az;
                if (q < 900) {
                    lamp[i].vx += ax / (q + 20) * 0.02f;
                    lamp[i].vz += az / (q + 20) * 0.02f;
                }
            }
        lamp[i].x += lamp[i].vx;
        lamp[i].z += lamp[i].vz;
        lamp[i].ang += 0.0016f;
    }
    for (i = 0; i < NFIRE; i++) {
        fire[i].a += (frnd() - 0.5f) * 0.35f;
        fire[i].x += cosf(fire[i].a) * 0.16f;
        fire[i].z += sinf(fire[i].a) * 0.16f;
        fire[i].y += (frnd() - 0.5f) * 0.25f + (16 - fire[i].y) * 0.002f;
        if (fire[i].x < -60 || fire[i].x > 390 || fire[i].z < -60 || fire[i].z > 330)
            fire[i].a = atan2f(126 - fire[i].z, 150 - fire[i].x);
        if (fire[i].y < 4)
            fire[i].y = 4;
    }
}

/* a glow that faces the eye */
static void glow(float x, float y, float z, float size, float r, float g, float b, float a)
{
    int i;
    glColor4f(r, g, b, a);
    for (i = 0; i < 4; i++) {
        float sx = (i == 1 || i == 2) ? size : -size, sy = i > 1 ? size : -size;
        glTexCoord2f(sx > 0, sy > 0);
        glVertex3f(x + eyeright[0] * sx + eyeup[0] * sy, y + eyeright[1] * sx + eyeup[1] * sy,
                   z + eyeright[2] * sx + eyeup[2] * sy);
    }
}

/* a glow laid flat */
static void pool(float x, float y, float z, float size, float r, float g, float b, float a)
{
    glColor4f(r, g, b, a);
    glTexCoord2f(0, 0); glVertex3f(x - size, y, z - size);
    glTexCoord2f(0, 1); glVertex3f(x - size, y, z + size);
    glTexCoord2f(1, 1); glVertex3f(x + size, y, z + size);
    glTexCoord2f(1, 0); glVertex3f(x + size, y, z - size);
}

static float flicker(int i)
{
    return 0.86f + 0.09f * sinf(now * 7.3f + i * 2.1f) + 0.05f * sinf(now * 17.0f + i * 5);
}

void fx_night(int mirrored)
{
    float g = mood.glow, rise = smoothf(g * 1.6f);
    int i, k;
    if (g < 0.03f)
        return;
    glDisable(GL_CULL_FACE);
    BIND(T_PAPER);
    for (i = 0; i < NLAMP; i++) {
        float y = (mirrored ? 0 : water_y(lamp[i].x, lamp[i].z)) - 12 * (1 - rise), f = flicker(i) * lerpf(0.45f, 1, g);
        float s = 4.3f, h = 10.5f, p[4][2], tilt = 0.03f * sinf(now * 0.9f + i);
        for (k = 0; k < 4; k++) {
            float a = lamp[i].ang + k * PI / 2;
            p[k][0] = cosf(a) * s * 1.414f;
            p[k][1] = sinf(a) * s * 1.414f;
        }
        for (k = 0; k < 4; k++) {
            int q = (k + 1) & 3;
            float l = f * (k & 1 ? 0.92f : 1);
            glColor3f(l, l * 0.96f, l * 0.9f);
            glBegin(GL_QUADS);
            glTexCoord2f(0, 0); glVertex3f(lamp[i].x + p[k][0], y + 0.8f, lamp[i].z + p[k][1]);
            glTexCoord2f(1, 0); glVertex3f(lamp[i].x + p[q][0], y + 0.8f, lamp[i].z + p[q][1]);
            glTexCoord2f(1, 1); glVertex3f(lamp[i].x + p[q][0] + tilt * h, y + h, lamp[i].z + p[q][1]);
            glTexCoord2f(0, 1); glVertex3f(lamp[i].x + p[k][0] + tilt * h, y + h, lamp[i].z + p[k][1]);
            glEnd();
        }
        /* its raft, and the light within seen from above */
        glDisable(GL_TEXTURE_2D);
        glBegin(GL_QUADS);
        glColor3f(0.16f * f, 0.10f * f, 0.05f * f);
        for (k = 0; k < 4; k++)
            glVertex3f(lamp[i].x + p[k][0] * 1.35f, y + 0.7f, lamp[i].z + p[k][1] * 1.35f);
        glColor3f(1.0f * f, 0.72f * f, 0.36f * f);
        for (k = 0; k < 4; k++)
            glVertex3f(lamp[i].x + p[k][0] * 0.96f + tilt * h, y + h * 0.5f, lamp[i].z + p[k][1] * 0.96f);
        glEnd();
        glEnable(GL_TEXTURE_2D);
    }
    glEnable(GL_BLEND);
    glBlendFunc(GL_SRC_ALPHA, GL_ONE);
    glDepthMask(GL_FALSE);
    BIND(T_GLOW);
    glBegin(GL_QUADS);
    for (i = 0; i < NLAMP; i++)
        glow(lamp[i].x, 7 - 10 * (1 - rise), lamp[i].z, 30, 1.0f, 0.55f, 0.20f, 0.42f * g * flicker(i));
    {   /* the stone lantern's windows */
        float y = terrain_y(LANTERN_X, LANTERN_Z) + 25.5f, f = flicker(9) * g;
        for (i = 0; i < 6; i++) {
            float a = (i + 0.5f) * PI / 3, x = LANTERN_X + cosf(a) * 4.9f, z = LANTERN_Z + sinf(a) * 4.9f;
            float tx = -sinf(a) * 1.8f, tz = cosf(a) * 1.8f;
            glColor4f(1, 0.80f, 0.42f, f);
            glTexCoord2f(0.5f, 0.5f);
            glVertex3f(x - tx, y - 2.4f, z - tz); glVertex3f(x + tx, y - 2.4f, z + tz);
            glVertex3f(x + tx, y + 2.4f, z + tz); glVertex3f(x - tx, y + 2.4f, z - tz);
        }
        glow(LANTERN_X, y, LANTERN_Z + 3, 44, 1.0f, 0.58f, 0.22f, 0.55f * f);
    }
    for (i = 0; i < NFIRE; i++) {       /* fireflies: a slow pulse, each to its own time */
        float p = sinf(now * fire[i].rate + fire[i].ph);
        p = smoothf(p * 1.6f) * g;
        if (p > 0.01f) {
            glow(fire[i].x, fire[i].y, fire[i].z, 4.2f, 0.75f, 1.0f, 0.30f, 0.75f * p);
            glow(fire[i].x, fire[i].y, fire[i].z, 0.9f, 1.0f, 1.0f, 0.7f, p);
        }
    }
    glEnd();
    glDepthMask(GL_TRUE);
    glDisable(GL_BLEND);
    glEnable(GL_CULL_FACE);
}

/* lantern light lying on the water and the grass */
void fx_glows_on_water(void)
{
    float g = mood.glow;
    int i, j;
    if (g < 0.03f)
        return;
    glEnable(GL_BLEND);
    glBlendFunc(GL_SRC_ALPHA, GL_ONE);
    glDepthMask(GL_FALSE);
    glDisable(GL_CULL_FACE);
    BIND(T_GLOW);
    glBegin(GL_QUADS);
    for (i = 0; i < NLAMP; i++)
        pool(lamp[i].x, 0.4f, lamp[i].z, 44, 1.0f, 0.46f, 0.14f, 0.34f * g * flicker(i));
    glEnd();
    /* on the moss: a patch that follows the ground */
    for (j = 0; j < 6; j++) {
        glBegin(GL_TRIANGLE_STRIP);
        for (i = 0; i <= 6; i++) {
            int k;
            for (k = 0; k < 2; k++) {
                float u = i / 6.0f, v = (j + k) / 6.0f, x = LANTERN_X + (u - 0.5f) * 100, z = LANTERN_Z + (v - 0.5f) * 100;
                float y = floor_y(x, z);
                glColor4f(1.0f, 0.52f, 0.20f, 0.50f * g * flicker(9));
                glTexCoord2f(u, v);
                glVertex3f(x, (y < 0 ? 0.2f : y) + 0.9f, z);
            }
        }
        glEnd();
    }
    glEnable(GL_CULL_FACE);
    glDepthMask(GL_TRUE);
    glDisable(GL_BLEND);
}

/* ------------------------------------------------------------ leaves, food */

static void lit(float r, float g, float b, float a)
{
    glColor4f(clampf(r * (mood.amb[0] * 0.7f + mood.sun[0] * 0.65f), 0, 1),
              clampf(g * (mood.amb[1] * 0.7f + mood.sun[1] * 0.65f), 0, 1),
              clampf(b * (mood.amb[2] * 0.7f + mood.sun[2] * 0.65f), 0, 1), a);
}

void fx_floats(float a)
{
    static const float leafc[3][3] = { { 0.86f, 0.10f, 0.07f }, { 0.98f, 0.38f, 0.09f }, { 1.0f, 0.70f, 0.18f } };
    Float3 f[FLOATS];
    int n = life_floats(f, FLOATS), i, k;
    (void)a;
    glDisable(GL_CULL_FACE);
    glEnable(GL_ALPHA_TEST);
    glAlphaFunc(GL_GREATER, 0.4f);
    for (i = 0; i < n; i++) {
        float x = f[i].x, z = f[i].z, y = f[i].y > 0 ? f[i].y + 0.5f : water_y(x, z) + 0.55f;
        float u[3] = { 1, 0, 0 }, v[3] = { 0, 0, 1 }, s = 4.6f;
        if (f[i].kind == PELLET) {
            glDisable(GL_TEXTURE_2D);
            lit(0.62f, 0.40f, 0.20f, 1);
            glBegin(GL_TRIANGLE_FAN);
            glVertex3f(x, y + 1.1f, z);
            for (k = 0; k <= 6; k++)
                glVertex3f(x + cosf(k * PI / 3) * 1.1f, y, z - sinf(k * PI / 3) * 1.1f);
            glEnd();
            glEnable(GL_TEXTURE_2D);
            continue;
        }
        {   /* spun flat on the water, tumbling in the air */
            float c = cosf(f[i].ang), q = sinf(f[i].ang), t = f[i].y > 0 ? sinf(f[i].y * 0.45f + i) * 1.1f : 0;
            u[0] = c; u[2] = q;
            u[1] = f[i].y > 0 ? sinf(f[i].y * 0.33f + i * 2) * 0.8f : 0;
            v[0] = -q * cosf(t); v[2] = c * cosf(t); v[1] = sinf(t);
        }
        if (f[i].kind == PETAL) {
            glDisable(GL_TEXTURE_2D);
            lit(1.0f, 0.76f, 0.85f, 1);
            s = 2.0f;
            glBegin(GL_TRIANGLE_FAN);
            for (k = 0; k < 8; k++) {
                float cx = cosf(k * PI / 4) * s, cz = sinf(k * PI / 4) * s * 0.65f;
                glVertex3f(x + u[0] * cx + v[0] * cz, y + u[1] * cx + v[1] * cz + 0.12f * cx * cx, z + u[2] * cx + v[2] * cz);
            }
            glEnd();
            glEnable(GL_TEXTURE_2D);
            continue;
        }
        BIND(T_LEAF);
        k = f[i].tex % 3;
        lit(leafc[k][0], leafc[k][1], leafc[k][2], 1);
        if (f[i].fade)
            s *= 0.75f;
        glBegin(GL_QUADS);
        for (k = 0; k < 4; k++) {
            float cx = (k == 1 || k == 2) ? s : -s, cz = k > 1 ? s : -s;
            glTexCoord2f(cx > 0, cz > 0);
            glVertex3f(x + u[0] * cx + v[0] * cz, y + u[1] * cx + v[1] * cz, z + u[2] * cx + v[2] * cz);
        }
        glEnd();
    }
    glDisable(GL_ALPHA_TEST);
    /* a drop from the spout, timed to land as the simulation's ripple starts */
    {
        float t = life_drip() / 24.0f;
        if (t < 1 && !submerged) {
            float q = 1 - t;
            glDisable(GL_TEXTURE_2D);
            glEnable(GL_BLEND);
            glBlendFunc(GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA);
            glColor4f(0.85f, 0.95f, 1.0f, 0.85f);
            glPointSize(3);
            glEnable(GL_POINT_SMOOTH);
            glBegin(GL_POINTS);
            glVertex3f(50.5f + 2.5f * q, 8.5f * (1 - q * q), 52.2f + 5.8f * q);
            glEnd();
            glDisable(GL_POINT_SMOOTH);
            glPointSize(1);
            glDisable(GL_BLEND);
            glEnable(GL_TEXTURE_2D);
        }
    }
    glEnable(GL_CULL_FACE);
}

/* ------------------------------------------------------------ dragonflies */

void fx_flies(float a)
{
    Fly3 f;
    int i, j, k;
    glDisable(GL_CULL_FACE);
    for (i = 0; i < FLIES; i++) {
        float c, s, beat;
        if (!flies_get(i, a, &f))
            continue;
        c = cosf(f.heading);
        s = sinf(f.heading);
#define AT(u, v, h) (f.x + c * (u) - s * (v)), (f.y + (h)), (f.z + s * (u) + c * (v))
        glDisable(GL_TEXTURE_2D);
        {   /* tail to head: a tapering square bar, striped */
            static const float bar[8][2] = { { -9.5f, 0.35f }, { -6.5f, 0.5f }, { -3.5f, 0.5f }, { -0.5f, 0.65f },
                                             { 0.8f, 1.25f }, { 3.4f, 1.3f }, { 4.2f, 0.8f }, { 5.6f, 1.2f } };
            for (k = 0; k < 4; k++) {
                glBegin(GL_QUAD_STRIP);
                for (j = 0; j < 8; j++) {
                    static const float cor[5][2] = { { 1, 0 }, { 0, 1 }, { -1, 0 }, { 0, -1 }, { 1, 0 } };
                    float w = bar[j][1], d = k == 0 || k == 1 ? 1 : 0.6f, sag = j < 4 ? -0.4f + j * 0.1f : 0;
                    if (j >= 6)
                        lit(0.62f * d, 0.10f * d, 0.06f * d, 1);
                    else
                        lit((j & 1 ? 0.95f : 0.80f) * d, (j & 1 ? 0.22f : 0.08f) * d, 0.06f * d, 1);
                    glVertex3f(AT(bar[j][0], cor[k][0] * w, cor[k][1] * w + sag));
                    glVertex3f(AT(bar[j][0], cor[k + 1][0] * w, cor[k + 1][1] * w + sag));
                }
                glEnd();
            }
        }
        glEnable(GL_TEXTURE_2D);
        BIND(T_WING);
        glEnable(GL_BLEND);
        glBlendFunc(GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA);
        glDepthMask(GL_FALSE);
        beat = f.perched ? -0.10f : sinf(now * 130 + i) * 0.55f;
        lit(1, 1, 1, f.perched ? 1 : 0.8f);
        glBegin(GL_QUADS);
        for (k = 0; k < 4; k++) {
            float sd = k & 1 ? -1 : 1, root = k < 2 ? 2.6f : 0.9f, sw = k < 2 ? 1.0f : -1.6f, len = k < 2 ? 9.5f : 8.8f;
            float up = len * (k < 2 ? beat : -beat) * 0.8f;
            glTexCoord2f(0, 0); glVertex3f(AT(root + 1.1f, sd * 0.7f, 0.7f));
            glTexCoord2f(1, 0); glVertex3f(AT(root + 1.5f + sw, sd * len, 0.7f + up));
            glTexCoord2f(1, 1); glVertex3f(AT(root - 1.5f + sw, sd * len, 0.7f + up));
            glTexCoord2f(0, 1); glVertex3f(AT(root - 1.1f, sd * 0.7f, 0.7f));
        }
        glEnd();
        glDepthMask(GL_TRUE);
        glDisable(GL_BLEND);
    }
    glEnable(GL_CULL_FACE);
}

/* ------------------------------------------------------------ weather */

void fx_rain(void)
{
    static float drop[420][4];
    static int made;
    int i, n = (int)(420 * rain);
    unsigned chance;
    if (n < 4)
        return;
    if (!made) {
        chance = frnd_seed(99);
        for (i = 0; i < 420; i++) {
            drop[i][0] = frnd();
            drop[i][1] = frnd();
            drop[i][2] = frnd();
            drop[i][3] = 0.85f + 0.3f * frnd();
        }
        frnd_seed(chance);
        made = 1;
    }
    glDisable(GL_TEXTURE_2D);
    glEnable(GL_BLEND);
    glBlendFunc(GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA);
    glDepthMask(GL_FALSE);
    glBegin(GL_LINES);
    for (i = 0; i < n; i++) {
        /* a box of rain that goes where the eye looks */
        float t = drop[i][1] - now * 1.7f * drop[i][3], y, x, z, d;
        t -= floorf(t);
        y = t * 190;
        d = 60 + 330 * drop[i][2];
        x = eye[0] + eyedir[0] * d * 0.9f + (drop[i][0] - 0.5f) * 420;
        z = eye[2] + eyedir[2] * d * 1.1f + (drop[i][3] - 1) * 400;
        glColor4f(mood.horizon[0] * 1.2f, mood.horizon[1] * 1.2f, mood.horizon[2] * 1.25f, 0.55f);
        glVertex3f(x, y, z);
        glColor4f(mood.horizon[0], mood.horizon[1], mood.horizon[2], 0.03f);
        glVertex3f(x - 0.7f, y + 13, z);
    }
    glEnd();
    glDepthMask(GL_TRUE);
    glDisable(GL_BLEND);
    glEnable(GL_TEXTURE_2D);
}

/* ------------------------------------------------------------ under water */

void fx_rays(void)
{
    int i;
    float str = mood.caustic * 0.16f;
    if (str < 0.01f)
        return;
    glEnable(GL_BLEND);
    glBlendFunc(GL_SRC_ALPHA, GL_ONE);
    glDepthMask(GL_FALSE);
    glDisable(GL_CULL_FACE);
    glDisable(GL_FOG);
    BIND(T_RAY);
    glBegin(GL_QUADS);
    for (i = 0; i < 26; i++) {          /* shafts slanting down along the sun */
        float p = now * 0.07f + i * 0.618f, q = p - floorf(p), a = sinf(q * PI);
        float x = 50 + 220 * (i * 0.381f - floorf(i * 0.381f)) + sinf(now * 0.2f + i) * 5;
        float z = 50 + 150 * (i * 0.723f - floorf(i * 0.723f)), w = 4 + 8 * (i * 0.27f - floorf(i * 0.27f));
        float bx = x - SUN_X / SUN_Y * 34, bz = z - SUN_Z / SUN_Y * 34, dx = eyeright[0] * w, dz = eyeright[2] * w, d;
        d = hypotf(x - eye[0], z - eye[2]);
        a *= smoothf(d / 45) * (1 - smoothf((d - 90) / 130));
        glColor4f(mood.sun[0] * 0.75f, mood.sun[1], mood.sun[2] * 0.92f, str * a);
        glTexCoord2f(0, 1); glVertex3f(x - dx, 0, z - dz);
        glTexCoord2f(1, 1); glVertex3f(x + dx, 0, z + dz);
        glTexCoord2f(1, 0); glVertex3f(bx + dx * 1.5f, -40, bz + dz * 1.5f);
        glTexCoord2f(0, 0); glVertex3f(bx - dx * 1.5f, -40, bz - dz * 1.5f);
    }
    glEnd();
    glEnable(GL_FOG);
    glEnable(GL_CULL_FACE);
    glDepthMask(GL_TRUE);
    glDisable(GL_BLEND);
}

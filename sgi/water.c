/* The water: a surface that really ripples, the floor seen bent through
 * it, the light it focuses there, and what it reflects.
 *
 * The surface is a grid of heights, WG units apart, that obeys the wave
 * equation (koi, drops, leaves and rain push on it), with a light breeze's
 * swell added when it's drawn. */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "koigl.h"

#define WG 2.0f
#define GX 162                          /* x 0..322 */
#define GZ 128                          /* z 0..254 */
#define IX(i, j) ((j) * GX + (i))

static float h0[GX * GZ], h1[GX * GZ];
static float *hh = h0, *hp = h1;
static unsigned char wet[GX * GZ];      /* 1: in the pond */

/* the swell: four little wave trains, as slopes and height */
#define NS 4
static const float swk[NS][2] = { { 0.21f, 0.13f }, { -0.16f, 0.24f }, { 0.34f, -0.11f }, { 0.09f, 0.41f } };
static const float sww[NS] = { 1.5f, 1.8f, 2.3f, 2.7f };
static const float swa[NS] = { 0.085f, 0.070f, 0.045f, 0.035f };
static float cx[NS][GX], sx[NS][GX], cz[NS][GZ], sz[NS][GZ];

static unsigned *strip;
static int strips, *strip_at, *strip_n;

static void floor_init(void);

static float wv[GX * GZ][3], wn[GX * GZ][3], wt[GX * GZ][4];
static unsigned char wc[GX * GZ][4], near_wet[GX * GZ];

void water_init(void)
{
    int i, j;
    strip = (unsigned *)malloc(sizeof(unsigned) * GX * GZ * 2 + 1024);
    strip_at = (int *)malloc(sizeof(int) * GZ * 8);
    strip_n = (int *)malloc(sizeof(int) * GZ * 8);
    for (j = 0; j < GZ; j++)
        for (i = 0; i < GX; i++)
        {
            int o = IX(i, j);
            wet[o] = pond_sdf(i * WG, j * WG) > -2.5f;
            wv[o][0] = i * WG;
            wv[o][2] = j * WG;
            wn[o][1] = 1;
            wt[o][3] = 1;
        }
    for (j = 2; j < GZ - 2; j++)
        for (i = 1; i < GX - 1; i++) {
            int a, b, o = IX(i, j);
            for (b = -2; b <= 2; b++)
                for (a = -1; a <= 1; a++)
                    near_wet[o] |= wet[o + a + b * GX];
        }
    /* strips over the cells with any water in them */
    {
        int n = 0;
        /* every other row does: the view foreshortens them */
        for (j = 0; j + 2 < GZ; j += 2) {
            int open = 0;
            for (i = 0; i < GX; i++) {
                int w = wet[IX(i, j)] || wet[IX(i, j + 1)] || wet[IX(i, j + 2)] ||
                        (i + 1 < GX && (wet[IX(i + 1, j)] || wet[IX(i + 1, j + 1)] || wet[IX(i + 1, j + 2)]));
                if (w && !open && i + 1 < GX && strips < GZ * 8) {
                    open = 1;
                    strip_at[strips] = n;
                }
                if (open) {
                    strip[n++] = IX(i, j);
                    strip[n++] = IX(i, j + 2);
                    if (!w || i + 1 == GX) {
                        open = 0;
                        strip_n[strips] = n - strip_at[strips];
                        strips++;
                    }
                }
            }
        }
    }
    floor_init();
}

void water_poke(float x, float z, float r, float amount)
{
    int i, j, i0 = (int)((x - r) / WG), i1 = (int)((x + r) / WG) + 1, j0 = (int)((z - r) / WG), j1 = (int)((z + r) / WG) + 1;
    if (i0 < 1) i0 = 1;
    if (j0 < 1) j0 = 1;
    if (i1 > GX - 2) i1 = GX - 2;
    if (j1 > GZ - 2) j1 = GZ - 2;
    for (j = j0; j <= j1; j++)
        for (i = i0; i <= i1; i++) {
            float dx = i * WG - x, dz = j * WG - z, q = 1 - (dx * dx + dz * dz) / (r * r);
            if (q > 0)
                hh[IX(i, j)] += amount * q * q;
        }
}

void water_tick(float rain)
{
    const float c2 = 0.11f, damp = 0.988f;
    float *t;
    int i, j, n;
    for (j = 1; j < GZ - 1; j++) {
        const float *h = hh + j * GX;
        float *o = hp + j * GX;
        const unsigned char *w = wet + j * GX;
        for (i = 1; i < GX - 1; i++) {
            float lap;
            if (!w[i])
                continue;
            /* the bank sends waves back: a dry neighbour counts as level */
            lap = (w[i - 1] ? h[i - 1] : h[i]) + (w[i + 1] ? h[i + 1] : h[i]) +
                  (w[i - GX] ? h[i - GX] : h[i]) + (w[i + GX] ? h[i + GX] : h[i]) - 4 * h[i];
            o[i] = h[i] + (h[i] - o[i]) * damp + c2 * lap - h[i] * 0.0012f;
        }
    }
    t = hh;
    hh = hp;
    hp = t;
    for (n = (int)(rain * 5 + frnd()); n > 0; n--)
        water_poke(frnd() * 320, frnd() * 254, 2.6f, -0.28f - frnd() * 0.25f);
}

static float swell(float x, float z)
{
    float h = 0;
    int n;
    for (n = 0; n < NS; n++)
        h += sinf(swk[n][0] * x + swk[n][1] * z + sww[n] * now) * swa[n] / hypotf(swk[n][0], swk[n][1]) * 0.35f;
    return h;
}

float water_y(float x, float z)
{
    int i = (int)clampf(x / WG, 1, GX - 2), j = (int)clampf(z / WG, 1, GZ - 2);
    return hh[IX(i, j)] + swell(x, z);
}

void water_slope(float x, float z, float *ox, float *oz)
{
    float fx = clampf(x / WG, 1, GX - 3), fz = clampf(z / WG, 1, GZ - 3);
    int i = (int)fx, j = (int)fz, n;
    const float *h = hh + IX(i, j);
    float a, b;
    fx -= i;
    fz -= j;
    a = lerpf(h[1] - h[-1], h[2] - h[0], fx);
    b = lerpf(h[GX] - h[-GX], h[2 * GX] - h[0], fz);
    *ox = a / (2 * WG);
    *oz = b / (2 * WG);
    for (n = 0; n < NS; n++) {
        float c = cosf(swk[n][0] * x + swk[n][1] * z + sww[n] * now) * swa[n] * 0.35f / hypotf(swk[n][0], swk[n][1]);
        *ox += c * swk[n][0];
        *oz += c * swk[n][1];
    }
}

/* ------------------------------------------------------------ the ground
 *
 * One grid, FG apart. Squares that lie wholly on land are compiled once;
 * the pond's are drawn each frame with their picture bent by the ripples
 * above, and lit by how the ripples gather the light. */

#define FG 5.0f
#define FN 105                          /* points a side: 520 / 5 + 1 */
typedef struct { float u, v; unsigned char c[4]; float x, y, z; } FV;   /* T2F_C4UB_V3F */
static FV fv[FN * FN];
static unsigned char fwet[FN * FN];     /* 1: some water at this point */
static float fdeep[FN * FN];
static unsigned *fidx;
static int fstrips, fat[FN * 4], fn[FN * 4];
static GLuint land;

static void floor_init(void)
{
    int i, j, n = 0;
    for (j = 0; j < FN; j++)
        for (i = 0; i < FN; i++) {
            FV *p = &fv[j * FN + i];
            float x = WX0 + i * FG, z = WZ0 + j * FG;
            p->x = x;
            p->z = z;
            p->y = terrain_y(x, z);
            p->u = i / (FN - 1.0f);
            p->v = j / (FN - 1.0f);
            p->c[0] = p->c[1] = p->c[2] = p->c[3] = 255;
            fwet[j * FN + i] = p->y < 0;
            fdeep[j * FN + i] = p->y < 0 ? -p->y / POND_DEEP : 0;
        }
    fidx = (unsigned *)malloc(sizeof(unsigned) * FN * FN * 2);
#define POND(i, j) (fwet[(j) * FN + (i)] | fwet[(j) * FN + (i) + 1] | fwet[((j) + 1) * FN + (i)] | fwet[((j) + 1) * FN + (i) + 1])
    for (j = 0; j + 1 < FN; j++) {
        int open = 0;
        for (i = 0; i < FN; i++) {
            int w = i + 1 < FN && POND(i, j);
            if (w && !open) {
                open = 1;
                fat[fstrips] = n;
            }
            if (open) {
                fidx[n++] = j * FN + i;
                fidx[n++] = (j + 1) * FN + i;
                if (!w) {
                    open = 0;
                    fn[fstrips] = n - fat[fstrips];
                    fstrips++;
                }
            }
        }
    }
    land = glGenLists(1);
    glNewList(land, GL_COMPILE);
    for (j = 0; j + 1 < FN; j++) {
        int open = 0;
        for (i = 0; i < FN; i++) {
            int dry = i + 1 < FN && !POND(i, j), k;
            if (dry && !open) {
                glBegin(GL_TRIANGLE_STRIP);
                open = 1;
            }
            if (open) {
                for (k = 0; k < 2; k++) {
                    const FV *p = &fv[(j + k) * FN + i];
                    glTexCoord2f(p->u, p->v);
                    glVertex3f(p->x, p->y, p->z);
                }
                if (!dry) {
                    glEnd();
                    open = 0;
                }
            }
        }
    }
    glEndList();
}

void land_draw(void)
{
    BIND(T_GROUND);
    glColor3fv(mood.ground);
    glCallList(land);
}

void floor_draw(void)
{
    int i, j, s;
    float g[3];
    for (s = 0; s < 3; s++)
        g[s] = mood.ground[s] * 255;
    for (j = 1; j < FN - 1; j++)
        for (i = 1; i < FN - 1; i++) {
            FV *p = &fv[j * FN + i];
            float u = i / (FN - 1.0f), v = j / (FN - 1.0f), k = 1;
            if (fwet[j * FN + i]) {
                float ax, az, d = fdeep[j * FN + i];
                int a = (int)(p->x / WG), b = (int)(p->z / WG);
                water_slope(p->x, p->z, &ax, &az);
                u += ax * d * (14 / WSIZE);
                v += az * d * (14 / WSIZE);
                if (a > 1 && b > 1 && a < GX - 2 && b < GZ - 2) {
                    /* under a hump the light gathers, under a hollow it spreads */
                    const float *h = hh + IX(a, b);
                    k = 1 - (h[-2] + h[2] + h[-2 * GX] + h[2 * GX] - 4 * h[0]) * 0.9f * (1 - 0.5f * d);
                    k = clampf(k * 0.9f, 0.6f, 1);
                }
            }
            p->u = u;
            p->v = v;
            p->c[0] = (unsigned char)(g[0] * k);
            p->c[1] = (unsigned char)(g[1] * k);
            p->c[2] = (unsigned char)(g[2] * k);
        }
    BIND(T_GROUND);
    glInterleavedArrays(GL_T2F_C4UB_V3F, sizeof(FV), fv);
    for (s = 0; s < fstrips; s++)
        glDrawElements(GL_TRIANGLE_STRIP, fn[s], GL_UNSIGNED_INT, fidx + fat[s]);
    glDisableClientState(GL_COLOR_ARRAY);
    glDisableClientState(GL_TEXTURE_COORD_ARRAY);
    glDisableClientState(GL_VERTEX_ARRAY);
}

/* the dancing net of light, added over the floor (and by koi3d.c over the
 * koi): dst = dst x (1 + net) */
void floor_caustics(float strength)
{
    static float tc[FN * FN][3];
    static unsigned char col[FN * FN][4];
    int i, j, s;
    if (strength < 0.01f)
        return;
    for (j = 0; j < FN; j++)
        for (i = 0; i < FN; i++) {
            int o = j * FN + i;
            const FV *p = &fv[o];
            float d = fdeep[o], k;
            if (!fwet[o]) {
                tc[o][0] = p->x / 62;
                tc[o][1] = p->z / 62;
                tc[o][2] = now * 0.22f;
                col[o][0] = col[o][1] = col[o][2] = 0;
                continue;
            }
            tc[o][0] = (p->x + (p->u - i / (FN - 1.0f)) * 700) / 62;
            tc[o][1] = (p->z + (p->v - j / (FN - 1.0f)) * 700) / 62;
            tc[o][2] = now * 0.22f;
            k = strength * clampf(d * 8, 0, 1) * (1 - 0.35f * d);
            col[o][0] = (unsigned char)(255 * clampf(k, 0, 1));
            col[o][1] = col[o][0];
            col[o][2] = (unsigned char)(col[o][0] * 0.85f);
            col[o][3] = 255;
        }
    glDisable(GL_TEXTURE_2D);
    glEnable(GL_TEXTURE_3D_EXT);
    glBindTexture(GL_TEXTURE_3D_EXT, tex[T_CAUSTIC]);
    glEnable(GL_BLEND);
    glBlendFunc(GL_DST_COLOR, GL_ONE);
    glDepthFunc(GL_EQUAL);
    glDepthMask(GL_FALSE);
    glEnableClientState(GL_VERTEX_ARRAY);
    glEnableClientState(GL_TEXTURE_COORD_ARRAY);
    glEnableClientState(GL_COLOR_ARRAY);
    glVertexPointer(3, GL_FLOAT, sizeof(FV), &fv[0].x);
    glTexCoordPointer(3, GL_FLOAT, 0, tc);
    glColorPointer(4, GL_UNSIGNED_BYTE, 0, col);
    for (s = 0; s < fstrips; s++)
        glDrawElements(GL_TRIANGLE_STRIP, fn[s], GL_UNSIGNED_INT, fidx + fat[s]);
    glDisableClientState(GL_COLOR_ARRAY);
    glDisableClientState(GL_TEXTURE_COORD_ARRAY);
    glDisableClientState(GL_VERTEX_ARRAY);
    glDepthMask(GL_TRUE);
    glDepthFunc(GL_LEQUAL);
    glDisable(GL_BLEND);
    glDisable(GL_TEXTURE_3D_EXT);
    glEnable(GL_TEXTURE_2D);
}

/* ------------------------------------------------------------ the surface */


static void shape_surface(float ripple)
{
    int i, j, n;
    for (n = 0; n < NS; n++) {
        float k = 0.35f * swa[n] / hypotf(swk[n][0], swk[n][1]) * ripple;
        for (i = 0; i < GX; i++) {
            cx[n][i] = cosf(swk[n][0] * i * WG + sww[n] * now) * k;
            sx[n][i] = sinf(swk[n][0] * i * WG + sww[n] * now) * k;
        }
        for (j = 0; j < GZ; j++) {
            cz[n][j] = cosf(swk[n][1] * j * WG);
            sz[n][j] = sinf(swk[n][1] * j * WG);
        }
    }
    for (j = 2; j < GZ - 1; j += 2)
        for (i = 1; i < GX - 1; i++) {
            int o = IX(i, j);
            float gx, gz, y, len;
            if (!near_wet[o])
                continue;
            y = hh[o];
            gx = (hh[o + 1] - hh[o - 1]) * (1 / (2 * WG));
            gz = (hh[o + GX] - hh[o - GX]) * (1 / (2 * WG));
            for (n = 0; n < NS; n++) {
                float c = cx[n][i] * cz[n][j] - sx[n][i] * sz[n][j];
                y += sx[n][i] * cz[n][j] + cx[n][i] * sz[n][j];
                gx += c * swk[n][0];
                gz += c * swk[n][1];
            }
            wv[o][0] = i * WG;
            wv[o][1] = y;
            wv[o][2] = j * WG;
            len = 1 / sqrtf(gx * gx + gz * gz + 1);
            wn[o][0] = -gx * len;
            wn[o][1] = len;
            wn[o][2] = -gz * len;
        }
}

static void surface_strips(void)
{
    int s;
    for (s = 0; s < strips; s++)
        glDrawElements(GL_TRIANGLE_STRIP, strip_n[s], GL_UNSIGNED_INT, strip + strip_at[s]);
}

void water_draw(void)
{
    int o, e = GX * (GZ - 1);
    const float *m = clip;
    static const float zero[4] = { 0, 0, 0, 1 }, one[4] = { 1, 1, 1, 1 };
    float spec[4], pos[4];
    shape_surface(1 + rain);
    for (o = 2 * GX; o < e; o++) {
        if (o % GX == 0 && (o / GX & 1)) {
            o += GX - 1;
            continue;
        }
        if (!near_wet[o])
            continue;
        float x = wv[o][0], y = wv[o][1], z = wv[o][2], nx = wn[o][0], ny = wn[o][1], nz = wn[o][2];
        float px, py, w, vx, vy, vz, c, f;
        /* where this spot is on the screen is where its reflection is in
         * the mirror picture, nudged by the slope of the ripple */
        px = m[0] * x + m[8] * z + m[12] + m[4] * y;
        py = m[1] * x + m[9] * z + m[13] + m[5] * y;
        w = m[3] * x + m[11] * z + m[15] + m[7] * y;
        wt[o][0] = (px * 0.5f + w * (0.5f + nx * 0.30f));
        wt[o][1] = (py * 0.5f + w * (0.5f + nz * -0.42f));
        wt[o][2] = 0;
        wt[o][3] = w;
        /* Fresnel: a mirror at a glance, a window from above */
        vx = eye[0] - x;
        vy = eye[1] - y;
        vz = eye[2] - z;
        c = (vx * nx + vy * ny + vz * nz) / sqrtf(vx * vx + vy * vy + vz * vz);
        c = 1 - clampf(c, 0, 1);
        f = c * c;
        f = 0.045f + 0.955f * f * f * c;
        f = clampf(f * 1.35f, 0, 0.92f);
        wc[o][0] = wc[o][1] = wc[o][2] = (unsigned char)(255 * clampf(f * 1.12f, 0, 1));
        wc[o][3] = (unsigned char)(255 * f);
    }
    BIND(T_MIRROR);
    glEnable(GL_BLEND);
    glBlendFunc(GL_ONE, GL_ONE_MINUS_SRC_ALPHA);
    glDepthMask(GL_FALSE);
    glEnableClientState(GL_VERTEX_ARRAY);
    glEnableClientState(GL_NORMAL_ARRAY);
    glEnableClientState(GL_TEXTURE_COORD_ARRAY);
    glEnableClientState(GL_COLOR_ARRAY);
    glVertexPointer(3, GL_FLOAT, 0, wv);
    glNormalPointer(GL_FLOAT, 0, wn);
    glTexCoordPointer(4, GL_FLOAT, 0, wt);
    glColorPointer(4, GL_UNSIGNED_BYTE, 0, wc);
    /* the V12 lights every pixel: the sun's glints */
    for (o = 0; o < 3; o++)
        spec[o] = mood.sun[o] * mood.glint;
    spec[3] = 1;
    pos[0] = -0.30f; pos[1] = 0.30f; pos[2] = -0.90f; pos[3] = 0;
    glFragmentLightfvSGIX(GL_FRAGMENT_LIGHT0_SGIX, GL_POSITION, pos);
    glFragmentLightfvSGIX(GL_FRAGMENT_LIGHT0_SGIX, GL_AMBIENT, zero);
    glFragmentLightfvSGIX(GL_FRAGMENT_LIGHT0_SGIX, GL_DIFFUSE, zero);
    glFragmentLightfvSGIX(GL_FRAGMENT_LIGHT0_SGIX, GL_SPECULAR, spec);
    glFragmentLightModelfvSGIX(GL_FRAGMENT_LIGHT_MODEL_AMBIENT_SGIX, zero);
    glFragmentMaterialfvSGIX(GL_FRONT_AND_BACK, GL_SPECULAR, one);
    glFragmentMaterialfSGIX(GL_FRONT_AND_BACK, GL_SHININESS, 120);
    glLightEnviSGIX(GL_LIGHT_ENV_MODE_SGIX, GL_ADD);
    glEnable(GL_FRAGMENT_LIGHTING_SGIX);
    surface_strips();
    glDisable(GL_FRAGMENT_LIGHTING_SGIX);
    glDisableClientState(GL_COLOR_ARRAY);
    glDisableClientState(GL_TEXTURE_COORD_ARRAY);
    glDisableClientState(GL_NORMAL_ARRAY);
    glDisableClientState(GL_VERTEX_ARRAY);
    glDepthMask(GL_TRUE);
    glDisable(GL_BLEND);
}

/* the surface from below: overhead a bright window on the sky, and past
 * its edge (Snell's window) a mirror of the dim pond */
void water_below(void)
{
    int o, e = GX * (GZ - 1);
    shape_surface(1.6f + rain);
    for (o = GX; o < e; o++) {
        float vx = wv[o][0] - eye[0], vy = wv[o][1] - eye[1], vz = wv[o][2] - eye[2];
        float c = (vx * wn[o][0] * 2.2f + vy * wn[o][1] + vz * wn[o][2] * 2.2f) / sqrtf(vx * vx + vy * vy + vz * vz + 0.01f);
        float t = smoothf((c - 0.52f) / 0.24f), s = smoothf((c - 0.80f) / 0.2f);
        int k;
        for (k = 0; k < 3; k++) {
            float sky = lerpf(mood.horizon[k], mood.zenith[k], 0.4f) + mood.sun[k] * mood.sunny * 0.35f * s;
            wc[o][k] = (unsigned char)(255 * clampf(lerpf(mood.under[k] * 1.25f, sky, t), 0, 1));
        }
        wc[o][3] = 255;
    }
    glDisable(GL_TEXTURE_2D);
    glEnableClientState(GL_VERTEX_ARRAY);
    glEnableClientState(GL_COLOR_ARRAY);
    glVertexPointer(3, GL_FLOAT, 0, wv);
    glColorPointer(4, GL_UNSIGNED_BYTE, 0, wc);
    surface_strips();
    glDisableClientState(GL_COLOR_ARRAY);
    glDisableClientState(GL_VERTEX_ARRAY);
    glEnable(GL_TEXTURE_2D);
}

/* the ground's height from its grid, as it's drawn */
float floor_y(float x, float z)
{
    float fx = clampf((x - WX0) / FG, 0, FN - 1.01f), fz = clampf((z - WZ0) / FG, 0, FN - 1.01f);
    int i = (int)fx, j = (int)fz;
    const FV *p = &fv[j * FN + i];
    fx -= i;
    fz -= j;
    return lerpf(lerpf(p[0].y, p[1].y, fx), lerpf(p[FN].y, p[FN + 1].y, fx), fz);
}

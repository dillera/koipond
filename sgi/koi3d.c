/* The koi, solid: the simulation's spine and the Amiga's swimming wave
 * (src/sim.c:build_pose), dressed in a body with scales, fins and eyes.
 *
 * A body is a tube of RINGS rings round the waved spine, textured from the
 * Amiga's own pattern for that fish (64 x 16 pigments) redrawn at 256 x
 * 128 with organic edges and scales, and lit by the V12 a pixel at a time
 * so that it gleams. */
#include <stdlib.h>
#include <string.h>
#include "koigl.h"

#define SUB 2                           /* rings between joints */
#define SNOUT 4
#define RINGS (SNOUT + (JOINTS - 1) * SUB + 1)
#define SIDES 14
#define NV (RINGS * (SIDES + 1))

typedef struct { float u, v, n[3], p[3]; } BV;  /* T2F_N3F_V3F */
typedef struct { float c[3], t[3], l[3], u[3], w, h; } Frame;

#define FIN_MAX 120
typedef struct { float u, v; unsigned char c[4]; float p[3]; } SV;      /* T2F_C4UB_V3F */

typedef struct {
    Koi3 k;
    BV v[NV];
    float tc[NV][3];
    unsigned char tint[NV][4], net[NV][4];
    Frame f[RINGS];
    SV fin[FIN_MAX * 4];                /* quads */
    int nfin;
    SV sh[RINGS + 4][2];
    float eyep[2][3], eyer;
} Body;

static Body body[KOIS];
static int order[KOIS], nbody;
static unsigned short idx[(RINGS - 1) * (SIDES + 1) * 2];
static float ringc[SIDES + 1], rings[SIDES + 1];
static GLuint ball;
static float fintint[KOIS][2][4];       /* pectorals, tail */


static const float pigment[9][3] = {
    { 0.95f, 0.93f, 0.88f }, { 0.86f, 0.15f, 0.07f }, { 0.97f, 0.46f, 0.09f }, { 0.07f, 0.07f, 0.085f },
    { 0.92f, 0.70f, 0.22f }, { 0.88f, 0.90f, 0.91f }, { 0.36f, 0.50f, 0.62f }, { 0.56f, 0.40f, 0.20f },
    { 1.00f, 0.78f, 0.22f },
};
enum { P_WHITE, P_RED, P_ORANGE, P_BLACK, P_GOLD, P_PLATINUM, P_ASAGI, P_BRONZE, P_YELLOW };
enum { KOHAKU, SANKE, SHOWA, TANCHO, YAMABUKI, PLATINUM, ASAGI, CHAGOI, KUJAKU };

static const float shine[KOIS] = { 0.45f, 0.45f, 0.5f, 0.45f, 0.95f, 1.0f, 0.4f, 0.4f, 0.85f };
static const float gloss[KOIS] = { 38, 38, 42, 38, 22, 24, 34, 30, 24 };

/* ------------------------------------------------------------ patterns */

#define TU 256
#define TV 128

static void paint(int id, int variety)
{
    static unsigned char px[TU * TV * 4];
    int U, V, c, a, b;
    int metal = variety == YAMABUKI || variety == PLATINUM || variety == KUJAKU;
    for (V = 0; V < TV; V++) {
        float th = (V + 0.5f) * 360 / TV, belly = th < 180 ? th : 360 - th;     /* 0 belly .. 180 back */
        for (U = 0; U < TU; U++) {
            float u = (U + 0.5f) / TU, pu, pv, w[9], col[3], total = 0, l = 1;
            int iu, iv, p, best = 0;
            unsigned char *o = px + (V * TU + U) * 4;
            /* the Amiga's pattern covers the back from flank to flank */
            pu = u * 64 - 0.5f + (noise2d(900 + id, U / 7.0f, V / 5.0f) - 0.5f) * 2.0f +
                 (noise2d(920 + id, U / 2.5f, V / 2.0f) - 0.5f) * 0.7f;
            pv = (th - 90) / 180 * 16 - 0.5f + (noise2d(940 + id, U / 7.0f, V / 5.0f) - 0.5f) * 1.6f;
            iu = (int)floorf(pu);
            iv = (int)floorf(pv);
            memset(w, 0, sizeof w);
            for (b = 0; b < 2; b++)
                for (a = 0; a < 2; a++) {
                    float k = (a ? pu - iu : 1 - pu + iu) * (b ? pv - iv : 1 - pv + iv);
                    w[life_pigment(id, iu + a, iv + b)] += k;
                }
            col[0] = col[1] = col[2] = 0;
            for (p = 0; p < 9; p++) {
                w[p] = w[p] * w[p] * w[p] * w[p];
                total += w[p];
                if (w[p] > w[best])
                    best = p;
                for (c = 0; c < 3; c++)
                    col[c] += pigment[p][c] * w[p];
            }
            for (c = 0; c < 3; c++)
                col[c] /= total;
            /* colour lies on the back; it pales toward the belly */
            {
                float t = smoothf((82 - belly) / 34);
                static const float pale[3] = { 0.93f, 0.90f, 0.84f };
                if (best == P_YELLOW || best == P_GOLD || best == P_BRONZE)
                    t *= 0.5f;
                for (c = 0; c < 3; c++)
                    col[c] = lerpf(col[c], pale[c], t * 0.85f);
            }
            /* scales: staggered rows of overlapping arcs, from the gills back */
            if (u > 0.185f && u < 0.97f && belly > 46) {
                float sv = th / 360 * 46, su = u * 36 + fabsf(th - 180) * 0.004f, fu, fv, r, e, fade;
                int row = (int)floorf(su);
                fu = su - row;
                sv += (row & 1) * 0.5f;
                fv = sv - floorf(sv) - 0.5f;
                r = sqrtf(fu * fu * 0.85f + fv * fv * 2.2f);
                e = smoothf((r - 0.52f) / 0.34f);
                fade = smoothf((belly - 46) / 22) * smoothf((u - 0.185f) / 0.04f);
                if (variety == ASAGI && best == P_ASAGI) {
                    for (c = 0; c < 3; c++)
                        col[c] = lerpf(col[c] * 0.70f, col[c] * 0.5f + 0.48f, e * fade);
                } else if (metal) {
                    l *= 1 + fade * (0.10f * (1 - e) - 0.30f * e);
                } else if (variety == CHAGOI) {
                    l *= 1 + fade * (0.10f * (1 - e) - 0.42f * e);
                } else if (best == P_BLACK) {
                    for (c = 0; c < 3; c++)
                        col[c] += 0.05f * e * fade;
                } else {
                    l *= 1 - 0.17f * e * fade;
                }
            }
            /* the head: smooth, a gill's edge, nostrils */
            if (u < 0.22f && belly > 50) {
                float g = fabsf(u - 0.178f - 0.02f * cosf((th - 180) / 57));
                l *= 1 - 0.22f * smoothf(1 - g / 0.009f);
            }
            {
                float nu = (u - 0.030f) / 0.004f, nv = (fabsf(th - 180) - 24) / 5;
                if (nu * nu + nv * nv < 1)
                    l *= 0.62f;
            }
            /* and a darker line down the back */
            l *= 1 - 0.10f * smoothf(1 - fabsf(th - 180) / 14);
            l *= 0.95f + 0.10f * noise2d(960 + id, U / 1.5f, V / 1.5f);
            for (c = 0; c < 3; c++)
                o[c] = (unsigned char)(255 * clampf(col[c] * l, 0, 1));
            o[3] = 255;
        }
    }
    tex_upload(T_KOI + id, px, TU, TV, 1);
}

void koi_init(void)
{
    static const float tint[5][3] = {   /* enum FinTint */
        { 0.97f, 0.96f, 0.93f }, { 0.97f, 0.52f, 0.18f }, { 0.97f, 0.78f, 0.30f }, { 0.10f, 0.10f, 0.12f },
        { 0.62f, 0.45f, 0.26f },
    };
    Koi3 k;
    int i, j, n = 0, c;
    for (i = 0; i < KOIS; i++) {
        static const int cast[KOIS] = { KOHAKU, SANKE, SHOWA, YAMABUKI, CHAGOI, ASAGI, TANCHO, PLATINUM, KUJAKU };
        const unsigned char *f = life_fins(i);
        paint(i, life_koi(i, 1, &k) ? k.variety : cast[i]);
        for (c = 0; c < 3; c++) {
            fintint[i][0][c] = lerpf(tint[f[0] / 2][c], tint[f[1] / 2][c], 0.45f);
            fintint[i][1][c] = lerpf(tint[f[2] / 2][c], tint[f[3] / 2][c], 0.35f);
        }
    }
    for (i = 0; i <= SIDES; i++) {
        ringc[i] = cosf(i * 2 * PI / SIDES);
        rings[i] = sinf(i * 2 * PI / SIDES);
    }
    for (j = 0; j < RINGS - 1; j++)
        for (i = 0; i <= SIDES; i++) {
            idx[n++] = (unsigned short)(j * (SIDES + 1) + i);
            idx[n++] = (unsigned short)((j + 1) * (SIDES + 1) + i);
        }
    ball = glGenLists(1);
    glNewList(ball, GL_COMPILE);
    for (j = 0; j < 4; j++) {
        glBegin(GL_TRIANGLE_STRIP);
        for (i = 0; i <= 8; i++) {
            float a = i * PI / 4;
            for (n = 0; n < 2; n++) {
                float b = (j + n) * PI / 4 - PI / 2;
                glNormal3f(cosf(b) * cosf(a), sinf(b), cosf(b) * sinf(a));
                glVertex3f(cosf(b) * cosf(a), sinf(b), cosf(b) * sinf(a));
            }
        }
        glEnd();
    }
    glEndList();
}

/* ------------------------------------------------------------ poses */

static float spline(float a, float b, float c, float d, float t)
{
    return b + 0.5f * t * (c - a + t * (2 * a - 5 * b + 4 * c - d + t * (3 * (b - c) + d - a)));
}

static void at3(float *o, const float *p, const float *a, float ka, const float *b, float kb, const float *c, float kc)
{
    int i;
    for (i = 0; i < 3; i++)
        o[i] = p[i] + a[i] * ka + b[i] * kb + c[i] * kc;
}

static void norm3(float *v)
{
    float l = sqrtf(v[0] * v[0] + v[1] * v[1] + v[2] * v[2]) + 1e-6f;
    v[0] /= l; v[1] /= l; v[2] /= l;
}

/* how much of a colour is left at this depth, and how the light's going */
static void deep_tint(float y, float *t)
{
    float d = clampf(-y / POND_DEEP, 0, 1);
    float s = submerged ? 0.45f : 1;
    t[0] = expf(-1.70f * d * s);
    t[1] = expf(-0.80f * d * s);
    t[2] = expf(-0.85f * d * s);
}

static SV *fv_put(Body *b, const float *p, float u, float v, const float *col, float alpha)
{
    SV *s = &b->fin[b->nfin];
    float t[3];
    int c;
    if (b->nfin >= FIN_MAX * 4)
        return s;
    deep_tint(p[1], t);
    s->u = u;
    s->v = v;
    for (c = 0; c < 3; c++) {
        s->p[c] = p[c];
        s->c[c] = (unsigned char)(255 * clampf(col[c] * t[c] * (mood.amb[c] * 0.75f + mood.sun[c] * 0.65f), 0, 1));
    }
    s->c[3] = (unsigned char)(255 * alpha);
    b->nfin++;
    return s;
}

/* a fin: n rays from base points to tips, two quads long, bowed by 'bow' */
static void fin_patch(Body *b, float base[][3], float tip[][3], int n, const float *bow, const float *col, float alpha)
{
    int i, j, c;
    for (i = 0; i + 1 < n; i++)
        for (j = 0; j < 2; j++) {
            float p[4][3], t0 = j * 0.5f, t1 = t0 + 0.5f;
            for (c = 0; c < 3; c++) {
                float b0 = bow[c] * 4 * t0 * (1 - t0), b1 = bow[c] * 4 * t1 * (1 - t1);
                p[0][c] = lerpf(base[i][c], tip[i][c], t0) + b0;
                p[1][c] = lerpf(base[i + 1][c], tip[i + 1][c], t0) + b0;
                p[2][c] = lerpf(base[i + 1][c], tip[i + 1][c], t1) + b1;
                p[3][c] = lerpf(base[i][c], tip[i][c], t1) + b1;
            }
            fv_put(b, p[0], i / (n - 1.0f), t0, col, alpha);
            fv_put(b, p[1], (i + 1) / (n - 1.0f), t0, col, alpha);
            fv_put(b, p[2], (i + 1) / (n - 1.0f), t1, col, alpha);
            fv_put(b, p[3], i / (n - 1.0f), t1, col, alpha);
        }
}

static void build(Body *b)
{
    static const float hprof[JOINTS] = { 0.66f, 0.88f, 1.02f, 1.08f, 1.06f, 1.0f, 0.92f, 0.82f, 0.70f, 0.58f, 0.49f, 0.44f };
    const Koi3 *k = &b->k;
    float x[JOINTS + 2], y[JOINTS + 2], z[JOINTS + 2], w[JOINTS + 2], h[JOINTS + 2];
    float W = k->w[3], roll = clampf(k->turn * 5, -0.35f, 0.35f);
    int i, j, c;

    /* the swimming wave, across the dragged spine */
    for (i = 0; i < JOINTS; i++) {
        int p = i ? i - 1 : 0, q = i < JOINTS - 1 ? i + 1 : i;
        float dx = k->x[p] - k->x[q], dz = k->z[p] - k->z[q], l = hypotf(dx, dz) + 1e-5f;
        float e = (24 + 232.0f * i * i / ((JOINTS - 1) * (JOINTS - 1))) / 256;
        float off = k->amp * e * sinf(k->phase - i * (5400 * 2 * PI / 65536));
        x[i + 1] = k->x[i] + dz / l * off;
        z[i + 1] = k->z[i] - dx / l * off;
        y[i + 1] = k->y[i];
        w[i + 1] = k->w[i];
        h[i + 1] = W * hprof[i];
        if (!submerged) {               /* seen through the ripples */
            float sx, sz, d = -y[i + 1] * 0.45f;
            water_slope(x[i + 1], z[i + 1], &sx, &sz);
            x[i + 1] -= sx * d;
            z[i + 1] -= sz * d;
        }
    }
    x[0] = 2 * x[1] - x[2];
    y[0] = 2 * y[1] - y[2];
    z[0] = 2 * z[1] - z[2];
    x[JOINTS + 1] = 2 * x[JOINTS] - x[JOINTS - 1];
    y[JOINTS + 1] = 2 * y[JOINTS] - y[JOINTS - 1];
    z[JOINTS + 1] = 2 * z[JOINTS] - z[JOINTS - 1];
    w[0] = w[1]; h[0] = h[1];
    w[JOINTS + 1] = w[JOINTS]; h[JOINTS + 1] = h[JOINTS];

    for (j = 0; j < RINGS; j++) {
        Frame *f = &b->f[j];
        int s = j - SNOUT, n = s < 0 ? 0 : s / SUB;
        float t = s < 0 ? 0 : (s % SUB) / (float)SUB;
        if (n > JOINTS - 1)
            n = JOINTS - 1;
        if (s >= 0) {
            int m = n + 1 > JOINTS ? JOINTS : n + 1, q = m + 1, r = m + 2 > JOINTS + 1 ? JOINTS + 1 : m + 2;
            f->c[0] = spline(x[m - 1], x[m], x[q], x[r], t);
            f->c[1] = spline(y[m - 1], y[m], y[q], y[r], t);
            f->c[2] = spline(z[m - 1], z[m], z[q], z[r], t);
            f->w = lerpf(w[m], w[q], t);
            f->h = lerpf(h[m], h[q], t);
        }
    }
    for (j = SNOUT; j < RINGS; j++) {
        Frame *f = &b->f[j];
        const Frame *p = &b->f[j > SNOUT ? j - 1 : j], *q = &b->f[j + 1 < RINGS ? j + 1 : j];
        for (c = 0; c < 3; c++)
            f->t[c] = p->c[c] - q->c[c];
        norm3(f->t);
    }
    for (j = 0; j < SNOUT; j++) {       /* a blunt, rounded nose ahead of the first joint */
        Frame *f = &b->f[j];
        const Frame *o = &b->f[SNOUT];
        float q = 1 - j / (float)SNOUT, r = sqrtf(1 - 0.9985f * q * q * q);
        for (c = 0; c < 3; c++) {
            f->t[c] = o->t[c];
            f->c[c] = o->c[c] + o->t[c] * o->w * 1.12f * q;
        }
        f->c[1] -= o->h * 0.14f * q * q;
        f->w = o->w * r;
        f->h = o->h * r;
    }
    for (j = 0; j < RINGS; j++) {
        Frame *f = &b->f[j];
        float l[3], u[3], cr, sr;
        l[0] = f->t[2]; l[1] = 0; l[2] = -f->t[0];
        norm3(l);
        u[0] = f->t[1] * l[2] - f->t[2] * l[1];
        u[1] = f->t[2] * l[0] - f->t[0] * l[2];
        u[2] = f->t[0] * l[1] - f->t[1] * l[0];
        cr = cosf(roll);
        sr = sinf(roll);
        for (c = 0; c < 3; c++) {
            f->l[c] = l[c] * cr + u[c] * sr;
            f->u[c] = u[c] * cr - l[c] * sr;
        }
    }

    b->f[RINGS - 2].w *= 0.85f;         /* the tail closes to an edge */
    b->f[RINGS - 1].w *= 0.30f;

    /* skin */
    for (j = 0; j < RINGS; j++) {
        const Frame *f = &b->f[j];
        int s = j - SNOUT;
        float u = s < 0 ? (4.5f - 4.2f * (-s) / SNOUT) / 64 : (4.5f + 58.0f * s / (RINGS - SNOUT - 1)) / 64;
        float taper = j == 0 ? 0.9f : j < SNOUT ? 0.5f : 0.05f, tn[3], net;
        deep_tint(f->c[1], tn);
        net = mood.caustic * (submerged ? 0.8f : 1) * clampf((-f->c[1] - 1) / 10, 0.25f, 1);
        for (i = 0; i <= SIDES; i++) {
            int o = j * (SIDES + 1) + i;
            BV *v = &b->v[o];
            float kl = rings[i], ku = -ringc[i];
            float hh = f->h * (ku > 0 ? 0.92f : 0.80f);
            at3(v->p, f->c, f->l, f->w * kl, f->u, hh * ku, f->t, 0);
            for (c = 0; c < 3; c++)
                v->n[c] = f->l[c] * kl / f->w + f->u[c] * ku / hh + f->t[c] * taper / f->w;
            norm3(v->n);
            v->u = u;
            v->v = i / (float)SIDES;
            b->tc[o][0] = v->p[0] / 48;
            b->tc[o][1] = v->p[2] / 48;
            b->tc[o][2] = now * 0.22f + 0.2f;
            for (c = 0; c < 3; c++) {
                b->tint[o][c] = (unsigned char)(255 * tn[c]);
                b->net[o][c] = (unsigned char)(255 * clampf(net * (v->n[1] > 0 ? v->n[1] : 0), 0, 1));
            }
            b->tint[o][3] = b->net[o][3] = 255;
        }
    }
    {
        const Frame *f = &b->f[SNOUT];
        for (i = 0; i < 2; i++)
            at3(b->eyep[i], f->c, f->t, f->w * 0.36f, f->l, f->w * (i ? -0.87f : 0.87f), f->u, f->h * 0.30f);
        b->eyer = f->w * 0.17f;
    }

    /* fins */
    b->nfin = 0;
    {
        const Frame *e = &b->f[RINGS - 1];
        float base[5][3], tip[5][3], bow[3], B[3], V[3], L = k->len * 0.27f;
        float lag = cosf(k->phase - JOINTS * (5400 * 2 * PI / 65536)) * k->amp * 150 * 256 / k->len * (2 * PI / 65536);
        float spread = 0.50f + (1 - k->effort) * 0.16f + 0.06f * sinf(k->phase * 2);
        float lean = 0.95f + 0.25f * sinf(k->phase - 1.2f);
        /* the tail, a forked fan, swung behind the wave and leant over so
         * that it shows from above */
        lag = clampf(lag, -0.8f, 0.8f);
        for (c = 0; c < 3; c++) {
            B[c] = -e->t[c] * cosf(lag) + e->l[c] * sinf(lag);
            V[c] = e->u[c] * cosf(lean) + e->l[c] * sinf(lean);
            bow[c] = e->l[c] * sinf(k->phase - 5.6f) * k->amp * 0.22f;
        }
        for (i = 0; i < 5; i++) {
            static const float fork[5] = { 1, 0.80f, 0.60f, 0.80f, 1 };
            float q = 1 - i * 0.5f, a = spread * q, r = L * fork[i];
            at3(base[i], e->c, e->t, e->w * 0.8f, e->u, e->h * 0.75f * q, e->l, 0);
            at3(tip[i], e->c, B, r * cosf(a), V, r * sinf(a) * 1.15f, e->u, 0);
        }
        fin_patch(b, base, tip, 5, bow, fintint[k->id][1], 0.92f);
        for (c = 0; c < 3; c++)
            bow[c] *= 0.5f;

        /* the dorsal: low in front, along the back, laid down at speed */
        {
            float db[7][3], dt[7][3], up = k->w[3] * lerpf(0.85f, 0.45f, clampf(k->speed, 0, 1));
            static const float prof[7] = { 0.45f, 1, 0.95f, 0.8f, 0.66f, 0.52f, 0.30f };
            for (i = 0; i < 7; i++) {
                const Frame *f = &b->f[SNOUT + 7 + i * 3 / 2 + (i > 3)];
                at3(db[i], f->c, f->u, f->h * 0.86f, f->t, 0, f->l, 0);
                at3(dt[i], f->c, f->u, f->h * 0.86f + up * prof[i], f->t, -up * 0.8f,
                    f->l, up * 0.35f * sinf(k->phase - 2.5f - i * 0.4f));
            }
            fin_patch(b, db, dt, 7, bow, fintint[k->id][1], 0.80f);
        }
        /* pectorals: they paddle, wide when slow and folded when fast */
        {
            float slow = clampf(200 - k->speed * 256, 0, 200), tw = k->turn * 3;
            float al0 = (4200 + slow * 34) * (2 * PI / 65536), paddle = (700 + slow * 15) * (2 * PI / 65536);
            float fl = k->len * 0.205f;
            for (j = 0; j < 2; j++) {
                float side = j ? -1 : 1, fb[4][3], ft[4][3], out, beat = sinf(k->finphase + j * PI / 2);
                out = al0 + (j ? tw : -tw) + paddle * beat;
                if (out < 0.16f)
                    out = 0.16f;
                for (i = 0; i < 4; i++) {
                    const Frame *f = &b->f[SNOUT + 4 + (i + 1) / 2];
                    static const float shape[4] = { 0.95f, 1, 0.92f, 0.68f };
                    float a = out + (1 - i) * 0.26f + 0.13f, r = fl * shape[i];
                    at3(fb[i], f->c, f->l, side * f->w * 0.86f, f->u, -f->h * 0.34f, f->t, (1.5f - i) * 0.9f);
                    at3(ft[i], fb[i], f->t, -cosf(a) * r, f->l, side * sinf(a) * r,
                        f->u, r * (-0.16f + 0.16f * beat));
                }
                bow[0] = bow[2] = 0;
                bow[1] = 0.10f * fl;
                fin_patch(b, fb, ft, 4, bow, fintint[k->id][0], 0.90f);
                /* and the smaller pelvics, half hidden */
                for (i = 0; i < 4; i++) {
                    const Frame *f = &b->f[SNOUT + 11 + (i + 1) / 2];
                    float a = 0.35f + (1.5f - i) * 0.22f + 0.15f * beat, r = fl * 0.55f;
                    at3(fb[i], f->c, f->l, side * f->w * 0.55f, f->u, -f->h * 0.66f, f->t, (1.5f - i) * 0.6f);
                    at3(ft[i], fb[i], f->t, -cosf(a) * r, f->l, side * sinf(a) * r, f->u, -r * 0.25f);
                }
                fin_patch(b, fb, ft, 4, bow, fintint[k->id][0], 0.80f);
            }
        }
    }

    /* the shadow on the floor, thrown along the sun's slant */
    for (j = 0; j < RINGS + 4; j++) {
        const Frame *f = &b->f[j < RINGS ? j : RINGS - 1];
        float back = j < RINGS ? 0 : (j - RINGS + 1) * k->len * 0.055f;
        float ww = j < RINGS ? f->w * 1.35f + 0.8f : f->w * (1.2f + (j - RINGS + 1) * 0.55f);
        float cx = f->c[0] - f->t[0] * back, cz = f->c[2] - f->t[2] * back;
        float drop = f->c[1] - floor_y(cx, cz), sx, sz;
        if (drop < 0)
            drop = 0;
        sx = cx - SUN_X / SUN_Y * drop * 0.75f;
        sz = cz - SUN_Z / SUN_Y * drop * 0.75f;
        for (i = 0; i < 2; i++) {
            SV *s = &b->sh[j][i];
            float g = i ? -ww : ww;
            s->u = (float)i;
            s->v = j / (RINGS + 3.0f);
            s->p[0] = sx + f->l[0] * g;
            s->p[2] = sz + f->l[2] * g;
            s->p[1] = floor_y(s->p[0], s->p[2]) + 0.35f;
            s->c[0] = s->c[1] = s->c[2] = 0;
            s->c[3] = (unsigned char)(255 * clampf((0.55f - drop * 0.006f) * (0.35f + 0.65f * mood.sunny), 0, 1));
        }
    }
}

void koi_pose(float a)
{
    int i, j;
    nbody = 0;
    for (i = 0; i < KOIS; i++)
        if (life_koi(i, a, &body[nbody].k)) {
            build(&body[nbody]);
            order[nbody] = nbody;
            nbody++;
        }
    /* deepest first, so a fin blends over whatever swims beneath it */
    for (i = 1; i < nbody; i++)
        for (j = i; j > 0 && body[order[j]].k.y[2] < body[order[j - 1]].k.y[2]; j--) {
            int t = order[j];
            order[j] = order[j - 1];
            order[j - 1] = t;
        }
}

int koi_count(void)
{
    return nbody;
}

const Koi3 *koi_get(int i)
{
    return &body[i].k;
}

void koi_shadows(void)
{
    int i;
    BIND(T_SOFT);
    glEnable(GL_BLEND);
    glBlendFunc(GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA);
    glDepthMask(GL_FALSE);
    glEnable(GL_POLYGON_OFFSET_FILL);
    glPolygonOffset(-4, -8);
    for (i = 0; i < nbody; i++) {
        glInterleavedArrays(GL_T2F_C4UB_V3F, sizeof(SV), body[i].sh);
        glDrawArrays(GL_TRIANGLE_STRIP, 0, (RINGS + 4) * 2);
    }
    glDisableClientState(GL_COLOR_ARRAY);
    glDisableClientState(GL_TEXTURE_COORD_ARRAY);
    glDisableClientState(GL_VERTEX_ARRAY);
    glDisable(GL_POLYGON_OFFSET_FILL);
    glDepthMask(GL_TRUE);
    glDisable(GL_BLEND);
}

static void skin(void)
{
    int j;
    for (j = 0; j < RINGS - 1; j++)
        glDrawElements(GL_TRIANGLE_STRIP, (SIDES + 1) * 2, GL_UNSIGNED_SHORT, idx + j * (SIDES + 1) * 2);
}

void koi_draw(float caustics)
{
    static const float zero[4] = { 0, 0, 0, 1 };
    float pos[4], amb[4], dif[4], spec[4], m[4];
    int i, c, e;
    pos[0] = SUN_X; pos[1] = SUN_Y; pos[2] = SUN_Z; pos[3] = 0;
    for (c = 0; c < 3; c++) {
        amb[c] = mood.amb[c] * 0.82f;
        dif[c] = mood.sun[c] * 0.85f;
        spec[c] = mood.sun[c] * 0.9f;
    }
    amb[3] = dif[3] = spec[3] = 1;
    glFragmentLightfvSGIX(GL_FRAGMENT_LIGHT0_SGIX, GL_POSITION, pos);
    glFragmentLightfvSGIX(GL_FRAGMENT_LIGHT0_SGIX, GL_AMBIENT, zero);
    glFragmentLightfvSGIX(GL_FRAGMENT_LIGHT0_SGIX, GL_DIFFUSE, dif);
    glFragmentLightfvSGIX(GL_FRAGMENT_LIGHT0_SGIX, GL_SPECULAR, spec);
    glFragmentLightModelfvSGIX(GL_FRAGMENT_LIGHT_MODEL_AMBIENT_SGIX, amb);
    for (i = 0; i < nbody; i++) {
        Body *b = &body[order[i]];
        BIND(T_KOI + b->k.id);
        for (c = 0; c < 3; c++)
            m[c] = shine[b->k.variety];
        m[3] = 1;
        glFragmentMaterialfvSGIX(GL_FRONT_AND_BACK, GL_SPECULAR, m);
        glFragmentMaterialfSGIX(GL_FRONT_AND_BACK, GL_SHININESS, gloss[b->k.variety]);
        glLightEnviSGIX(GL_LIGHT_ENV_MODE_SGIX, GL_MODULATE);
        glEnable(GL_FRAGMENT_LIGHTING_SGIX);
        glInterleavedArrays(GL_T2F_N3F_V3F, sizeof(BV), b->v);
        glEnableClientState(GL_COLOR_ARRAY);
        glColorPointer(4, GL_UNSIGNED_BYTE, 0, b->tint);
        skin();
        glDisable(GL_FRAGMENT_LIGHTING_SGIX);
        if (caustics > 0.01f) {         /* sunlight rippling over its back */
            glDisable(GL_TEXTURE_2D);
            glEnable(GL_TEXTURE_3D_EXT);
            glBindTexture(GL_TEXTURE_3D_EXT, tex[T_CAUSTIC]);
            glEnable(GL_BLEND);
            glBlendFunc(GL_DST_COLOR, GL_ONE);
            glDepthFunc(GL_EQUAL);
            glTexCoordPointer(3, GL_FLOAT, 0, b->tc);
            glColorPointer(4, GL_UNSIGNED_BYTE, 0, b->net);
            skin();
            glDepthFunc(GL_LEQUAL);
            glDisable(GL_BLEND);
            glDisable(GL_TEXTURE_3D_EXT);
            glEnable(GL_TEXTURE_2D);
        }
        glDisableClientState(GL_COLOR_ARRAY);
        glDisableClientState(GL_NORMAL_ARRAY);
        glDisableClientState(GL_TEXTURE_COORD_ARRAY);
        glDisableClientState(GL_VERTEX_ARRAY);
        /* eyes */
        glLightEnviSGIX(GL_LIGHT_ENV_MODE_SGIX, GL_REPLACE);
        glDisable(GL_TEXTURE_2D);
        m[0] = m[1] = m[2] = 1;
        glFragmentMaterialfvSGIX(GL_FRONT_AND_BACK, GL_SPECULAR, m);
        glFragmentMaterialfSGIX(GL_FRONT_AND_BACK, GL_SHININESS, 60);
        glEnable(GL_FRAGMENT_LIGHTING_SGIX);
        glColor3f(0.02f, 0.02f, 0.03f);
        glEnable(GL_NORMALIZE);
        for (e = 0; e < 2; e++) {
            glPushMatrix();
            glTranslatef(b->eyep[e][0], b->eyep[e][1], b->eyep[e][2]);
            glScalef(b->eyer, b->eyer, b->eyer);
            glCallList(ball);
            glPopMatrix();
        }
        glDisable(GL_NORMALIZE);
        glDisable(GL_FRAGMENT_LIGHTING_SGIX);
        glEnable(GL_TEXTURE_2D);
        /* fins, see-through */
        BIND(T_FIN);
        glEnable(GL_BLEND);
        glBlendFunc(GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA);
        glDepthMask(GL_FALSE);
        glDisable(GL_CULL_FACE);
        glInterleavedArrays(GL_T2F_C4UB_V3F, sizeof(SV), b->fin);
        glDrawArrays(GL_QUADS, 0, b->nfin);
        glDisableClientState(GL_COLOR_ARRAY);
        glDisableClientState(GL_TEXTURE_COORD_ARRAY);
        glDisableClientState(GL_VERTEX_ARRAY);
        glEnable(GL_CULL_FACE);
        glDepthMask(GL_TRUE);
        glDisable(GL_BLEND);
    }
}

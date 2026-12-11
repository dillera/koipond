/* Textures: two painted beforehand by mkgarden, the rest made here at
 * startup. Everything is procedural. */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "koigl.h"

GLuint tex[T_N];

/* ------------------------------------------------------------ SGI images */

static unsigned char *load(const char *path, int *w, int *h, int *z)
{
    unsigned char hd[512], *px, *row;
    FILE *f = fopen(path, "rb");
    int c, x, y;
    if (!f) {
        perror(path);
        return 0;
    }
    if (fread(hd, 1, 512, f) != 512 || hd[0] != 1 || hd[1] != 0xda || hd[2] || hd[3] != 1) {
        fprintf(stderr, "%s: not a verbatim SGI image\n", path);
        fclose(f);
        return 0;
    }
    *w = hd[6] << 8 | hd[7];
    *h = hd[8] << 8 | hd[9];
    *z = hd[11];
    px = (unsigned char *)malloc((size_t)*w * *h * *z);
    row = (unsigned char *)malloc(*w);
    for (c = 0; c < *z; c++)
        for (y = *h - 1; y >= 0; y--) {
            if (fread(row, 1, *w, f) != (size_t)*w) {
                fprintf(stderr, "%s: cut short\n", path);
                fclose(f);
                free(px);
                free(row);
                return 0;
            }
            for (x = 0; x < *w; x++)
                px[((size_t)y * *w + x) * *z + c] = row[x];
        }
    free(row);
    fclose(f);
    return px;
}

/* ------------------------------------------------------------ uploading */

static int skip;                        /* leave the largest size out */

static void upload(int t, const unsigned char *px, int w, int h, int z, GLint inner, int repeat)
{
    GLenum fmt = z == 4 ? GL_RGBA : GL_RGB;
    unsigned char *a = (unsigned char *)malloc((size_t)w * h * z), *b;
    int level = 0, x, y, c;
    memcpy(a, px, (size_t)w * h * z);
    glBindTexture(GL_TEXTURE_2D, tex[t]);
    glPixelStorei(GL_UNPACK_ALIGNMENT, 1);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, repeat ? GL_REPEAT : GL_CLAMP_TO_EDGE_SGIS);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, repeat ? GL_REPEAT : GL_CLAMP_TO_EDGE_SGIS);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
    /* trilinear costs the V12 twice what this does */
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR_MIPMAP_NEAREST);
    for (;;) {
        int nw = w > 1 ? w / 2 : 1, nh = h > 1 ? h / 2 : 1;
        if (!skip)
            glTexImage2D(GL_TEXTURE_2D, level++, inner, w, h, 0, fmt, GL_UNSIGNED_BYTE, a);
        skip = 0;
        if (w == 1 && h == 1)
            break;
        b = (unsigned char *)malloc((size_t)nw * nh * z);
        for (y = 0; y < nh; y++)
            for (x = 0; x < nw; x++) {
                int x0 = x * w / nw, y0 = y * h / nh, x1 = w > 1 ? x0 + 1 : x0, y1 = h > 1 ? y0 + 1 : y0;
                const unsigned char *p[4];
                p[0] = a + (y0 * w + x0) * z;
                p[1] = a + (y0 * w + x1) * z;
                p[2] = a + (y1 * w + x0) * z;
                p[3] = a + (y1 * w + x1) * z;
                for (c = 0; c < z; c++) {
                    if (z == 4 && c < 3) {
                        /* weigh colours by coverage, so edges don't darken */
                        int s = 0, n = 0, k;
                        for (k = 0; k < 4; k++) {
                            s += p[k][c] * (p[k][3] + 1);
                            n += p[k][3] + 1;
                        }
                        b[(y * nw + x) * z + c] = (unsigned char)(s / n);
                    } else {
                        b[(y * nw + x) * z + c] = (unsigned char)((p[0][c] + p[1][c] + p[2][c] + p[3][c] + 2) / 4);
                    }
                }
            }
        free(a);
        a = b;
        w = nw;
        h = nh;
    }
    free(a);
}

void tex_upload(int t, const unsigned char *rgba, int w, int h, int repeat)
{
    upload(t, rgba, w, h, 4, GL_RGBA8, repeat);
}

/* ------------------------------------------------------------ painting */

static unsigned char cv[512 * 512 * 4];
static int cw, ch;

static void canvas(int w, int h, float r, float g, float b, float a)
{
    int i;
    cw = w;
    ch = h;
    for (i = 0; i < w * h; i++) {
        cv[i * 4] = (unsigned char)(255 * r);
        cv[i * 4 + 1] = (unsigned char)(255 * g);
        cv[i * 4 + 2] = (unsigned char)(255 * b);
        cv[i * 4 + 3] = (unsigned char)(255 * a);
    }
}

static void put(int x, int y, float r, float g, float b, float a)
{
    unsigned char *o = cv + (y * cw + x) * 4;
    o[0] = (unsigned char)(255 * clampf(r, 0, 1));
    o[1] = (unsigned char)(255 * clampf(g, 0, 1));
    o[2] = (unsigned char)(255 * clampf(b, 0, 1));
    o[3] = (unsigned char)(255 * clampf(a, 0, 1));
}

static void done(int t, int repeat)
{
    tex_upload(t, cv, cw, ch, repeat);
}

static float leaf5(float dx, float dy, float s, float ang)      /* a maple leaf, + inside */
{
    float r = hypotf(dx, dy), th = atan2f(dy, dx) - ang, c = cosf(th - PI);
    float lobe = 0.30f + 0.70f * powf(fabsf(cosf(th * 2.5f)), 0.9f);
    return s * lobe * (0.72f + 0.28f * c * c) - r;
}

static void leaf_into(float cx, float cy, float s, float ang, float lit)
{
    int x, y;
    for (y = (int)(cy - s); y <= (int)(cy + s) + 1; y++)
        for (x = (int)(cx - s); x <= (int)(cx + s) + 1; x++)
            if (x >= 0 && y >= 0 && x < cw && y < ch) {
                float d = leaf5(x - cx, y - cy, s, ang);
                if (d > 0) {
                    float vein = 1 - 0.2f * smoothf(1 - fabsf(sinf((atan2f(y - cy, x - cx) - ang) * 2.5f)) * 5);
                    put(x, y, lit * vein, lit * vein, lit * vein, 1);
                }
            }
}

/* a slim blade or leaf from one point to another */
static void blade(float x0, float y0, float x1, float y1, float wide, float r, float g, float b)
{
    int x, y;
    float dx = x1 - x0, dy = y1 - y0, l2 = dx * dx + dy * dy + 1e-3f, l = sqrtf(l2);
    for (y = 0; y < ch; y++)
        for (x = 0; x < cw; x++) {
            float t = ((x - x0) * dx + (y - y0) * dy) / l2, n = ((x - x0) * -dy + (y - y0) * dx) / l;
            if (t > 0 && t < 1) {
                float w = wide * sinf(PI * (0.12f + 0.88f * t)) + 0.2f, k = 1 - 0.35f * fabsf(n) / w;
                if (fabsf(n) < w)
                    put(x, y, r * k, g * k, b * k, 1);
            }
        }
}

int tex_init(const char *dir)
{
    char path[1024];
    unsigned char *px;
    int w, h, z, x, y, i;

    glGenTextures(T_N, tex);
    sprintf(path, "%s/ground.rgb", dir);
    if (!(px = load(path, &w, &h, &z)))
        return 0;
    /* a full screen leaves the V12 little room for so large a texture: then
     * it goes in with 16 bits a pixel, or failing that at half the size.
     * GL doesn't notice until it's drawn with. */
    for (i = 0; i < 3; i++) {
        while (glGetError())
            ;
        skip = i == 2;
        upload(T_GROUND, px, w, h, z, i == 1 ? GL_RGB5 : GL_RGB8, 0);
        glBegin(GL_TRIANGLES);
        glTexCoord2f(0, 0); glVertex2f(-1, -1);
        glTexCoord2f(1, 0); glVertex2f(1, -1);
        glTexCoord2f(1, 1); glVertex2f(1, 1);
        glEnd();
        glFinish();
        if (!glGetError())
            break;
        fprintf(stderr, "koipond: short of texture memory\n");
    }
    free(px);

    sprintf(path, "%s/caustic.bw", dir);
    if (!(px = load(path, &w, &h, &z)))
        return 0;
    glBindTexture(GL_TEXTURE_3D_EXT, tex[T_CAUSTIC]);
    glTexParameteri(GL_TEXTURE_3D_EXT, GL_TEXTURE_MIN_FILTER, GL_LINEAR);
    glTexParameteri(GL_TEXTURE_3D_EXT, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
    glTexParameteri(GL_TEXTURE_3D_EXT, GL_TEXTURE_WRAP_S, GL_REPEAT);
    glTexParameteri(GL_TEXTURE_3D_EXT, GL_TEXTURE_WRAP_T, GL_REPEAT);
    glTexParameteri(GL_TEXTURE_3D_EXT, GL_TEXTURE_WRAP_R_EXT, GL_REPEAT);
    glTexImage3DEXT(GL_TEXTURE_3D_EXT, 0, GL_LUMINANCE8, w, w, h / w, 0, GL_LUMINANCE, GL_UNSIGNED_BYTE, px);
    free(px);

    glBindTexture(GL_TEXTURE_2D, tex[T_MIRROR]);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE_SGIS);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE_SGIS);
    glTexImage2D(GL_TEXTURE_2D, 0, GL_RGB8, MIRROR, MIRROR, 0, GL_RGB, GL_UNSIGNED_BYTE, 0);

    frnd_seed(321);
    canvas(128, 128, 1, 1, 1, 1);
    for (y = 0; y < 128; y++)           /* stone: speckled, a little lichen */
        for (x = 0; x < 128; x++) {
            float n = 0.62f + 0.34f * fbm2d(61, x / 18.0f, y / 18.0f, 4), s = noise2d(62, x / 1.7f, y / 1.7f);
            float li = clampf((fbm2d(63, x / 22.0f, y / 22.0f, 3) - 0.60f) * 7, 0, 1) * 0.6f;
            n += s > 0.82f ? 0.14f : s < 0.16f ? -0.12f : 0;
            put(x, y, lerpf(n, 0.74f, li), lerpf(n * 0.98f, 0.76f, li), lerpf(n * 0.93f, 0.48f, li), 1);
        }
    done(T_STONE, 1);

    canvas(128, 128, 0.4f, 0.4f, 0.4f, 0);
    for (i = 0; i < 900; i++) {         /* a bush's leaves, some of them flowers (alpha = leaf) */
        float cx = frnd() * 128, cy = frnd() * 128, r = 2.5f + frnd() * 3, l = 0.40f + 0.6f * i / 900 * (0.7f + 0.3f * frnd());
        for (y = (int)(cy - r); y <= cy + r; y++)
            for (x = (int)(cx - r); x <= cx + r; x++) {
                float dx = x - cx, dy = y - cy;
                if (dx * dx + dy * dy * 1.8f < r * r)
                    put(x & 127, y & 127, l, l, l, 1);
            }
    }
    done(T_BUSH, 1);

    canvas(128, 128, 0.7f, 0.7f, 0.7f, 0);
    for (i = 0; i < 46; i++) {          /* a spray of maple leaves */
        float a = frnd() * 2 * PI, r = 50 * sqrtf(frnd());
        leaf_into(64 + cosf(a) * r, 64 + sinf(a) * r, 10 + frnd() * 6, frnd() * 6, 0.55f + 0.45f * i / 46);
    }
    done(T_LEAVES, 0);

    canvas(64, 64, 1, 1, 1, 0);
    leaf_into(32, 32, 30, PI / 2, 1);
    done(T_LEAF, 0);

    canvas(128, 128, 0.4f, 0.55f, 0.2f, 0);
    for (i = 0; i < 34; i++) {          /* bamboo leaves, hanging */
        float x0 = 20 + frnd() * 88, y0 = 80 + frnd() * 44, a = -PI / 2 + (frnd() - 0.5f) * 1.9f, l = 34 + frnd() * 30;
        float k = 0.55f + 0.45f * i / 34;
        blade(x0, y0, x0 + cosf(a) * l, y0 + sinf(a) * l, 3.4f, 0.62f * k, 0.80f * k, 0.30f * k);
    }
    done(T_BAMBOO, 0);

    canvas(32, 128, 1, 1, 1, 1);
    for (y = 0; y < 128; y++)           /* a bamboo stalk: a node every 64 */
        for (x = 0; x < 32; x++) {
            float n = 0.85f + 0.15f * noise2d(64, x / 3.0f, y / 40.0f), q = (y & 63);
            n *= q < 2 ? 0.55f : q < 4 ? 1.15f : q < 9 ? 0.85f : 1;
            put(x, y, 0.58f * n, 0.68f * n, 0.28f * n, 1);
        }
    done(T_STALK, 1);

    canvas(128, 128, 1, 1, 1, 1);
    for (y = 0; y < 128; y++)           /* weathered boards, three abreast */
        for (x = 0; x < 128; x++) {
            int bd = y * 3 / 128, e = y * 3 % 128;
            float n = fbm2d(65 + bd, x / 40.0f, y / 2.6f, 3), l = 0.72f + 0.5f * n - 0.05f * bd;
            if (e < 6 || e > 121)
                l *= 0.42f;
            put(x, y, 0.74f * l, 0.60f * l, 0.45f * l, 1);
        }
    done(T_WOOD, 1);

    canvas(64, 64, 1, 1, 1, 1);
    for (y = 0; y < 64; y++)            /* roof tiles */
        for (x = 0; x < 64; x++) {
            float u = (x & 31) / 32.0f, v = (y & 31) / 32.0f;
            float l = 0.35f + 0.45f * sinf(u * PI) + 0.1f * noise2d(66, x / 2.0f, y / 2.0f);
            if (v < 0.12f)
                l *= 0.5f;
            put(x, y, 0.50f * l, 0.54f * l, 0.58f * l, 1);
        }
    done(T_ROOF, 1);

    canvas(128, 64, 1, 1, 1, 1);
    for (y = 0; y < 64; y++)            /* a plaster wall on a stone footing, v up */
        for (x = 0; x < 128; x++) {
            float n = fbm2d(67, x / 16.0f, y / 16.0f, 3), l = 0.84f + 0.16f * n;
            float st = clampf(1.2f - y / 22.0f, 0, 1) * 0.28f * n;
            if (y < 8)
                put(x, y, 0.42f * l, 0.41f * l, 0.39f * l, 1);
            else if (y > 57 || (x & 63) < 4)
                put(x, y, 0.36f * l, 0.27f * l, 0.20f * l, 1);
            else
                put(x, y, (0.90f - st) * l, (0.86f - st) * l, (0.77f - st) * l, 1);
        }
    done(T_PLASTER, 1);

    canvas(128, 128, 0.25f, 0.45f, 0.15f, 0);
    for (y = 0; y < 128; y++)           /* a lily pad, notched toward +x */
        for (x = 0; x < 128; x++) {
            float dx = (x - 63.5f) / 62, dy = (y - 63.5f) / 62, r = hypotf(dx, dy), th = atan2f(dy, dx);
            float edge = 0.95f + 0.025f * sinf(3 * th + 1) + 0.02f * sinf(7 * th), f = edge - r, notch = (fabsf(th) - 0.13f) * r;
            float l = 0.80f + 0.30f * fbm2d(68, x / 9.0f, y / 9.0f, 3), ve = fabsf(sinf(th * 7));
            if (notch < f)
                f = notch;
            if (f <= 0)
                continue;
            if (ve < 0.10f + 0.05f / (r + 0.1f) && r > 0.1f)
                l *= 1.18f;
            l *= 0.82f + 0.22f * r;
            if (f < 0.05f)
                l *= 0.68f;
            put(x, y, 0.80f * l, 0.88f * l, 0.62f * l, 1);
        }
    done(T_PAD, 0);

    canvas(64, 64, 1, 1, 1, 0);
    for (y = 0; y < 64; y++)            /* a fin: rays, thinning to the edge (v out along them) */
        for (x = 0; x < 64; x++) {
            float u = x / 63.0f, v = y / 63.0f, ray = 0.5f + 0.5f * cosf(u * 2 * PI * 13);
            float a = 0.46f + 0.50f * ray * ray * (1 - 0.3f * v), l = 0.80f + 0.20f * ray;
            a *= 1 - 0.50f * v * v;
            if (v > 0.90f)
                a *= clampf((1 - v) * 10 + 0.35f * sinf(u * 70), 0, 1);
            if (u < 0.04f || u > 0.96f)
                a = a * 0.4f + 0.5f * (1 - v);
            put(x, y, l, l, l, a);
        }
    done(T_FIN, 0);

    canvas(64, 64, 1, 1, 1, 0);
    for (y = 0; y < 64; y++)
        for (x = 0; x < 64; x++) {
            float r = hypotf(x - 31.5f, y - 31.5f) / 31, a = clampf(1 - r, 0, 1);
            put(x, y, 1, 1, 1, a * a * (0.7f + 0.3f * a));
        }
    done(T_GLOW, 0);

    canvas(256, 256, 1, 1, 1, 0);
    for (y = 0; y < 256; y++)           /* clouds, tiling */
        for (x = 0; x < 256; x++) {
            float n = 0, u = x / 256.0f, v = y / 256.0f;
            float a = fbm2d(69, u * 6, v * 6, 5), b = fbm2d(69, (u - 1) * 6, v * 6, 5);
            float c = fbm2d(69, u * 6, (v - 1) * 6, 5), d = fbm2d(69, (u - 1) * 6, (v - 1) * 6, 5);
            float su = smoothf(u), sv = smoothf(v);
            n = lerpf(lerpf(a, b, su), lerpf(c, d, su), sv);
            n = clampf((n - 0.44f) * 4.5f, 0, 1);
            put(x, y, 1, 1, 1, n * n * (3 - 2 * n));
        }
    done(T_CLOUD, 1);

    canvas(512, 128, 0, 0, 0, 0);
    for (x = 0; x < 512; x++) {         /* far hills and a certain mountain, v up */
        float u = x / 512.0f, w2 = u * 2 * PI;
        float far_ = 46 + 10 * sinf(w2 * 3 + 1) + 6 * sinf(w2 * 7) + 5 * fbm2d(70, x / 16.0f, 0, 3);
        float near_ = 22 + 7 * sinf(w2 * 4 + 2) + 5 * sinf(w2 * 9 + 1) + 7 * noise2d(71, x / 3.0f, 0);
        float m = fabsf(u - 0.5f) * 512, fuji = 112 - m * 0.95f + 0.0042f * m * m;
        if (m > 100)
            fuji = 0;
        if (fuji > 108)
            fuji = 108 + noise2d(73, x / 2.0f, 0) * 2;
        for (y = 0; y < 128; y++) {
            float fog = y / 128.0f;
            if (y < near_) {
                float k = 0.75f + 0.4f * noise2d(72, x / 2.0f, y / 2.0f);
                put(x, y, 0.22f * k, 0.34f * k, 0.22f * k, 1);
            } else if (y < far_) {
                put(x, y, 0.42f + 0.15f * fog, 0.55f + 0.1f * fog, 0.60f + 0.1f * fog, 1);
            } else if (y < fuji) {
                float snow = y > 82 + 9 * noise2d(74, x / 3.0f, y / 20.0f) + 4 * sinf(x * 0.5f);
                put(x, y, snow ? 0.96f : 0.50f, snow ? 0.97f : 0.60f, snow ? 1 : 0.76f, 1);
            }
        }
    }
    done(T_HILLS, 1);

    canvas(64, 64, 0.3f, 0.5f, 0.15f, 0);
    for (i = 0; i < 26; i++) {          /* a tuft of grass */
        float x0 = 22 + frnd() * 20, l = 30 + frnd() * 32, a = PI / 2 + (frnd() - 0.5f) * 1.2f, k = 0.6f + 0.4f * frnd();
        blade(x0, -2, x0 + cosf(a) * l, sinf(a) * l, 1.5f, 0.45f * k, 0.66f * k, 0.22f * k);
    }
    done(T_GRASS, 0);

    canvas(64, 64, 1, 1, 1, 1);
    for (y = 0; y < 64; y++)            /* lantern paper, brightest low down, on a wooden frame */
        for (x = 0; x < 64; x++) {
            float dx = (x - 32) / 34.0f, dy = (y - 22) / 44.0f, l = clampf(1.12f - (dx * dx + dy * dy) * 0.75f, 0, 1);
            l *= 0.93f + 0.07f * noise2d(75, x / 2.0f, y / 9.0f);
            if (x < 3 || x > 60 || y < 3 || y > 60 || x == 31 || x == 32)
                put(x, y, 0.25f, 0.13f, 0.06f, 1);
            else
                put(x, y, l, l * 0.80f, l * 0.48f, 1);
        }
    done(T_PAPER, 0);

    canvas(64, 32, 1, 1, 1, 0);
    for (y = 0; y < 32; y++)            /* a dragonfly's wing: u root to tip */
        for (x = 0; x < 64; x++) {
            float u = x / 63.0f, v = (y - 16) / 16.0f, half = 0.35f + 0.6f * sinf(u * PI * 0.85f + 0.25f) * (u < 0.97f);
            float d = half - fabsf(v);
            int vein = (x % 7 == 0) || (y % 6 == 0) || fabsf(v) < 0.07f;
            if (d < 0 || u > 0.985f)
                continue;
            if (u > 0.84f && u < 0.94f && v < -0.2f)
                put(x, y, 0.35f, 0.12f, 0.08f, 0.95f);
            else if (d < 0.12f || vein)
                put(x, y, 0.35f, 0.24f, 0.16f, 0.75f);
            else
                put(x, y, 0.98f, 0.93f, 0.78f, 0.34f);
        }
    done(T_WING, 0);

    canvas(32, 64, 0, 0, 0, 0);
    for (y = 0; y < 64; y++)            /* a soft-edged shadow: u across, v along */
        for (x = 0; x < 32; x++) {
            float u = fabsf(x / 31.0f * 2 - 1), v = y / 63.0f;
            put(x, y, 0, 0, 0, smoothf((1 - u) / 0.45f) * smoothf(v / 0.06f) * smoothf((1 - v) / 0.16f));
        }
    done(T_SOFT, 0);

    canvas(64, 64, 0.2f, 0.4f, 0.2f, 0);
    for (i = 0; i < 90; i++) {          /* pine needles, a round tuft */
        float a = frnd() * 2 * PI, l = 14 + frnd() * 17, k = 0.5f + 0.5f * i / 90;
        blade(32, 32, 32 + cosf(a) * l, 32 + sinf(a) * l, 1.2f, 0.42f * k, 0.62f * k, 0.34f * k);
    }
    done(T_NEEDLES, 0);

    canvas(32, 64, 1, 1, 1, 0);
    for (y = 0; y < 64; y++)            /* a sunbeam under water */
        for (x = 0; x < 32; x++) {
            float u = fabsf(x / 31.0f * 2 - 1), v = y / 63.0f;
            put(x, y, 1, 1, 1, (1 - u) * (1 - u) * smoothf(v * 3) * (1 - 0.8f * (1 - v)));
        }
    done(T_RAY, 0);
    return 1;
}

/* The light: the time of day, the weather, and the sky they make. */
#include <stdlib.h>
#include "koigl.h"

Mood mood;
float rain;

static const Mood moods[TIMES] = {
    /* day */
    { { 1.00f, 0.96f, 0.88f }, { 0.50f, 0.54f, 0.58f }, { 1, 1, 1 },
      { 0.22f, 0.45f, 0.82f }, { 0.80f, 0.89f, 0.95f }, { 1, 1, 1, 0.9f },
      { 0.055f, 0.23f, 0.22f }, 0.85f, 1.0f, 0, 0, 1, 0 },
    /* dusk */
    { { 1.00f, 0.56f, 0.28f }, { 0.44f, 0.36f, 0.42f }, { 0.95f, 0.70f, 0.58f },
      { 0.20f, 0.20f, 0.44f }, { 1.00f, 0.56f, 0.28f }, { 1.0f, 0.62f, 0.48f, 0.95f },
      { 0.10f, 0.17f, 0.18f }, 0.45f, 1.0f, 0.12f, 0, 0.75f, 0.65f },
    /* night */
    { { 0.34f, 0.43f, 0.62f }, { 0.15f, 0.18f, 0.29f }, { 0.25f, 0.32f, 0.50f },
      { 0.010f, 0.020f, 0.065f }, { 0.07f, 0.11f, 0.21f }, { 0.22f, 0.26f, 0.38f, 0.5f },
      { 0.015f, 0.05f, 0.075f }, 0.14f, 0.9f, 1, 1, 0.35f, 1 },
};

static Mood dry;                        /* before the rain's had its say */
static int time_now, raining;

#define NSTARS 700
static float star[NSTARS][4];

void sky_init(void)
{
    int i;
    frnd_seed(7);
    for (i = 0; i < NSTARS; i++) {
        float a = frnd() * 2 * PI, s = 0.06f + 0.94f * frnd(), c = sqrtf(1 - s * s);
        star[i][0] = cosf(a) * c * 900;
        star[i][1] = s * 900;
        star[i][2] = sinf(a) * c * 900;
        star[i][3] = 0.25f + 0.75f * frnd() * frnd();
    }
}

void sky_set(int t, int rainy, int at_once)
{
    time_now = t;
    raining = rainy;
    if (at_once) {
        dry = moods[t];
        rain = (float)rainy;
        sky_tick(0);
    }
}

int sky_time(void)
{
    return time_now;
}

void sky_tick(float dt)
{
    float *a = (float *)&dry, k = 1 - expf(-dt * 0.55f), d = dt * 0.2f;
    const float *b = (const float *)&moods[time_now];
    int i;
    for (i = 0; i < (int)(sizeof(Mood) / sizeof(float)); i++)
        a[i] += (b[i] - a[i]) * k;
    rain = raining ? (rain + d > 1 ? 1 : rain + d) : (rain - d < 0 ? 0 : rain - d);
    mood = dry;
    if (rain > 0) {
        /* cloud over: the colour goes, and the sun with it */
        float g = dry.horizon[0] * 0.3f + dry.horizon[1] * 0.4f + dry.horizon[2] * 0.3f;
        for (i = 0; i < 3; i++) {
            static const float cool[3] = { 0.94f, 1.0f, 1.04f };
            mood.sun[i] = lerpf(dry.sun[i], g * 0.42f * cool[i], rain);
            mood.amb[i] = lerpf(dry.amb[i], dry.amb[i] * 0.4f + g * 0.45f * cool[i], rain);
            mood.ground[i] = lerpf(dry.ground[i], (dry.ground[0] + dry.ground[1] + dry.ground[2]) * 0.23f * cool[i], rain);
            mood.zenith[i] = lerpf(dry.zenith[i], g * 0.50f * cool[i], rain);
            mood.horizon[i] = lerpf(dry.horizon[i], g * 0.72f * cool[i], rain);
            mood.cloud[i] = lerpf(dry.cloud[i], g * 0.55f * cool[i], rain);
        }
        mood.caustic *= 1 - 0.95f * rain;
        mood.glint *= 1 - 0.8f * rain;
        mood.stars *= 1 - rain;
        mood.moon *= 1 - rain;
        mood.sunny *= 1 - 0.85f * rain;
    }
}

static void ball_of_light(const float *dir, float size, const float *c, float a, int t)
{
    float p[3];
    int i;
    for (i = 0; i < 3; i++)
        p[i] = dir[i] * 850;
    BIND(t);
    glColor4f(c[0], c[1], c[2], a);
    glBegin(GL_QUADS);
    for (i = 0; i < 4; i++) {
        float sx = (i == 1 || i == 2) ? size : -size, sy = i > 1 ? size : -size;
        glTexCoord2f(sx > 0, sy > 0);
        glVertex3f(p[0] + eyeright[0] * sx + eyeup[0] * sy, p[1] + eyeright[1] * sx + eyeup[1] * sy,
                   p[2] + eyeright[2] * sx + eyeup[2] * sy);
    }
    glEnd();
}

/* round the eye, behind everything */
void sky_draw(void)
{
    static const float elev[6] = { -0.15f, 0.02f, 0.14f, 0.34f, 0.70f, 1.571f };
    float c[6][3];
    int i, j, k;
    glPushMatrix();
    glTranslatef(eye[0], 0, eye[2]);
    glDepthMask(GL_FALSE);
    glDepthRange(1, 1);                 /* behind everything, whenever it's drawn */
    glDisable(GL_CULL_FACE);
    glDisable(GL_TEXTURE_2D);
    for (j = 0; j < 6; j++)
        for (k = 0; k < 3; k++) {
            static const float t[6] = { 0, 0, 0.25f, 0.60f, 0.88f, 1 };
            c[j][k] = lerpf(mood.horizon[k], mood.zenith[k], t[j]);
        }
    for (j = 0; j < 5; j++) {
        glBegin(GL_TRIANGLE_STRIP);
        for (i = 0; i <= 24; i++) {
            float a = i * 2 * PI / 24;
            for (k = 0; k < 2; k++) {
                float e = elev[j + k];
                glColor3fv(c[j + k]);
                glVertex3f(cosf(a) * cosf(e) * 1000, sinf(e) * 1000, sinf(a) * cosf(e) * 1000);
            }
        }
        glEnd();
    }
    glEnable(GL_BLEND);
    if (mood.stars > 0.02f) {
        glBlendFunc(GL_SRC_ALPHA, GL_ONE);
        glPointSize(2);
        glEnable(GL_POINT_SMOOTH);
        glBegin(GL_POINTS);
        for (i = 0; i < NSTARS; i++) {
            float tw = 0.8f + 0.2f * sinf(now * 3 + i * 1.7f);
            glColor4f(1, 0.97f, 0.9f, star[i][3] * mood.stars * tw);
            glVertex3fv(star[i]);
        }
        glEnd();
        glDisable(GL_POINT_SMOOTH);
        glPointSize(1);
    }
    glEnable(GL_TEXTURE_2D);
    /* the sun, or the moon, over the north wall */
    glBlendFunc(GL_SRC_ALPHA, GL_ONE);
    {
        static const float sun[3] = { -0.35f, 0.62f, -0.70f }, moon[3] = { 0.10f, 0.56f, -0.82f };
        static const float warm[3] = { 1, 0.97f, 0.90f }, pale[3] = { 1.0f, 0.98f, 0.90f }, cool[3] = { 0.55f, 0.65f, 0.95f };
        if (mood.moon < 0.9f) {
            float a = mood.sunny * (1 - mood.moon);
            ball_of_light(sun, 300, mood.sun, 0.28f * a, T_GLOW);
            ball_of_light(sun, 95, warm, 1.0f * a, T_GLOW);
        }
        if (mood.moon > 0.02f) {
            ball_of_light(moon, 260, cool, 0.35f * mood.moon, T_GLOW);
            glDisable(GL_TEXTURE_2D);
            {
                float m[3];
                for (k = 0; k < 3; k++)
                    m[k] = moon[k] * 850;
                glColor4f(pale[0], pale[1], pale[2], mood.moon);
                glBegin(GL_TRIANGLE_FAN);
                for (i = 0; i <= 32; i++) {
                    float a = i * 2 * PI / 32, s = 36 * sinf(a), q = 36 * cosf(a);
                    glVertex3f(m[0] + eyeright[0] * q + eyeup[0] * s, m[1] + eyeright[1] * q + eyeup[1] * s,
                               m[2] + eyeright[2] * q + eyeup[2] * s);
                }
                glEnd();
            }
            glEnable(GL_TEXTURE_2D);
        }
    }
    /* clouds: a high flat sheet, fading out far off */
    glBlendFunc(GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA);
    BIND(T_CLOUD);
    for (j = 0; j < 4; j++) {
        static const float rad[5] = { 0, 600, 1300, 2400, 3800 };
        static const float al[5] = { 1, 1, 0.8f, 0.4f, 0 };
        glBegin(GL_TRIANGLE_STRIP);
        for (i = 0; i <= 24; i++) {
            float a = i * 2 * PI / 24;
            for (k = 0; k < 2; k++) {
                float r = rad[j + k], x = cosf(a) * r, z = sinf(a) * r;
                glColor4f(mood.cloud[0], mood.cloud[1], mood.cloud[2], mood.cloud[3] * al[j + k]);
                glTexCoord2f(x / 1500 + now * 0.0022f, z / 1500 + now * 0.0009f);
                glVertex3f(x, 420, z);
            }
        }
        glEnd();
    }
    /* the hills */
    BIND(T_HILLS);
    for (k = 0; k < 3; k++)
        c[0][k] = clampf(mood.amb[k] * 0.9f + mood.horizon[k] * 0.42f, 0, 1);
    glColor4f(c[0][0], c[0][1], c[0][2], 1);
    glBegin(GL_TRIANGLE_STRIP);
    for (i = 0; i <= 32; i++) {
        float a = i * 2 * PI / 32;      /* the mountain to the north */
        glTexCoord2f(i / 32.0f * 3, 0.01f);
        glVertex3f(sinf(a) * 960, -30, cosf(a) * 960);
        glTexCoord2f(i / 32.0f * 3, 0.98f);
        glVertex3f(sinf(a) * 960, 230, cosf(a) * 960);
    }
    glEnd();
    glDisable(GL_BLEND);
    glEnable(GL_CULL_FACE);
    glDepthRange(0, 1);
    glDepthMask(GL_TRUE);
    glPopMatrix();
}

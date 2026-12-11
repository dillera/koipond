/* Koi Pond for SGI: the Amiga's koi pond as a garden you can look round,
 * in OpenGL. This is the window, the camera, the keys and the frame. */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>
#include <sys/time.h>
#include <X11/Xlib.h>
#include <X11/Xutil.h>
#include <X11/Xatom.h>
#include <X11/keysym.h>
#include <GL/glx.h>
#include "koigl.h"

float now, eye[3], eyedir[3], eyeright[3], eyeup[3], clip[16];
int submerged;

static Display *dpy;
static Window win;
static GLXContext ctx;
static GLXPbuffer pbuf;
static int W = 0, H = 0, quit;
static GLuint font;
static int fonth = 18;
static XFontStruct *fs;

enum { GARDEN, ABOVE, FOLLOW, VERANDA, UNDER, VIEWS };
static const char *viewname[VIEWS] = { "The garden", "From above", "Following a koi", "From the veranda", "Under water" };
static int view = GARDEN, sound = 1, koto, rainy, showhelp, showinfo, showfps, tour;
static float turn, tilt, zoom = 1, fade, fadeto = 1, viewage, fps;
static int nextview = -1;
static char note[64];
static float notetime;

static const char *help[] = {
    "Koi Pond", "", "click\tscatter food", "drag\tlook round; right drag or wheel: nearer, further",
    "0 - 9\thow many koi", "Ctrl 1-4\thow many dragonflies", "V, F1-F5\tanother view", "T\tday, dusk, night",
    "R\train", "S\tsound", "M\ta koto", "A\ttake the tour", "D\tframes a second", "I\tinformation", "H\tthis help", "Esc\tleave",
};

static double clock_now(void)
{
    struct timeval t;
    gettimeofday(&t, 0);
    return t.tv_sec + t.tv_usec * 1e-6;
}

double prof_clock(void)
{
    return clock_now();
}

static void say(const char *s)
{
    strncpy(note, s, sizeof note - 1);
    notetime = 2.5f;
}

/* ------------------------------------------------------------ camera */

static float at[3], want_eye[3], want_at[3];

static void orbit(float az, float el, float d, float x, float y, float z)
{
    el = clampf(el, 0.05f, 1.57f);
    want_at[0] = x; want_at[1] = y; want_at[2] = z;
    want_eye[0] = x + sinf(az) * cosf(el) * d;
    want_eye[1] = y + sinf(el) * d;
    want_eye[2] = z + cosf(az) * cosf(el) * d;
}

static void camera(float dt, int jump)
{
    float k = jump ? 1 : 1 - expf(-dt * 1.6f), d, floor;
    static int who;
    const Koi3 *f;
    int i;
    submerged = view == UNDER;
    who = koi_count() ? who % koi_count() : 0;
    f = koi_count() ? koi_get(who) : 0;
    switch (view) {
    case GARDEN:
        orbit(turn + sinf(now * 0.06f) * 0.22f, 0.60f + tilt + sinf(now * 0.043f) * 0.05f, 335 * zoom, 157, 0, 128);
        break;
    case ABOVE:
        orbit(turn, 1.56f + tilt, 372 * zoom, 160, 0, 128);
        break;
    case VERANDA:
        orbit(turn + sinf(now * 0.05f) * 0.12f, 0.17f + tilt, 250 * zoom, 160, 8, 110);
        break;
    case FOLLOW:
        if (f)
            orbit(turn + PI * 1.5f - f->heading + PI - PI * 0.0f, 0.62f + tilt, 150 * zoom, f->x[3], -4, f->z[3]);
        break;
    case UNDER:
        if (f) {
            float a = now * 0.05f + turn;
            want_at[0] = f->x[4]; want_at[1] = f->y[4] + 2; want_at[2] = f->z[4];
            want_eye[0] = 150 + cosf(a) * 78;
            want_eye[1] = -19 + tilt * 14;
            want_eye[2] = 126 + sinf(a) * 52;
        }
        k *= 0.6f;
        break;
    }
    if (jump)
        k = 1;
    for (i = 0; i < 3; i++) {
        eye[i] += (want_eye[i] - eye[i]) * k;
        at[i] += (want_at[i] - at[i]) * k;
    }
    if (!submerged) {
        floor = terrain_y(eye[0], eye[2]) + 8;
        if (eye[1] < floor)
            eye[1] = floor;
        if (eye[1] < 8)
            eye[1] = 8;
    }
    for (i = 0; i < 3; i++)
        eyedir[i] = at[i] - eye[i];
    d = sqrtf(eyedir[0] * eyedir[0] + eyedir[1] * eyedir[1] + eyedir[2] * eyedir[2]) + 1e-5f;
    for (i = 0; i < 3; i++)
        eyedir[i] /= d;
    d = hypotf(eyedir[0], eyedir[2]) + 1e-6f;
    eyeright[0] = -eyedir[2] / d; eyeright[1] = 0; eyeright[2] = eyedir[0] / d;
    eyeup[0] = eyeright[1] * eyedir[2] - eyeright[2] * eyedir[1];
    eyeup[1] = eyeright[2] * eyedir[0] - eyeright[0] * eyedir[2];
    eyeup[2] = eyeright[0] * eyedir[1] - eyeright[1] * eyedir[0];
}

#define FOV 0.344f                      /* tangent of half the view's height */

static void matrices(float *proj, float *v)
{
    float n = submerged ? 1.5f : 6, f = 2600, t = FOV * (submerged ? 1.45f : 1), as = (float)W / H;
    int i, j, k;
    memset(proj, 0, 64);
    proj[0] = 1 / (t * as); proj[5] = 1 / t;
    proj[10] = -(f + n) / (f - n); proj[11] = -1; proj[14] = -2 * f * n / (f - n);
    memset(v, 0, 64);
    for (i = 0; i < 3; i++) {
        v[i * 4] = eyeright[i];
        v[i * 4 + 1] = eyeup[i];
        v[i * 4 + 2] = -eyedir[i];
        v[12] -= eyeright[i] * eye[i];
        v[13] -= eyeup[i] * eye[i];
        v[14] += eyedir[i] * eye[i];
    }
    v[15] = 1;
    for (i = 0; i < 4; i++)
        for (j = 0; j < 4; j++) {
            clip[i * 4 + j] = 0;
            for (k = 0; k < 4; k++)
                clip[i * 4 + j] += proj[k * 4 + j] * v[i * 4 + k];
        }
}

/* ------------------------------------------------------------ a frame */

static void sunlight(void)
{
    float p[4] = { SUN_X, SUN_Y, SUN_Z, 0 }, d[4], a[4];
    int c;
    for (c = 0; c < 3; c++) {
        d[c] = mood.sun[c] * 0.85f;
        a[c] = mood.amb[c] * 0.95f;
    }
    d[3] = a[3] = 1;
    glLightfv(GL_LIGHT0, GL_POSITION, p);
    glLightfv(GL_LIGHT0, GL_DIFFUSE, d);
    glLightModelfv(GL_LIGHT_MODEL_AMBIENT, a);
}

static void text(int x, int y, const char *s)
{
    char part[128];
    const char *tab = strchr(s, '\t');
    int k;
    if (!font)
        return;
    if (tab) {
        strncpy(part, s, tab - s);
        part[tab - s] = 0;
        text(x, y, part);
        text(x + 110, y, tab + 1);
        return;
    }
    glListBase(font);
    for (k = 1; k >= 0; k--) {
        glColor3f(k ? 0 : 1, k ? 0 : 1, k ? 0 : 0.96f);
        glRasterPos2i(x + k, y - k);
        glCallLists(strlen(s), GL_UNSIGNED_BYTE, s);
    }
}

static void centred(int y, const char *s)
{
    text((W - (fs ? XTextWidth(fs, s, strlen(s)) : 0)) / 2, y, s);
}

static void overlay(void)
{
    char s[128];
    int i, n = sizeof help / sizeof help[0];
    glMatrixMode(GL_PROJECTION);
    glLoadIdentity();
    glOrtho(0, W, 0, H, -1, 1);
    glMatrixMode(GL_MODELVIEW);
    glLoadIdentity();
    glDisable(GL_DEPTH_TEST);
    glDisable(GL_TEXTURE_2D);
    glDisable(GL_CULL_FACE);
    glEnable(GL_BLEND);
    glBlendFunc(GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA);
    if (fade < 0.99f) {
        glColor4f(0, 0, 0, 1 - fade);
        glRecti(0, 0, W, H);
    }
    if (showhelp) {
        int h = n * (fonth + 5) + 40, w = 560, y = (H + h) / 2, x = (W - w) / 2;
        glColor4f(0, 0.03f, 0.04f, 0.62f);
        glRecti(x, y - h, x + w, y);
        for (i = 0; i < n; i++)
            text(x + 34, y - 36 - i * (fonth + 5), help[i]);
    }
    if (showinfo) {
        centred(92, "Koi Pond for SGI, after the Amiga's, by Diller 2026 GPL3");
        sprintf(s, "%s, OpenGL %.30s", (const char *)glGetString(GL_RENDERER), (const char *)glGetString(GL_VERSION));
        centred(92 - fonth - 6, s);
    }
    if (notetime > 0)
        centred(36, note);
    if (showfps) {
        sprintf(s, "%.1f frames a second", fps);
        text(16, H - 30, s);
    }
    glDisable(GL_BLEND);
    glEnable(GL_CULL_FACE);
    glEnable(GL_TEXTURE_2D);
    glEnable(GL_DEPTH_TEST);
}

#ifdef PROF
#define MARK(what) mark(__LINE__, what)
static void mark(int line, const char *what)
{
    static double sum[2000], last;
    static int n[2000];
    double t;
    glFinish();
    t = clock_now();
    if (what) {
        sum[line] += t - last;
        if (++n[line] == 60)
            fprintf(stderr, "%6.2f ms %s\n", sum[line] / 60 * 1000, what);
        if (n[line] == 1 && glGetError())
            fprintf(stderr, "error in or before %s\n", what);
    }
    last = clock_now();
}
#else
#define MARK(what)
#endif

static void frame(float a)
{
    float p[16], v[16];
    int mirror;
    static int seen, since;
    MARK("simulation");
    matrices(p, v);
    /* a moment's lag in a reflection doesn't show: every other frame, and
     * looking straight down, when there's hardly any, every fourth */
    mirror = !submerged && W >= MIRROR && H >= MIRROR && (!seen || ++since >= (eyedir[1] < -0.9f ? 4 : 2));
    if (mirror)
        seen = 1, since = 0;
    glMatrixMode(GL_PROJECTION);
    glLoadMatrixf(p);
    glMatrixMode(GL_MODELVIEW);
    if (mirror) {                       /* the garden upside down, for the water */
        static const GLdouble plane[4] = { 0, 1, 0, 0 };
        glViewport(0, 0, MIRROR, MIRROR);
        glScissor(0, 0, MIRROR, MIRROR);
        glEnable(GL_SCISSOR_TEST);
        glClearColor(mood.horizon[0], mood.horizon[1], mood.horizon[2], 1);
        glClear(GL_DEPTH_BUFFER_BIT | GL_STENCIL_BUFFER_BIT);
        glLoadMatrixf(v);
        glScalef(1, -1, 1);
        sky_draw();
        glClipPlane(GL_CLIP_PLANE0, plane);
        glEnable(GL_CLIP_PLANE0);
        MARK("mirror clear and sky");
        sunlight();
        garden_draw(1);
        fx_flies(a);
        fx_night(1);
        glDisable(GL_CLIP_PLANE0);
        glDisable(GL_SCISSOR_TEST);
        BIND(T_MIRROR);
        glCopyTexSubImage2D(GL_TEXTURE_2D, 0, 0, 0, 0, 0, MIRROR, MIRROR);
    }
    MARK("mirror");
    glViewport(0, 0, W, H);
    glLoadMatrixf(v);
    if (submerged) {
        float f[4] = { 0, 0, 0, 1 };
        int c;
        for (c = 0; c < 3; c++)
            f[c] = mood.under[c] * 1.15f;
        glClearColor(f[0], f[1], f[2], 1);
        glFogfv(GL_FOG_COLOR, f);
        glFogi(GL_FOG_MODE, GL_EXP2);
        glFogf(GL_FOG_DENSITY, 0.0078f);
        glEnable(GL_FOG);
    } else {
        glClearColor(mood.horizon[0], mood.horizon[1], mood.horizon[2], 1);
    }
    /* above water everything gets drawn on */
    glClear((submerged ? GL_COLOR_BUFFER_BIT : 0) | GL_DEPTH_BUFFER_BIT | GL_STENCIL_BUFFER_BIT);
    MARK("clear");
    sunlight();
    garden_draw(0);
    MARK("garden");
    land_draw();
    MARK("land");
    if (!submerged)
        sky_draw();                     /* late, for there's little of it to see */
    MARK("sky");
    floor_draw();
    MARK("floor");
    floor_caustics(mood.caustic);
    MARK("caustics");
    koi_shadows();
    MARK("shadows");
    weeds_draw();
    MARK("weeds");
    koi_draw(mood.caustic);
    MARK("koi");
    fx_flies(a);
    if (submerged) {
        water_below();
    } else {
        fx_glows_on_water();
        water_draw();
    MARK("water");
    }
    pads_draw();
    MARK("pads");
    fx_floats(a);
    if (submerged) {
        fx_rays();
        glDisable(GL_FOG);
    } else {
        fx_night(0);
        fx_rain();
    }
    overlay();
    MARK("rest");
}

/* ------------------------------------------------------------ time */

static void go_view(int v)
{
    if (v == view)
        return;
    say(viewname[v]);
    viewage = 0;
    if ((v == UNDER) != (view == UNDER)) {      /* through the surface: in the dark */
        nextview = v;
        fadeto = 0;
    } else {
        view = v;
        turn = tilt = 0;
        zoom = 1;
    }
}

static double acc;

static float advance(float dt)
{
    int n = 0, jump = 0;
    if (dt > 0.25f)
        dt = 0.25f;
    now += dt;
    acc += dt;
    while (acc >= TICK && n++ < 12) {
        life_tick();
        flies_tick();
        water_tick(rain);
        fx_tick();
        snd_tick();
        acc -= TICK;
    }
    sky_tick(dt);
    snd_rain = rain;
    snd_night = mood.stars;
    fade += clampf(fadeto - fade, -dt * 2.2f, dt * 2.2f);
    if (nextview >= 0 && fade < 0.02f) {
        view = nextview;
        nextview = -1;
        turn = tilt = 0;
        zoom = 1;
        fadeto = 1;
        jump = 1;
    }
    notetime -= dt;
    viewage += dt;
    if (tour && viewage > 24) {
        int v = (view + 1) % VIEWS;
        if (v == GARDEN)
            sky_set((sky_time() + 1) % TIMES, rainy, 0);
        go_view(v);
    }
    koi_pose((float)(acc / TICK));
    camera(dt, jump);
    return (float)(acc / TICK);
}

static void key(KeySym k, int ctrl)
{
    char s[64];
    if (k >= XK_KP_0 && k <= XK_KP_9)
        k = XK_0 + (k - XK_KP_0);
    if (k >= XK_0 && k <= XK_9) {
        int n = k - XK_0;
        if (!ctrl) {
            life_want(n);
            sprintf(s, n == 1 ? "1 koi" : n ? "%d koi" : "No koi", n);
            say(s);
        } else if (n >= 1 && n <= FLIES) {
            flies_want(n);
            sprintf(s, n == 1 ? "1 dragonfly" : "%d dragonflies", n);
            say(s);
        }
        return;
    }
    if (k >= XK_F1 && k < XK_F1 + VIEWS) {
        go_view(k - XK_F1);
        return;
    }
    switch (k) {
    case XK_Escape:
        if (showhelp)
            showhelp = 0;
        else
            quit = 1;
        break;
    case XK_q: quit = 1; break;
    case XK_h: showhelp = !showhelp; break;
    case XK_i: showinfo = !showinfo; break;
    case XK_d: showfps = !showfps; break;
    case XK_v: case XK_space: go_view((view + 1) % VIEWS); break;
    case XK_s: sound = !sound; snd_mute(!sound); say(sound ? "Sound on" : "Sound off"); break;
    case XK_m: koto = !koto; snd_music(koto); say(koto ? "A koto plays" : "The koto rests"); break;
    case XK_a: tour = !tour; viewage = 0; say(tour ? "The tour" : "Staying here"); break;
    case XK_r: rainy = !rainy; sky_set(sky_time(), rainy, 0); say(rainy ? "Rain" : "It clears"); break;
    case XK_t: {
        static const char *t[TIMES] = { "Midday", "Dusk", "Night" };
        sky_set((sky_time() + 1) % TIMES, rainy, 0);
        say(t[sky_time()]);
        break;
    }
    }
}

/* food goes where the click meets the water */
static void feed(int mx, int my)
{
    float x = (2.0f * mx / W - 1) * FOV * W / H, y = (1 - 2.0f * my / H) * FOV, d[3], t;
    int i;
    for (i = 0; i < 3; i++)
        d[i] = eyedir[i] + eyeright[i] * x + eyeup[i] * y;
    if (submerged || d[1] > -0.01f)
        return;
    t = -eye[1] / d[1];
    life_feed(eye[0] + d[0] * t, eye[2] + d[2] * t);
}

/* ------------------------------------------------------------ setup */

static void gl_setup(void)
{
    glEnable(GL_DEPTH_TEST);
    glDepthFunc(GL_LEQUAL);
    glEnable(GL_TEXTURE_2D);
    glFrontFace(GL_CCW);
    glDisable(GL_CULL_FACE);
    glEnable(GL_LIGHT0);
    glColorMaterial(GL_FRONT_AND_BACK, GL_AMBIENT_AND_DIFFUSE);
    glShadeModel(GL_SMOOTH);
    glEnable(GL_FRAGMENT_LIGHT0_SGIX);
    glFragmentColorMaterialSGIX(GL_FRONT_AND_BACK, GL_AMBIENT_AND_DIFFUSE);
    glEnable(GL_FRAGMENT_COLOR_MATERIAL_SGIX);
    glLightEnviSGIX(GL_LIGHT_ENV_MODE_SGIX, GL_REPLACE);
    fs = XLoadQueryFont(dpy, "-*-helvetica-medium-r-normal--20-*-*-*-*-*-iso8859-1");
    if (!fs)
        fs = XLoadQueryFont(dpy, "fixed");
    if (fs) {
        font = glGenLists(256);
        glXUseXFont(fs->fid, 0, 256, font);
        fonth = fs->ascent + fs->descent;
    }
}

static int quiet(Display *d, XErrorEvent *e)
{
    (void)d; (void)e;
    return 0;
}

static void open_pbuffer(void)
{
    int fa[] = { GLX_DRAWABLE_TYPE, GLX_PBUFFER_BIT, GLX_RED_SIZE, 8, GLX_GREEN_SIZE, 8, GLX_BLUE_SIZE, 8,
                 GLX_DEPTH_SIZE, 24, GLX_DOUBLEBUFFER, True, None };
    int pa[] = { GLX_PBUFFER_WIDTH, 0, GLX_PBUFFER_HEIGHT, 0, GLX_PRESERVED_CONTENTS, False, None };
    int n = 0, i;
    GLXFBConfig *c = glXChooseFBConfig(dpy, DefaultScreen(dpy), fa, &n);
    pa[1] = W;
    pa[3] = H;
    XSetErrorHandler(quiet);
    for (i = n - 1; i >= 0; i--) {
        unsigned w = 0;
        pbuf = glXCreatePbuffer(dpy, c[i], pa);
        XSync(dpy, False);
        if (pbuf)
            glXQueryDrawable(dpy, pbuf, GLX_WIDTH, &w);
        if (w == (unsigned)W && (ctx = glXCreateNewContext(dpy, c[i], GLX_RGBA_TYPE, 0, True)) &&
            glXMakeContextCurrent(dpy, pbuf, pbuf, ctx))
            return;
    }
    fprintf(stderr, "koipond: no pbuffer that size\n");
    exit(1);
}

static void open_window(int full)
{
    int at_[] = { GLX_RGBA, GLX_DOUBLEBUFFER, GLX_RED_SIZE, 8, GLX_GREEN_SIZE, 8, GLX_BLUE_SIZE, 8, GLX_DEPTH_SIZE, 24, None };
    XVisualInfo *vi = glXChooseVisual(dpy, DefaultScreen(dpy), at_);
    XSetWindowAttributes a;
    Window root = DefaultRootWindow(dpy);
    if (!vi) {
        fprintf(stderr, "koipond: no RGB double-buffered visual with depth\n");
        exit(1);
    }
    a.colormap = XCreateColormap(dpy, root, vi->visual, AllocNone);
    a.border_pixel = 0;
    a.event_mask = KeyPressMask | ButtonPressMask | ButtonReleaseMask | PointerMotionMask | StructureNotifyMask;
    win = XCreateWindow(dpy, root, 0, 0, W, H, 0, vi->depth, InputOutput, vi->visual,
                        CWColormap | CWBorderPixel | CWEventMask, &a);
    XStoreName(dpy, win, "Koi Pond");
    {
        static Atom del;
        XSizeHints sh;
        XWMHints wh;
        memset(&sh, 0, sizeof sh);
        sh.flags = USPosition | USSize;
        sh.x = full ? 0 : 80; sh.y = full ? 0 : 80; sh.width = W; sh.height = H;
        XSetWMNormalHints(dpy, win, &sh);
        memset(&wh, 0, sizeof wh);      /* or 4Dwm may keep the keyboard from it */
        wh.flags = InputHint;
        wh.input = True;
        XSetWMHints(dpy, win, &wh);
        del = XInternAtom(dpy, "WM_DELETE_WINDOW", False);
        XSetWMProtocols(dpy, win, &del, 1);
    }
    if (full) {                         /* ask 4Dwm for no frame */
        long mwm[5] = { 2, 0, 0, 0, 0 };
        Atom m = XInternAtom(dpy, "_MOTIF_WM_HINTS", False);
        XChangeProperty(dpy, win, m, m, 32, PropModeReplace, (unsigned char *)mwm, 5);
    }
    ctx = glXCreateContext(dpy, vi, 0, True);
    XMapRaised(dpy, win);
    glXMakeCurrent(dpy, win, ctx);
}

static void save_rgb(const char *path)
{
    unsigned char *px = (unsigned char *)malloc(W * H * 3), hd[512], *row = (unsigned char *)malloc(W);
    FILE *f = fopen(path, "wb");
    int c, x, y;
    if (!f)
        return;
    glReadBuffer(GL_BACK);
    glPixelStorei(GL_PACK_ALIGNMENT, 1);
    glReadPixels(0, 0, W, H, GL_RGB, GL_UNSIGNED_BYTE, px);
    memset(hd, 0, sizeof hd);
    hd[0] = 1; hd[1] = 0xda; hd[3] = 1; hd[5] = 3;
    hd[6] = W >> 8; hd[7] = W; hd[8] = H >> 8; hd[9] = H; hd[11] = 3; hd[19] = 255;
    fwrite(hd, 1, 512, f);
    for (c = 0; c < 3; c++)
        for (y = 0; y < H; y++) {
            for (x = 0; x < W; x++)
                row[x] = px[(y * W + x) * 3 + c];
            fwrite(row, 1, W, f);
        }
    fclose(f);
    free(px);
    free(row);
}

int main(int argc, char **argv)
{
    const char *dir = getenv("KOIPOND_DATA"), *shot = 0, *record = 0;
    int i, full = 1, koi = 5, time_ = DAY, bench = 0, seed = 0, px = 0, py = 0, downx = 0, downy = 0, drag = 0, hidden = 0;
    float secs = 8, mousetime = 2;
    double last;
    Cursor blank;
    for (i = 1; i < argc; i++) {
        const char *o = argv[i], *v = i + 1 < argc ? argv[i + 1] : "0";
        if (!strcmp(o, "-window")) { full = 0; if (sscanf(v, "%dx%d", &W, &H) == 2) i++; }
        else if (!strcmp(o, "-data")) dir = v, i++;
        else if (!strcmp(o, "-koi")) koi = atoi(v), i++;
        else if (!strcmp(o, "-time")) time_ = atoi(v) % TIMES, i++;
        else if (!strcmp(o, "-view")) view = atoi(v) % VIEWS, i++;
        else if (!strcmp(o, "-rain")) rainy = 1;
        else if (!strcmp(o, "-tour")) tour = 1;
        else if (!strcmp(o, "-koto")) koto = 1;
        else if (!strcmp(o, "-quiet")) sound = 0;
        else if (!strcmp(o, "-shot")) shot = v, i++;        /* a picture, drawn offscreen */
        else if (!strcmp(o, "-after")) secs = atof(v), i++;
        else if (!strcmp(o, "-bench")) bench = atoi(v), i++;
        else if (!strcmp(o, "-record")) record = v, i++;
        else if (!strcmp(o, "-seed")) seed = atoi(v), i++;
        else {
            fprintf(stderr, "usage: koipond [-window [WxH]] [-koi n] [-view 0-4] [-time 0-2] [-rain] [-tour] [-koto]\n"
                            "               [-quiet] [-data dir] [-shot file.rgb [-after secs]] [-bench frames]\n");
            return 1;
        }
    }
    if (!(dpy = XOpenDisplay(0))) {
        fprintf(stderr, "koipond: no display\n");
        return 1;
    }
    if (!W) {
        W = full ? DisplayWidth(dpy, DefaultScreen(dpy)) : 1280;
        H = full ? DisplayHeight(dpy, DefaultScreen(dpy)) : 800;
    }
    if (shot || bench || record)
        open_pbuffer();
    else
        open_window(full);
    gl_setup();
    if (!tex_init(dir ? dir : "data"))
        return 1;
   
    life_init(seed ? seed : (shot || bench) ? 1234 : (unsigned)(clock_now() * 1000), koi);
    water_init();
    koi_init();
    garden_init();
    sky_init();
    fx_init();
    if (glGetError())
        fprintf(stderr, "koipond: a GL error setting up\n");
    sky_set(time_, rainy, 1);
    fade = (shot || bench) ? 1 : 0;

    if (record) {                       /* what it sounds like, to a file */
        snd_init();
        snd_music(koto);
        snd_rain = rainy;
        snd_night = time_ == NIGHT;
        snd_record(record, (int)secs);
        snd_close();
        return 0;
    }
    if (shot || bench) {
        float a = 0;
        double t0;
        for (i = 0; i < secs * 30; i++)
            a = advance(1 / 30.0f);
        camera(0, 1);
        frame(a);
        if (glGetError())
            fprintf(stderr, "koipond: a GL error\n");
        if (shot)
            save_rgb(shot);
        glFinish();
        t0 = clock_now();
        for (i = 0; i < bench; i++) {
            a = advance(1 / 60.0f);
            frame(a);
            glXSwapBuffers(dpy, pbuf);
        }
        glFinish();
        if (bench)
            printf("%s: %.1f ms a frame\n", viewname[view], (clock_now() - t0) / bench * 1000);
        return 0;
    }

    {
        static char none[8];
        XColor c;
        Pixmap p = XCreateBitmapFromData(dpy, win, none, 8, 8);
        memset(&c, 0, sizeof c);
        blank = XCreatePixmapCursor(dpy, p, p, &c, &c, 0, 0);
    }
    snd_init();
    snd_mute(!sound);
    snd_music(koto);
    camera(0, 1);
    last = clock_now();
    while (!quit) {
        double t = clock_now();
        float dt = (float)(t - last), a;
        last = t;
        fps += ((dt > 0 ? 1 / dt : 60) - fps) * 0.05f;
        while (XPending(dpy)) {
            XEvent e;
            char b[8];
            KeySym k;
            XNextEvent(dpy, &e);
            switch (e.type) {
            case KeyPress:
                k = XLookupKeysym(&e.xkey, 0);
                (void)b;
                key(k, e.xkey.state & ControlMask);
                break;
            case ButtonPress:
                downx = px = e.xbutton.x;
                downy = py = e.xbutton.y;
                drag = e.xbutton.button < 4 ? e.xbutton.button : 0;
                if (e.xbutton.button == 4) zoom *= 0.93f;
                if (e.xbutton.button == 5) zoom *= 1.07f;
                break;
            case ButtonRelease:
                if (e.xbutton.button == 1 && abs(e.xbutton.x - downx) + abs(e.xbutton.y - downy) < 6)
                    feed(e.xbutton.x, e.xbutton.y);
                drag = 0;
                break;
            case MotionNotify:
                if (drag == 1 && abs(e.xmotion.x - downx) + abs(e.xmotion.y - downy) >= 6) {
                    turn -= (e.xmotion.x - px) * 0.004f;
                    tilt += (e.xmotion.y - py) * 0.004f;
                    turn = view == FOLLOW || view == UNDER ? turn : clampf(turn, -1.25f, 1.25f);
                    tilt = clampf(tilt, -1.0f, 1.0f);
                } else if (drag > 1) {
                    zoom *= 1 + (e.xmotion.y - py) * 0.004f;
                }
                px = e.xmotion.x;
                py = e.xmotion.y;
                mousetime = 2.5f;
                if (hidden) {
                    XUndefineCursor(dpy, win);
                    hidden = 0;
                }
                break;
            case ConfigureNotify:
                W = e.xconfigure.width;
                H = e.xconfigure.height > 0 ? e.xconfigure.height : 1;
                break;
            case ClientMessage:
                quit = 1;
                break;
            }
            zoom = clampf(zoom, 0.35f, 1.35f);
        }
        if ((mousetime -= dt) < 0 && !hidden) {
            XDefineCursor(dpy, win, blank);
            hidden = 1;
        }
        a = advance(dt);
        frame(a);
        glXSwapBuffers(dpy, win);
        snd_pump();
    }
    snd_close();
    glXMakeCurrent(dpy, None, 0);
    glXDestroyContext(dpy, ctx);
    XCloseDisplay(dpy);
    return 0;
}

/* Runs the pond on this machine: the same simulation and renderer, with
 * two emulated display buffers fed only the tiles scene_render reports, so
 * a stale tile shows up as a mismatch. Writes PPM frames.
 *
 * Usage: preview <outdir> [ticks] [every]   (a click lands at tick 300) */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#include "../src/koi.h"
#include "../src/synth.h"

void sound_event(int kind, int x) { (void)kind; (void)x; }
void sound_mute(int on) { (void)on; }

static UBYTE frame[POND_W * POND_H], above[POND_W * POND_H];
static UBYTE disp[2][POND_W * POND_H];
static World world;

static void save(const char *dir, int n, const UBYTE *img, ULONG t)
{
    static UBYTE pal[256 * 3];
    char path[512];
    int first, count, i;
    FILE *f;
    memcpy(pal, pond_palette, sizeof pal);
    count = light_compute(t, 256, pal + 3 * CAUSTIC_BASE, &first);
    (void)count;
    snprintf(path, sizeof path, "%s/f%04d.ppm", dir, n);
    f = fopen(path, "wb");
    fprintf(f, "P6\n%d %d\n255\n", POND_W, POND_H);
    for (i = 0; i < POND_W * POND_H; i++)
        fwrite(pal + img[i] * 3, 1, 3, f);
    fclose(f);
}

int main(int argc, char **argv)
{
    const char *dir = argc > 1 ? argv[1] : ".";
    int ticks = argc > 2 ? atoi(argv[2]) : 600, every = argc > 3 ? atoi(argv[3]) : 50;
    int t, n = 0, cur = 0, bad = 0, frames = 0;
    clock_t c0, rtime = 0;

    sim_init(1234);
    scene_init(frame, above);
    for (t = 1; t <= ticks; t++) {
        if (t == 300)
            sim_feed(150, 120);
        if (t == 600)
            sim_want(2);        /* most leave by the stream... */
        if (t == 2400)
            sim_want(9);        /* ...and come back */
        sim_step();
        if (t % 2)
            continue;
        sim_snapshot(&world);
        c0 = clock();
        {
            const UBYTE *tiles = scene_render(&world);
            int tx, ty, y;
            extern long r_pixels, r_tris;
            static long tiles_total;
            for (y = 0; y < TILES_X * TILES_Y; y++)
                tiles_total += tiles[y];
            if (t == ticks)
                fprintf(stderr, "avg dirty px %ld, drawn px %ld, triangles %ld per frame\n",
                        tiles_total * TILE_W * TILE_H / frames, r_pixels / frames, r_tris / frames);
            for (ty = 0; ty < TILES_Y; ty++)
                for (tx = 0; tx < TILES_X; tx++)
                    if (tiles[ty * TILES_X + tx])
                        for (y = ty * TILE_H; y < ty * TILE_H + TILE_H; y++)
                            memcpy(disp[cur] + y * POND_W + tx * TILE_W,
                                   frame + y * POND_W + tx * TILE_W, TILE_W);
        }
        rtime += clock() - c0;
        frames++;
        if (memcmp(disp[cur], frame, sizeof frame)) {
            if (!bad)
                fprintf(stderr, "display out of step with frame at tick %d\n", t);
            bad++;
        }
        if (t % every == 0)
            save(dir, n++, disp[cur], t / 2);
        cur ^= 1;
    }
    fprintf(stderr, "%d frames, %d stale, %.2f ms/frame render on host\n", frames, bad,
            1000.0 * rtime / CLOCKS_PER_SEC / frames);
    return bad != 0;
}

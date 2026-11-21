/* Dumps the dragonfly sprite images as a PPM sheet: body over wings. */
#include <stdio.h>
#include "../src/koi.h"

void sound_event(int kind, int x) { (void)kind; (void)x; }
void sound_mute(int on) { (void)on; }
void dragon_dipped(LONG x, LONG y) { (void)x; (void)y; }

int main(void)
{
    static const UBYTE body[4][3] = { { 30, 70, 60 }, { 120, 20, 15 }, { 190, 40, 25 }, { 235, 80, 55 } };
    static const UBYTE wing[4][3] = { { 30, 70, 60 }, { 240, 200, 160 }, { 20, 20, 25 }, { 60, 60, 65 } };
    int a, f, y, x, S = 4;
    FILE *o = fopen("build/frames/df.ppm", "wb");
    dragon_images();
    fprintf(o, "P6\n%d %d\n255\n", DF_ANGLES * 18 * S, DF_FRAMES * 18 * S);
    for (f = 0; f < DF_FRAMES; f++)
        for (y = 0; y < 18 * S; y++)
            for (a = 0; a < DF_ANGLES; a++)
                for (x = 0; x < 18 * S; x++) {
                    int px = x / S - 1, py = y / S - 1, c = 0;
                    const UBYTE *rgb = body[0];
                    if (px >= 0 && px < 16 && py >= 0 && py < 16) {
                        int bit = 15 - px;
                        int cb = ((df_img[a][f][0][py][0] >> bit) & 1) | (((df_img[a][f][0][py][1] >> bit) & 1) << 1);
                        int cw = ((df_img[a][f][1][py][0] >> bit) & 1) | (((df_img[a][f][1][py][1] >> bit) & 1) << 1);
                        if (cb) rgb = body[cb];
                        else if (cw) rgb = wing[cw];
                        c = 1;
                    }
                    (void)c;
                    fwrite(rgb, 1, 3, o);
                }
    fclose(o);
    return 0;
}

/* Presses number keys at set times and prints the koi census. */
#include <stdio.h>
#include <stdlib.h>
#include "../src/koi.h"

void sound_event(int kind, int x) { (void)kind; (void)x; }
void sound_mute(int on) { (void)on; }

int main(int argc, char **argv)
{
    int t, h, c, g, seed = argc > 1 ? atoi(argv[1]) : 1234;
    sim_init(seed);
    for (t = 0; t <= 50 * 70; t++) {
        if (t == 50 * 2) sim_want(3);
        if (t == 50 * 35) sim_want(9);
        sim_step();
        if (t % 250 == 0) {
            sim_census(&h, &c, &g);
            printf("%3ds: home %d, coming %d, going %d\n", t / 50, h, c, g);
        }
    }
    return 0;
}

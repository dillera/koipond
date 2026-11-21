/* The 68000 benchmark's entry, first in its code hunk: runs the command
 * the host left at $100, then an A-line trap hands back to the host. */
#include "koi.h"

static World w;

void start(void)
{
    for (;;) {
        switch (*(volatile LONG *)0x100) {
        case 1:
            sim_init(1234);
            sim_set_count(*(volatile LONG *)0x104);
            break;
        case 2:
            sim_step();
            break;
        case 3:
            sim_snapshot(&w);
            break;
        }
        __asm__ volatile(".word 0xa000");
    }
}

void sound_event(int kind, int x) { (void)kind; (void)x; }
void sound_mute(int on) { (void)on; }

/* libnix's memcpy is CopyMem: the benchmark has no exec, so its own */
void *memcpy(void *d, const void *s, unsigned long n)
{
    UBYTE *a = d;
    const UBYTE *b = s;
    while (n--)
        *a++ = *b++;
    return d;
}

/* The 68000 benchmark's entry, first in its code hunk: runs the command
 * the host left at $100, then an A-line trap hands back to the host. */
#include "koi.h"
#include "pond_ecs.h"
#include "draw_ecs.h"

static World w;
static UBYTE planes[ECS_DEPTH][ECS_PLANE], scratch[2][ECS_PLANE];
static UBYTE *dst[ECS_DEPTH];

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
        case 4: {               /* draw the last snapshot's koi */
            int i;
            Box kb;
            if (!dst[0]) {
                for (i = 0; i < ECS_DEPTH; i++)
                    dst[i] = planes[i];
                ecs_scratch[0] = scratch[0];
                ecs_scratch[1] = scratch[1];
                ecs_looks(1234);
            }
            for (i = 0; i < w.nkoi; i++) {
                kb.x0 = kb.x1 = 0;
                ecs_koi(dst, &w.koi[w.order[i]], &kb);
            }
            break;
        }
        }
        __asm__ volatile(".word 0xa000");
    }
}

ULONG lines_now(void) { return 0; }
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

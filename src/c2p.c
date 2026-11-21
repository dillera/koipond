/* Chunky to planar: 32 pixels at a time, transposed with five merge
 * passes (each swaps one bit of the long index with one bit position), so
 * every bitplane gets one longword write per 32 pixels. */
#include "koi.h"

#define MERGE(a, b, s, m) do { ULONG t_ = (((a) >> (s)) ^ (b)) & (m); \
                               (b) ^= t_; (a) ^= t_ << (s); } while (0)

/* After the passes, long i holds this bitplane. */
static const UBYTE plane_of[8] = { 7, 3, 6, 2, 5, 1, 4, 0 };

static void c2p_run(const ULONG *src, UBYTE *const *planes, LONG ofs, int groups, int depth)
{
    while (groups--) {
        ULONG d0 = src[0], d1 = src[1], d2 = src[2], d3 = src[3];
        ULONG d4 = src[4], d5 = src[5], d6 = src[6], d7 = src[7];
        src += 8;

        MERGE(d4, d0, 16, 0x0000ffff);
        MERGE(d5, d1, 16, 0x0000ffff);
        MERGE(d6, d2, 16, 0x0000ffff);
        MERGE(d7, d3, 16, 0x0000ffff);

        MERGE(d2, d0, 8, 0x00ff00ff);
        MERGE(d3, d1, 8, 0x00ff00ff);
        MERGE(d6, d4, 8, 0x00ff00ff);
        MERGE(d7, d5, 8, 0x00ff00ff);

        MERGE(d1, d0, 4, 0x0f0f0f0f);
        MERGE(d3, d2, 4, 0x0f0f0f0f);
        MERGE(d5, d4, 4, 0x0f0f0f0f);
        MERGE(d7, d6, 4, 0x0f0f0f0f);

        MERGE(d4, d0, 2, 0x33333333);
        MERGE(d5, d1, 2, 0x33333333);
        MERGE(d6, d2, 2, 0x33333333);
        MERGE(d7, d3, 2, 0x33333333);

        MERGE(d2, d0, 1, 0x55555555);
        MERGE(d3, d1, 1, 0x55555555);
        MERGE(d6, d4, 1, 0x55555555);
        MERGE(d7, d5, 1, 0x55555555);

        if (depth == 8) {
            *(ULONG *)(planes[plane_of[0]] + ofs) = d0;
            *(ULONG *)(planes[plane_of[1]] + ofs) = d1;
            *(ULONG *)(planes[plane_of[2]] + ofs) = d2;
            *(ULONG *)(planes[plane_of[3]] + ofs) = d3;
            *(ULONG *)(planes[plane_of[4]] + ofs) = d4;
            *(ULONG *)(planes[plane_of[5]] + ofs) = d5;
            *(ULONG *)(planes[plane_of[6]] + ofs) = d6;
            *(ULONG *)(planes[plane_of[7]] + ofs) = d7;
        } else {
            ULONG d[8];
            int i;
            d[0] = d0; d[1] = d1; d[2] = d2; d[3] = d3;
            d[4] = d4; d[5] = d5; d[6] = d6; d[7] = d7;
            for (i = 0; i < 8; i++)
                if (plane_of[i] < depth)
                    *(ULONG *)(planes[plane_of[i]] + ofs) = d[i];
        }
        ofs += 4;
    }
}

/* Convert the dirty tiles (TILES_X x TILES_Y flags) of the chunky frame.
 * Display row y shows chunky row y + yofs; only 'rows' rows are shown. */
void c2p_tiles(const UBYTE *chunky, UBYTE *const *planes, LONG bpr, int depth,
               const UBYTE *tiles, int yofs, int rows)
{
    int ty, tx;
    for (ty = 0; ty < TILES_Y; ty++) {
        const UBYTE *row = tiles + ty * TILES_X;
        int y0 = ty * TILE_H - yofs, y1 = y0 + TILE_H, y;
        if (y0 < 0)
            y0 = 0;
        if (y1 > rows)
            y1 = rows;
        if (y0 >= y1)
            continue;
        for (tx = 0; tx < TILES_X;) {
            int run;
            if (!row[tx]) {
                tx++;
                continue;
            }
            for (run = 1; tx + run < TILES_X && row[tx + run]; run++)
                ;
            for (y = y0; y < y1; y++)
                c2p_run((const ULONG *)(chunky + (y + yofs) * POND_W + tx * TILE_W),
                        planes, y * bpr + tx * (TILE_W / 8), run * (TILE_W / 32), depth);
            tx += run;
        }
    }
}

void c2p_full(const UBYTE *chunky, UBYTE *const *planes, LONG bpr, int depth,
              int yofs, int rows)
{
    int y;
    for (y = 0; y < rows; y++)
        c2p_run((const ULONG *)(chunky + (y + yofs) * POND_W), planes, y * bpr,
                POND_W / 32, depth);
}

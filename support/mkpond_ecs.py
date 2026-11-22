"""The ECS half of the garden painter: sliced Extra Half-Brite.

Called by mkpond.py --ecs with the finished painting. An OCS/ECS lores
screen shows 32 12-bit colours, and in Extra Half-Brite mode a sixth
bitplane halves any of them, for 64. Here the copper also reloads entries
1-14 every SLICE rows in the horizontal blank, so each band of rows gets
colours of its own. The rest are shared by every slice: the koi and
sprite colours (17-27), the ripple colour (28), and the entries the light
task animates (glints 15-16, though the copper sets those again halfway
down each slice so that their brightness can change down the screen, and
caustics 29-31). Both quantisation and dithering
work row by row against the palette that row will actually show.
"""
import numpy as np

SLICE = 8
FREE = list(range(1, 15))
GLINTS = (15, 16)
RIPPLE = 28
CAUSTICS = (29, 30, 31)

# fixed colours, sRGB: koi pigments and the dragonfly sprites share these;
# the koi colours all sit in 16-31 (draw_ecs.c stamps patterns in planes 0-3)
# (sprites 2/3 show 21-23, 4/5 show 25-27, the pointer 17-19)
FIXED = {
    17: (0.93, 0.91, 0.84),     # cream: koi white, pointer
    18: (0.09, 0.09, 0.11),     # sumi black, eyes, pointer
    19: (0.80, 0.83, 0.86),     # platinum, pointer
    20: (0.92, 0.70, 0.22),     # gold
    21: (0.50, 0.09, 0.07),     # dark red: dragonfly edges, maple
    22: (0.84, 0.17, 0.10),     # hi red
    23: (0.95, 0.50, 0.14),     # orange
    24: (0.98, 0.84, 0.36),     # yellow
    25: (0.84, 0.92, 0.92),     # fin: pale, stippled over water
    26: (0.56, 0.40, 0.22),     # bronze: chagoi, wing tips
    27: (0.45, 0.58, 0.68),     # asagi blue-grey, wing veins
    28: (0.78, 0.92, 0.94),     # ripple
}
PIG_INDEX = [17, 22, 23, 18, 20, 19, 27, 26, 24]   # per enum Pigment
MISC_INDEX = [26, 20, 22, 23, 20, 21, 17, 17, 18, 28, 18]  # per enum Misc


def run(g, args):
    out = args[0]
    preview = args[1] if len(args) > 1 else None
    rng = np.random.default_rng(1985)
    H, W = g["H"], g["W"]
    final, above, inside = g["final"], g["above"], g["inside"]
    depth, caustic, cphase_f, light = g["depth"], g["caustic"], g["CPHASE"], g["LIGHTMAP"]
    oklab = _oklab
    q = lambda c: np.clip(np.round(np.asarray(c) * 15), 0, 15).astype(np.int64)

    # the shimmer entries' resting colours come from the water they sit in
    mid = caustic & (depth > 0.12) & (depth < 0.6)
    caustic_base = final[mid].mean(0)
    deep_open = inside & ~above & ~caustic & (depth > 0.55) & (light > 0.92)
    glint_base = final[deep_open].mean(0)
    fixed = {0: final[inside].min(0) * 0.6}
    fixed.update(FIXED)
    for gi in GLINTS:
        fixed[gi] = glint_base
    for ci in CAUSTICS:
        fixed[ci] = caustic_base
    fixed_idx = sorted(fixed)
    fixed_q = np.array([q(fixed[i]) for i in fixed_idx])

    nslices = H // SLICE
    slices = np.zeros((nslices, 32, 3), dtype=np.int64)
    prev = None
    for s in range(nslices):
        px = final[s * SLICE:(s + 1) * SLICE].reshape(-1, 3)
        lab = oklab(px)
        # start from the band above, so neighbouring bands settle on the
        # same tones where the picture runs on (no stripes in open water)
        free = prev.copy() if prev is not None else px[rng.choice(len(px), len(FREE), replace=False)].copy()
        nf = len(fixed_q)
        for _ in range(12):
            base = np.concatenate([fixed_q, q(free)])
            allc = np.concatenate([base, base >> 1]) / 15.0
            d = ((lab[:, None, :] - oklab(allc)[None]) ** 2).sum(-1)
            a = d.argmin(1)
            for j in range(len(FREE)):
                pts = np.concatenate([px[a == nf + j],
                                      np.clip(px[a == len(base) + nf + j] * 2, 0, 1)])
                free[j] = pts.mean(0) if len(pts) else px[rng.integers(len(px))]
        prev = free.copy()
        for k, i in enumerate(fixed_idx):
            slices[s, i] = fixed_q[k]
        slices[s, FREE] = q(free)

    # dither each row against its own 64 colours; the animated entries
    # (and their halves) are placed afterwards, not by the dither
    banned = set(GLINTS) | set(CAUSTICS)
    allowed = np.array([i for i in range(64) if i % 32 not in banned])
    idx = np.zeros((H, W), dtype=np.int64)
    work = final.copy()
    for y in range(H):
        pal = slices[y // SLICE]
        p64 = np.concatenate([pal, pal >> 1])[allowed] / 15.0
        plab = oklab(p64)
        row = work[y]
        for x in range(W):
            c = np.clip(row[x], 0, 1)
            j = ((plab - oklab(c)) ** 2).sum(-1).argmin()
            idx[y, x] = allowed[j]
            err = (c - p64[j]) * 0.75
            if x + 1 < W:
                row[x + 1] += err * (7 / 16)
            if y + 1 < H:
                if x > 0:
                    work[y + 1, x - 1] += err * (3 / 16)
                work[y + 1, x] += err * (5 / 16)
                if x + 1 < W:
                    work[y + 1, x + 1] += err * (1 / 16)

    # caustic network and glints, where the floor is near their resting colour
    near = lambda c: ((oklab(final) - oklab(c)) ** 2).sum(-1)
    cmask = caustic & (near(caustic_base) < 0.004)
    ph = np.clip((cphase_f * len(CAUSTICS)).astype(int), 0, len(CAUSTICS) - 1)
    idx = np.where(cmask, np.array(CAUSTICS)[ph], idx)
    cand = np.argwhere(deep_open & (near(glint_base) < 0.0012) & ~cmask)
    for i, (y, x) in enumerate(cand[rng.choice(len(cand), min(len(cand), 140), replace=False)]):
        idx[y, x] = GLINTS[i % 2]

    planes = np.zeros((6, H, W // 8), dtype=np.uint8)
    for p in range(6):
        planes[p] = np.packbits(((idx >> p) & 1).astype(np.uint8), axis=1)
    above_bits = np.packbits(above.astype(np.uint8), axis=1)

    rgb12 = lambda v: int(v[0]) << 8 | int(v[1]) << 4 | int(v[2])
    lit = q(np.clip(caustic_base * 1.5 + 0.06, 0, 1))
    pieces = [
        "/* Generated by support/mkpond.py --ecs from its seeds: do not edit. */\n",
        '#include "pond_ecs.h"\n\n',
        _carray("ecs_palette[32]", "UWORD", [rgb12(c) for c in slices[0]]),
        _carray("ecs_slices[ECS_SLICES][ECS_FREE]", "UWORD",
                [[rgb12(slices[s, i]) for i in FREE] for s in range(nslices)]),
        # the blitter reads these: chip RAM (support/chiphunk.py)
        _carray("ecs_bg[6 * POND_W / 8 * POND_H]", "UBYTE __chip", planes, const=False),
        _carray("ecs_above[POND_W / 8 * POND_H]", "UBYTE __chip", above_bits, const=False),
        _carray("ecs_caustic[2]", "UWORD", [rgb12(q(caustic_base)), rgb12(lit)]),
        f"const UWORD ecs_glint = {rgb12(q(glint_base))};\n",
        _carray("pigment_ramp[PIGMENTS][SHADES]", "UBYTE", [[i] * 5 for i in PIG_INDEX]),
        _carray("pond_misc[MISC_COUNT]", "UBYTE", MISC_INDEX),
        _carray("swim_field[FIELD_H][FIELD_W]", "BYTE", g["field"]),
        _carray("floor_depth[FIELD_H][FIELD_W]", "UBYTE", g["fdepth"]),
        _carray("pond_pads[%d][3]" % len(g["PADS"]), "WORD", np.round(np.array(g["PADS"]) * 16)),
        f"const WORD pond_pad_count = {len(g['PADS'])};\n",
        _carray("sintab[1024]", "WORD",
                [round(np.sin(i * 2 * np.pi / 1024) * 16384) for i in range(1024)]),
        _carray("atantab[257]", "UWORD",
                [round(np.arctan(i / 256) / (2 * np.pi) * 65536) for i in range(257)]),
    ]
    with open(out, "w") as f:
        f.write("".join(pieces))
    if preview:
        from PIL import Image
        img = np.zeros((H, W, 3), dtype=np.uint8)
        for y in range(H):
            pal = slices[y // SLICE].copy()
            for ci in CAUSTICS[:1]:
                pal[ci] = lit
            p64 = np.concatenate([pal, pal >> 1]) * 17
            img[y] = p64[idx[y]]
        Image.fromarray(img).resize((W * 2, H * 2), Image.NEAREST).save(preview)
    print(f"ECS: {nslices} slices of {SLICE} rows, {len(FREE)} free entries each; "
          f"caustic px {int(cmask.sum())}")


def _carray(name, ctype, data, per=24, const=True):
    data = [int(v) for v in np.asarray(data).ravel()]
    lines = ["  " + ",".join(str(v) for v in data[i:i + per]) + "," for i in range(0, len(data), per)]
    return ("const " if const else "") + f"{ctype} {name} = {{\n" + "\n".join(lines) + "\n};\n"


def _oklab(c):
    c = np.clip(np.asarray(c, dtype=np.float64), 0, 1)
    lin = np.where(c <= 0.04045, c / 12.92, ((c + 0.055) / 1.055) ** 2.4)
    m1 = np.array([[0.4122214708, 0.5363325363, 0.0514459929],
                   [0.2119034982, 0.6806995451, 0.1073969566],
                   [0.0883024619, 0.2817188376, 0.6299787005]])
    m2 = np.array([[0.2104542553, 0.7936177850, -0.0040720468],
                   [1.9779984951, -2.4285922050, 0.4505937099],
                   [0.0259040371, 0.7827717662, -0.8086757660]])
    return np.cbrt(lin @ m1.T) @ m2.T

#!/usr/bin/env python3
"""Paint Koi Pond's garden: the 320x256 background, its 256-colour AGA
palette, the blend tables the renderer looks colours up in, and the field
the koi steer by.

Usage: mkpond.py <out.c> [preview.png]
       mkpond.py --ecs <out.c> [preview.png]   (sliced EHB, mkpond_ecs.py)

Everything is procedural and seeded, so the output is reproducible. The
garden is painted supersampled in floating point, then quantised: a fixed
block of the palette holds the koi's pigment ramps and the colour-cycled
caustics and glints, and k-means picks the rest from the painting plus the
colours the blend tables will need (shadowed water, fins over water...).
"""
import math
import sys

import numpy as np
from PIL import Image

W, H = 320, 256
SS = 2                                  # supersampling for anti-aliased edges
SW, SH = W * SS, H * SS
FIELD = 4                               # swim field cell size in pixels

# Palette layout, mirrored by src/pond.h
CAUSTIC_BASE, CAUSTIC_ZONES, CAUSTIC_PHASES = 1, 4, 6
GLINT_BASE, GLINTS = 25, 6
RAMP_BASE = 31
SHADES = 5
PIGMENTS = [                            # order matches enum Pigment in pond.h
    (0.93, 0.91, 0.86),                 # white (shiroji)
    (0.84, 0.17, 0.10),                 # hi: kohaku red
    (0.95, 0.47, 0.12),                 # orange
    (0.11, 0.11, 0.13),                 # sumi black
    (0.92, 0.70, 0.22),                 # gold (yamabuki ogon)
    (0.86, 0.88, 0.89),                 # platinum
    (0.42, 0.55, 0.64),                 # asagi blue
    (0.56, 0.40, 0.22),                 # chagoi bronze
    (0.98, 0.80, 0.30),                 # yellow
]
DEEP_MIX = 0.42                         # depth level 2 = ramps mixed this far into water
FIN_TINTS = [                           # (colour, membrane alpha, ray alpha)
    ((0.97, 0.96, 0.93), 0.40, 0.62),   # white
    ((0.97, 0.52, 0.18), 0.45, 0.66),   # orange
    ((0.95, 0.76, 0.30), 0.45, 0.66),   # gold
    ((0.08, 0.08, 0.10), 0.50, 0.70),   # black
    ((0.62, 0.45, 0.26), 0.45, 0.66),   # bronze
]
MISC = [                                # order matches enum Misc in pond.h
    (0.50, 0.32, 0.16),                 # pellet
    (0.78, 0.58, 0.34),                 # pellet highlight
    (0.72, 0.10, 0.08),                 # leaf crimson
    (0.90, 0.35, 0.10),                 # leaf orange
    (0.95, 0.66, 0.15),                 # leaf gold
    (0.40, 0.12, 0.08),                 # leaf dark
    (0.98, 0.72, 0.82),                 # petal pink
    (0.99, 0.95, 0.96),                 # petal white
    (0.03, 0.03, 0.04),                 # eye
    (0.88, 0.95, 0.96),                 # foam
    (0.30, 0.20, 0.30),                 # dragonfly shadow-ish dark
]
SHADOW_DARK = np.array([0.50, 0.58, 0.62])
SHADOW_SOFT = np.array([0.74, 0.79, 0.82])
DEEP_WATER = np.array([0.07, 0.22, 0.20])
RIPPLE_TINT = np.array([0.82, 0.93, 0.95])

LIGHT = np.array([-0.45, -0.55, 0.70])
LIGHT /= np.linalg.norm(LIGHT)
LX, LY, LZ = LIGHT

rng = np.random.default_rng(1988)

# ---------------------------------------------------------------- noise


class Noise:
    """Smooth value noise on a wrapped 256x256 lattice."""

    def __init__(self, seed):
        self.g = np.random.default_rng(seed).random((256, 256))

    def __call__(self, x, y):
        xi = np.floor(x).astype(np.int64)
        yi = np.floor(y).astype(np.int64)
        fx = x - xi
        fy = y - yi
        fx = fx * fx * (3 - 2 * fx)
        fy = fy * fy * (3 - 2 * fy)
        x0, y0 = xi & 255, yi & 255
        x1, y1 = (x0 + 1) & 255, (y0 + 1) & 255
        g = self.g
        top = g[y0, x0] + (g[y0, x1] - g[y0, x0]) * fx
        bot = g[y1, x0] + (g[y1, x1] - g[y1, x0]) * fx
        return top + (bot - top) * fy


def fbm(n, x, y, octaves=4, gain=0.5):
    total, amp, norm, f = 0.0, 1.0, 0.0, 1.0
    for i in range(octaves):
        total = total + amp * n(x * f + i * 31.7, y * f + i * 17.3)
        norm += amp
        amp *= gain
        f *= 2.03
    return total / norm


def worley(x, y, seed):
    r = np.random.default_rng(seed)
    jx, jy = r.random((256, 256)), r.random((256, 256))
    xi = np.floor(x).astype(np.int64)
    yi = np.floor(y).astype(np.int64)
    f1 = np.full(x.shape, 9.0)
    f2 = np.full(x.shape, 9.0)
    for dy in (-1, 0, 1):
        for dx in (-1, 0, 1):
            cx, cy = xi + dx, yi + dy
            px = cx + jx[cy & 255, cx & 255]
            py = cy + jy[cy & 255, cx & 255]
            d = np.hypot(px - x, py - y)
            f2 = np.where(d < f1, f1, np.minimum(f2, d))
            f1 = np.minimum(f1, d)
    return f1, f2


def smin(a, b, k):
    h = np.clip(0.5 + 0.5 * (b - a) / k, 0, 1)
    return b + (a - b) * h - k * h * (1 - h)


def smax(a, b, k):
    return -smin(-a, -b, k)


def sd_ellipse(x, y, cx, cy, rx, ry, ang=0.0):
    """Approximate distance to an ellipse's edge, positive inside."""
    c, s = math.cos(ang), math.sin(ang)
    dx, dy = x - cx, y - cy
    u, v = dx * c + dy * s, -dx * s + dy * c
    k = np.sqrt((u / rx) ** 2 + (v / ry) ** 2) + 1e-9
    g = np.sqrt((u / rx ** 2) ** 2 + (v / ry ** 2) ** 2) / k + 1e-9
    return np.minimum((1 - k) / g, min(rx, ry))


def cover(f):
    """Anti-aliased coverage of a distance field (pixels, positive inside)."""
    return np.clip(f * SS + 0.5, 0, 1)


def mix(a, b, t):
    t = np.asarray(t)
    if t.ndim and (np.shape(a)[-1:] == (3,) or np.shape(b)[-1:] == (3,)):
        t = t[..., None]
    return a + (b - a) * t


def rgb(*c):
    return np.array(c, dtype=np.float64)


# ---------------------------------------------------------------- canvas

YY, XX = np.mgrid[0:SH, 0:SW].astype(np.float64)
XX = (XX + 0.5) / SS
YY = (YY + 0.5) / SS


class Layer:
    """Premultiplied RGBA at supersampled resolution."""

    def __init__(self):
        self.rgb = np.zeros((SH, SW, 3))
        self.a = np.zeros((SH, SW))

    def paint(self, box, fn, caster=None):
        x0, y0, x1, y1 = box
        i0, i1 = max(0, int(y0 * SS)), min(SH, int(math.ceil(y1 * SS)))
        j0, j1 = max(0, int(x0 * SS)), min(SW, int(math.ceil(x1 * SS)))
        if i0 >= i1 or j0 >= j1:
            return
        sl = (slice(i0, i1), slice(j0, j1))
        a, col = fn(XX[sl], YY[sl])
        a = np.clip(a, 0, 1)
        self.rgb[sl] = self.rgb[sl] * (1 - a[..., None]) + np.clip(col, 0, 1) * a[..., None]
        self.a[sl] = self.a[sl] + a * (1 - self.a[sl])
        if caster is not None:
            casters[caster][sl] = np.maximum(casters[caster][sl], a)


def down(a):
    """Box-filter a supersampled array to screen resolution."""
    if a.ndim == 3:
        return a.reshape(H, SS, W, SS, a.shape[2]).mean(axis=(1, 3))
    return a.reshape(H, SS, W, SS).mean(axis=(1, 3))


# shadow casters by height: low (rocks, pads, planks), mid (bushes,
# bamboo, lantern), high (the maple's canopy)
casters = {k: np.zeros((SH, SW)) for k in ("low", "mid", "high")}
CAST_OFFSET = {"low": (1.6, 2.2), "mid": (4.0, 5.2), "high": (9.0, 11.5)}
CAST_DEPTH = (5.0, 6.5)                 # extra offset onto the pond floor at full depth
CAST_STRENGTH = {"low": 0.50, "mid": 0.48, "high": 0.42}

# ---------------------------------------------------------------- the pond

N_POND = Noise(11)


def pond_sdf(x, y):
    e1 = sd_ellipse(x, y, 150, 126, 130, 98, -0.06)
    e2 = sd_ellipse(x, y, 300, 206, 82, 26, 0.28)
    d = smax(e1, e2, 22)
    bank = np.hypot(x - 334, y + 18) - 92        # the maple's bank, top right
    d = smin(d, bank, 16)
    gravel = np.hypot(x + 20, y - 276) - 84      # the dry garden, bottom left
    d = smin(d, gravel, 14)
    nook = np.hypot(x - 18, y - 36) - 34         # the spout's corner, top left
    d = smin(d, nook, 10)
    d = d + (fbm(N_POND, x / 30, y / 30, 3) - 0.5) * 10
    return d


SDF = pond_sdf(XX, YY)
sdf = down(SDF)
inside = sdf > 0
DEPTH_SS = np.clip(SDF / 42, 0, 1) ** 0.85
depth = down(DEPTH_SS)

# ---------------------------------------------------------------- ground

N_GROUND = Noise(21)
N_GRAIN = Noise(22)


def paint_ground():
    x, y = XX, YY
    big = fbm(N_GROUND, x / 26, y / 26, 4)
    fine = fbm(N_GROUND, x / 3.1 + 40, y / 3.1, 2)
    grain = N_GRAIN(x * 2.7, y * 2.7)
    moss = mix(rgb(0.19, 0.31, 0.11), rgb(0.42, 0.53, 0.19), np.clip(big * 1.5 - 0.25, 0, 1))
    moss = moss * (0.82 + 0.36 * fine)[..., None]
    # clover-like light flecks and dark hollows
    moss = mix(moss, rgb(0.55, 0.64, 0.26), np.clip((grain - 0.86) * 6, 0, 1) * 0.6)
    moss = mix(moss, rgb(0.10, 0.17, 0.07), np.clip((0.12 - grain) * 6, 0, 1) * 0.5)

    # the dry garden: raked gravel around a mossy stone
    g = np.hypot(x + 14, y - 270) - 104 + (fbm(N_GROUND, x / 9, y / 9, 2) - 0.5) * 8
    gx, gy = 36.0, 226.0
    dr = np.hypot(x - gx, y - gy)
    ring = np.sin(2 * np.pi * dr / 3.4)
    lines = np.sin(2 * np.pi * (x * 0.42 - y * 0.91) / 3.4)
    rake = np.where(dr < 30, ring, lines)
    blend = np.clip((dr - 27) / 4, 0, 1)
    rake = ring * (1 - blend) + lines * blend
    gravel = rgb(0.79, 0.77, 0.71) * (0.93 + 0.14 * N_GRAIN(x * 3.7 + 11, y * 3.7))[..., None]
    gravel = gravel * (0.93 + 0.08 * rake)[..., None]
    ingravel = cover(-g)
    ground = mix(moss, gravel, ingravel)

    # damp, darker earth at the waterline
    wet = np.clip(1 - (-SDF) / 4.0, 0, 1)
    ground = ground * (1 - 0.45 * wet)[..., None]
    return ground, ingravel


ground_rgb, gravel_mask = paint_ground()

# ---------------------------------------------------------------- floor

N_FLOOR = Noise(31)


def paint_floor():
    x, y = XX, YY
    d = DEPTH_SS
    n = fbm(N_FLOOR, x / 14, y / 14, 4)
    sand = rgb(0.74, 0.66, 0.48) * (0.88 + 0.24 * n)[..., None]
    silt = mix(rgb(0.40, 0.40, 0.27), rgb(0.27, 0.31, 0.21), n)
    deep = rgb(0.17, 0.22, 0.16) * (0.85 + 0.3 * n)[..., None]
    floor = mix(sand, silt, np.clip(d * 2.6 - 0.15 + (n - 0.5) * 0.6, 0, 1))
    floor = mix(floor, deep, np.clip(d * 1.8 - 0.8, 0, 1))
    # algae patches in the mid depths
    alg = fbm(N_FLOOR, x / 7 + 70, y / 7, 3)
    floor = mix(floor, rgb(0.24, 0.33, 0.14), np.clip((alg - 0.6) * 4, 0, 1) * np.clip(d * 3, 0, 1) * 0.7)
    return floor


floor_rgb = paint_floor()
floor = Layer()
floor.rgb = floor_rgb.copy()
floor.a = np.ones((SH, SW))

PEBBLE_COLOURS = [rgb(0.62, 0.60, 0.55), rgb(0.48, 0.45, 0.40), rgb(0.72, 0.62, 0.48),
                  rgb(0.58, 0.38, 0.26), rgb(0.85, 0.83, 0.78), rgb(0.35, 0.34, 0.33),
                  rgb(0.66, 0.52, 0.36)]


def pebble(cx, cy, r, col):
    def fn(x, y):
        dx, dy = (x - cx) / r, (y - cy) / (r * 0.8)
        k = np.hypot(dx, dy)
        a = cover((1 - k) * r)
        h = np.sqrt(np.clip(1 - k * k, 0, 1))
        diff = np.clip((dx * LX + dy * LY + h * LZ) * 0.9 + 0.1, 0, 1)
        c = col * (0.35 + 0.8 * diff)[..., None] + 0.12 * (diff ** 8)[..., None]
        return a, c
    return fn


def scatter_pebbles():
    pts = 0
    tries = 0
    while pts < 2600 and tries < 60000:
        tries += 1
        x, y = rng.random() * W, rng.random() * H
        sx, sy = min(W - 1, int(x)), min(H - 1, int(y))
        dd = depth[sy, sx]
        if not inside[sy, sx] or dd > 0.5:
            continue
        if rng.random() > (1 - dd * 1.9) ** 2:
            continue
        r = 0.7 + rng.random() * 1.7 * (1.2 - dd)
        col = PEBBLE_COLOURS[rng.integers(len(PEBBLE_COLOURS))] * (0.85 + 0.3 * rng.random())
        floor.paint((x - r - 1, y - r - 1, x + r + 1, y + r + 1), pebble(x, y, r, col))
        pts += 1


scatter_pebbles()


def weed(cx, cy, n, seed):
    """A clump of submerged waterweed: curling strands with leaflets."""
    r = np.random.default_rng(seed)
    for _ in range(n):
        a = r.random() * 2 * np.pi
        L = 10 + r.random() * 16
        curl = (r.random() - 0.5) * 0.12
        x, y = cx, cy
        for step in range(int(L)):
            t = step / L
            col = mix(rgb(0.10, 0.24, 0.09), rgb(0.30, 0.48, 0.16), t)
            rr = 0.9 + 0.5 * (1 - t)
            floor.paint((x - 2, y - 2, x + 2, y + 2), dot(x, y, rr, col))
            a += curl
            x += math.cos(a)
            y += math.sin(a)


def dot(cx, cy, r, col, alpha=1.0):
    def fn(x, y):
        return cover(r - np.hypot(x - cx, y - cy)) * alpha, np.broadcast_to(col, x.shape + (3,))
    return fn


def leaf_shape(x, y, cx, cy, s, ang, lobes=5):
    """Palmate (maple) leaf: distance-ish field, positive inside."""
    dx, dy = x - cx, y - cy
    r = np.hypot(dx, dy) + 1e-9
    th = np.arctan2(dy, dx) - ang
    lobe = 0.45 + 0.55 * np.abs(np.cos(th * lobes / 2)) ** 0.7
    # the stalk notch side is shorter
    lobe *= 0.75 + 0.25 * np.cos(th - np.pi) ** 2
    return s * lobe - r


def sunken_leaves():
    for _ in range(45):
        x = 230 + rng.random() * 90
        y = rng.random() * 95
        sx, sy = min(W - 1, int(x)), min(H - 1, int(y))
        if not inside[sy, sx]:
            continue
        s = 1.6 + rng.random() * 1.4
        col = mix(rgb(0.42, 0.16, 0.10), rgb(0.55, 0.36, 0.14), rng.random())
        ang = rng.random() * 6.28
        floor.paint((x - 5, y - 5, x + 5, y + 5),
                    lambda xx, yy, x=x, y=y, s=s, ang=ang, col=col:
                    (cover(leaf_shape(xx, yy, x, y, s, ang)) * 0.85,
                     np.broadcast_to(col, xx.shape + (3,))))


sunken_leaves()
weed(118, 190, 9, 1)
weed(212, 96, 7, 2)
weed(64, 120, 6, 3)
weed(250, 178, 5, 4)

# ---------------------------------------------------------------- objects

objs = Layer()
N_ROCK = Noise(41)


def rock(cx, cy, rx, ry, ang, base, moss, seed):
    n = Noise(seed)
    c, s = math.cos(ang), math.sin(ang)

    def fn(x, y):
        dx, dy = x - cx, y - cy
        u = (dx * c + dy * s) / rx
        v = (-dx * s + dy * c) / ry
        th = np.arctan2(v, u)
        wob = 1 + 0.22 * (n(np.cos(th) * 1.6 + 5, np.sin(th) * 1.6 + 5) - 0.5)
        k = np.hypot(u, v) / wob
        a = cover((1 - k) * min(rx, ry))
        h = np.sqrt(np.clip(1 - k * k, 0, 1))
        nx, ny, nz = dx / rx, dy / ry, h * 1.1 + 0.15
        ln = np.sqrt(nx * nx + ny * ny + nz * nz)
        diff = np.clip((nx * LX + ny * LY + nz * LZ) / ln, 0, 1)
        tex = fbm(n, x * 0.9, y * 0.9, 3)
        speck = n(x * 4.3 + 3, y * 4.3 + 7)
        col = base * (0.80 + 0.40 * (tex - 0.5) * 2)[..., None]
        col = col * (0.40 + 0.78 * diff)[..., None] + 0.12 * (diff ** 6)[..., None]
        col = col + np.where(speck > 0.80, 0.07, 0.0)[..., None] - np.where(speck < 0.18, 0.05, 0.0)[..., None]
        if moss:
            m = np.clip((fbm(n, x * 0.5 + 9, y * 0.5, 3) - 0.48) * 5, 0, 1) * np.clip(0.4 - ny, 0, 1)
            mc = rgb(0.30, 0.42, 0.14) * (0.45 + 0.75 * diff)[..., None]
            col = mix(col, mc, m * moss)
        return a, col
    return fn


ROCK_BASES = [rgb(0.74, 0.72, 0.68), rgb(0.68, 0.63, 0.56), rgb(0.62, 0.63, 0.66),
              rgb(0.78, 0.70, 0.60), rgb(0.58, 0.57, 0.54), rgb(0.70, 0.66, 0.62)]


N_GAP = Noise(42)


def place_rocks():
    """Boulders along the waterline, greedily spaced; skips the beaches."""
    ys, xs = np.nonzero((np.abs(sdf) < 1.2))
    order = rng.permutation(len(xs))
    placed = []
    for idx in order:
        x, y = float(xs[idx]), float(ys[idx])
        # leave open: the gravel beach, the bridge ends, the arm, the spout
        if np.hypot(x + 20, y - 276) < 112:
            continue
        if x > 236 and y > 150:
            continue
        if np.hypot(x - 48, y - 52) < 14:
            continue
        # stretches of open bank, where the moss runs down to the water
        if N_GAP(x / 40, y / 40) < 0.36:
            continue
        r = 3.2 + (rng.random() ** 1.8) * 9.0
        if any(np.hypot(x - px, y - py) < (r + pr) * 0.92 for px, py, pr in placed):
            continue
        placed.append((x, y, r))
    for i, (x, y, r) in enumerate(placed):
        base = ROCK_BASES[i % len(ROCK_BASES)] * (0.9 + 0.2 * rng.random())
        ang = rng.random() * 3.14
        ell = 0.75 + rng.random() * 0.3
        objs.paint((x - r - 2, y - r - 2, x + r + 2, y + r + 2),
                   rock(x, y, r, r * ell, ang, base, rng.random() * 0.9, 100 + i), "low")
    return placed


def feature_rocks():
    # the dry garden's mossy stone, and stepping stones across the moss
    objs.paint((20, 210, 52, 242), rock(36, 226, 12, 10, 0.4, rgb(0.52, 0.50, 0.46), 1.0, 7), "mid")
    objs.paint((48, 236, 64, 252), rock(56, 244, 5, 4, 1.0, rgb(0.55, 0.53, 0.49), 0.6, 8), "low")
    for i, (x, y, r) in enumerate([(132, 246, 7.5), (152, 250, 6.5), (174, 245, 7.0), (196, 250, 6.5),
                                   (218, 244, 7.0)]):
        objs.paint((x - r - 2, y - r - 2, x + r + 2, y + r + 2),
                   rock(x, y, r, r * 0.72, 0.1 * i, rgb(0.62, 0.61, 0.58), 0.25, 60 + i), "low")


def lily_pad(cx, cy, r, notch, tint, seed):
    n = Noise(seed)

    def fn(x, y):
        dx, dy = x - cx, y - cy
        rr = np.hypot(dx, dy)
        th = np.arctan2(dy, dx)
        edge = r * (1 + 0.035 * np.sin(3 * th + seed) + 0.025 * np.sin(5 * th + 2 * seed))
        f = edge - rr
        dth = np.abs((th - notch + np.pi) % (2 * np.pi) - np.pi)
        f = np.minimum(f, (dth - 0.10) * rr)
        a = cover(f)
        base = mix(rgb(0.20, 0.44, 0.13), tint, 0.35 + 0.3 * n(x / 3, y / 3))
        vein = np.abs(np.sin(th * 7 + 0.3 * np.sin(rr))) < 0.10
        col = base * np.where(vein & (rr > 1.5), 0.80, 1.0)[..., None]
        light = 0.86 + 0.24 * np.clip(-(dx * LX + dy * LY) / r, -1, 1)
        col = col * light[..., None]
        rim = np.clip(1 - np.abs(f - 0.9) / 0.6, 0, 1)
        col = mix(col, col * 1.25 + 0.04, rim * 0.7)
        col = col * np.where(f < 0.45, 0.6, 1.0)[..., None]
        col = mix(col, rgb(0.9, 0.95, 0.9), np.clip((n(x * 1.9, y * 1.9) - 0.93) * 30, 0, 1))
        return a, col
    return fn


def water_lily(cx, cy, r, petal, seed):
    rr_ = np.random.default_rng(seed)
    phases = rr_.random(3) * 6.28

    def fn(x, y):
        dx, dy = x - cx, y - cy
        rad = np.hypot(dx, dy)
        th = np.arctan2(dy, dx)
        a = np.zeros(x.shape)
        col = np.zeros(x.shape + (3,))
        for layer, (count, length, width, shade) in enumerate(
                [(11, 1.0, 0.30, 0.82), (9, 0.78, 0.30, 0.95), (7, 0.55, 0.32, 1.05)]):
            for i in range(count):
                pa = phases[layer] + i * 2 * np.pi / count
                u = dx * math.cos(pa) + dy * math.sin(pa)
                v = -dx * math.sin(pa) + dy * math.cos(pa)
                k = ((u - r * length * 0.5) / (r * length * 0.5)) ** 2 + (v / (r * width)) ** 2
                pa_ = cover((1 - np.sqrt(k)) * r * width)
                lit = 0.85 + 0.25 * np.clip(-(math.cos(pa) * LX + math.sin(pa) * LY), -1, 1)
                pc = mix(petal * 0.82, rgb(1, 0.97, 0.98), np.clip(u / (r * length), 0, 1) * 0.6)
                pc = pc * shade * lit
                col = col * (1 - pa_[..., None]) + pc * pa_[..., None]
                a = a + pa_ * (1 - a)
        cen = cover(r * 0.22 - rad)
        cc = mix(rgb(0.98, 0.80, 0.22), rgb(0.95, 0.55, 0.12), np.clip(rad / (r * 0.22), 0, 1))
        col = col * (1 - cen[..., None]) + cc * cen[..., None]
        a = a + cen * (1 - a)
        return a, col / np.maximum(a, 1e-6)[..., None]
    return fn


PADS = []


def place_pads():
    clusters = [(98, 84, 4), (206, 156, 5), (62, 176, 3), (236, 70, 2), (160, 200, 2), (128, 40, 2)]
    for ci, (cx, cy, count) in enumerate(clusters):
        for k in range(count):
            for _ in range(200):
                x = cx + (rng.random() - 0.5) * 34
                y = cy + (rng.random() - 0.5) * 28
                r = 6.0 + rng.random() * 6.5
                sx, sy = int(x), int(y)
                if not (0 <= sx < W and 0 <= sy < H) or sdf[sy, sx] < r + 5:
                    continue
                if any(np.hypot(x - px, y - py) < r + pr - 1.5 for px, py, pr in PADS):
                    continue
                PADS.append((x, y, r))
                break
    tints = [rgb(0.36, 0.54, 0.16), rgb(0.22, 0.46, 0.20), rgb(0.48, 0.52, 0.14), rgb(0.50, 0.30, 0.18)]
    for i, (x, y, r) in enumerate(PADS):
        objs.paint((x - r - 2, y - r - 2, x + r + 2, y + r + 2),
                   lily_pad(x, y, r, rng.random() * 6.28, tints[i % 4] if i % 7 else tints[3], 200 + i), "low")
    # flowers sit on a few pads
    for i, colr in [(1, rgb(0.97, 0.56, 0.74)), (6, rgb(0.98, 0.92, 0.94)), (9, rgb(0.95, 0.48, 0.66)),
                    (13, rgb(0.97, 0.62, 0.78))]:
        if i < len(PADS):
            x, y, r = PADS[i]
            fx, fy, fr = x + r * 0.25, y - r * 0.2, 4.2 + rng.random() * 1.2
            objs.paint((fx - fr - 1, fy - fr - 1, fx + fr + 1, fy + fr + 1),
                       water_lily(fx, fy, fr, colr, 300 + i), "mid")


def plank(cx, cy, length, width, ang, seed):
    n = Noise(seed)
    c, s = math.cos(ang), math.sin(ang)

    def fn(x, y):
        dx, dy = x - cx, y - cy
        u = dx * c + dy * s
        v = -dx * s + dy * c
        f = np.minimum(length / 2 - np.abs(u), width / 2 - np.abs(v))
        a = cover(f)
        grain = n(u * 0.22 + 3, v * 2.2)
        board = np.floor((v / width + 0.5) * 3)
        col = mix(rgb(0.62, 0.47, 0.32), rgb(0.74, 0.66, 0.54), np.clip(grain * 1.3 - 0.2, 0, 1))
        col = col * (0.9 + 0.06 * board)[..., None]
        gap = np.abs(((v / width + 0.5) * 3) % 1 - 0.0) < 0.07
        col = col * np.where(gap, 0.45, 1.0)[..., None]
        col = col * np.where(f < 0.6, 0.65, 1.0)[..., None]
        nail = (np.abs(np.abs(u) - length / 2 + 2.2) < 0.45) & (np.abs(((v / width + 0.5) * 3) % 1 - 0.5) < 0.12)
        col = np.where(nail[..., None], rgb(0.22, 0.20, 0.18), col)
        return a, col
    return fn


def bridge():
    # yatsuhashi: planks zig-zag across the arm
    # each plank starts where the last ended, stepped aside, as at a post
    x, y = 249.0, 146.0
    for i, a in enumerate([1.18, 1.90, 1.18]):
        L, w = 33.0, 13.0
        ex, ey = x + math.cos(a) * L, y + math.sin(a) * L
        cx, cy = (x + ex) / 2, (y + ey) / 2
        objs.paint((cx - 22, cy - 22, cx + 22, cy + 22), plank(cx, cy, L + 4, w, a, 400 + i), "mid")
        x, y = ex, ey


def capsule(x, y, ax, ay, bx, by, r):
    pax, pay = x - ax, y - ay
    bax, bay = bx - ax, by - ay
    h = np.clip((pax * bax + pay * bay) / (bax * bax + bay * bay), 0, 1)
    return r - np.hypot(pax - bax * h, pay - bay * h), h


def bamboo(ax, ay, bx, by, r, seed, node_every=12.0):
    L = math.hypot(bx - ax, by - ay)
    ux, uy = (bx - ax) / L, (by - ay) / L

    def fn(x, y):
        f, h = capsule(x, y, ax, ay, bx, by, r)
        a = cover(f)
        t = ((x - ax) * -uy + (y - ay) * ux) / r
        hgt = np.sqrt(np.clip(1 - t * t, 0, 1))
        diff = np.clip(-uy * t * LX + ux * t * LY + hgt * LZ, 0, 1)
        col = rgb(0.56, 0.62, 0.24) * (0.3 + 0.85 * diff)[..., None] + 0.12 * (diff ** 10)[..., None]
        along = h * L
        node = np.abs((along % node_every) - node_every / 2) < 0.7
        col = np.where(node[..., None], col * 0.7 + rgb(0.05, 0.05, 0.0), col)
        tip = along > L - 2.2
        col = np.where((tip & (np.abs(t) < 0.6))[..., None], rgb(0.12, 0.13, 0.06), col)
        return a, col
    return fn


def spout():
    objs.paint((-4, 24, 58, 62), bamboo(-6, 30, 50, 52, 2.6, 1), "mid")
    objs.paint((16, 30, 34, 58), bamboo(20, 34, 30, 56, 1.4, 2, 7.0), "mid")
    objs.paint((26, 30, 40, 58), bamboo(36, 34, 26, 56, 1.4, 3, 7.0), "mid")


def bush(cx, cy, r, flower, seed):
    n = Noise(seed)

    def fn(x, y):
        dx, dy = x - cx, y - cy
        th = np.arctan2(dy, dx)
        rad = np.hypot(dx, dy)
        edge = r * (1 + 0.12 * (n(np.cos(th) * 2 + 3, np.sin(th) * 2) - 0.5) +
                    0.05 * np.sin(th * 9 + seed))
        a = cover(edge - rad)
        k = np.clip(rad / edge, 0, 1)
        hgt = np.sqrt(np.clip(1 - k * k, 0, 1))
        nx, ny = dx / r, dy / r
        diff = np.clip(nx * LX + ny * LY + hgt * LZ, 0, 1)
        f1, f2 = worley(x * 0.9 + seed, y * 0.9, seed)
        leaf = np.clip(f1 * 1.6, 0, 1)
        col = mix(rgb(0.10, 0.22, 0.08), rgb(0.30, 0.48, 0.16), leaf) * (0.35 + 0.85 * diff)[..., None]
        fl = n(x * 1.1 + 50, y * 1.1)
        bloom = np.clip((fl - 0.5) * 6, 0, 1) * np.clip(diff * 1.4 - 0.3, 0, 1)
        fc = flower * (0.55 + 0.6 * diff)[..., None] * (0.85 + 0.3 * (1 - f1))[..., None]
        col = mix(col, fc, bloom)
        return a, col
    return fn


def bushes():
    for i, (x, y, r, fc) in enumerate([
            (8, 150, 17, rgb(0.90, 0.24, 0.56)),
            (98, 2, 15, rgb(0.98, 0.60, 0.72)),
            (196, 254, 14, rgb(0.96, 0.42, 0.36)),
            (-2, 92, 12, rgb(0.97, 0.94, 0.94)),
            (304, 128, 16, rgb(0.90, 0.24, 0.56)),
            (312, 248, 13, rgb(0.98, 0.60, 0.72)),
            (80, 250, 11, rgb(0.97, 0.94, 0.94))]):
        objs.paint((x - r - 3, y - r - 3, x + r + 3, y + r + 3), bush(x, y, r, fc, 500 + i), "mid")


def iris(cx, cy, seed):
    r = np.random.default_rng(seed)
    blades = []
    for i in range(9):
        a = -np.pi / 2 + (r.random() - 0.5) * 2.6
        L = 9 + r.random() * 8
        blades.append((a, L))

    def fn(x, y):
        a_ = np.zeros(x.shape)
        col = np.zeros(x.shape + (3,))
        for i, (ang, L) in enumerate(blades):
            bx, by = cx + math.cos(ang) * L, cy + math.sin(ang) * L
            f, h = capsule(x, y, cx, cy, bx, by, 0.9)
            f = f - h * 0.6
            al = cover(f)
            c = mix(rgb(0.18, 0.34, 0.16), rgb(0.42, 0.60, 0.30), h) * (0.85 + 0.1 * (i % 3))
            col = col * (1 - al[..., None]) + c * al[..., None]
            a_ = a_ + al * (1 - a_)
        for k, (ang, L) in enumerate(blades[:3]):
            fx, fy = cx + math.cos(ang) * L * 0.75, cy + math.sin(ang) * L * 0.75
            for p in range(3):
                pa = p * 2.09 + ang
                px, py = fx + math.cos(pa) * 1.5, fy + math.sin(pa) * 1.5
                al = cover(1.5 - np.hypot(x - px, y - py))
                c = rgb(0.46, 0.30, 0.78) * (0.8 + 0.25 * math.cos(pa + 2.3))
                col = col * (1 - al[..., None]) + c * al[..., None]
                a_ = a_ + al * (1 - a_)
            al = cover(0.7 - np.hypot(x - fx, y - fy))
            col = col * (1 - al[..., None]) + rgb(0.98, 0.85, 0.25) * al[..., None]
        return a_, col / np.maximum(a_, 1e-6)[..., None]
    return fn


def irises():
    for i, (x, y) in enumerate([(238, 246), (250, 150), (16, 112), (118, 18), (70, 30), (300, 168)]):
        objs.paint((x - 20, y - 20, x + 20, y + 20), iris(x, y, 600 + i), "mid")


def lantern(cx, cy, r):
    """A stone lantern seen from above: a hexagonal roof with a jewel."""
    n = Noise(77)

    def fn(x, y):
        dx, dy = x - cx, y - cy
        th = np.arctan2(dy, dx) + 0.2
        rad = np.hypot(dx, dy)
        sector = np.floor(th / (np.pi / 3) + 0.5)
        mid = sector * np.pi / 3 - 0.2
        f = r * 0.92 / np.maximum(np.cos(th - 0.2 - sector * np.pi / 3), 0.3) - rad
        a = cover(f)
        fnx, fny = np.cos(mid), np.sin(mid)
        slope = 0.75
        diff = np.clip((fnx * slope * LX + fny * slope * LY + LZ) / math.sqrt(1 + slope * slope), 0, 1)
        stone = rgb(0.62, 0.61, 0.57) * (0.85 + 0.3 * fbm(n, x * 0.8, y * 0.8, 3))[..., None]
        col = stone * (0.3 + 0.85 * diff)[..., None]
        ridge = np.abs(np.sin((th - 0.2) * 3)) < 0.07
        col = np.where((ridge & (rad > 2))[..., None], col * 1.15, col)
        lich = np.clip((n(x * 1.3 + 20, y * 1.3) - 0.72) * 6, 0, 1)
        col = mix(col, rgb(0.70, 0.72, 0.42) * (0.4 + 0.7 * diff)[..., None], lich * 0.6)
        jew = cover(r * 0.28 - rad)
        h = np.sqrt(np.clip(1 - (rad / (r * 0.28)) ** 2, 0, 1))
        jd = np.clip((dx / (r * 0.28)) * LX + (dy / (r * 0.28)) * LY + h * LZ, 0, 1)
        col = mix(col, stone * (0.3 + 0.9 * jd)[..., None] + 0.15 * (jd ** 8)[..., None], jew)
        return a, col
    return fn


def maple():
    """A Japanese maple's canopy over the top-right bank."""
    n = Noise(88)
    # branches first, seen through gaps in the leaves
    for i in range(9):
        a = math.pi * (0.55 + 0.45 * rng.random())
        L = 40 + rng.random() * 45
        ax, ay = 330.0, -14.0
        bx, by = ax + math.cos(a) * L, ay + math.sin(a) * L
        objs.paint((min(ax, bx) - 4, min(ay, by) - 4, max(ax, bx) + 4, max(ay, by) + 4),
                   lambda x, y, ax=ax, ay=ay, bx=bx, by=by:
                   (cover(capsule(x, y, ax, ay, bx, by, 1.6)[0] - capsule(x, y, ax, ay, bx, by, 1.6)[1] * 1.0),
                    np.broadcast_to(rgb(0.24, 0.16, 0.12), x.shape + (3,))), "high")
    leaves = []
    for _ in range(2600):
        a = math.pi * (0.45 + 0.6 * rng.random())
        d = 92 * math.sqrt(rng.random())
        x = 332 + math.cos(a) * d * 1.05
        y = -16 + math.sin(a) * d
        edge = 70 + 22 * (n(math.cos(a) * 3 + 2, math.sin(a) * 3) - 0.5) * 2
        if d > edge:
            continue
        hgt = 1 - d / edge + rng.random() * 0.5
        leaves.append((hgt, x, y))
    leaves.sort()
    for hgt, x, y in leaves:
        s = 2.0 + rng.random() * 1.8
        t = n(x / 14, y / 14)
        base = mix(rgb(0.62, 0.07, 0.07), rgb(0.88, 0.22, 0.08), np.clip(t * 1.4 - 0.2, 0, 1))
        if rng.random() < 0.18:
            base = mix(base, rgb(0.95, 0.55, 0.12), 0.7)
        if rng.random() < 0.04:
            base = rgb(0.95, 0.75, 0.25)
        lit = 0.45 + 0.75 * min(1.0, hgt)
        ang = rng.random() * 6.28

        def fn(xx, yy, x=x, y=y, s=s, ang=ang, base=base, lit=lit):
            f = leaf_shape(xx, yy, x, y, s, ang)
            dx, dy = xx - x, yy - y
            shade = 0.9 + 0.25 * np.clip(-(dx * LX + dy * LY) / s, -1, 1)
            vein = np.abs(np.sin(np.arctan2(dy, dx) * 2.5 - ang * 2.5)) < 0.15
            c = base * lit * shade[..., None] * np.where(vein, 0.85, 1.0)[..., None]
            return cover(f), c
        objs.paint((x - s - 1, y - s - 1, x + s + 1, y + s + 1), fn, "high")
    # a scatter of fallen leaves on the moss below
    for _ in range(70):
        x = 200 + rng.random() * 120
        y = rng.random() * 120
        sx, sy = min(W - 1, max(0, int(x))), min(H - 1, max(0, int(y)))
        if inside[sy, sx]:
            continue
        s = 1.4 + rng.random()
        base = mix(rgb(0.66, 0.10, 0.06), rgb(0.85, 0.40, 0.10), rng.random())
        ang = rng.random() * 6.28
        objs.paint((x - 4, y - 4, x + 4, y + 4),
                   lambda xx, yy, x=x, y=y, s=s, ang=ang, base=base:
                   (cover(leaf_shape(xx, yy, x, y, s, ang)), np.broadcast_to(base, xx.shape + (3,))), "low")


feature_rocks()
ROCKS = place_rocks()
place_pads()
bridge()
irises()
bushes()
objs.paint((188, -2, 224, 30), lantern(206, 12, 13), "mid")
spout()
maple()

# ---------------------------------------------------------------- light

F_GROUND = down(ground_rgb)
F_FLOOR = down(floor.rgb)
F_OBJ = down(objs.rgb)
F_OBJA = down(objs.a)
CAST = {k: down(v) for k, v in casters.items()}


def blur(a, r=1):
    out = a.copy()
    for _ in range(r):
        p = np.pad(out, 1, mode="edge")
        out = (p[:-2, 1:-1] + p[2:, 1:-1] + p[1:-1, :-2] + p[1:-1, 2:] + 2 * p[1:-1, 1:-1]) / 6
    return out


def shadow_map():
    """Sunlight reaching each pixel's surface (ground, rock top or pond floor)."""
    yy, xx = np.mgrid[0:H, 0:W].astype(np.float64)
    light = np.ones((H, W))
    under = np.where(inside, depth, 0.0)
    for k, (ox, oy) in CAST_OFFSET.items():
        c = blur(CAST[k], 1 if k == "low" else 2)
        sx = np.clip(np.round(xx - ox - CAST_DEPTH[0] * under).astype(int), 0, W - 1)
        sy = np.clip(np.round(yy - oy - CAST_DEPTH[1] * under).astype(int), 0, H - 1)
        light *= 1 - CAST_STRENGTH[k] * c[sy, sx]
    return light


LIGHTMAP = shadow_map()
WATER = rgb(0.06, 0.24, 0.22)
SKY = rgb(0.03, 0.05, 0.06)

T = np.exp(-1.6 * depth)[..., None]
sun = LIGHTMAP[..., None]
water_rgb = F_FLOOR * sun * T + WATER * (1 - T) * (0.55 + 0.45 * sun) + SKY
ground_lit = F_GROUND * sun
base = np.where(inside[..., None], water_rgb, ground_lit)
# objects below the canopy are shaded by it; the canopy itself is not
canopy_self = CAST["high"]
obj_light = mix(sun, np.ones_like(sun), canopy_self[..., None])
final = base * (1 - F_OBJA[..., None]) + F_OBJ * obj_light
final = np.clip(final, 0, 1)
above = (F_OBJA > 0.5) | ~inside

# ---------------------------------------------------------------- caustics


def caustic_field():
    yy, xx = np.mgrid[0:H, 0:W].astype(np.float64)
    n = Noise(91)
    wx = xx + (fbm(n, xx / 22, yy / 22, 2) - 0.5) * 9
    wy = yy + (fbm(n, xx / 22 + 7, yy / 22, 2) - 0.5) * 9
    cell = 9.5 + 6.0 * depth
    f1, f2 = worley(wx / cell, wy / cell, 92)
    strength = np.clip(1 - (f2 - f1) / 0.16, 0, 1) ** 1.5
    strength *= np.clip(1 - 0.6 * depth, 0, 1)
    phase = (0.6 * (xx * 0.7 + yy * 0.5) / 70 + 1.8 * fbm(n, xx / 40 + 3, yy / 40, 3)) % 1.0
    return strength, phase


CSTR, CPHASE = caustic_field()
caustic = (CSTR > 0.42) & inside & ~above & (LIGHTMAP > 0.88) & (depth > 0.04)
zone = np.clip((depth * CAUSTIC_ZONES * 1.15).astype(int), 0, CAUSTIC_ZONES - 1)
cphase = np.clip((CPHASE * CAUSTIC_PHASES).astype(int), 0, CAUSTIC_PHASES - 1)

# ---------------------------------------------------------------- swim field

fh, fw = H // FIELD, W // FIELD
field = np.zeros((fh, fw), dtype=np.int64)
fdepth = np.zeros((fh, fw), dtype=np.int64)
for j in range(fh):
    for i in range(fw):
        x, y = i * FIELD + FIELD // 2, j * FIELD + FIELD // 2
        s = sdf[y, x]
        s = min(s, x - 4, W - 5 - x, y - 4, H - 5 - y)
        field[j, i] = int(np.clip(round(s), -127, 127))
        fdepth[j, i] = int(np.clip(round(depth[y, x] * 255), 0, 255))

# the ECS build quantises the same painting its own way
if "--ecs" in sys.argv:
    import mkpond_ecs
    mkpond_ecs.run(globals(), [a for a in sys.argv[1:] if a != "--ecs"])
    sys.exit(0)

# ---------------------------------------------------------------- palette


def srgb_to_lin(c):
    return np.where(c <= 0.04045, c / 12.92, ((c + 0.055) / 1.055) ** 2.4)


M1 = np.array([[0.4122214708, 0.5363325363, 0.0514459929],
               [0.2119034982, 0.6806995451, 0.1073969566],
               [0.0883024619, 0.2817188376, 0.6299787005]])
M2 = np.array([[0.2104542553, 0.7936177850, -0.0040720468],
               [1.9779984951, -2.4285922050, 0.4505937099],
               [0.0259040371, 0.7827717662, -0.8086757660]])


def oklab(c):
    lms = np.cbrt(srgb_to_lin(np.clip(c, 0, 1)) @ M1.T)
    return lms @ M2.T


def ramp_colour(p, s):
    base = rgb(*PIGMENTS[p])
    if p == 3:                           # sumi: dark with a blue-grey sheen on top
        return [base * 0.55, base * 0.8, base, base + 0.07, rgb(0.30, 0.32, 0.36)][s]
    f = [0.56, 0.74, 0.88, 1.0, 1.0][s]
    c = base * f
    if s == 4:
        c = mix(base, rgb(1, 1, 1), 0.38)
    return np.clip(c, 0, 1)


fixed = [rgb(0, 0, 0)] + [rgb(0, 0, 0)] * (CAUSTIC_ZONES * CAUSTIC_PHASES) + [rgb(0, 0, 0)] * GLINTS
ramps = [ramp_colour(p, s) for p in range(len(PIGMENTS)) for s in range(SHADES)]
ramps_deep = [mix(c, DEEP_WATER, DEEP_MIX) for c in ramps]
fixed += ramps + ramps_deep
NFIXED = len(fixed)
assert NFIXED == RAMP_BASE + 2 * len(PIGMENTS) * SHADES
NFREE = 256 - NFIXED

# what the free colours must cover: the painting, and what blending makes of it
pix = final.reshape(-1, 3)
water_pix = final[inside & ~above]
samp = [pix]
pick = lambda a, n: a[rng.integers(0, len(a), n)]
samp.append(pick(water_pix, 9000) * SHADOW_DARK)
samp.append(pick(water_pix, 7000) * SHADOW_SOFT)
samp.append(mix(pick(water_pix, 5000), RIPPLE_TINT, 0.30))
samp.append(mix(pick(water_pix, 3000), RIPPLE_TINT, 0.16))
for col, am, ar in FIN_TINTS:
    samp.append(mix(pick(water_pix, 1500), rgb(*col), am))
    samp.append(mix(pick(water_pix, 800), rgb(*col), ar))
    samp.append(mix(np.array(ramps)[rng.integers(0, len(ramps), 600)], rgb(*col), am))
for lvl in (0.2, 0.62):
    for _ in range(25):
        samp.append(np.array([mix(c, DEEP_WATER, lvl) for c in ramps]))
for c in MISC:
    samp.append(np.tile(rgb(*c), (300, 1)))
samples = np.concatenate(samp)


def kmeans(data, k, iters=14):
    lab = oklab(data)
    cent = data[rng.choice(len(data), k, replace=False)]
    for it in range(iters):
        cl = oklab(cent)
        assign = np.empty(len(data), dtype=np.int64)
        for s in range(0, len(data), 20000):
            d = ((lab[s:s + 20000, None, :] - cl[None]) ** 2).sum(-1)
            assign[s:s + 20000] = d.argmin(1)
        for j in range(k):
            m = assign == j
            if m.any():
                cent[j] = data[m].mean(0)
            else:
                cent[j] = data[rng.integers(len(data))]
    return cent


free = kmeans(samples, NFREE)
palette = np.array(fixed + list(free))
palette8 = np.clip(np.round(palette * 255), 0, 255).astype(np.int64)
palette = palette8 / 255.0
PAL_LAB = oklab(palette)
STATIC = np.array([i >= NFIXED or RAMP_BASE <= i < NFIXED for i in range(256)])


def nearest(c, allowed=None):
    lab = oklab(np.atleast_2d(c))
    d = ((lab[:, None, :] - PAL_LAB[None]) ** 2).sum(-1)
    if allowed is not None:
        d[:, ~allowed] = 1e9
    return d.argmin(1)


# ---------------------------------------------------------------- dither

BG_ALLOWED = np.zeros(256, bool)
BG_ALLOWED[NFIXED:] = True


def dither(img, allowed):
    idx = np.zeros((H, W), dtype=np.int64)
    work = img.copy()
    plab = PAL_LAB[allowed]
    pidx = np.nonzero(allowed)[0]
    prgb = palette[allowed]
    for y in range(H):
        row = work[y]
        for x in range(W):
            c = np.clip(row[x], 0, 1)
            lab = oklab(c)
            j = ((plab - lab) ** 2).sum(-1).argmin()
            idx[y, x] = pidx[j]
            err = (c - prgb[j]) * 0.8
            if x + 1 < W:
                row[x + 1] += err * (7 / 16)
            if y + 1 < H:
                if x > 0:
                    work[y + 1, x - 1] += err * (3 / 16)
                work[y + 1, x] += err * (5 / 16)
                if x + 1 < W:
                    work[y + 1, x + 1] += err * (1 / 16)
    return idx


bg = dither(final, BG_ALLOWED)

# caustics and glints replace the floor's own colour with cycled ones
zone_unlit = np.zeros((CAUSTIC_ZONES, 3))
zone_lit = np.zeros((CAUSTIC_ZONES, 3))
for z in range(CAUSTIC_ZONES):
    m = caustic & (zone == z)
    mean = final[m].mean(0) if m.any() else WATER
    zone_unlit[z] = mean
    zone_lit[z] = np.clip(mean * (1.55 - 0.15 * z) + rgb(0.10, 0.10, 0.06) * (1 - z / CAUSTIC_ZONES), 0, 1)
bg = np.where(caustic, CAUSTIC_BASE + zone * CAUSTIC_PHASES + cphase, bg)

deep_open = inside & ~above & ~caustic & (depth > 0.55) & (LIGHTMAP > 0.92)
glint_base = final[deep_open].mean(0)
close = deep_open & (((oklab(final) - oklab(glint_base)) ** 2).sum(-1) < 0.0009)
cand = np.argwhere(close)
gsel = cand[rng.choice(len(cand), min(len(cand), 180), replace=False)]
# numbered by where they lie along the breeze (from the top, a little from
# the left), a little scattered, so light.c lights them in drifting bands
GLINT_WAVE = 96     # px, as koi.h
along = (gsel[:, 1] * 0.5 + gsel[:, 0] * 0.866) / GLINT_WAVE + rng.random(len(gsel)) * 0.2
for (y, x), a in zip(gsel, along):
    bg[y, x] = GLINT_BASE + int(a * GLINTS) % GLINTS

for z in range(CAUSTIC_ZONES):
    for k in range(CAUSTIC_PHASES):
        palette8[CAUSTIC_BASE + z * CAUSTIC_PHASES + k] = np.round(zone_unlit[z] * 255)
for g in range(GLINTS):
    palette8[GLINT_BASE + g] = np.round(glint_base * 255)
palette = palette8 / 255.0

# ---------------------------------------------------------------- tables


def lut(fn, allowed=STATIC):
    """For every palette entry, the nearest static entry to fn(its colour)."""
    src = palette.copy()
    for z in range(CAUSTIC_ZONES):
        src[CAUSTIC_BASE + z * CAUSTIC_PHASES:CAUSTIC_BASE + (z + 1) * CAUSTIC_PHASES] = zone_unlit[z]
    src[GLINT_BASE:GLINT_BASE + GLINTS] = glint_base
    return nearest(fn(src), allowed)


lut_shadow = [lut(lambda c: c * SHADOW_DARK), lut(lambda c: c * SHADOW_SOFT)]
lut_ripple = [lut(lambda c: mix(c, RIPPLE_TINT, 0.30)), lut(lambda c: mix(c, RIPPLE_TINT, 0.16))]
lut_depth = [np.arange(256)]
lut_depth.append(lut(lambda c: mix(c, DEEP_WATER, 0.2)))
d2 = lut(lambda c: mix(c, DEEP_WATER, DEEP_MIX))
nr = len(PIGMENTS) * SHADES
d2[RAMP_BASE:RAMP_BASE + nr] = np.arange(RAMP_BASE + nr, RAMP_BASE + 2 * nr)
lut_depth.append(d2)
lut_depth.append(lut(lambda c: mix(c, DEEP_WATER, 0.62)))
lut_fin = []
for col, am, ar in FIN_TINTS:
    lut_fin.append(lut(lambda c: mix(c, rgb(*col), am)))
    lut_fin.append(lut(lambda c: mix(c, rgb(*col), ar)))
misc = [int(nearest(rgb(*c), STATIC)[0]) for c in MISC]

# ---------------------------------------------------------------- output


def carray(name, ctype, data, per=24):
    data = [int(v) for v in np.asarray(data).ravel()]
    lines = []
    for i in range(0, len(data), per):
        lines.append("  " + ",".join(str(v) for v in data[i:i + per]) + ",")
    return f"const {ctype} {name} = {{\n" + "\n".join(lines) + "\n};\n"


def main():
    out = sys.argv[1]
    above_bits = np.packbits(above.astype(np.uint8), axis=1)
    pieces = [
        "/* Generated by support/mkpond.py from its seeds: do not edit. */\n",
        '#include "pond.h"\n\n',
        carray("pond_palette[256 * 3]", "UBYTE", palette8),
        carray("pond_bg[POND_W * POND_H]", "UBYTE", bg),
        carray("pond_above[POND_W / 8 * POND_H]", "UBYTE", above_bits),
        carray("lut_shadow[2][256]", "UBYTE", lut_shadow),
        carray("lut_ripple[2][256]", "UBYTE", lut_ripple),
        carray("lut_depth[DEPTH_LEVELS][256]", "UBYTE", lut_depth),
        carray("lut_fin[FIN_TINTS * 2][256]", "UBYTE", lut_fin),
        carray("pigment_ramp[PIGMENTS][SHADES]", "UBYTE",
               [[RAMP_BASE + p * SHADES + s for s in range(SHADES)] for p in range(len(PIGMENTS))]),
        carray("pond_misc[MISC_COUNT]", "UBYTE", misc),
        carray("caustic_rgb[CAUSTIC_ZONES][2][3]", "UBYTE",
               np.round(np.stack([zone_unlit, zone_lit], 1) * 255)),
        carray("glint_rgb[3]", "UBYTE", np.round(glint_base * 255)),
        carray("swim_field[FIELD_H][FIELD_W]", "BYTE", field),
        carray("floor_depth[FIELD_H][FIELD_W]", "UBYTE", fdepth),
        carray("pond_pads[%d][3]" % len(PADS), "WORD", np.round(np.array(PADS) * 16)),
        f"const WORD pond_pad_count = {len(PADS)};\n",
        carray("sintab[1024]", "WORD", [round(math.sin(i * 2 * math.pi / 1024) * 16384) for i in range(1024)]),
        carray("atantab[257]", "UWORD", [round(math.atan(i / 256) / (2 * math.pi) * 65536) for i in range(257)]),
    ]
    with open(out, "w") as f:
        f.write("".join(pieces))
    if len(sys.argv) > 2:
        shown = palette8[bg].astype(np.uint8)
        for z in range(CAUSTIC_ZONES):
            for k in range(CAUSTIC_PHASES):
                if k == 0:
                    m = bg == CAUSTIC_BASE + z * CAUSTIC_PHASES + k
                    shown[m] = np.round(zone_lit[z] * 255)
        Image.fromarray(shown).resize((W * 2, H * 2), Image.NEAREST).save(sys.argv[2])
        Image.fromarray((final * 255).astype(np.uint8)).resize((W * 2, H * 2), Image.NEAREST).save(
            sys.argv[2].replace(".png", "-rgb.png"))
    print(f"palette: {NFIXED} fixed + {NFREE} free; caustic px {int(caustic.sum())}; "
          f"glints {len(gsel)}; pads {len(PADS)}; rocks {len(ROCKS)}")


if __name__ == "__main__":
    main()

#!/usr/bin/env python3
"""Draw art/icon.png: a koi curling in a pond, in Workbench 3's four pens
(0 grey, 1 black, 2 white, 3 blue). Usage: mkiconart.py <icon.png>"""
import math
import sys

from PIL import Image, ImageDraw

W, H, S = 54, 30, 4
PENS = [(170, 170, 170), (0, 0, 0), (255, 255, 255), (102, 136, 187)]


def main():
    big = Image.new("L", (W * S, H * S), 0)
    d = ImageDraw.Draw(big)
    # the pond, rimmed in black
    d.ellipse((1 * S, 2 * S, (W - 2) * S, (H - 1) * S), fill=1)
    d.ellipse((2 * S, 3 * S, (W - 3) * S, (H - 2) * S), fill=3)
    # a lily pad with its notch
    d.ellipse((8 * S, 5 * S, 17 * S, 11 * S), fill=1)
    d.pieslice((9 * S, 6 * S, 16 * S, 10 * S), 20, 340, fill=2)
    # the koi: an outline round a gently curving spine, widest behind
    # the head, with a fanned tail and pectoral fins
    spine = []
    for i in range(30):
        t = i / 29
        x = 11 + t * 30
        y = 19 - 5.0 * math.sin(t * 2.4 + 0.3)
        spine.append((x, y))
    width = lambda t: 2.9 * (math.sin(math.pi * min(1.0, 0.12 + t * 0.95)) ** 0.8) + 0.5
    left, right = [], []
    for i, (x, y) in enumerate(spine):
        t = i / 29
        a, b = spine[max(i - 1, 0)], spine[min(i + 1, 29)]
        dx, dy = b[0] - a[0], b[1] - a[1]
        n = math.hypot(dx, dy)
        nx, ny = -dy / n, dx / n
        w = width(t)
        left.append((x + nx * w, y + ny * w))
        right.append((x - nx * w, y - ny * w))
    tx, ty = spine[-1]
    tail = [(tx, ty), (tx + 7, ty - 6), (tx + 5, ty - 1), (tx + 7, ty + 4)]
    fx, fy = spine[6]
    fins = [[(fx, fy - 2), (fx + 2, fy - 7), (fx + 5, fy - 2)],
            [(fx, fy + 2), (fx + 1, fy + 7), (fx + 5, fy + 2)]]
    body = left + right[::-1]
    S_ = lambda pts: [(x * S, y * S) for x, y in pts]
    for col, grow in ((1, 1), (2, 0)):
        for f in fins + [tail]:
            d.polygon(S_(f), fill=col, outline=1 if col == 2 else None)
        d.polygon(S_(body), fill=col)
        if grow:
            for pts in [body] + fins + [tail]:
                d.line(S_(pts + [pts[0]]), fill=1, width=2 * S + 2)
    # sumi spots and an eye
    for i, r in ((9, 1.5), (15, 1.3), (20, 1.0)):
        x, y = spine[i]
        d.ellipse(((x - r) * S, (y - r - 0.6) * S, (x + r) * S, (y + r - 0.6) * S), fill=1)
    x, y = spine[2]
    d.ellipse(((x - 0.6) * S, (y - 2.2) * S, (x + 0.6) * S, (y - 1.0) * S), fill=1)
    small = big.resize((W, H), Image.NEAREST)
    out = Image.frombytes("P", (W, H), small.tobytes())
    out.putpalette([c for p in PENS for c in p])
    out.save(sys.argv[1])


if __name__ == "__main__":
    main()

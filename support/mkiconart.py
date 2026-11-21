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
    d.ellipse((36 * S, 6 * S, 45 * S, 12 * S), fill=1)
    d.pieslice((37 * S, 7 * S, 44 * S, 11 * S), 20, 340, fill=2)
    # the koi: a spine curving through the water, widest behind the head
    pts = []
    for i in range(22):
        t = i / 21
        x = 12 + t * 28
        y = 18 - 6 * math.sin(t * 2.6)
        w = 3.3 * math.sin(math.pi * min(1, 0.15 + t * 0.95)) + 0.6
        pts.append((x, y, w))
    tail = pts[-1]
    tx, ty = tail[0] + 5, tail[1] - 4
    for col, grow in ((1, 0.9), (2, 0)):
        for x, y, w in pts:
            r = w + grow
            d.ellipse(((x - r) * S, (y - r) * S, (x + r) * S, (y + r) * S), fill=col)
        d.polygon([(tail[0] * S, tail[1] * S), ((tx + 2 - grow) * S, (ty - 3) * S),
                   ((tx + 1) * S, (ty + 2 + grow) * S)], fill=col)
    # spots and an eye
    for i, r in ((5, 1.6), (11, 1.4), (15, 1.1)):
        x, y, _ = pts[i]
        d.ellipse(((x - r) * S, (y - r - 0.5) * S, (x + r) * S, (y + r - 0.5) * S), fill=1)
    x, y, _ = pts[1]
    d.ellipse(((x - 0.6) * S, (y - 1.8) * S, (x + 0.6) * S, (y - 0.6) * S), fill=1)
    small = big.resize((W, H), Image.NEAREST)
    out = Image.frombytes("P", (W, H), small.tobytes())
    out.putpalette([c for p in PENS for c in p])
    out.save(sys.argv[1])


if __name__ == "__main__":
    main()

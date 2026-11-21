#!/usr/bin/env python3
"""Draw art/readme.png: a page with a folded corner and lines of text, in
Workbench 3's four pens (0 grey, 1 black, 2 white, 3 blue).
Usage: mkreadmeart.py <readme.png>"""
import sys

from PIL import Image, ImageDraw

W, H = 30, 24
PENS = [(170, 170, 170), (0, 0, 0), (255, 255, 255), (102, 136, 187)]


def main():
    im = Image.new("P", (W, H), 0)
    im.putpalette([c for p in PENS for c in p])
    d = ImageDraw.Draw(im)
    page = [(5, 1), (20, 1), (25, 6), (25, 22), (5, 22)]
    d.polygon(page, fill=2, outline=1)
    d.polygon([(20, 1), (20, 6), (25, 6)], fill=3, outline=1)
    for i, y in enumerate(range(5, 21, 3)):
        d.line((8, y, 22 if i else 17, y), fill=3 if i == 0 else 1)
    im.save(sys.argv[1])


if __name__ == "__main__":
    main()

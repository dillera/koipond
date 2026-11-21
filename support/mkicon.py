#!/usr/bin/env python3
"""Write KoiPond.info: a Workbench tool icon from art/icon.png.

The .info format is the classic DiskObject: magic, a Gadget whose render
is one Image, then the planar image data and the Tool Types. Everything is
big-endian; pointer fields only need to be non-zero where data follows.
The PNG's pens are Workbench 3's: 0 grey, 1 black, 2 white, 3 blue.

Usage: mkicon.py [--pens a,b,c,d] <icon.png> <output.info> [default-tool]

With a default tool it writes a project icon instead (a document that
opens in that tool), such as the disk's ReadMe in MultiView.
"""
import os
import struct
import sys

sys.path.insert(0, os.path.dirname(__file__))
from png2planes import read_png  # noqa: E402

STACK = 16384


def planes(img, w, depth=2):
    words = (w + 15) // 16
    out = bytearray()
    for plane in range(depth):
        for row in img:
            bits = [(pen >> plane) & 1 for pen in row] + [0] * (words * 16 - w)
            for k in range(words):
                value = 0
                for b in bits[k * 16:(k + 1) * 16]:
                    value = (value << 1) | b
                out += struct.pack(">H", value)
    return bytes(out)


def disk_object(w, h, project=False):
    gadget = struct.pack(
        ">IhhhhHHHIIIiIHI",
        0,            # NextGadget
        0, 0, w, h,   # LeftEdge, TopEdge, Width, Height
        0x0004,       # Flags: GADGIMAGE, highlight by complement
        0x0003,       # Activation: RELVERIFY | GADGIMMEDIATE
        0x0001,       # GadgetType: BOOLGADGET
        1,            # GadgetRender: an Image follows
        0, 0, 0, 0, 0, 0,
    )
    header = struct.pack(">HH", 0xE310, 1) + gadget + struct.pack(
        ">BBIIiiIIi",
        4 if project else 3, 0,     # do_Type WBPROJECT or WBTOOL, pad
        1 if project else 0,        # DefaultTool: its string follows the image
        1,                 # ToolTypes: present
        -0x80000000,       # CurrentX: NO_ICON_POSITION
        -0x80000000,       # CurrentY
        0, 0,              # DrawerData, ToolWindow
        STACK,
    )
    assert len(header) == 78
    return header


def main():
    pens = None
    if len(sys.argv) > 2 and sys.argv[1] == "--pens":
        # remap the PNG's pens, e.g. 0,2,1,0 for Workbench 1.3's colours
        pens = [int(p) for p in sys.argv[2].split(",")]
        del sys.argv[1:3]
    if len(sys.argv) not in (3, 4):
        sys.exit(__doc__)
    w, h, _, rows = read_png(sys.argv[1])
    if pens:
        rows = [[pens[p] for p in row] for row in rows]
    tool = sys.argv[3].encode("latin-1") + b"\0" if len(sys.argv) == 4 else b""
    image = struct.pack(">hhhhhIBBI", 0, 0, w, h, 2, 1, 3, 0, 0)
    default_tool = struct.pack(">I", len(tool)) + tool if tool else b""
    tool_types = struct.pack(">I", 4)          # an empty list
    with open(sys.argv[2], "wb") as f:
        f.write(disk_object(w, h, bool(tool)) + image + planes(rows, w) + default_tool + tool_types)


if __name__ == "__main__":
    main()

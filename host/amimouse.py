#!/usr/bin/env python3
"""Point and click in Amiberry over its IPC socket (relative mouse only).

Usage: amimouse.py <x> <y> [click|double|right|none]
x, y are screen pixels in hires columns and lines; the pointer is slammed
to the top-left first, as Amiberry caps each relative move."""
import socket
import sys
import time

SOCK = "/tmp/amiberry.sock"


def ipc(*args):
    s = socket.socket(socket.AF_UNIX, socket.SOCK_STREAM)
    s.settimeout(2)
    s.connect(SOCK)
    s.sendall(("\t".join(str(a) for a in args) + "\n").encode())
    r = s.recv(256)
    s.close()
    return r


def move(dx, dy):
    while dx or dy:
        sx = max(-100, min(100, dx))
        sy = max(-100, min(100, dy))
        ipc("SEND_MOUSE", sx, sy, 0)
        dx -= sx
        dy -= sy
        time.sleep(0.02)


def main():
    x, y = int(sys.argv[1]), int(sys.argv[2])
    what = sys.argv[3] if len(sys.argv) > 3 else "click"
    for _ in range(12):
        ipc("SEND_MOUSE", -100, -100, 0)
        time.sleep(0.02)
    time.sleep(0.1)
    move(x, y * 2)
    time.sleep(0.15)
    clicks = {"click": 1, "double": 2}.get(what, 0)
    for _ in range(clicks):
        ipc("SEND_MOUSE", 0, 0, 1)
        time.sleep(0.06)
        ipc("SEND_MOUSE", 0, 0, 0)
        time.sleep(0.08)
    if what == "right":
        ipc("SEND_MOUSE", 0, 0, 2)
        time.sleep(0.08)
        ipc("SEND_MOUSE", 0, 0, 0)


if __name__ == "__main__":
    main()

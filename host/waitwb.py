#!/usr/bin/env python3
"""Wait (up to 90 s) until Amiberry shows the Workbench screen's title bar."""
import os
import socket
import sys
import time

from PIL import Image

shot = os.path.join(os.environ.get("TMPDIR", "/tmp"), "koi-waitwb.png")
deadline = time.time() + 90
while time.time() < deadline:
    try:
        s = socket.socket(socket.AF_UNIX)
        s.connect("/tmp/amiberry.sock")
        s.sendall(f"SCREENSHOT\t{shot}\n".encode())
        s.recv(256)
        s.close()
        im = Image.open(shot).convert("RGB")
        # the Workbench window's title bar is blue-grey across the top
        if im.getpixel((300, 69)) == im.getpixel((500, 69)) and sum(im.getpixel((300, 69))) > 200 \
                and im.getpixel((300, 69))[2] > im.getpixel((300, 69))[0]:
            time.sleep(3)
            sys.exit(0)
    except OSError:
        pass
    time.sleep(2)
sys.exit(1)

#!/usr/bin/env python3
"""ismenu.py [SCREEN.ppm]: exit 0 if a QEMU screendump shows Windows 98's start-up
menu ("Microsoft Windows 98 Startup Menu", shown after a VM was killed), else 1.

The menu is a text-mode screen (720x400) with a dozen lines of text; the other
text-mode screens of a start ("Starting Windows 98...", BIOS lines) have one or two.
Base images are made with BootWarn=0 / BootMenu=0 in MSDOS.SYS (tests/vm/mkbase.py),
so this is a fallback. Default file: /tmp/bt.ppm (where older tests write it).
"""
import sys

from PIL import Image


def main():
    path = sys.argv[1] if len(sys.argv) > 1 else "/tmp/bt.ppm"
    try:
        im = Image.open(path).convert("L")
    except OSError:
        return 1
    if im.size != (720, 400):
        return 1
    w, h = im.size
    px = im.load()
    rows = 0
    for cy in range(25):               # text rows of 16 pixels
        y0 = cy * 16
        if any(px[x, y0 + dy] > 100 for dy in range(4, 12) for x in range(0, w, 3)):
            rows += 1
    # the menu: title, 6-8 numbered choices, "Enter a choice", the key help line
    return 0 if rows >= 9 else 1


if __name__ == "__main__":
    sys.exit(main())

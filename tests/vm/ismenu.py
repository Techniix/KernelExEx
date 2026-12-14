#!/usr/bin/env python3
"""ismenu.py [SCREEN.ppm]: exit 0 if a QEMU screendump shows Windows 98's start-up
menu ("Microsoft Windows 98 Startup Menu", shown after a VM was killed), else 1.

The menu is a text-mode screen (720x400) with several lines of text and the selected
choice shown as a bright bar (inverse video, at least 150 pixels wide); other text
screens of a start (BIOS lines, AUTOEXEC.BAT echo, "Starting Windows 98...") have no bar.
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
    rows = bar = 0
    for cy in range(25):               # text rows of 16 pixels
        if any(px[x, cy * 16 + dy] > 100 for dy in range(3, 13) for x in range(0, w, 3)):
            rows += 1
        # the bar is lit on the cell's top pixel line too, where glyphs leave a gap
        lit = [px[x, cy * 16 + 1] > 100 for x in range(w)]
        run = best = 0
        for v in lit:                  # the longest bright stretch on the row's middle line
            run = run + 1 if v else 0
            best = max(best, run)
        if best >= 150:
            bar += 1
    # the menu: title, numbered choices, one highlighted, "Enter a choice"
    return 0 if rows >= 5 and bar == 1 else 1


if __name__ == "__main__":
    sys.exit(main())

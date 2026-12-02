#!/usr/bin/env python3
"""kexres_rom.py IN.ROM OUT.ROM [W H]: a working VGA BIOS (QEMU's SeaVGABIOS for the
Cirrus card) with an Intel-style mode table (type 3, as Intel 9xx-and-later BIOSes have)
and a VBT whose LFP panel is W x H (default 1366x768) appended, size byte and checksum
fixed. KEXRES.EXE /A then has a whole Intel-like table to list and patch in QEMU
(tests/display/kexrestest.py). GPLv2."""
import struct
import sys

MODES = [(0x30, 8, 640, 480), (0x32, 8, 800, 600), (0x34, 8, 1024, 768), (0x38, 8, 1280, 1024),
         (0x3A, 8, 1600, 1200), (0x3C, 8, 1920, 1440),
         (0x41, 16, 640, 480), (0x43, 16, 800, 600), (0x45, 16, 1024, 768), (0x49, 16, 1280, 1024),
         (0x4B, 16, 1600, 1200),
         (0x50, 32, 640, 480), (0x52, 32, 800, 600), (0x54, 32, 1024, 768), (0x58, 32, 1280, 1024),
         (0x5A, 32, 1600, 1200), (0x5C, 32, 1920, 1440)]


def dtd(ha, va, hbl=160, vbl=22, hfp=48, hsw=32, vfp=3, vsw=5, clk_10khz=7230):
    return bytes([clk_10khz & 255, clk_10khz >> 8, ha & 255, hbl & 255, ((ha >> 8) << 4) | (hbl >> 8),
                  va & 255, vbl & 255, ((va >> 8) << 4) | (vbl >> 8), hfp & 255, hsw & 255,
                  ((vfp & 15) << 4) | (vsw & 15),
                  ((hfp >> 8) << 6) | ((hsw >> 8) << 4) | ((vfp >> 4) << 2) | (vsw >> 4)]) + bytes(6)


def main():
    rom = bytearray(open(sys.argv[1], "rb").read())
    w, h = (int(sys.argv[3]), int(sys.argv[4])) if len(sys.argv) > 4 else (1366, 768)
    size = rom[2] * 512
    rom = rom[:size]
    base = (len(rom) + 15) & ~15
    rom += bytes(base - len(rom))
    tab = base
    res = tab + len(MODES) * 5 + 16
    blk = 6 + 3 * 38
    out = bytearray(res - tab + len(MODES) * blk)
    for i, (m, bpp, x, y) in enumerate(MODES):
        r = res + i * blk
        struct.pack_into("<BBHB", out, i * 5, m, bpp, r, 0)
        for j in range(3):
            l = r - tab + 6 + j * 38
            struct.pack_into("<IHHHHHH", out, l, 0, x - 1, x - 1, x - 1, x - 1, x - 1, x - 1)
            struct.pack_into("<HHHHHH", out, l + 16, y - 1, y - 1, y - 1, y - 1, y - 1, y - 1)
    out[len(MODES) * 5] = 0xFF
    rom += out
    v = (len(rom) + 15) & ~15
    rom += bytes(v - len(rom))
    bdb = v + 0x30
    vbt = bytearray(0x30 + 0x200 + 16 * 18)
    vbt[0:20] = b"$VBT TEST-PANEL     "
    struct.pack_into("<H", vbt, 28, 0x30)
    b = bytearray(b"BIOS_DATA_BLOCK " + struct.pack("<HHH", 160, 22, 0x200 + 16 * 18))
    b += bytes([40]) + struct.pack("<H", 1) + bytes([3])                 # panel type 3
    ptrs = bytes([16]) + b"".join(struct.pack("<HBHBHB", 0, 0, 0x200 + i * 18, 18, 0, 0) for i in range(16))
    b += bytes([42]) + struct.pack("<H", len(ptrs)) + ptrs
    vbt[0x30:0x30 + len(b)] = b
    for i in range(16):
        d = dtd(w, h) if i == 3 else dtd(1024, 768)
        vbt[0x30 + 0x200 + i * 18:0x30 + 0x200 + i * 18 + 18] = d
    rom += vbt
    rom += bytes((-len(rom) - 1) % 512 + 1)       # room for the checksum byte, 512-byte multiple
    if len(rom) > 0xFE00:
        sys.exit("too big")
    rom[2] = len(rom) // 512
    rom[-1] = 0
    rom[-1] = (-sum(rom)) & 255
    open(sys.argv[2], "wb").write(rom)
    print(f"{sys.argv[2]}: {len(rom)} bytes, table at {tab:#x}, VBT at {v:#x}, panel {w}x{h}")


if __name__ == "__main__":
    main()

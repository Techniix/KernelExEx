#!/usr/bin/env python3
"""fatclean.py DISK [OFFSET]: mark a FAT32 volume clean after its VM was killed, so
Windows 98 does not run ScanDisk or show the start-up menu at the next start.

FAT32 keeps two flags in FAT entry 1 of every FAT copy: bit 27 "volume shut down
cleanly" and bit 26 "no disk errors" (set = all is well). Windows 98 clears bit 27
while the volume is mounted and sets it again at a clean shutdown. OFFSET is the
partition's byte offset in the disk image (32256 for our images: sector 63).
"""
import struct
import sys


def main():
    disk = sys.argv[1]
    off = int(sys.argv[2]) if len(sys.argv) > 2 else 32256
    with open(disk, "r+b") as f:
        f.seek(off)
        bs = f.read(512)
        if bs[82:90] != b"FAT32   ":
            sys.exit("not a FAT32 volume")
        bps = struct.unpack_from("<H", bs, 11)[0]
        reserved = struct.unpack_from("<H", bs, 14)[0]
        nfats = bs[16]
        fatsz = struct.unpack_from("<I", bs, 36)[0]
        for i in range(nfats):
            pos = off + (reserved + i * fatsz) * bps + 4
            f.seek(pos)
            e1 = struct.unpack("<I", f.read(4))[0]
            f.seek(pos)
            f.write(struct.pack("<I", e1 | 0x0C000000))


if __name__ == "__main__":
    main()

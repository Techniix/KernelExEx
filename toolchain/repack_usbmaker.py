#!/usr/bin/env python3
"""Make a new KernelExEx-USB-Maker.exe from an earlier one by replacing payload entries:
for a test build whose base ISO and boot files are unchanged, only setup (and the
other stage files that changed) need to go in. A full maker is built by
media/build_usbmaker.sh.

usage: repack_usbmaker.py OLD.EXE OUT.EXE [--exe KEXMEDIA.EXE] [NAME=FILE ...]
  NAME is a payload entry as listed (STAGE/KEXINST/KEXSETUP.EXE); --exe replaces the
  program in front of the payload. Without NAME=FILE it lists the entries.
Format: media/pack_media.py. GPLv2.
"""
import struct
import sys

TRAILER = b"KXPAY1\0\0"


def read(path):
    d = open(path, "rb").read()
    if d[-16:-8] != TRAILER:
        sys.exit(f"{path}: no KernelExEx media payload")
    count, size = struct.unpack("<II", d[-8:])
    p = len(d) - 16 - size
    exe, entries = d[:p], []
    for _ in range(count):
        n = struct.unpack("<I", d[p:p + 4])[0]
        name = d[p + 4:p + 4 + n].decode()
        p += 4 + n
        s = struct.unpack("<I", d[p:p + 4])[0]
        entries.append([name, d[p + 4:p + 4 + s]])
        p += 4 + s
    return exe, entries


def main():
    args = sys.argv[1:]
    if len(args) < 2:
        sys.exit(__doc__)
    old, out, rest = args[0], args[1], args[2:]
    exe, entries = read(old)
    if "--exe" in rest:
        i = rest.index("--exe")
        exe = open(rest[i + 1], "rb").read()
        del rest[i:i + 2]
    if not rest and "--exe" not in args:
        for name, data in entries:
            print(f"{name:40} {len(data)}")
        return
    names = [e[0] for e in entries]
    for r in rest:
        name, _, path = r.partition("=")
        if name not in names:
            sys.exit(f"no entry {name} (entries: {', '.join(names)})")
        entries[names.index(name)][1] = open(path, "rb").read()
        print(f"replaced {name}")
    body = b"".join(struct.pack("<I", len(n.encode())) + n.encode() + struct.pack("<I", len(d)) + d
                    for n, d in entries)
    open(out, "wb").write(exe + body + TRAILER + struct.pack("<II", len(entries), len(body)))
    print(f"{out}: {len(exe) + len(body) + 16} bytes, {len(entries)} entries")


if __name__ == "__main__":
    main()

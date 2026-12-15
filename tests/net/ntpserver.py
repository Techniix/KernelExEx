#!/usr/bin/env python3
"""A small SNTP server (RFC 4330, server mode 4, stratum 2) for testing kexntp in a VM:
it answers with the host's clock plus an offset that the test can change while it runs
(OFFSET_FILE holds seconds as text, read on every request). On QEMU's user network the
guest reaches it at 10.0.2.2:123.

usage: ntpserver.py [PORT] [OFFSET_FILE]   (defaults 123, /tmp/ntpserver.offset)
GPLv2."""
import socket
import struct
import sys
import time
from pathlib import Path

NTP_DELTA = 2208988800   # 1900 -> 1970


def stamp(t):
    sec = int(t)
    return struct.pack("!II", (sec + NTP_DELTA) & 0xFFFFFFFF, int((t - sec) * (1 << 32)) & 0xFFFFFFFF)


def offset(path):
    try:
        return float(path.read_text().strip() or 0)
    except (OSError, ValueError):
        return 0.0


def serve(port=123, off_file=Path("/tmp/ntpserver.offset")):
    s = socket.socket(socket.AF_INET, socket.SOCK_DGRAM)
    s.setsockopt(socket.SOL_SOCKET, socket.SO_REUSEADDR, 1)
    s.bind(("0.0.0.0", port))
    while True:
        data, peer = s.recvfrom(512)
        rx = time.time() + offset(off_file)
        if len(data) < 48 or (data[0] & 7) != 3:   # client requests only
            continue
        reply = bytes([0x24, 2, data[2], 0xEC]) + struct.pack("!II", 0, 0) + b"KEXT"
        reply += stamp(rx - 1) + data[40:48] + stamp(rx) + stamp(time.time() + offset(off_file))
        s.sendto(reply, peer)
        print(f"{peer[0]} offset {offset(off_file):+.0f} s", flush=True)


if __name__ == "__main__":
    serve(int(sys.argv[1]) if len(sys.argv) > 1 else 123,
          Path(sys.argv[2]) if len(sys.argv) > 2 else Path("/tmp/ntpserver.offset"))

#!/usr/bin/env python3
"""A small DNS server for tests (UDP and TCP, port 53 by default) with fixed records
under kextest.lan, so DnsQuery-style clients can be checked for every record type and for
the TCP retry of a truncated answer. The guest reaches it at 10.0.2.2 (QEMU user net).

  kextest.lan           A 10.0.2.2, AAAA 2001:db8::42, MX 10 mail.kextest.lan,
                        TXT "v=kex1" "second string", SOA ns./hostmaster. 2026121401
  _sip._tcp.kextest.lan SRV 1 2 5060 sip.kextest.lan
  big.kextest.lan       TXT: 20 strings of 100 bytes (over UDP: truncated, TC set)
  anything else         NXDOMAIN

usage: dnsserver.py [PORT]   (as a module: start(port) -> stop function). GPLv2."""
import socket
import struct
import sys
import threading

TTL = 300


def name_bytes(n):
    return b"".join(bytes([len(l)]) + l.encode() for l in n.rstrip(".").split(".")) + b"\0"


def rr(name, t, data):
    return name_bytes(name) + struct.pack(">HHIH", t, 1, TTL, len(data)) + data


def records(qname, qtype):
    """(rcode, [answer RRs])"""
    q = qname.lower().rstrip(".")
    soa = name_bytes("ns.kextest.lan") + name_bytes("hostmaster.kextest.lan") + \
        struct.pack(">IIIII", 2026121401, 3600, 600, 86400, 300)
    table = {
        ("kextest.lan", 1): [rr(q, 1, socket.inet_aton("10.0.2.2"))],
        ("kextest.lan", 28): [rr(q, 28, socket.inet_pton(socket.AF_INET6, "2001:db8::42"))],
        ("kextest.lan", 15): [rr(q, 15, struct.pack(">H", 10) + name_bytes("mail.kextest.lan"))],
        ("kextest.lan", 16): [rr(q, 16, b"\x06v=kex1\x0dsecond string")],
        ("kextest.lan", 6): [rr(q, 6, soa)],
        ("_sip._tcp.kextest.lan", 33): [rr(q, 33, struct.pack(">HHH", 1, 2, 5060) + name_bytes("sip.kextest.lan"))],
        ("big.kextest.lan", 16): [rr(q, 16, b"".join(bytes([100]) + bytes([65 + i]) * 100 for i in range(20)))],
    }
    if (q, qtype) in table:
        return 0, table[(q, qtype)]
    if q in ("kextest.lan", "_sip._tcp.kextest.lan", "big.kextest.lan"):
        return 0, []
    return 3, []


def answer(msg, tcp):
    qid, flags, qd = struct.unpack(">HHH", msg[:6])
    p, labels = 12, []
    while msg[p]:
        labels.append(msg[p + 1:p + 1 + msg[p]].decode())
        p += 1 + msg[p]
    qtype = struct.unpack(">H", msg[p + 1:p + 3])[0]
    question = msg[12:p + 5]
    rcode, ans = records(".".join(labels), qtype)
    body = b"".join(ans)
    tc = 0
    if not tcp and 12 + len(question) + len(body) > 512:
        ans, body, tc = [], b"", 0x0200
    return struct.pack(">HHHHHH", qid, 0x8180 | tc | rcode, 1, len(ans), 0, 0) + question + body


def start(port=53):
    u = socket.socket(socket.AF_INET, socket.SOCK_DGRAM)
    u.setsockopt(socket.SOL_SOCKET, socket.SO_REUSEADDR, 1)
    u.bind(("0.0.0.0", port))
    t = socket.socket(socket.AF_INET, socket.SOCK_STREAM)
    t.setsockopt(socket.SOL_SOCKET, socket.SO_REUSEADDR, 1)
    t.bind(("0.0.0.0", port))
    t.listen(4)
    stop = threading.Event()

    def udp():
        u.settimeout(0.5)
        while not stop.is_set():
            try:
                m, a = u.recvfrom(4096)
                u.sendto(answer(m, False), a)
            except (socket.timeout, OSError, IndexError, struct.error):
                pass

    def tcp():
        t.settimeout(0.5)
        while not stop.is_set():
            try:
                c, _ = t.accept()
            except (socket.timeout, OSError):
                continue
            try:
                c.settimeout(5)
                n = struct.unpack(">H", c.recv(2))[0]
                m = b""
                while len(m) < n:
                    m += c.recv(n - len(m))
                r = answer(m, True)
                c.sendall(struct.pack(">H", len(r)) + r)
            except (OSError, IndexError, struct.error):
                pass
            c.close()

    for f in (udp, tcp):
        threading.Thread(target=f, daemon=True).start()

    def close():
        stop.set()
        u.close()
        t.close()
    return close


if __name__ == "__main__":
    start(int(sys.argv[1]) if len(sys.argv) > 1 else 53)
    threading.Event().wait()

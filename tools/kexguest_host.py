#!/usr/bin/env python3
"""kexguest_host.py: the host end of kexguest.exe (KernelExEx's VM guest agent).

The guest's COM port must reach this tool. QEMU:
    -chardev socket,id=kxg,path=/tmp/kxg.sock,server=on,wait=off -serial chardev:kxg
VirtualBox: Serial Port 1, Host Pipe (a Unix socket or Windows named pipe path);
VMware: serial port to a named pipe; 86Box/PCem: a host serial port or pipe.

usage: kexguest_host.py --sock PATH | --tcp HOST:PORT | --dev /dev/ttyS0  COMMAND ...
    ping                         wait for the agent, print its version
    put LOCAL REMOTE             copy a file into the guest (folders are made)
    get REMOTE LOCAL             copy a file out of the guest
    ls REMOTE_DIR                list a guest folder
    rm REMOTE                    delete a guest file
    exec [--capture] [--timeout MS] "CMDLINE"
                                 run a program; --capture: through COMMAND.COM, print its
                                 output; the exit code is this tool's exit code (with
                                 --capture it is COMMAND.COM's, which on Windows 98 is 0)
    clip TEXT                    set the guest's clipboard
    restart | shutdown           restart or shut down Windows
    sync [--drop DIR] [--inbox DIR] [--codepage CP]
                                 stay connected: the guest's clipboard goes to the host's
                                 (xclip, wl-copy, pbcopy or PowerShell, whichever exists)
                                 and back; files put in DIR (default ./ToGuest) go to
                                 C:\\FROMHOST in the guest; files the guest sends with
                                 "Send To > Host" land in INBOX (default ./FromGuest)

Python 3, standard library only (pyserial for --dev if installed, else the device is
opened as a file). Usable as a module: Agent(...).ping() / put() / get() / run().
"""
import argparse
import os
import shutil
import socket
import struct
import subprocess
import sys
import time
import zlib


class Agent:
    def __init__(self, sock=None, tcp=None, dev=None, timeout=60):
        self.timeout = timeout
        self.seq = 0
        self.buf = b""
        self.codepage = "cp1252"   # the guest's ANSI code page, for text it sends
        self.events = []   # unsolicited frames: ('k', clipboard) and ('t', sent file)
        if sock:
            self.s = socket.socket(socket.AF_UNIX)
            self.s.connect(sock)
        elif tcp:
            h, p = tcp.rsplit(":", 1)
            self.s = socket.create_connection((h, int(p)))
        else:
            self.s = None
            self.f = os.open(dev, os.O_RDWR | os.O_NOCTTY)
        if self.s:
            self.s.settimeout(0.2)

    def close(self):
        if self.s:
            self.s.close()
        else:
            os.close(self.f)

    # ---- frames ----
    def _send(self, t, payload=b""):
        self.seq = (self.seq + 1) & 0xFF
        body = struct.pack("<BBI", ord(t), self.seq, len(payload)) + payload
        data = b"KX" + body + struct.pack("<I", zlib.crc32(body) & 0xFFFFFFFF)
        if self.s:
            self.s.settimeout(self.timeout)   # the guest reads a big frame at serial speed
            try:
                self.s.sendall(data)
            finally:
                self.s.settimeout(0.2)
        else:
            os.write(self.f, data)
        return self.seq

    def _read_some(self):
        try:
            d = self.s.recv(65536) if self.s else os.read(self.f, 65536)
        except socket.timeout:
            return False
        if not d and self.s:
            raise ConnectionError("the VM closed the channel")
        self.buf += d
        return bool(d)

    def _frame(self, until):
        """next frame (type, seq, payload) before time 'until', or None"""
        while True:
            i = self.buf.find(b"KX")
            if i > 0:
                self.buf = self.buf[i:]
            elif i < 0:
                self.buf = self.buf[-1:]
            if len(self.buf) >= 8 and self.buf[:2] == b"KX":
                t, seq, n = struct.unpack("<BBI", self.buf[2:8])
                if n > 64 << 20:
                    self.buf = self.buf[2:]
                    continue
                if len(self.buf) >= 12 + n:
                    body, crc = self.buf[2:8 + n], struct.unpack("<I", self.buf[8 + n:12 + n])[0]
                    self.buf = self.buf[12 + n:]
                    if zlib.crc32(body) & 0xFFFFFFFF == crc:
                        return chr(t), seq, body[6:]
                    continue
            if time.time() > until:
                return None
            self._read_some()

    def _request(self, t, payload=b"", reply=None, timeout=None):
        until = time.time() + (timeout or self.timeout)
        for _ in range(3):
            seq = self._send(t, payload)
            while True:
                f = self._frame(until)
                if f is None:
                    raise TimeoutError(f"no answer to {t!r}")
                ft, fseq, body = f
                if ft in ("k", "t"):
                    self.events.append((ft, body))
                    continue
                if ft == "h" or fseq != seq:
                    continue
                if ft == "e":
                    break   # bad frame: send again
                if reply and ft != reply:
                    raise RuntimeError(f"unexpected answer {ft!r} to {t!r}")
                return body
        raise RuntimeError(f"{t!r}: the guest kept refusing the frame")

    # ---- commands ----
    def ping(self, wait=120):
        """the agent's version, waiting up to 'wait' s for Windows to start it"""
        until = time.time() + wait
        while time.time() < until:
            try:
                return self._request("P", reply="p", timeout=3).decode("latin-1")
            except TimeoutError:
                pass
        raise TimeoutError("kexguest did not answer")

    CHUNK = 32768   # one frame: a lost byte costs only this much again

    def put(self, local, remote):
        data = open(local, "rb").read() if isinstance(local, (str, os.PathLike)) else local
        path = remote.encode("latin-1") + b"\0"
        for i in range(0, max(len(data), 1), self.CHUNK):
            st = struct.unpack("<I", self._request("F" if i == 0 else "A", path + data[i:i + self.CHUNK],
                                                    "f" if i == 0 else "a"))[0]
            if st:
                raise OSError(f"put {remote}: error {st}")

    def get(self, remote, local=None):
        body = self._request("G", remote.encode("latin-1") + b"\0", "g")
        st = struct.unpack("<I", body[:4])[0]
        if st:
            raise FileNotFoundError(remote)
        if local:
            open(local, "wb").write(body[4:])
        return body[4:]

    def ls(self, d):
        return self._request("L", d.encode("latin-1") + b"\0", "l").decode("latin-1")

    def rm(self, remote):
        return struct.unpack("<I", self._request("D", remote.encode("latin-1") + b"\0", "d"))[0] == 0

    def windows(self):
        """the guest's visible top-level windows and their controls' text"""
        return self._request("W", b"", "w").decode(self.codepage, "replace")

    def processes(self):
        """the guest's processes: [(pid, parent pid, threads, program path)]"""
        out = []
        for l in self._request("O", b"", "o").decode(self.codepage, "replace").splitlines():
            f = l.split(" ", 3)
            if len(f) == 4:
                out.append((int(f[0], 16), int(f[1], 16), int(f[2]), f[3]))
        return out

    def kill(self, exe):
        """end every guest process whose program file is called exe; how many ended"""
        return struct.unpack("<I", self._request("Q", exe.encode("latin-1") + b"\0", "q"))[0]

    def run(self, cmd, capture=False, timeout_ms=60000):
        """(exit code, output bytes); exit code 0xFFFFFFFD: still running at the timeout"""
        payload = struct.pack("<II", 1 if capture else 0, timeout_ms) + cmd.encode("latin-1") + b"\0"
        # time_scale: how much slower the guest's clock runs than ours (86Box: several times)
        body = self._request("X", payload, "x", timeout=timeout_ms / 1000 * getattr(self, "time_scale", 1) + 30)
        return struct.unpack("<I", body[:4])[0], body[4:]

    def clip(self, text, codepage="cp1252"):
        self._request("B", text.encode(codepage, "replace"), "b")

    def restart(self, shutdown=False):
        self._request("R", bytes([1 if shutdown else 0]), "r")

    def poll(self, seconds):
        """unsolicited frames for 'seconds': [('k', text bytes) | ('t', name NUL data)]"""
        until = time.time() + seconds
        while True:
            f = self._frame(until)
            if f is None:
                break
            if f[0] in ("k", "t"):
                self.events.append((f[0], f[2]))
        ev, self.events = self.events, []
        return ev


# ---- the host clipboard ----
def host_clip_get():
    for cmd in (["wl-paste", "-n"], ["xclip", "-o", "-selection", "clipboard"], ["pbpaste"],
                ["powershell", "-NoProfile", "-Command", "Get-Clipboard"]):
        if shutil.which(cmd[0]):
            r = subprocess.run(cmd, capture_output=True)
            if r.returncode == 0:
                return r.stdout.decode("utf-8", "replace").rstrip("\r\n") if cmd[0] == "powershell" else r.stdout.decode("utf-8", "replace")
    return None


def host_clip_set(text):
    for cmd in (["wl-copy"], ["xclip", "-i", "-selection", "clipboard"], ["pbcopy"], ["clip"]):
        if shutil.which(cmd[0]):
            subprocess.run(cmd, input=text.encode("utf-8"))
            return True
    return False


def sync(a, drop, inbox, cp):
    os.makedirs(drop, exist_ok=True)
    os.makedirs(inbox, exist_ok=True)
    print(f"connected to {a.ping()}; Ctrl+C ends")
    last_host = host_clip_get()
    while True:
        for t, body in a.poll(0.5):
            if t == "k":
                text = body.decode(cp, "replace")
                last_host = text
                host_clip_set(text)
                print(f"guest clipboard -> host ({len(text)} chars)")
            elif t == "t":
                name, data = body.split(b"\0", 1)
                name = os.path.basename(name.decode(cp, "replace"))
                open(os.path.join(inbox, name), "wb").write(data)
                print(f"guest sent {name} ({len(data)} bytes) -> {inbox}")
        cur = host_clip_get()
        if cur is not None and cur != last_host:
            last_host = cur
            a.clip(cur, cp)
            print(f"host clipboard -> guest ({len(cur)} chars)")
        for n in sorted(os.listdir(drop)):
            p = os.path.join(drop, n)
            if os.path.isfile(p) and time.time() - os.path.getmtime(p) > 1:
                a.put(p, "C:\\FROMHOST\\" + n)
                os.remove(p)
                print(f"{n} -> C:\\FROMHOST")


def main():
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    g = ap.add_mutually_exclusive_group(required=True)
    g.add_argument("--sock")
    g.add_argument("--tcp")
    g.add_argument("--dev")
    ap.add_argument("cmd")
    ap.add_argument("args", nargs="*")
    ap.add_argument("--capture", action="store_true")
    ap.add_argument("--timeout", type=int, default=60000)
    ap.add_argument("--drop", default="ToGuest")
    ap.add_argument("--inbox", default="FromGuest")
    ap.add_argument("--codepage", default="cp1252")
    a = ap.parse_args()
    ag = Agent(a.sock, a.tcp, a.dev)
    c = a.cmd
    if c == "ping":
        print(ag.ping())
    elif c == "put":
        ag.ping()
        ag.put(a.args[0], a.args[1])
    elif c == "get":
        ag.ping()
        ag.get(a.args[0], a.args[1])
    elif c == "ls":
        ag.ping()
        sys.stdout.write(ag.ls(a.args[0]))
    elif c == "rm":
        ag.ping()
        return 0 if ag.rm(a.args[0]) else 1
    elif c == "exec":
        ag.ping()
        code, out = ag.run(" ".join(a.args), a.capture, a.timeout)
        sys.stdout.write(out.decode(a.codepage, "replace"))
        return code & 0xFF if code < 0x80000000 else 255
    elif c == "clip":
        ag.ping()
        ag.clip(" ".join(a.args), a.codepage)
    elif c in ("restart", "shutdown"):
        ag.ping()
        ag.restart(c == "shutdown")
    elif c == "sync":
        sync(ag, a.drop, a.inbox, a.codepage)
    else:
        ap.error(f"unknown command {c}")
    return 0


if __name__ == "__main__":
    sys.exit(main())

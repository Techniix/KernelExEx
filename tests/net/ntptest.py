#!/usr/bin/env python3
"""kexntp.exe (clock sync) in QEMU against tests/net/ntpserver.py on the host, through
"kexntp /once" as installed by setup (the image from tests/vm/kexbase.py). The servers are
10.0.2.2 and kextest.lan (HOSTS: the same host), so two answers agree. Checks kexntp's own
verdicts, which also covers its safety rules:

  1. a clock off by 5 minutes is corrected, and a second run finds it right;
  2. a server 3 days ahead is refused while the clock looks plausible;
  3. with only one server answering, the clock is not changed;
  4. a clock in 2001 (dead CMOS battery) is corrected by the big step, and is right after.

usage: ntptest.py [KEXNTP.EXE] [--keep]   (a KEXNTP.EXE given replaces the installed one)   Exit 0 and "PASS" when all passed. GPLv2."""
import re
import subprocess
import sys
import time
from pathlib import Path

ROOT = Path(__file__).resolve().parents[2]
sys.path.insert(0, str(ROOT / "tests/vm"))
from guestvm import GuestVM  # noqa: E402

W = Path("/tmp/ntptest")
W.mkdir(exist_ok=True)
OFF = W / "offset"
results = []


def check(name, ok, detail=""):
    results.append(ok)
    print(("PASS " if ok else "FAIL ") + name + ("" if ok else f": {str(detail)[:800]}"), flush=True)


def servers(a, s):
    reg = ("REGEDIT4\r\n\r\n[HKEY_LOCAL_MACHINE\\Software\\KernelEx\\TimeSync]\r\n"
           f'"Servers"="{s}"\r\n')
    a.put(reg.encode(), "C:\\NTP.REG")
    a.run("C:\\WINDOWS\\REGEDIT.EXE /S C:\\NTP.REG", timeout_ms=60000)


NTP_EXE = "C:\\WINDOWS\\KERNELEX\\KEXNTP.EXE"
LOG = "C:\\WINDOWS\\KERNELEX\\LOGS\\KEXNTP.LOG"


def log(a):
    try:
        return a.get(LOG).decode("cp1252", "replace")
    except Exception:
        return ""


def sync(a, offset):
    """kexntp /once with the server OFFSET s ahead of the host's clock: what it logged
    (/once writes its report to a console of its own, so the log is what we read)"""
    OFF.write_text(str(offset))
    before = len(log(a))
    a.run(NTP_EXE + " /once", timeout_ms=120000)
    text = log(a)[before:].strip().replace("\r\n", " | ")
    print(f"  [server {offset:+d} s] {text}", flush=True)
    return text


srv = subprocess.Popen([sys.executable, str(ROOT / "tests/net/ntpserver.py"), "123", str(OFF)],
                       stdout=open(W / "server.log", "w"), stderr=subprocess.STDOUT)
t0 = time.time()
try:
    OFF.write_text("0")
    with GuestVM(str(W / "vm"), base="/home/claude/vm/kexex-installed.img", keep="--keep" in sys.argv) as g:
        a = g.agent
        a.codepage = "cp1252"
        exe = [x for x in sys.argv[1:] if not x.startswith("--")]
        if exe:   # beside the installed one, which the copy started from the Run key holds open
            a.put(exe[0], "C:\\KEXNTPT.EXE")
            NTP_EXE = "C:\\KEXNTPT.EXE"
        a.put(b"127.0.0.1 localhost\r\n10.0.2.2 kextest.lan\r\n", "C:\\WINDOWS\\HOSTS")
        servers(a, "10.0.2.2 kextest.lan")
        sync(a, 0)   # whatever the start-up clock was (the RTC holds the host's time, Windows a time zone)
        t = sync(a, 0)
        # Windows 98 counts timer ticks, and under TCG on a busy host it loses some: a
        # second or two between runs is the emulator's drift, not kexntp's
        m = re.search(r"clock corrected by (-?\d+) ms", t)
        check("in step with the servers: nothing to do (or the emulator's drift, under 2 s)",
              "clock is right" in t or (m and abs(int(m.group(1))) < 2000), t)
        t = sync(a, 300)
        m = re.search(r"clock corrected by (-?\d+) (m?s)\b", t)
        got = m and int(m.group(1)) * (1 if m.group(2) == "ms" else 1000)
        check("5 minutes behind: corrected", m and abs(got - 300000) < 2000, t)
        t = sync(a, 300)
        check("after the correction: right", "clock is right" in t, t)
        t = sync(a, 300 + 3 * 86400)
        check("a server 3 days ahead: refused (the clock looks plausible)", "refused" in t, t)
        servers(a, "10.0.2.2 10.0.2.77")
        t = sync(a, 300)
        check("one server answering: the clock is not changed", "fewer than two" in t, t)
        servers(a, "10.0.2.2 kextest.lan")
        a.run("C:\\COMMAND.COM /C DATE 01-01-2001", timeout_ms=60000)
        t = sync(a, 300)
        m = re.search(r"clock corrected by (-?\d+) s\b", t)
        check("a clock in 2001 (dead CMOS battery): corrected by the big step, logged right",
              m and int(m.group(1)) > 20 * 365 * 86400, t)
        t = sync(a, 300)
        check("after the big step: right", "clock is right" in t, t)
finally:
    srv.terminate()
print(f"{time.time() - t0:.0f} s")
print("PASS" if all(results) else "FAIL")
sys.exit(0 if all(results) else 1)

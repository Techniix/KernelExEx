#!/usr/bin/env python3
"""The swap file in RAM (KEXRAM.VXD, RAM disk Z:) in Windows 98 SE, as a user gets it:
KernelExEx setup /S /RAMD on a clean 98 with 256 MB (setup also puts KEXMEM's memory limit
in CONFIG.SYS: 1 GB), then the same disk started with 3 GB: the RAM above the limit becomes Z:,
labelled "KEXRAM SWAP", Windows swaps there, a file written to Z: reads back, and
kexinfo's report names it. Then a program that uses more memory than Windows has
(memhog, tests/ramdisk) runs to the end, so pages really go through Z:.

usage: ramtest.py [SETUP.EXE] [--mem=MB] [--keep]   Exit 0 and "PASS" when all passed.
Work in /tmp/ramtest. GPLv2."""
import os
import sys
import time
from pathlib import Path

ROOT = Path(__file__).resolve().parents[2]
sys.path.insert(0, str(ROOT / "tests/vm"))
from guestvm import GuestVM  # noqa: E402

W = Path("/tmp/ramtest")
args = [a for a in sys.argv[1:] if not a.startswith("--")]
setup = args[0] if args else "/home/claude/build/installer/KernelExEx-setup.exe"
MEM = int(next((a.split("=", 1)[1] for a in sys.argv if a.startswith("--mem=")), "3072"))
results = []


def check(name, ok, detail=""):
    results.append(ok)
    print(("PASS " if ok else "FAIL ") + name + ("" if ok else f": {str(detail)[:800]}"), flush=True)


t0 = time.time()
# 1. setup with the machine's usual memory, then switched off
with GuestVM(str(W / "setup"), files={setup: "C:\\KEXSETUP.EXE"}, keep=True) as g:
    a = g.agent
    code, _ = a.run("C:\\KEXSETUP.EXE /S /RAMD", timeout_ms=900000)
    check("KernelExEx setup /S /RAMD", code == 0, f"exit {code:#x}")
    cfg = a.get("C:\\CONFIG.SYS").decode("cp1252", "replace")
    check("KEXMEM.SYS (the memory limit) in CONFIG.SYS", "KEXMEM" in cfg.upper(), cfg)
    a.restart(shutdown=True)
    time.sleep(40)

# 2. the same disk with more RAM than Windows 98 can use
with GuestVM(str(W / "big"), base=str(W / "setup" / "disk.img"), mem=MEM, keep="--keep" in sys.argv) as g:
    a = g.agent
    a.codepage = "cp1252"
    data = b"KEXRAM test 42\r\n" * 4096
    # KEXRAM gives Z: its letter at "appy time", once the shell runs: kexguest can answer
    # before that, so give it a minute
    for _ in range(12):
        try:
            a.put(data, "Z:\\KEXRAMT.TXT")
            back = a.get("Z:\\KEXRAMT.TXT")
            break
        except Exception as e:
            back = repr(e).encode()
            time.sleep(5)
    check(f"Z: is there with {MEM} MB (the RAM above the limit): a file written there reads back", back == data,
          back[:200])
    a.run("C:\\WINDOWS\\KERNELEX\\KEXINFO.EXE /q", timeout_ms=300000)
    rep = a.get("C:\\KEXINFO.TXT").decode("cp1252", "replace")
    line = next((l for l in rep.splitlines() if l.startswith("RAM disk")), "")
    print(line, flush=True)
    check("kexinfo reports the RAM disk with Windows swapping there",
          line.startswith("RAM disk (KEXRAM): Z:") and "swap file there: yes" in line, line or rep[:1200])
    import proberun
    exe = proberun.build("memhog", False, src=ROOT / "tests/ramdisk/memhog.c", entry="_start@0")
    a.put(str(exe), "C:\\MEMHOG.EXE")
    want = 1400   # more than the 1 GB Windows has below KEXMEM's limit; under 98's 2 GB address space
    code, _ = a.run(f"C:\\MEMHOG.EXE {want}", timeout_ms=1800000)
    hog = a.get("C:\\MEMHOG.TXT").decode("cp1252", "replace").strip()
    print(hog, flush=True)
    check(f"memhog commits {want} MB, more than Windows has, and reads it all back (pages through Z:)",
          hog.startswith(f"{want} MB") and " 0 bad" in hog, hog)
print(f"{time.time() - t0:.0f} s")
print("PASS" if all(results) else "FAIL")
sys.exit(0 if all(results) else 1)

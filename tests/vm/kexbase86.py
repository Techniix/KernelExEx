#!/usr/bin/env python3
"""KernelExEx in 86Box (README decision 1: a release is tested in 86Box too): setup run
silently on the settled 86Box image (tests/vm/mkbase.py --emu 86box: an ASUS P3B-F,
Pentium II, English 98 SE), Windows restarted, KernelEx checked, then a program used:
7-Zip installed silently, an archive made and tested. Writes the image with KernelExEx
for later 86Box tests.

usage: kexbase86.py [SETUP.EXE] [OUT.img]   (defaults: the last installer build,
       /home/claude/vm/kexex-installed-86box.img). Exit 0 and "PASS" when all passed.
Slow: the emulated Pentium II runs Windows at a fraction of QEMU's speed. GPLv2."""
import subprocess
import sys
import time
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parent))
from box86 import Box86  # noqa: E402
import apptest  # noqa: E402

setup = sys.argv[1] if len(sys.argv) > 1 else "/home/claude/build/installer/KernelExEx-setup.exe"
out = Path(sys.argv[2] if len(sys.argv) > 2 else "/home/claude/vm/kexex-installed-86box.img")
results = []


def check(name, ok, detail=""):
    results.append(ok)
    print(("PASS " if ok else "FAIL ") + name + ("" if ok else f": {detail}"), flush=True)


t0 = time.time()
b = Box86("/tmp/kexbase86", base="/home/claude/vm/settled-86box.img", keep=True,
          files={setup: "C:\\KEXSETUP.EXE", str(apptest.fetch("7zip")): "C:\\7ZSETUP.EXE"})
try:
    a = b.agent
    code, _ = a.run("C:\\KEXSETUP.EXE /S", timeout_ms=1800000)
    check("setup /S", code == 0, f"exit {code}")
    a = b.restart()
    kex = a.ls("C:\\WINDOWS\\KERNELEX").upper()
    check("KernelEx installed (KernelEx.dll, kexbases.dll, dnsapi.dll)",
          all(n in kex for n in ("KERNELEX.DLL", "KEXBASES.DLL", "DNSAPI.DLL")), kex[:300])
    code, _ = a.run("C:\\7ZSETUP.EXE /S /D=C:\\7ZIP", timeout_ms=1200000)
    check("7-Zip silent install", code == 0 and "7Z.EXE" in a.ls("C:\\7ZIP").upper(), f"exit {code}")
    code, outp = a.run("C:\\7ZIP\\7Z.EXE a C:\\T.7Z C:\\WINDOWS\\WIN.INI", capture=True, timeout_ms=600000)
    check("7z.exe a (create .7z)", code == 0 and b"Everything is Ok" in outp, outp[-300:])
    code, outp = a.run("C:\\7ZIP\\7Z.EXE t C:\\T.7Z", capture=True, timeout_ms=600000)
    check("7z.exe t (test archive)", code == 0 and b"Everything is Ok" in outp, outp[-300:])
    box = apptest.crash_box(a)
    if "successfully installed" in box:   # KernelEx's welcome after setup, not an error
        a.kill("verify.exe")
        box = "" if box.count("[#32770]") == 1 else box
    check("no error box on screen (KernelEx's welcome aside)", not box, box[:500])
    a.restart(shutdown=True)
    time.sleep(60)
finally:
    b.close()
subprocess.run(["cp", "--sparse=always", str(b.disk), str(out)], check=True)
print(f"{out} written; {time.time() - t0:.0f} s")
print("PASS" if all(results) else "FAIL")
sys.exit(0 if all(results) else 1)

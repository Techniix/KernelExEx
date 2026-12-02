#!/usr/bin/env python3
"""kexrestest.py: KEXRES.EXE end to end in QEMU. The Cirrus card gets a video BIOS with an
Intel-style mode table and VBT appended (kexres_rom.py); KEXRES /A lists it, finds the
VBT panel (1366x768), opens the shadow RAM through the 440FX PAM registers, rewrites
the biggest mode of each depth, closes it again; a second run finds nothing to do.
Runs through kexguest (tests/vm/guestvm.py). GPLv2."""
import subprocess
import sys
from pathlib import Path

HERE = Path(__file__).resolve().parent
sys.path.insert(0, str(HERE.parent / "vm"))
from guestvm import GuestVM  # noqa: E402

CORE = Path(sys.argv[1] if len(sys.argv) > 1 else "/home/claude/build/core")
rom = "/tmp/kexrestest.rom"
subprocess.run([sys.executable, HERE / "kexres_rom.py", "/usr/share/seabios/vgabios-cirrus.bin", rom], check=True)
results = []


def check(name, ok, detail=""):
    results.append(ok)
    print(("PASS " if ok else "FAIL ") + name, flush=True)
    if not ok:
        print(detail)


with GuestVM("/tmp/kexrestest", base="/home/claude/vm/kexex-installed.img",
             extra=["-global", f"cirrus-vga.romfile={rom}"],
             files={str(CORE / "KEXRES.EXE"): "C:\\KEXRES.EXE"}) as g:
    a = g.agent

    def kexres(args):
        a.run("C:\\KEXRES.EXE " + args, timeout_ms=60000)
        return a.get("C:\\KEXRES.TXT").decode("latin-1")

    t = kexres("/L /A")
    print(t)
    check("finds the type 3 table", "type 3, 17 entries" in t, t)
    check("shadow RAM protected before, 440FX PAM found", "write-protected, PAM: host bridge 5Ah" in t, t)
    check("VBT panel 1366x768", "VBT panel type 3: 1366x768" in t, t)
    check("plans 3C, 4B, 5C", "would change: 3C(1920x1440x8) 4B(1600x1200x16) 5C(1920x1440x32)" in t, t)
    t = kexres("/A")
    print(t)
    check("patches through the PAM registers", t.count("-> 1366x768\r\n") == 3 and "failed" not in t, t)
    t = kexres("/L /A")
    print(t)
    check("the table now has 1366x768 at every depth",
          all(f"1366x768x{d}" in t for d in (8, 16, 32)) and "already offers" in t, t)
    check("write protection put back", "video BIOS copy: write-protected" in t, t)
    w = a.windows()
    check("Windows still runs (no error box)", "#32770" not in w, w)
print("PASS" if all(results) else "FAIL")
sys.exit(0 if all(results) else 1)

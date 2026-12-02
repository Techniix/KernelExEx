#!/usr/bin/env python3
"""kexressetup.py [SETUP]: setup's "Native panel resolution" option (/RES) adds KEXRES.EXE
to AUTOEXEC.BAT; after a restart it has run before Windows (C:\\KEXRES.TXT); kexinfo's
report has its section; uninstalling the option is covered by KernelEx.nsi. GPLv2."""
import sys
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parents[1] / "vm"))
from guestvm import GuestVM  # noqa: E402

setup = sys.argv[1] if len(sys.argv) > 1 else "/home/claude/build/installer/KernelExEx-setup.exe"
ok = []


def check(name, cond, detail=""):
    ok.append(cond)
    print(("PASS " if cond else "FAIL ") + name + ("" if cond else "\n" + detail), flush=True)


with GuestVM("/tmp/kexressetup", base="/home/claude/vm/kexex-installed.img", wizards=True) as g:
    a = g.agent
    a.put(setup, "C:\\KEXSETUP.EXE")
    code, _ = a.run("C:\\KEXSETUP.EXE /S /RES", timeout_ms=900000)
    ae = a.get("C:\\AUTOEXEC.BAT").decode("latin-1")
    check("setup ran", code == 0, str(code))
    check("AUTOEXEC.BAT runs KEXRES.EXE", "KEXRES.EXE" in ae.upper(), ae)
    check("KEXRES.EXE in WINDOWS", "KEXRES.EXE" in a.ls("C:\\WINDOWS").upper())
    try:
        a.rm("C:\\KEXRES.TXT")
    except Exception:
        pass
    a = g.restart()
    t = a.get("C:\\KEXRES.TXT").decode("latin-1")
    check("KEXRES ran at start-up (before Windows)", "nothing to do" in t, t)
    a.run("C:\\WINDOWS\\KERNELEX\\KEXINFO.EXE /q", timeout_ms=300000)
    rep = a.get("C:\\KEXINFO.TXT").decode("latin-1")
    check("the hardware report has the KEXRES section", "== Native panel resolution (KEXRES.EXE /L)" in rep,
          rep[-2000:])
print("PASS" if all(ok) else "FAIL")
sys.exit(0 if all(ok) else 1)

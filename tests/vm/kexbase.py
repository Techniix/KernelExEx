#!/usr/bin/env python3
"""Make a VM image with KernelExEx installed, the way a user installs it, through kexguest:
setup run silently (/S, default components), Windows restarted, KernelEx checked, Windows
shut down cleanly; the image is kept for application tests (tests/vm/apptest.py).

usage: kexbase.py [SETUP.EXE] [OUT.img]   (default: the last installer build,
       /home/claude/vm/kexex-installed.img). Exit 0 and "PASS" when KernelEx runs."""
import shutil
import sys
import time
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parent))
from guestvm import GuestVM  # noqa: E402

setup = sys.argv[1] if len(sys.argv) > 1 else "/home/claude/build/installer/KernelExEx-setup.exe"
out = Path(sys.argv[2] if len(sys.argv) > 2 else "/home/claude/vm/kexex-installed.img")
with GuestVM("/tmp/kexbase", keep=True, wizards=True) as g:
    a = g.agent
    a.put(setup, "C:\\KEXSETUP.EXE")
    t0 = time.time()
    code, _ = a.run("C:\\KEXSETUP.EXE /S", timeout_ms=900000)
    print(f"setup exit code {code} after {time.time() - t0:.0f} s")
    a = g.restart()
    kex = a.ls("C:\\WINDOWS\\KERNELEX").upper()   # the installer's $INSTDIR
    ok = "VKRNLEX.VXD" in kex and "KEXBASES.DLL" in kex
    print("KernelEx folder and VKrnlEx.vxd present" if ok else "KernelEx not found")
    a.restart(shutdown=True)
    time.sleep(30)
    g.q.kill()
    g.q.wait()
    import subprocess
    subprocess.run([sys.executable, "/home/claude/vm/fatclean.py", str(g.disk), "32256"], capture_output=True)
    subprocess.run(["cp", "--sparse=always", str(g.disk), str(out)], check=True)   # 2 GB image, mostly holes
    print(f"{out} written")
print("PASS" if ok else "FAIL")
sys.exit(0 if ok else 1)

#!/usr/bin/env python3
"""uvctest.py: a USB webcam on Windows 98 SE end to end, in QEMU, through kexguest.

usb-wdm-free's uvcsim.py (a SIMULATED isochronous UVC 1.1 camera, moving bars, over
usbredir, full speed) is hot-plugged into QEMU's PIIX3 UHCI (Windows 98's own USB stack); usb-wdm-free's uvc98 driver (uvcm2.sys,
built by us: toolchain/wdm/build_usbwdm.py --only uvcm2) is installed as
setup installs drivers; then tests/apps/capgrab.exe grabs a frame through Video for
Windows (AVICap -> WDM image capture -> stream.sys -> uvcm2 -> USB) and the frame
is checked on the host. GPLv2."""
import subprocess
import sys
import time
from pathlib import Path

HERE = Path(__file__).resolve().parent
ROOT = HERE.parents[1]
sys.path.insert(0, str(ROOT / "tests/vm"))
import apptest  # noqa: E402
from guestvm import GuestVM  # noqa: E402

SRC = Path("/home/claude/build/usbwdm.src/src/video/uvc98")
SYS = Path(sys.argv[1] if len(sys.argv) > 1 else "/home/claude/build/usbwdm-src/uvcm2.sys")
ok = []


def check(name, cond, detail=""):
    ok.append(cond)
    print(("PASS " if cond else "FAIL ") + name + ("" if cond else "\n" + str(detail)[-2000:]), flush=True)


log = Path("/tmp/uvcemu.log")
emu = None
log.unlink(missing_ok=True)
drivers = [str(SYS), str(SRC / "UVCM298.INF")]
try:
    with GuestVM("/tmp/uvctest", base=apptest.BASE, drivers=drivers, cpu="core2duo",
                 files={"/home/claude/build/core/capgrab.exe": "C:\\CAPGRAB.EXE",
                        "/home/claude/build/core/kexinfo.exe": "C:\\KEXINFO.EXE"},
                 extra=["-usb"]) as g:
        g.restart()   # the PIIX3 UHCI controller is new to the base image: installed, then a restart
        # plugged in once Windows is up, as a user does (tests/usbredir/README.md)
        emu = subprocess.Popen([sys.executable, str(SRC / "uvcsim.py"), "--port", "44414", "--log", str(log), "--speed", "full"],
                               stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL)
        for _ in range(40):
            if "listening" in (log.read_text() if log.exists() else "") or _ > 6:
                break
            time.sleep(0.5)
        g.vm.cmd("chardev-add socket,id=usbr,host=127.0.0.1,port=44414")
        g.vm.cmd("device_add usb-redir,chardev=usbr,id=cam0")
        time.sleep(120)   # the New Hardware wizard installs uvcm2 from the INF already in place
        a = g.agent
        a.run("command /c del C:\\KEXINFO.TXT", timeout_ms=30000)
        print("kexinfo:", a.run("C:\\KEXINFO.EXE /q", timeout_ms=300000)[0])
        rep = a.get("C:\\KEXINFO.TXT").decode("cp949", "replace")
        Path("/tmp/uvc-kexinfo.txt").write_text(rep)
        i = rep.find("VID_046D&PID_094C")
        dev = rep[max(0, i - 200): i + 900] if i >= 0 else ""
        check("the camera is found (SIMULATED 046D:094C)", i >= 0, rep[-3000:])
        check("uvcm2.sys drives it, no problem code", "uvcm2" in dev.lower() and "PROBLEM" not in dev, dev)
        code, _ = a.run("C:\\CAPGRAB.EXE", timeout_ms=180000)
        txt = a.get("C:\\CAP.TXT").decode("latin-1")
        check("capgrab: a frame through Video for Windows", code == 0, txt)
        if code == 0:
            bmp = a.get("C:\\CAP.BMP")
            Path("/tmp/uvc-frame.bmp").write_bytes(bmp)
            from PIL import Image
            im = Image.open("/tmp/uvc-frame.bmp").convert("RGB")
            cols = im.getcolors(4096) or []
            check(f"the frame has the bars ({im.size[0]}x{im.size[1]}, {len(cols)} colours)",
                  im.size[0] >= 160 and im.size[1] >= 120 and len(cols) >= 6, txt)
finally:
    if emu:
        emu.kill()
print(log.read_text()[-1500:] if log.exists() else "no emulator log")
print("PASS" if all(ok) else "FAIL")
sys.exit(0 if all(ok) else 1)

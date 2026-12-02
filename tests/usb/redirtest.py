#!/usr/bin/env python3
"""redirtest.py: a simulated USB device, its usb-wdm-free driver and a program that uses
it, end to end on Windows 98 SE in QEMU, through kexguest.

usb-wdm-free's device emulators (SIMULATED devices over usbredir; nothing is real
hardware) are hot-plugged into QEMU's PIIX3 UHCI (Windows 98's own USB stack) once
Windows is up, as a user plugs a device in; the driver (built by us:
toolchain/wdm/build_usbwdm.py) is installed as setup installs drivers, the New Hardware
wizard binds it, KEXINFO checks the device has no problem code, and a test program
(tests/apps) uses it.

  uvc   uvcsim.py camera (046D:094C, isochronous)  uvcm2.sys    capgrab.exe: a frame
        of colour bars through Video for Windows (AVICap -> WDM Image Capture -> uvcm2)
  uac2  uacemu.py UAC 2.0 sound card (profile hs24: high speed, async playback with
        feedback; on ICH9 EHCI and kexehci, which splits the composite device)  uac2wdm.sys  Sound Recorder plays TADA.WAV; the emulator's received
        PCM must not be silence
  midi  midiemu.py MIDI interface (FFFF:0003, echoes every cable)  usbmidi.sys
        midiloop.exe: note on/off and a controller out through winmm, back in

usage: redirtest.py uvc|uac2|midi [driver.sys]   GPLv2."""
import subprocess
import sys
import time
from pathlib import Path

HERE = Path(__file__).resolve().parent
ROOT = HERE.parents[1]
sys.path.insert(0, str(ROOT / "tests/vm"))
import apptest  # noqa: E402
from guestvm import GuestVM  # noqa: E402

WDM = Path("/home/claude/build/usbwdm.src/src")
BUILT = Path("/home/claude/build/usbwdm-src")
CORE = Path("/home/claude/build/core")
UMCODEC = Path("/tmp/umhost/umcodec.so")   # midiemu's C codec (usbmidi/umpkt.c) built for the host


def umcodec():
    UMCODEC.parent.mkdir(exist_ok=True)
    subprocess.run(["gcc", "-O2", "-shared", "-fPIC", "-o", str(UMCODEC), str(WDM / "audio/usbmidi/umpkt.c")], check=True)
    return ["--codec", str(UMCODEC)]


CASES = {
    "uvc": dict(emu=[WDM / "video/uvc98/uvcsim.py", "--speed", "full"],
                drivers=[BUILT / "uvcm2.sys", WDM / "video/uvc98/UVCM298.INF"],
                devid="VID_046D&PID_094C", sysname="uvcm2", prog=CORE / "capgrab.exe", out="C:\\CAP.TXT"),
    # a composite device: 98 SE's own hub does not split it (USB\COMPOSITE, problem 1);
    # kexehci's per-function PDOs do, so this one is high speed on ICH9 EHCI + kexehci
    "uac2": dict(emu=[WDM / "audio/uac2/uacemu.py", "--profile", "hs24", "--pcm", "/tmp/redir-uac2.pcm"],
                 drivers=[BUILT / "uac2wdm.sys", WDM.parent / "free/audio/uac2/w98se-me/uac2wdm.inf"], ehci=True,
                 devid="VID_FFFF&PID_0201", sysname="uac2wdm",
                 run="C:\\WINDOWS\\SNDREC32.EXE /play /close C:\\WINDOWS\\MEDIA\\TADA.WAV"),
    "midi": dict(emu=[WDM / "audio/usbmidi/midiemu.py", "--profile", "lone"], emu_extra=umcodec,
                 drivers=[BUILT / "usbmidi.sys", WDM.parent / "free/audio/usbmidi/w98se/usbmidi.inf"],
                 devid="VID_FFFF&PID_0003", sysname="usbmidi", prog=CORE / "midiloop.exe", out="C:\\MIDI.TXT"),
}
ok = []


def check(name, cond, detail=""):
    ok.append(cond)
    print(("PASS " if cond else "FAIL ") + name + ("" if cond else "\n" + str(detail)[-2500:]), flush=True)


def frame_ok(a):
    """uvc: the saved frame has the emulator's colour bars"""
    from PIL import Image
    Path("/tmp/redir-cap.bmp").write_bytes(a.get("C:\\CAP.BMP"))
    im = Image.open("/tmp/redir-cap.bmp").convert("RGB")
    cols = im.getcolors(4096) or []
    check(f"the frame has the bars ({im.size[0]}x{im.size[1]}, {len(cols)} colours)",
          im.size[0] >= 160 and im.size[1] >= 120 and len(cols) >= 6)


def pcm_ok():
    """uac2: what reached the device is TADA.WAV, not silence"""
    import array
    pcm = Path("/tmp/redir-uac2.pcm").read_bytes()
    x = array.array("h", pcm[:len(pcm) // 2 * 2])
    peak = max((abs(v) for v in x), default=0)
    check(f"the device received sound ({len(pcm)} bytes, peak {peak})", peak > 1000)


def main():
    which = sys.argv[1]
    c = CASES[which]
    if len(sys.argv) > 2:
        c["drivers"][0] = Path(sys.argv[2])
    log = Path(f"/tmp/redir-{which}.jsonl")
    log.unlink(missing_ok=True)
    port = 44414
    emu = None
    prog = c.get("run") or "C:\\" + c["prog"].name.upper()
    files = {str(CORE / "kexinfo.exe"): "C:\\KEXINFO.EXE"}
    if "prog" in c:
        files[str(c["prog"])] = prog
    Path("/tmp/redir-uac2.pcm").unlink(missing_ok=True)
    drivers, extra, bus = [str(d) for d in c["drivers"]], ["-usb"], None
    if c.get("ehci"):
        drivers += ["/home/claude/build/kexusb/kexehci.sys", str(ROOT / "drivers/usb/ehci/kexehci.inf")]
        extra, bus = ["-device", "ich9-usb-ehci1,id=ehci"], "ehci.0"
    try:
        with GuestVM(f"/tmp/redir-{which}", base=apptest.BASE, drivers=drivers, cpu="core2duo", extra=extra,
                     files=files) as g:
            g.restart()   # the USB controller is new to the base image: installed, then a restart
            extra = c["emu_extra"]() if "emu_extra" in c else []
            emu = subprocess.Popen([sys.executable, *map(str, c["emu"]), "--port", str(port), "--log", str(log), *extra],
                                   stdout=subprocess.PIPE, stderr=subprocess.STDOUT, text=True)
            emu.stdout.readline()   # "... listening on 127.0.0.1:port"
            g.plug_usbredir(port, "dev0", bus)
            time.sleep(120)   # the New Hardware wizard binds the driver from the INF already in place
            g.screenshot(f"/tmp/redir-{which}-wizard.png")
            a = g.agent
            a.run("command /c del C:\\KEXINFO.TXT", timeout_ms=30000)
            a.run("C:\\KEXINFO.EXE /q", timeout_ms=300000)
            rep = a.get("C:\\KEXINFO.TXT").decode("cp949", "replace")
            Path(f"/tmp/redir-{which}-kexinfo.txt").write_text(rep)
            i = rep.find(c["devid"])
            dev = rep[max(0, i - 200): i + 900] if i >= 0 else ""
            check(f"the device is found ({c['devid']})", i >= 0, rep[-3000:])
            check(f"{c['sysname']}.sys drives it, no problem code",
                  c["sysname"] in dev.lower() and "PROBLEM" not in dev, dev)
            code, _ = a.run(prog, timeout_ms=180000)
            txt = a.get(c["out"]).decode("latin-1") if "out" in c else ""
            print(txt)
            check(f"{prog} exits 0", code == 0, txt)
            if which == "uvc" and code == 0:
                frame_ok(a)
    finally:
        if emu:
            emu.kill()
    if which == "uac2":
        pcm_ok()
    print(log.read_text()[-1200:] if log.exists() else "no emulator log")
    print("PASS" if all(ok) else "FAIL")
    sys.exit(0 if all(ok) else 1)


if __name__ == "__main__":
    main()

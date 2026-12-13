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
  libusb  uacemu.py's device as 16C0:05DC  libusb0.sys  TESTLIBU.EXE lists it
  mtp   mtpemu.py camera (FFFF:0062)  usbmtp.sys  MTPTEST storage: a PTP session
  floppy  ufiemu.py UFI floppy over CBI (FFFF:0020)  kexumass.sys  a file read back
  midi  midiemu.py MIDI interface (FFFF:0003, echoes every cable)  usbmidi.sys
        midiloop.exe: note on/off and a controller out through winmm, back in

usage: redirtest.py uvc|uac2|libusb|mtp|floppy|midi [driver.sys]   GPLv2."""
import os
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


MTPTEST = Path("/tmp/umhost/mtptest.exe")   # usb-wdm-free's MTPTEST.EXE (test client), built here


def mtptest():
    """usbmtp's test client, built with mingw-w64 for the guest (not shipped)"""
    MTPTEST.parent.mkdir(exist_ok=True)
    subprocess.run(["i686-w64-mingw32-gcc", "-O1", "-mwindows", "-o", str(MTPTEST),
                    str(WDM / "image/usbmtp/test/mtptest.c"), "-luser32"], check=True)
    return MTPTEST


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
                 devid="VID_FFFF&PID_0201", sysname="uac2wdm", restart=True,
                 any_exit=True,   # Sound Recorder's exit code says nothing (1 after playing)
                 run="C:\\WINDOWS\\SNDREC32.EXE /play /close C:\\WINDOWS\\MEDIA\\TADA.WAV"),
    # libusb-win32's driver on a device it is told to own (its INF lists VID/PID only):
    # uacemu's full-speed device presented as a USBasp (16C0:05DC); TESTLIBU.EXE (theirs,
    # LGPL) lists it with its descriptors through LIBUSB0.DLL -> LIBUSB0.SYS
    "libusb": dict(emu=[WDM / "audio/uac2/uacemu.py", "--profile", "fs", "--vid", "16c0", "--pid", "05dc"],
                   drivers=[BUILT / "libusb0.sys", WDM.parent / "free/generic/libusb0/w98se-me/LIBUSB0.INF",
                            WDM.parent / "free/generic/libusb0/w98se-me/LIBUSB0.DLL"],
                   devid="VID_16C0&PID_05DC", sysname="libusb0",
                   prog=WDM.parent / "free/generic/libusb0/w98se-me/TESTLIBU.EXE", capture=True),
    # MTP/PTP: mtpemu's SIMULATED camera (one 06/01/01 interface, FFFF:0062); MTPTEST's
    # read-only "storage" walk (OpenSession ... CloseSession) through USBMTP.SYS
    "mtp": dict(emu=[WDM / "image/usbmtp/mtpemu.py", "--profile", "camera", "--speed", "full"],
                drivers=[BUILT / "usbmtp.sys", WDM / "image/usbmtp/USBMTP.INF"],
                devid="VID_FFFF&PID_0062", sysname="usbmtp", prog=MTPTEST, prep=mtptest,
                run="C:\\MTPTEST.EXE storage 0 C:\\MTP.TXT", out="C:\\MTP.TXT"),
    # a USB floppy drive (UFI over CBI, unlisted FFFF:0020) on kexumass's CBI transport:
    # the drive gets a letter and PATTERN.BIN (200 KiB) reads back with the CRC-32 CRC.TXT gives
    "floppy": dict(emu=[WDM / "storage/usbflop/ufiemu.py"],
                   drivers=["/home/claude/build/kexusb/kexumass.sys", ROOT / "drivers/usb/storage/kexumass.inf"],
                   devid="VID_FFFF&PID_0020", sysname="kexumass"),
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


def floppy_ok(a):
    """floppy: find the drive letter the floppy got, read PATTERN.BIN, compare CRC-32s"""
    import zlib
    for d in "DEFGHIJKLMNOP":
        try:
            crc = a.get(f"{d}:\\CRC.TXT").decode("latin-1")
        except Exception:
            continue
        pat = a.get(f"{d}:\\PATTERN.BIN")
        want = [l for l in crc.splitlines() if "PATTERN" in l.upper()]
        got = f"{zlib.crc32(pat):08X}"
        check(f"the floppy is {d}:, PATTERN.BIN reads back ({len(pat)} bytes, CRC {got})",
              len(pat) == 200 * 1024 and want and got.lower() in want[0].lower(), crc)
        return
    check("the floppy has a drive letter with CRC.TXT", False)


def pcm_ok():
    """uac2: what reached the device is TADA.WAV, not silence"""
    import array
    import glob
    files = sorted(glob.glob("/tmp/redir-uac2*.pcm"), key=lambda f: Path(f).stat().st_size)
    pcm = Path(files[-1]).read_bytes() if files else b""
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
    if "prep" in c:
        c["prep"]()
    prog = c.get("run") or ("C:\\" + c["prog"].name.upper() if "prog" in c else None)
    files = {str(CORE / "kexinfo.exe"): "C:\\KEXINFO.EXE"}
    if "prog" in c:
        files[str(c["prog"])] = "C:\\" + c["prog"].name.upper()
    import glob
    for f in glob.glob("/tmp/redir-uac2*.pcm"):
        Path(f).unlink()
    drivers, extra, bus = [str(d) for d in c["drivers"]], ["-usb"], None
    dbg = os.environ.get("REDIR_DEBUGCON")   # a file: port E9 output (debug builds of the drivers)
    if c.get("ehci"):
        drivers += [os.environ.get("REDIR_KEXEHCI", "/home/claude/build/kexusb/kexehci.sys"),
                    str(ROOT / "drivers/usb/ehci/kexehci.inf")]
        extra, bus = ["-device", "ich9-usb-ehci1,id=ehci"], "ehci.0"
    if dbg:   # appended to, so a power cycle (a new QEMU) keeps what came before
        extra += ["-chardev", f"file,id=dbgc,path={dbg},append=on", "-device", "isa-debugcon,chardev=dbgc"]
    # restart cases: the device is on QEMU's command line, so it stays across restarts and
    # power cycles; the emulator serves each new connection (a thread, one log per connection)
    stop, served = [], []
    if c.get("restart"):
        import threading

        def serve():
            n = 0
            while not stop:
                n += 1
                lg = log.with_suffix(f".{n}.jsonl")
                lg.unlink(missing_ok=True)
                args = [str(x).replace(".pcm", f".{n}.pcm") for x in c["emu"]]   # uacemu: a new PCM file each time
                px = subprocess.Popen([sys.executable, *args, "--port", str(port), "--log", str(lg)],
                                      stdout=subprocess.DEVNULL, stderr=subprocess.STDOUT)
                served.append(lg)
                while px.poll() is None and not stop:
                    time.sleep(0.5)
                if stop:
                    px.kill()
        threading.Thread(target=serve, daemon=True).start()
        time.sleep(2)
        extra += ["-chardev", f"socket,id=dev0,host=127.0.0.1,port={port},reconnect=2",
                  "-device", "usb-redir,chardev=dev0" + (f",bus={bus}" if bus else "")]
    try:
        with GuestVM(f"/tmp/redir-{which}", base=apptest.BASE, drivers=drivers, cpu="core2duo", extra=extra,
                     files=files) as g:
            g.restart()   # the USB controller is new to the base image: installed, then a restart
            if not c.get("restart"):
                extra = c["emu_extra"]() if "emu_extra" in c else []
                emu = subprocess.Popen([sys.executable, *map(str, c["emu"]), "--port", str(port), "--log", str(log),
                                        *extra], stdout=subprocess.PIPE, stderr=subprocess.STDOUT, text=True)
                emu.stdout.readline()   # "... listening on 127.0.0.1:port"
                g.plug_usbredir(port, "dev0", bus)
                time.sleep(30)
            g.answer_wizards()   # the New Hardware wizard binds the driver from the INF already in place
            g.screenshot(f"/tmp/redir-{which}-wizard.png")
            if c.get("restart"):   # a new sound device becomes Windows' playback device at the next start
                g.restart()
            a = g.agent
            a.run("command /c del C:\\KEXINFO.TXT", timeout_ms=30000)
            a.run("C:\\KEXINFO.EXE /q", timeout_ms=300000)
            rep = a.get("C:\\KEXINFO.TXT").decode("cp1252", "replace")
            Path(f"/tmp/redir-{which}-kexinfo.txt").write_text(rep)
            i = rep.find(c["devid"])
            dev = rep[max(0, i - 200): i + 900] if i >= 0 else ""
            check(f"the device is found ({c['devid']})", i >= 0, rep[-3000:])
            check(f"{c['sysname']}.sys drives it, no problem code",
                  c["sysname"] in dev.lower() and "PROBLEM" not in dev, dev)
            code, txt = 0, ""
            if prog:
                code, outp = a.run(prog, capture=bool(c.get("capture")), timeout_ms=180000)
                txt = a.get(c["out"]).decode("latin-1") if "out" in c else outp.decode("latin-1")
                print(txt)
                check(f"{prog} " + ("ran" if c.get("any_exit") else "exits 0"),
                      code != 0xFFFFFFFD if c.get("any_exit") else code == 0, f"exit code {code:#x}\n{txt}")
            if which == "uvc" and code == 0:
                frame_ok(a)
            if which == "floppy":
                floppy_ok(a)
            if which == "mtp":
                check("a PTP session through usbmtp (OpenSession, GetDeviceInfo, GetStorageIDs, CloseSession: 2001)",
                      all(f"{op}: response 2001" in txt for op in ("OpenSession", "GetDeviceInfo", "GetStorageIDs",
                                                                     "CloseSession")), txt)
            if which == "libusb":
                check("TESTLIBU reads the device's strings through libusb0", "UAC2 fs - SIMULATED" in txt, txt)
    finally:
        stop.append(1)
        if emu:
            emu.kill()
    if served:
        log = served[-1]
    if which == "uac2":
        pcm_ok()
    print(log.read_text()[-1200:] if log.exists() else "no emulator log")
    print("PASS" if all(ok) else "FAIL")
    sys.exit(0 if all(ok) else 1)


if __name__ == "__main__":
    main()

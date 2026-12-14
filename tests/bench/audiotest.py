#!/usr/bin/env python3
"""Sound through KernelExEx's HD Audio driver (kexhda) as a user gets it, in QEMU:

  1. a clean Windows 98 SE with QEMU's Intel HD Audio controller and an output codec, its
     sound written to a WAV file on the host;
  2. KernelExEx setup /S ("Recommended" picks the driver for hardware it finds), restart;
     Windows sets the device up (its wizards answered; the WDM sound files come from
     C:\\WIN98, the image's setup folder);
  3. a 1 s 440 Hz tone (tests/apps/sndprobe.c, waveOut) must reach the WAV file;
  4. Windows restarted twice more, the tone again each time: a sound driver must keep
     working after restarts (drvtest's hda case found no sound device after one).

usage: audiotest.py [SETUP.EXE] [--codec=hda-output|hda-duplex|hda-micro] [--debug]

--debug: kexhda built with its port-0xE9 log (QEMU -debugcon into /tmp/audiotest/hda.log)
replaces the installed one, Windows starts with WIN /B (C:\\BOOTLOG.TXT), and the disk is
kept in /tmp/audiotest/vm for a look afterwards.  GPLv2."""
import struct
import subprocess
import sys
import time
from pathlib import Path

HERE = Path(__file__).resolve().parent
sys.path.insert(0, str(HERE.parent / "vm"))
from guestvm import GuestVM  # noqa: E402
import proberun  # noqa: E402

setup = next((a for a in sys.argv[1:] if not a.startswith("--")), "/home/claude/build/installer/KernelExEx-setup.exe")
codec = next((a.split("=", 1)[1] for a in sys.argv if a.startswith("--codec=")), "hda-output")
W = Path("/tmp/audiotest")
W.mkdir(exist_ok=True)
wav = W / "out.wav"
results = []


def check(name, ok, detail=""):
    results.append(ok)
    print(("PASS " if ok else "FAIL ") + name + ("" if ok else f": {detail}"), flush=True)


def tone_from(offset):
    """what the capture holds after byte offset: (peak, main frequency, largest left/right
    difference) of its loud part. The probe plays 440 Hz with both channels equal; a
    garbled stream (wrong buffer, format, position) shows another frequency or unequal
    channels even when it is loud. QEMU's WAV capture only grows while a stream runs."""
    import numpy as np
    if not wav.exists():
        return 0, 0, 0
    d = wav.read_bytes()
    ch, rate = struct.unpack("<HI", d[22:28])
    s = d[max(offset, 44):]
    x = np.frombuffer(s[:len(s) // (2 * ch) * 2 * ch], dtype="<i2").reshape(-1, ch).astype(float)
    if len(x) < rate // 10:
        return 0, 0, 0
    loud = np.flatnonzero(np.abs(x[:, 0]) > 2000)
    if len(loud) < rate // 10:
        return int(np.abs(x).max()), 0, 0
    t = x[loud[0]:loud[-1] + 1]
    f = np.abs(np.fft.rfft(t[:, 0] * np.hanning(len(t))))
    hz = float(np.fft.rfftfreq(len(t), 1 / rate)[np.argmax(f)])
    lr = float(np.abs(t[:, 0] - t[:, -1]).max())
    return int(np.abs(t).max()), round(hz), int(lr)


def play(a, tag):
    before = wav.stat().st_size if wav.exists() else 0
    code, _ = a.run("C:\\SNDPROBE.EXE", timeout_ms=90000)
    txt = a.get("C:\\SNDPROBE.TXT").decode("cp1252", "replace") if code != 0xFFFFFFFD else ""
    last, t1 = -1, time.time()
    while time.time() - t1 < 30:   # QEMU writes the capture as the stream runs: wait until it stops
        n = wav.stat().st_size if wav.exists() else 0
        if n == last:
            break
        last = n
        time.sleep(3)
    pk, hz, lr = tone_from(before)
    print(txt.strip(), flush=True)
    check(f"{tag}: a sound device, and the 440 Hz tone reaches the speakers (peak {pk}, {hz} Hz, L/R diff {lr})",
          code == 0 and pk > 4000 and 430 <= hz <= 450 and lr < pk // 10, f"exit {code:#x}")


def debug_start(a):
    """the debug kexhda over every installed copy, and a logged start (WIN /B) from now on"""
    a.run("C:\\WINDOWS\\COMMAND.COM /C DIR /S /B C:\\KEXHDA.SYS > C:\\HDAFILES.TXT", timeout_ms=120000)
    for f in a.get("C:\\HDAFILES.TXT").decode("cp1252", "replace").split():
        if f.upper().endswith("KEXHDA.SYS"):
            a.run(f"C:\\WINDOWS\\COMMAND.COM /C COPY /Y C:\\KEXHDA.DBG {f}", timeout_ms=60000)
            print("debug kexhda over", f, flush=True)
    a.run("C:\\WINDOWS\\COMMAND.COM /C ATTRIB -R -S -H C:\\MSDOS.SYS", timeout_ms=30000)
    ms = a.get("C:\\MSDOS.SYS").replace(b"BootGUI=1", b"BootGUI=0")
    a.put(ms, "C:\\MSDOS.SYS")
    ae = a.get("C:\\AUTOEXEC.BAT").rstrip(b"\r\n\x1a")
    if b"WIN /B" not in ae:
        a.put(ae + b"\r\nWIN /B\r\n", "C:\\AUTOEXEC.BAT")


DEBUG = "--debug" in sys.argv
probe = proberun.build("sndprobe", False)
extra = ["-audiodev", f"wav,id=snd0,path={wav}", "-device", "intel-hda", "-device", f"{codec},audiodev=snd0"]
files = {setup: "C:\\KEXSETUP.EXE", str(probe): "C:\\SNDPROBE.EXE"}
if DEBUG:
    subprocess.run([sys.executable, str(HERE.parent.parent / "toolchain/wdm/build_kexaudio.py"),
                    "--out", str(W / "dbg"), "--debugcon"], check=True)
    files[str(W / "dbg" / "kexhda.sys")] = "C:\\KEXHDA.DBG"
    # appended, so the log survives the power cycles of QEMU's first-start hang
    extra += ["-chardev", f"file,id=hdalog,path={W / 'hda.log'},append=on", "-device", "isa-debugcon,chardev=hdalog"]
t0 = time.time()
with GuestVM(str(W / "vm"), files=files, extra=extra, wizards=True, keep=DEBUG) as g:   # the first start asks for the new PCI card: Next ... Finish
    a = g.wait_agent()
    a.codepage = "cp1252"
    code, _ = a.run("C:\\KEXSETUP.EXE /S", timeout_ms=1200000)
    check("KernelExEx setup /S", code == 0, f"exit {code:#x}")
    a.run("C:\\WINDOWS\\REGEDIT.EXE /E C:\\KC.REG HKEY_LOCAL_MACHINE\\Software\\KernelEx\\Components",
                timeout_ms=60000)
    comps = a.get("C:\\KC.REG").decode("cp1252", "replace")
    check("setup chose the HD Audio driver for the device it found", "KexHda" in comps, comps[-400:])
    if DEBUG:
        debug_start(a)
    a = g.restart()
    a.codepage = "cp1252"
    g.answer_wizards(seconds=400, quiet=40)   # the new device's wizards (and the CD files)
    a = g.restart()   # a new WDM sound device plays after one more start
    a.codepage = "cp1252"
    g.answer_wizards(seconds=120, quiet=30)
    play(a, "after the device was set up")
    for i in (1, 2):
        a = g.restart()
        a.codepage = "cp1252"
        g.answer_wizards(seconds=60, quiet=20)
        play(a, f"after restart {i}")
print(f"{time.time() - t0:.0f} s")
print("PASS" if all(results) else "FAIL")
sys.exit(0 if all(results) else 1)

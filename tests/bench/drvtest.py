#!/usr/bin/env python3
"""tests/bench/drvtest.py: the driver test bench (QEMU, Windows 98 SE).

usage: drvtest.py CASE [--sys FILE ...] [--keep] [--list]

A case names the emulated devices, the driver files to put on the test disk and
what the driver's debug log must (and must not) contain. The bench:
  1. copies the base image (a Windows 98 SE install, VM_BASE) copy-on-write,
  2. puts the driver files into C:\\KEXDRV,
  3. boots QEMU with the case's devices and -debugcon (build drivers with --debugcon),
  4. installs the driver through the "Add New Hardware" wizard ("Have disk",
     C:\\KEXDRV) as a user would,
  5. waits, then checks the debug log and saves a screenshot,
and prints PASS or FAIL with the reasons. Exit code 0 = pass.

Images and tools: VM_BASE (default /home/claude/vm/net-pci.img: Korean 98 SE, 2 GB,
MBR partition at sector 63), mtools, qemu-system-i386, socat-free (UNIX socket).
Copyright (C) 2026, KernelExEx contributors. GPLv2.
"""
import argparse
import os
import re
import socket
import subprocess
import sys
import time
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parents[1] / "vm"))
import rig  # noqa: E402

ROOT = Path(__file__).resolve().parents[2]
VM = Path(os.environ.get("VM_DIR", "/home/claude/vm"))
BASE = Path(os.environ.get("VM_BASE", str(VM / "net-pci.img")))
WORK = Path(os.environ.get("BENCH_DIR", "/tmp/bench"))
OFF = int(os.environ.get("VM_PART_OFFSET", "32256"))
# the user's Windows 98 CD: device installs copy Windows' own parts from it (WDM audio:
# KMixer, SysAudio, WDMAUD)
CD = os.environ.get("VM_CD", "/home/claude/w98/win98se.iso")

# ---- the cases ---------------------------------------------------------------------------
# usb-wdm-free's released files (toolchain/fetch_usbwdm.py's checkout)
USBWDM_FREE = "/home/claude/build/usbwdm.src/free"

CASES = {
    "hda": {
        "what": "kexhda.sys on QEMU's Intel HD Audio (ICH6) with a generic output codec",
        "qemu": ["-audiodev", "wav,id=snd0,path={work}/out.wav", "-device", "intel-hda",
                 "-device", "hda-output,audiodev=snd0"],
        "files": ["{sys:kexhda.sys}", str(ROOT / "drivers/audio/hda/kexhda.inf")],
        "expect": [r"kexhda: registers at", r"kexhda: CORB \d+ / RIRB \d+ entries",
                   r"kexhda: interrupt connected", r"kexhda: start result 0+\b"],
        "forbid": [r"start result 0*[1-9a-f]", r"\?\?"],
        "wait": 150,
        # playback check: off until it works in QEMU with the old driver too (after the
        # restart Sound Recorder finds no sound device and kexhda is not loaded again;
        # same before the KEDCL move). See docs/KEDCL.md.
        "play": False,
    },
    "em": {
        "what": "kexem.sys + kexbsd.sys (OpenBSD em) on QEMU's Intel 82540EM (e1000)",
        "nic": "user,model=e1000",
        "qemu": [],
        "files": ["{sys:kexem.sys}", "{sys:kexbsd.sys}", str(ROOT / "drivers/kexnet/kexem.inf")],
        "expect": [r"kexbsd: framework ready", r"address [0-9a-f]{2}(:[0-9a-f]{2}){5}", r"em0: link up"],
        "forbid": [r"failed", r"panic"],
        "wait": 150,
        "play": False,
        "ping": True,
        # Windows finds the card at start-up and installs from its INF folder (as with
        # setup's DevicePath), then asks to restart: no wizard
        "install": "inf",
    },
    "usbcom": {
        "what": "usb-wdm-free's usbcom on QEMU's USB serial adapter (FTDI) on UHCI: a Win32 program writes to its COM port",
        "nic": "user,model=pcnet",
        "qemu": ["-usb", "-device", "usb-serial,chardev=ser0", "-chardev", "file,id=ser0,path={work}/com.out"],
        # QEMU's adapter is an FT232R (0403:6001), which usbcom's INF leaves to FTDI's own
        # driver: the test's copy of the INF lists it too (usbcom drives the FTDI family)
        "files": ["/home/claude/build/usbwdm/usbcom/USBCOM.SYS", "/home/claude/build/usbwdm/usbcom/USBCOMV.VXD",
                  "{work}/usbcom.inf", "/home/claude/build/usbwdm/usbcom/USBCOMP.INF"],
        "prepare": "usbcom_inf",
        "expect": [],
        "forbid": [],
        "wait": 150,
        "play": False,
        "bat": "@C:\\COMWRITE.EXE",
        "batfiles": ["{work}/comwrite.exe"],
        "hostfile": "{work}/com.out",
        "hostexpect": r"KEXHELLO COM\d",
        "install": "inf",
        "wizard_pages": 14,   # Windows' UHCI driver first, then the adapter
    },
    "usbcom-src": {
        "what": "usb-wdm-free's usbcom built from source (build_usbwdm.py), their port VxD, on QEMU's USB serial adapter (FTDI) on UHCI: a Win32 program writes to its COM port",
        "nic": "user,model=pcnet",
        "qemu": ["-usb", "-device", "usb-serial,chardev=ser0", "-chardev", "file,id=ser0,path={work}/com.out"],
        # QEMU's adapter is an FT232R (0403:6001), which usbcom's INF leaves to FTDI's own
        # driver: the test's copy of the INF lists it too (usbcom drives the FTDI family)
        "files": ["/home/claude/build/usbwdm-src/usbcom.sys", "/home/claude/build/usbwdm/usbcom/USBCOMV.VXD",
                  "{work}/usbcom.inf", "/home/claude/build/usbwdm/usbcom/USBCOMP.INF"],
        "prepare": "usbcom_inf",
        "expect": [],
        "forbid": [],
        "wait": 150,
        "play": False,
        "bat": "@C:\\COMWRITE.EXE",
        "batfiles": ["{work}/comwrite.exe"],
        "hostfile": "{work}/com.out",
        "hostexpect": r"KEXHELLO COM\d",
        "install": "inf",
        "wizard_pages": 14,   # Windows' UHCI driver first, then the adapter
    },
    "absptr": {
        "what": "usb-wdm-free's absptr built from source (build_usbwdm.py) on QEMU's Wacom PenPartner tablet on UHCI: the device starts",
        "nic": "user,model=pcnet",
        "qemu": ["-usb", "-device", "usb-wacom-tablet"],
        "files": ["/home/claude/build/usbwdm-src/absptr.sys", "/home/claude/build/usbwdm/absptr/absptr.inf"],
        "expect": [],
        "forbid": [],
        "wait": 150,
        "play": False,
        # the hardware report (kexinfo /q) written by the Run-key batch file
        "bat": "@C:\\KEXINFO.EXE /q",
        "batfiles": ["/home/claude/build/core/kexinfo.exe"],
        "guestfile": "::/KEXINFO.TXT",
        "guestexpect": r"USB\\VID_056A&PID_0000\\[^\r\n]*\r\n",
        "guestforbid": r"USB\\VID_056A&PID_0000\\[^\r\n]*(PROBLEM|not started)",
        "install": "inf",
        "wizard_pages": 14,
    },
    "uaudio-hs": {
        "what": "kexehci isochronous + composite: QEMU's USB audio at high speed (tests/usb/qemu-usb-audio-hs.patch) on EHCI, Windows' usbaudio plays TADA.WAV (known to stop: usbaudio and UAC1 at high speed, docs/WIN98.md)",
        "qemu_bin": "/tmp/qemu-new",
        # our QEMU build has no user networking: the image's PCnet card, unconnected
        "nic": "none",
        "qemu": ["-device", "pcnet,addr=03.0", "-audiodev", "wav,id=snd0,path={work}/out.wav", "-device", "ich9-usb-ehci1,id=ehci",
                 "-device", "usb-audio,bus=ehci.0,highspeed=on,audiodev=snd0"],
        "files": ["{sys:kexehci.sys}", str(ROOT / "drivers/usb/ehci/kexehci.inf")],
        "expect": [],
        "forbid": [],
        "wait": 60,
        "play": True,
        "install": "inf",
        # after kexehci's restart: the audio device's wizard (Windows' usbaudio, from the CD)
        "post_pages": 10,
    },
    "uaudio-uac1": {
        "what": "kexehci isochronous + composite: QEMU's USB audio at high speed (tests/usb/qemu-usb-audio-hs.patch) on EHCI, usb-wdm-free's uac1 plays TADA.WAV",
        "qemu_bin": "/tmp/qemu-new",
        # our QEMU build has no user networking: the image's PCnet card, unconnected
        "nic": "none",
        "qemu": ["-device", "pcnet,addr=03.0", "-audiodev", "wav,id=snd0,path={work}/out.wav", "-device", "ich9-usb-ehci1,id=ehci",
                 "-device", "usb-audio,bus=ehci.0,highspeed=on,audiodev=snd0"],
        "files": ["{sys:kexehci.sys}", str(ROOT / "drivers/usb/ehci/kexehci.inf"),
                  USBWDM_FREE + "/audio/uac1/w98se/uac1wdm.sys", USBWDM_FREE + "/audio/uac1/w98se/uac1wdm.inf"],
        "expect": [],
        "forbid": [],
        "wait": 60,
        "play": True,
        "install": "inf",
        # after kexehci's restart: the audio device's wizard (uac1, Windows' KS parts from the CD)
        "post_pages": 10,
    },
    "uaudio-uac1-src": {
        "what": "kexehci isochronous + composite: QEMU's USB audio at high speed (tests/usb/qemu-usb-audio-hs.patch) on EHCI, usb-wdm-free's uac1 built from source (build_usbwdm.py, C++ PortCls miniport) plays TADA.WAV",
        "qemu_bin": "/tmp/qemu-new",
        # our QEMU build has no user networking: the image's PCnet card, unconnected
        "nic": "none",
        "qemu": ["-device", "pcnet,addr=03.0", "-audiodev", "wav,id=snd0,path={work}/out.wav", "-device", "ich9-usb-ehci1,id=ehci",
                 "-device", "usb-audio,bus=ehci.0,highspeed=on,audiodev=snd0"],
        "files": ["{sys:kexehci.sys}", str(ROOT / "drivers/usb/ehci/kexehci.inf"),
                  "/home/claude/build/usbwdm-src/uac1wdm.sys", USBWDM_FREE + "/audio/uac1/w98se/uac1wdm.inf"],
        "expect": [],
        "forbid": [],
        "wait": 60,
        "play": True,
        "install": "inf",
        # after kexehci's restart: the audio device's wizard (uac1, Windows' KS parts from the CD)
        "post_pages": 10,
    },
    "ehci-storage": {
        "what": "kexehci + kexumass (debug builds: build_kexusb.py --debugcon, pass with --sys): a high-speed USB disk on QEMU's ICH9 EHCI is found and read (regression check for kexehci)",
        "qemu": ["-drive", "if=none,id=ustick,file={work}/stick.img,format=raw", "-device", "ich9-usb-ehci1,id=ehci",
                 "-device", "usb-storage,bus=ehci.0,drive=ustick"],
        "prepare": "stick",
        "files": ["{sys:kexehci.sys}", str(ROOT / "drivers/usb/ehci/kexehci.inf"), "{sys:kexumass.sys}",
                  str(ROOT / "drivers/usb/storage/kexumass.inf")],
        "expect": [r"kexehci: port \d: high-speed device", r"kexehci: 1: configuration 1, 1 interface",
                   r"kexumass: LUN 0: type 0 \"QEMU QEMU HARDDISK"],
        "forbid": [r"not supported", r"failed"],
        "wait": 120,
        "play": False,
        "install": "inf",
        "post_pages": 10,
    },
    "cdcnet-src": {
        "what": "usb-wdm-free's cdcnet built from source on QEMU's usb-net (RNDIS/ECM gadget) on UHCI: Windows pings the gateway through it",
        "nic": "none",
        "qemu": ["-device", "pcnet,addr=03.0", "-usb", "-netdev", "user,id=un0", "-device", "usb-net,netdev=un0"],
        "files": ["/home/claude/build/usbwdm-src/cdcnet.sys", USBWDM_FREE + "/net/cdcnet/w98se-me/CDCNET.INF"],
        "expect": [],
        "forbid": [],
        "wait": 150,
        "play": False,
        "ping": True,
        "install": "inf",
        "wizard_pages": 14,   # Windows' UHCI driver first, then the adapter
    },
    "urndis": {
        "what": "our kexrndis (OpenBSD urndis on kexbsd) on QEMU's usb-net on UHCI: Windows pings the gateway through it",
        "nic": "none",
        "qemu": ["-device", "pcnet,addr=03.0", "-usb", "-netdev", "user,id=un0", "-device", "usb-net,netdev=un0"],
        "files": ["{sys:kexrndis.sys}", "{sys:kexbsd.sys}", str(ROOT / "drivers/kexnet/kexrndis.inf")],
        "expect": [],
        "forbid": [r"panic"],
        "wait": 150,
        "play": False,
        "ping": True,
        "install": "inf",
        "wizard_pages": 14,
    },
    "em-wiz": {
        "what": "as em, installed through the wizard's Have Disk (no restart before the driver runs)",
        "nic": "user,model=e1000",
        "qemu": [],
        "files": ["{sys:kexem.sys}", "{sys:kexbsd.sys}", str(ROOT / "drivers/kexnet/kexem.inf")],
        "expect": [r"kexbsd: framework ready", r"address [0-9a-f]{2}(:[0-9a-f]{2}){5}", r"em0: link up"],
        "forbid": [r"failed", r"panic"],
        "wait": 150,
        "play": False,
    },
    "sdhc": {
        "what": "kexsdhc.mpd on QEMU's sdhci-pci with a 64 MB FAT16 card (/tmp/sdtest/sd.img)",
        "qemu": ["-device", "sdhci-pci", "-drive", "if=none,id=sdcard,file=/tmp/sdtest/sd.img,format=raw",
                 "-device", "sd-card,drive=sdcard"],
        "files": ["{sys:kexsdhc.mpd}", str(ROOT / "drivers/storage/sdhc/kexsdhc.inf")],
        "extra_ret": 1,
        "expect": [r"kexsdhc: SD host 1b36:7", r"kexsdhc: card .*: SD.*, 64 MB, 4-bit bus", r"kexsdhc: interrupts on"],
        "forbid": [r"kexsdhc: .*(error|timed out|did not come up|busy)"],
        "wait": 150,
        "play": False,
    },
    "ne2k-control": {
        "what": "control: an NE2000 PCI card with Windows' own driver (detect, install, restart)",
        "nic": "user,model=ne2k_pci",
        "qemu": [],
        "files": [],
        "expect": [],
        "forbid": [],
        "wait": 150,
        "play": False,
        "install": "inf",
    },
    "ac97": {
        "what": "kexac97.sys on QEMU's ICH AC'97",
        "qemu": ["-audiodev", "wav,id=snd0,path={work}/out.wav", "-device", "AC97,audiodev=snd0"],
        "files": ["{sys:kexac97.sys}", str(ROOT / "drivers/audio/ac97/kexac97.inf")],
        "expect": [r"kexac97"],
        "forbid": [],
        "wait": 150,
        "play": False,
    },
}


def install_like_setup(raw, files, work):
    """as setup does it (toolchain/infother.py): each INF without its CopyFiles in the INF
    folder, the files where the INF would have put them"""
    sys.path.insert(0, str(ROOT / "toolchain"))
    import infother
    import shutil
    stage = work / "stage"
    shutil.rmtree(stage, ignore_errors=True)
    (stage / "drv").mkdir(parents=True)
    for f in files:
        shutil.copy(f, stage / "drv" / Path(f).name.lower())
    dirs = {"$WINDIR": "WINDOWS", "$SYSDIR": "WINDOWS/SYSTEM"}
    for inf in (stage / "drv").glob("*.inf"):
        base, lines, _ = infother.process(inf, stage, stage / "infother")
        src = None
        for ln in lines:
            m = re.search(r'File /oname=\$0 "([^"]+)"', ln)
            if m:
                src = stage / m.group(1).replace("\\", "/")
            m = re.search(r'Rename /REBOOTOK \$0 "([^"]+)"', ln)
            if m and src:
                d = m.group(1).replace("\\", "/")
                for k, v in dirs.items():
                    d = d.replace(k, v)
                parent = d.rsplit("/", 1)[0]
                parts = parent.split("/")
                for i in range(1, len(parts) + 1):
                    subprocess.run(["mmd", "-i", f"{raw}@@{OFF}", "::/" + "/".join(parts[:i])], capture_output=True)
                mtools("mcopy", "-o", "-i", f"{raw}@@{OFF}", str(src), "::/" + d)
                src = None
        mtools("mcopy", "-o", "-i", f"{raw}@@{OFF}", str(stage / "infother" / f"{base}.inf"),
               f"::/WINDOWS/INF/KernelExEx{base}.inf")
    # without the driver index Windows reads every INF again
    for n in ("DRVIDX.BIN", "DRVDATA.BIN"):
        subprocess.run(["mdel", "-i", f"{raw}@@{OFF}", f"::/WINDOWS/INF/{n}"], capture_output=True)
    forget_devices(raw, stage, work)


def forget_devices(raw, stage, work):
    """devices the image already knows without a driver (problem 28: the case's device met
    the base image before) are offered no driver again; setup's kexinfo /reinstall makes
    Windows forget them. Here: their Enum keys deleted once, at the next start (AUTOEXEC)"""
    sys.path.insert(0, str(ROOT / "tests" / "tools"))
    import w9xreg
    ids = set()
    for inf in (stage / "infother").glob("*.inf"):
        ids |= {m.upper() for m in re.findall(r"PCI\\(VEN_[0-9A-Fa-f]{4}&DEV_[0-9A-Fa-f]{4})", inf.read_text("latin-1"))}
    dat = work / "system.dat"
    subprocess.run(["mcopy", "-n", "-i", f"{raw}@@{OFF}", "::/WINDOWS/SYSTEM.DAT", str(dat)], check=True,
                   capture_output=True)
    keys = sorted({name for name, _ in w9xreg.records(dat.read_bytes())
                   if any(name.upper().startswith(i + "&") or name.upper() == i for i in ids)})
    if not keys:
        return
    print("forget (problem 28 in the base image): " + ", ".join(keys))
    ae = subprocess.run(["mtype", "-i", f"{raw}@@{OFF}", "::/AUTOEXEC.BAT"], capture_output=True).stdout
    rg = b"C:\\WINDOWS\\REGEDIT.EXE /L:C:\\WINDOWS\\SYSTEM.DAT /R:C:\\WINDOWS\\USER.DAT /D "
    add = b"".join(b"IF EXIST C:\\KEXONCE.FLG " + rg + b"HKEY_LOCAL_MACHINE\\Enum\\PCI\\" + k.encode() + b"\r\n"
                   for k in keys) + b"IF EXIST C:\\KEXONCE.FLG DEL C:\\KEXONCE.FLG\r\n"
    (work / "ae.bat").write_bytes(ae.rstrip(b"\r\n\x1a") + b"\r\n" + add)
    (work / "once.flg").write_bytes(b"1")
    mtools("mcopy", "-o", "-i", f"{raw}@@{OFF}", str(work / "ae.bat"), "::/AUTOEXEC.BAT")
    mtools("mcopy", "-o", "-i", f"{raw}@@{OFF}", str(work / "once.flg"), "::/KEXONCE.FLG")


class Vm:
    def __init__(self, sock):
        self.sock = sock

    def cmd(self, line):
        for _ in range(20):
            try:
                s = socket.socket(socket.AF_UNIX)
                s.connect(str(self.sock))
                # wait for the prompt before and after: newer QEMU (11) drops input sent
                # before its monitor is ready, and a command cut off by the close
                self._prompt(s)
                s.sendall((line + "\n").encode())
                out = self._prompt(s)
                s.close()
                # the command's output (echo and prompt removed), for those that print
                text = out.decode("latin-1", "replace").replace("\r", "")
                text = text.split("\n", 1)[1] if "\n" in text else ""
                return text.rsplit("(qemu)", 1)[0]
            except OSError:
                time.sleep(0.5)

    @staticmethod
    def _prompt(s, timeout=5):
        s.settimeout(timeout)
        got = b""
        try:
            while not got.rstrip().endswith(b"(qemu)"):
                b = s.recv(4096)
                if not b:
                    break
                got += b
        except OSError:
            pass
        return got

    def key(self, k, pause=0.3):
        self.cmd(f"sendkey {k}")
        time.sleep(pause)

    def type(self, text):
        m = {' ': 'spc', '.': 'dot', '\\': 'backslash', ':': 'shift-semicolon', '_': 'shift-minus', '-': 'minus',
             '/': 'slash', ',': 'comma'}
        for c in text:
            self.key(m.get(c, ('shift-' + c.lower()) if c.isupper() else c), 0.08)

    def eip(self):
        """the CPU's EIP (or None)"""
        try:
            s = socket.socket(socket.AF_UNIX)
            s.connect(str(self.sock))
            s.sendall(b"info registers\n")
            time.sleep(0.5)
            out = s.recv(65536).decode("latin-1", "replace")
            s.close()
            m = re.search(r"EIP=([0-9a-f]{8})", out)
            return int(m.group(1), 16) if m else None
        except OSError:
            return None

    def shot(self, path):
        ppm = str(path) + ".ppm"
        self.cmd(f'screendump "{ppm}"')
        time.sleep(1)
        try:
            from PIL import Image
            Image.open(ppm).save(path)
            os.remove(ppm)
        except Exception:
            pass


def wav_peak(path):
    """largest absolute 16-bit sample in QEMU's WAV capture (0 if none)"""
    import struct
    try:
        d = path.read_bytes()
    except OSError:
        return 0
    i = d.find(b"data")
    if i < 0:
        return 0
    pcm = d[i + 8:]
    n = len(pcm) // 2
    return max((abs(v) for v in struct.unpack(f"<{n}h", pcm[:n * 2])), default=0)


def mtools(*args):
    subprocess.run(list(args), check=True, capture_output=True)


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("case", nargs="?")
    ap.add_argument("--sys", action="append", default=[], help="driver binary to test (default: build dirs)")
    ap.add_argument("--keep", action="store_true", help="leave QEMU running")
    ap.add_argument("--inf", action="store_true",
                    help="install from the INF folder (as setup does) instead of the wizard's Have Disk")
    ap.add_argument("--list", action="store_true")
    a = ap.parse_args()
    if a.list or not a.case:
        for k, v in CASES.items():
            print(f"{k:8} {v['what']}")
        return 0
    case = dict(CASES[a.case])
    if a.inf:
        case["install"] = "inf"
    work = WORK / a.case
    work.mkdir(parents=True, exist_ok=True)
    img, log, sock = work / "disk.qcow2", work / "debug.log", work / "mon.sock"
    for f in (img, log, sock):
        f.unlink(missing_ok=True)
    # the driver files: --sys overrides, else the default build directories
    given = {Path(p).name.lower(): Path(p) for p in a.sys}
    files = []
    for f in case["files"]:
        m = re.fullmatch(r"\{sys:(.+)\}", f)
        if m:
            name = m.group(1)
            p = given.get(name.lower())
            if not p:
                cands = sorted(ROOT.parent.glob(f"build/*/{name}"), key=lambda q: q.stat().st_mtime)
                if not cands:
                    sys.exit(f"{name}: not built (pass --sys)")
                p = cands[-1]
            files.append(p)
        else:
            files.append(Path(f.format(work=work)))
    if case.get("prepare") == "stick":   # a blank 32 MB disk for usb-storage
        work.mkdir(parents=True, exist_ok=True)
        subprocess.run(["truncate", "-s", "32M", str(work / "stick.img")], check=True)
    if case.get("prepare") == "usbcom_inf":
        t = Path("/home/claude/build/usbwdm/usbcom/USBCOM.INF").read_bytes()
        t = t.replace(b"%Generic%=UsbCom,USB\\Class_02&SubClass_02",
                      b"%FtdiX%=UsbCom,USB\\VID_0403&PID_6001\r\n%Generic%=UsbCom,USB\\Class_02&SubClass_02")
        assert b"PID_6001" in t
        (work / "usbcom.inf").write_bytes(t)
    # a writable copy of the base image with C:\KEXDRV
    raw = work / "disk.img"
    subprocess.run(["cp", "--sparse=always", str(BASE), str(raw)], check=True)
    mtools("mmd", "-i", f"{raw}@@{OFF}", "::/KEXDRV")
    for f in files:
        mtools("mcopy", "-o", "-i", f"{raw}@@{OFF}", str(f), "::/KEXDRV/")
    if case.get("ping") or case.get("bat"):
        bat = case.get("bat", "@ping -n 4 10.0.2.2 > C:\\PING.TXT").encode() + b"\r\n"
        for f in case.get("batfiles", []):
            if f.endswith("comwrite.exe") and not Path(f.format(work=work)).exists():
                work.mkdir(parents=True, exist_ok=True)
                subprocess.run(["i686-w64-mingw32-gcc", "-O2", "-nostdlib", "-Wl,-e,_start@0", "-Wl,--subsystem,windows",
                                "-o", f.format(work=work), str(ROOT / "tests/usb/comwrite.c"), "-lkernel32"], check=True)
            mtools("mcopy", "-o", "-i", f"{raw}@@{OFF}", f.format(work=work), "::/")
        (work / "pingt.bat").write_bytes(bat)
        mtools("mcopy", "-o", "-i", f"{raw}@@{OFF}", str(work / "pingt.bat"), "::/PINGT.BAT")
        (work / "ping.reg").write_bytes(b"REGEDIT4\r\n\r\n[HKEY_LOCAL_MACHINE\\Software\\Microsoft\\Windows\\"
                                        b"CurrentVersion\\Run]\r\n\"KexPing\"=\"C:\\\\PINGT.BAT\"\r\n")
        mtools("mcopy", "-o", "-i", f"{raw}@@{OFF}", str(work / "ping.reg"), "::/PING.REG")
        ae = subprocess.run(["mtype", "-i", f"{raw}@@{OFF}", "::/AUTOEXEC.BAT"], capture_output=True).stdout
        (work / "ae0.bat").write_bytes(ae.rstrip(b"\r\n\x1a") + b"\r\nIF EXIST C:\\PING.REG C:\\WINDOWS\\REGEDIT.EXE "
                                       b"/L:C:\\WINDOWS\\SYSTEM.DAT /R:C:\\WINDOWS\\USER.DAT C:\\PING.REG\r\n"
                                       b"IF EXIST C:\\PING.REG DEL C:\\PING.REG\r\n")
        mtools("mcopy", "-o", "-i", f"{raw}@@{OFF}", str(work / "ae0.bat"), "::/AUTOEXEC.BAT")
    if case.get("install") == "inf":
        install_like_setup(raw, files, work)
        # as setup does: without the driver index Windows reads every INF again
        for n in ("DRVIDX.BIN", "DRVDATA.BIN"):
            subprocess.run(["mdel", "-i", f"{raw}@@{OFF}", f"::/WINDOWS/INF/{n}"], capture_output=True)
    qemu = [case.get("qemu_bin", rig.QEMU), "-M", "pc", "-cpu", "pentium2", "-m", "256", "-rtc", "base=localtime",
            "-drive", f"file={raw},format=raw,if=ide,index=0", "-boot", "c", "-vga", "cirrus",
            "-nic", case.get("nic", "user,model=pcnet"), "-display", "none", "-monitor", f"unix:{sock},server,nowait",
            # append: a power cycle starts QEMU again with the same log
            "-chardev", f"file,id=dbg,path={log},append=on", "-device", "isa-debugcon,chardev=dbg"] + (["-cdrom", CD] if CD and Path(CD).exists() else []) + \
        [x.format(work=work) for x in case["qemu"]]
    q = subprocess.Popen(qemu, stdout=subprocess.DEVNULL, stderr=open(work / "qemu.err", "ab"), start_new_session=True)
    vm = Vm(sock)

    def first_start_hang():
        """Windows' ISA PnP delay loop with a frozen timer (VTD, C0053Bxx): the first start
        after a new device was installed sometimes stops there in QEMU (docs/NEXT.md).
        Do what a user would: switch off, start again (disk marked clean first)."""
        nonlocal q
        hits = sum(1 for _ in range(6) if 0xC0053B00 <= (vm.eip() or 0) < 0xC0053C00)
        if hits < 5:
            return False
        print("first-start hang (ISA PnP timer loop): power cycle")
        q.terminate()
        q.wait()
        subprocess.run([sys.executable, str(VM / "fatclean.py"), str(raw), str(OFF)], capture_output=True)
        sock.unlink(missing_ok=True)
        q = subprocess.Popen(qemu, stdout=subprocess.DEVNULL, stderr=open(work / "qemu.err", "ab"), start_new_session=True)
        # the start-up menu after a failed start defaults to Safe mode: choose 1, Normal
        for _ in range(40):
            time.sleep(2)
            vm.cmd('screendump "/tmp/bt.ppm"')
            if subprocess.run([sys.executable, str(VM / "ismenu.py")]).returncode == 0:
                vm.key("1", 0.5)
                vm.key("ret", 1)
                break
        time.sleep(170)
        vm.key("ret", 30)   # log-on box, if any
        return True
    try:
        # Windows starts; the wizard comes up for the new device: Next, "list of drivers"?
        # As vm/hdatest.sh: Enter, Enter, then "Specify a location" with Have Disk.
        time.sleep(125)
        if case.get("install") == "inf":
            # Windows installs from our INF and asks to restart: yes; then the driver runs
            vm.shot(work / "found.png")
            # the New Hardware wizard, if it shows: Next (search), Next (found ours),
            # Next (copy), Finish; then the restart question: yes
            # (several devices: one wizard after the other; on until the screen stays the same)
            from PIL import Image, ImageChops
            prev, still = None, 0
            for i in range(case.get("wizard_pages", 4)):
                vm.key("ret", 15)
                vm.shot(work / f"wiz{i}.png")
                im = Image.open(work / f"wiz{i}.png").convert("RGB")
                still = still + 1 if prev is not None and ImageChops.difference(prev, im).getbbox() is None else 0
                prev = im
                if still >= 2:
                    break
            vm.key("y", 200)
            first_start_hang()
            vm.key("ret", 1)
            for i in range(case.get("post_pages", 0)):   # wizards for what the new driver finds
                if first_start_hang():   # restarts after a device install can stop there too
                    vm.key("ret", 1)
                vm.key("ret", 15)
                vm.shot(work / f"post{i}.png")
        else:
            vm.key("ret", 3)
            vm.key("ret", 3)
            vm.key("alt-f", 1)
            vm.key("alt-l", 1)
            vm.key("tab", 1)
            vm.type("C:\\KEXDRV")
            vm.key("ret", 8)
            vm.key("ret", 1)
            for _ in range(case.get("extra_ret", 0)):
                # a slower driver search: "ready to install" comes after the Enter above
                vm.key("ret", 10)
        time.sleep(case["wait"])
        vm.shot(work / "end.png")
        if case.get("play"):
            # Finish; restart (Windows asks for it, or we ask: a new WDM audio device plays
            # only after one), then play a sound through Windows (Sound Recorder) into
            # QEMU's WAV file
            vm.key("ret", 10)
            vm.key("ctrl-esc", 3)
            vm.key("r", 6)
            vm.type("rundll32 shell32.dll,SHExitWindowsEx 2")
            vm.key("ret", 180)
            if first_start_hang():
                vm.key("ret", 1)
            vm.shot(work / "restarted.png")
            vm.key("ret", 40)
            vm.key("ctrl-esc", 3)
            vm.key("r", 6)
            vm.type("sndrec32 /play /close C:\\WINDOWS\\MEDIA\\TADA.WAV")
            vm.key("ret", 40)
            vm.shot(work / "play.png")
        if case.get("ping") or case.get("bat"):
            # traffic through the driver: Windows' ping to QEMU's user-network gateway.
            # Windows binds TCP/IP to the new adapter and asks to restart once more: yes
            # (C:\\PINGT.BAT runs at every start from the Run key: no typing into dialogs)
            vm.key("y", 200)
            first_start_hang()
            vm.key("ret", 60)   # log-on box, if any; the ping runs meanwhile
            vm.shot(work / "ping.png")
    finally:
        if not a.keep:
            q.terminate()
            q.wait()
    text = log.read_text("latin-1") if log.exists() else ""
    fails = [f"missing: {e}" for e in case["expect"] if not re.search(e, text)]
    if case.get("play"):
        peak = wav_peak(work / "out.wav")
        print(f"audio captured: peak {peak} of 32767")
        if peak < 1000:
            fails.append("no sound in the captured audio")
    fails += [f"found: {f}" for f in case["forbid"] if re.search(f, text)]
    if case.get("hostfile"):   # what the batch file sent through the device, as the host saw it
        hf = Path(case["hostfile"].format(work=work))
        got = hf.read_bytes() if hf.exists() else b""
        print(f"{hf.name}: {got[:200]!r}")
        if not re.search(case["hostexpect"].encode(), got):
            fails.append(f"{hf.name}: no {case['hostexpect']}")
    if case.get("guestfile"):   # a file the batch file wrote in the guest
        subprocess.run([sys.executable, str(VM / "fatclean.py"), str(raw), str(OFF)], capture_output=True)
        got = subprocess.run(["mtype", "-i", f"{raw}@@{OFF}", case["guestfile"]], capture_output=True).stdout
        (work / "guestfile.txt").write_bytes(got)
        print(f"{case['guestfile']}: {len(got)} bytes, in {work / 'guestfile.txt'}")
        if not re.search(case["guestexpect"].encode(), got):
            fails.append(f"{case['guestfile']}: no {case['guestexpect']}")
        if case.get("guestforbid") and re.search(case["guestforbid"].encode(), got):
            fails.append(f"{case['guestfile']}: {case['guestforbid']}")
    if case.get("ping"):
        subprocess.run([sys.executable, str(VM / "fatclean.py"), str(raw), str(OFF)], capture_output=True)
        out = subprocess.run(["mtype", "-i", f"{raw}@@{OFF}", "::/PING.TXT"], capture_output=True).stdout
        print(out.decode("cp1252", "replace"))
        if not re.search(rb"(?i)(reply from|\xc0\xc0\xb4\xe4).*10\.0\.2\.2", out) and b"TTL=" not in out.upper():
            fails.append("no ping replies from 10.0.2.2")
    print(text[-3000:])
    print(f"screenshot: {work / 'end.png'}")
    print("PASS" if not fails else "FAIL: " + "; ".join(fails))
    if not os.environ.get("KEEPDISK"):   # KEEPDISK=1: leave the disk image for a look
        raw.unlink(missing_ok=True)
    return 0 if not fails else 1


if __name__ == "__main__":
    sys.exit(main())

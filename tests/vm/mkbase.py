#!/usr/bin/env python3
"""mkbase.py: install Windows 98 SE unattended in QEMU and settle it into the test rig's
base image, /home/claude/vm/settled-cirrus-pcnet.img (docs/WIN98.md, "Test rig").

    python3 tests/vm/mkbase.py [--cd ISO] [--key FILE] [--out IMG] [--work DIR] [--size-mb N]

Needs: the Windows 98 SE CD (default /home/claude/w98/win98se.iso, English OEM) and its
product key in a local file (default /home/claude/w98/productkey.txt: never in the repo).
How it works, all offline except the install itself:
  1. a raw disk (2 GB, one FAT32 LBA partition at sector 63 = byte 32256, made with
     sfdisk + mkfs.fat) holding the CD's WIN98 folder (so Setup and later driver
     installs never ask for the CD), the boot disk's tools and MSBATCH.INF;
  2. the CD's own boot floppy, trimmed: no CD-ROM drivers, an AUTOEXEC.BAT that runs
     FDISK /MBR, SYS C: and C:\\WIN98\\SETUP.EXE with the answer file (/p i: no ACPI,
     as our install media do);
  3. QEMU boots the floppy once (-boot once=a), on the machine the tests use (pentium2,
     256 MB, Cirrus, PCnet, CD drive), and Setup runs to the desktop; screenshots of every
     phase go to WORK/shots;
  4. settle: MSDOS.SYS without the start-up menu or logo, no Welcome screen, the disk
     marked clean. Windows then starts straight to its desktop, ready for GuestVM.
Microsoft's files stay on the CD and in the image; nothing of theirs goes into the repo.
"""
import argparse
import os
import shutil
import socket
import subprocess
import sys
import time
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parent))
import rig  # noqa: E402

HERE = Path(__file__).resolve().parent
OFF = 32256

MSBATCH = r"""; KernelExEx test rig: unattended Windows 98 SE Setup (tests/vm/mkbase.py)
[BatchSetup]
Version=3.0 (32-bit)

[Version]
Signature="$CHICAGO$"

[Setup]
Express=1
InstallDir="C:\WINDOWS"
InstallType=1
ProductKey="{key}"
EBD=0
ShowEula=0
ChangeDir=0
OptionalComponents=1
Network=1
System=0
CCP=0
CleanBoot=0
Display=0
DevicePath=0
NoDirWarn=1
TimeZone="Eastern"
Uninstall=0
VRC=0
NoPrompt2Boot=1
PenWinWarning=0
SaveSUBoot=0

[NameAndOrg]
Name="KernelExEx"
Org="Test"
Display=0

[Network]
ComputerName="KEXTEST"
Workgroup="WORKGROUP"
Description="KernelExEx test VM"
Display=0
Clients=
Protocols=MSTCP
IgnoreDetectedNetCards=0
ValidateNetCardResources=0

[MSTCP]
DHCP=1

[Install]
AddReg=KexSettle

[KexSettle]
HKLM,"Software\Microsoft\Windows\CurrentVersion\Setup","WelcomeTo",,"0"
HKCU,"Software\Microsoft\Windows\CurrentVersion\Explorer\Tips","Show",1,00,00,00,00
"""

AUTOEXEC = (b"@ECHO OFF\r\n"
            b"IF EXIST C:\\WINDOWS\\WIN.COM GOTO END\r\n"
            b"A:\\FDISK.EXE /MBR\r\n"
            b"C:\\T\\SYS.COM C:\r\n"
            b"C:\r\n"
            b"CD \\WIN98\r\n"
            b"SETUP.EXE C:\\WIN98\\MSBATCH.INF /IS /IE /IM /IQ /NF /p i\r\n"
            b":END\r\n")
CONFIG = b"DEVICE=HIMEM.SYS /TESTMEM:OFF\r\nFILES=40\r\nBUFFERS=20\r\nLASTDRIVE=Z\r\n"


def sh(*a, **kw):
    return subprocess.run([str(x) for x in a], check=True, capture_output=True, **kw)


def make_disk(cd, key, work, size_mb):
    disk = work / "disk.img"
    disk.unlink(missing_ok=True)
    sh("truncate", "-s", f"{size_mb}M", disk)
    sh("sfdisk", "-q", disk, input=b"label: dos\nstart=63, type=c, bootable\n")
    sectors = size_mb * 2048 - 63
    part = work / "part.img"
    part.unlink(missing_ok=True)
    # QEMU's BIOS presents a 2 GB disk as 128 heads x 63 sectors (LBA translation)
    sh("mkfs.fat", "-F", "32", "-h", "63", "-g", "128/63", "-n", "WIN98", "-C", part, str(sectors // 2))
    img = f"{part}"
    iso = work / "iso"
    if not (iso / "win98").is_dir():
        sh("7z", "x", "-y", "-bd", f"-o{iso}", cd, "win98")
    sh("mcopy", "-s", "-i", img, iso / "win98", "::/WIN98")
    (work / "msbatch.inf").write_bytes(MSBATCH.format(key=key).replace("\n", "\r\n").encode("ascii"))
    sh("mcopy", "-o", "-i", img, work / "msbatch.inf", "::/WIN98/MSBATCH.INF")
    sh("mmd", "-i", img, "::/T")
    for f in sorted((work / "ebd").iterdir()):
        sh("mcopy", "-o", "-i", img, f, f"::/T/{f.name}")
    with open(disk, "r+b") as d, open(part, "rb") as p:
        d.seek(OFF)
        shutil.copyfileobj(p, d, 1 << 20)
    part.unlink()
    return disk


def make_floppy(cd, work):
    et = work / "eltorito"
    if not et.is_dir():
        sh("xorriso", "-osirrox", "on", "-indev", cd, "-extract_boot_images", f"{et}/")
    fl = work / "boot.img"
    fl.write_bytes((et / "eltorito_img1_bios.img").read_bytes()[:1474560])
    ebd = work / "ebd"
    if not ebd.is_dir():
        sh("mcopy", "-o", "-i", fl, "::/EBD.CAB", work / "ebd.cab")
        sh("7z", "x", "-y", "-bd", f"-o{ebd}", work / "ebd.cab")
    for n in ("CONFIG.SYS", "AUTOEXEC.BAT"):
        subprocess.run(["mdel", "-i", fl, f"::/{n}"], capture_output=True)
    (work / "config.sys").write_bytes(CONFIG)
    (work / "autoexec.bat").write_bytes(AUTOEXEC)
    sh("mcopy", "-o", "-i", fl, work / "config.sys", "::/CONFIG.SYS")
    sh("mcopy", "-o", "-i", fl, work / "autoexec.bat", "::/AUTOEXEC.BAT")
    return fl


class Monitor:
    def __init__(self, path):
        for _ in range(50):
            try:
                self.s = socket.socket(socket.AF_UNIX)
                self.s.connect(path)
                break
            except OSError:
                time.sleep(0.2)
        self.s.settimeout(5)
        self._read()

    def _read(self):
        data = b""
        try:
            while not data.endswith(b"(qemu) "):
                data += self.s.recv(65536)
        except socket.timeout:
            pass
        return data.decode("latin-1")

    def cmd(self, c):
        self.s.sendall(c.encode() + b"\n")
        return self._read()

    def key(self, k, wait=0.3):
        self.cmd(f"sendkey {k}")
        time.sleep(wait)


MSDOS_OPTIONS = {   # MSDOS.SYS [Options]: straight to the desktop, also after a killed VM
    "BootMenu": "0", "BootWarn": "0", "BootDelay": "0", "Logo": "0", "AutoScan": "0", "BootGUI": "1",
}
SETTLE_REG = r"""REGEDIT4

[HKEY_LOCAL_MACHINE\Software\Microsoft\Windows\CurrentVersion\Run]
"KexWelcomeOff"=-
"Welcome"=-

[HKEY_CURRENT_USER\Software\Microsoft\Windows\CurrentVersion\Explorer\Tips]
"Show"=hex:00,00,00,00

[HKEY_LOCAL_MACHINE\Software\Microsoft\Windows\CurrentVersion\Setup]
"SourcePath"="C:\\WIN98"

; Setup installs Client for Microsoft Networks despite "Clients=" and makes it the primary
; logon: its password box then comes up at every start, before the Run key (kexguest).
; With "Windows Logon" primary and the blank password given once, no box comes up.
[HKEY_LOCAL_MACHINE\Network\Logon]
"PrimaryProvider"="Windows Logon"
"""


def settle(disk, work, emu="qemu"):
    """offline: MSDOS.SYS options, the disk marked clean; then once through GuestVM (or
    Box86): the Welcome screen off, Setup's source path on C:\\WIN98, a clean shutdown"""
    img = f"{disk}@@{OFF}"
    sh("mattrib", "-i", img, "-r", "-s", "-h", "::/MSDOS.SYS")
    text = subprocess.run(["mtype", "-i", img, "::/MSDOS.SYS"], capture_output=True).stdout.decode("latin-1")
    lines = text.replace("\r\n", "\n").split("\n")
    out, seen, in_opt = [], set(), False
    for l in lines:
        s = l.strip()
        if s.startswith("["):
            if in_opt:
                out += [f"{k}={v}" for k, v in MSDOS_OPTIONS.items() if k not in seen]
            in_opt = s.lower() == "[options]"
        elif in_opt and "=" in s and s.split("=", 1)[0] in MSDOS_OPTIONS:
            k = s.split("=", 1)[0]
            seen.add(k)
            l = f"{k}={MSDOS_OPTIONS[k]}"
        out.append(l)
    if in_opt:
        out += [f"{k}={v}" for k, v in MSDOS_OPTIONS.items() if k not in seen]
    (work / "msdos.sys").write_bytes("\r\n".join(out).encode("latin-1"))
    sh("mcopy", "-o", "-i", img, work / "msdos.sys", "::/MSDOS.SYS")
    sh("mattrib", "-i", img, "+r", "+s", "+h", "::/MSDOS.SYS")
    subprocess.run([sys.executable, str(HERE / "fatclean.py"), str(disk), str(OFF)], check=True)
    sys.path.insert(0, str(HERE))
    (work / "settle.reg").write_bytes(SETTLE_REG.replace("\n", "\r\n").encode("latin-1"))
    if emu == "86box":
        from box86 import Box86
        with Box86(work / "g", base=disk, keep=True) as b:
            b.agent.put(str(work / "settle.reg"), "C:\\SETTLE.REG")
            b.agent.run("C:\\WINDOWS\\REGEDIT.EXE /s C:\\SETTLE.REG", timeout_ms=60000)
            b.agent.rm("C:\\SETTLE.REG")
            b.agent.restart(shutdown=True)
            time.sleep(60)
            settled = b.disk
        subprocess.run([sys.executable, str(HERE / "fatclean.py"), str(settled), str(OFF)], check=True)
        shutil.copy(settled, work / "settled.img")
        return work / "settled.img"
    from guestvm import GuestVM
    with GuestVM(work / "g", base=disk, keep=True, wizards=True) as g:   # Enter answers the logon box and New Hardware wizards
        g.agent.put(str(work / "settle.reg"), "C:\\SETTLE.REG")
        g.agent.run("C:\\WINDOWS\\REGEDIT.EXE /s C:\\SETTLE.REG", timeout_ms=60000)
        g.agent.rm("C:\\SETTLE.REG")
        g.agent.restart(shutdown=True)
        time.sleep(40)
        g.q.kill()
        g.q.wait()
        subprocess.run([sys.executable, str(HERE / "fatclean.py"), str(g.disk), str(OFF)], check=True)
        # the Run key entry GuestVM added for kexguest is harmless without the program
        shutil.copy(g.disk, work / "settled.img")
    return work / "settled.img"


def desktop_shown(ppm):
    """Windows' default desktop: teal (0,128,128) along the right edge, a taskbar below"""
    from PIL import Image
    try:
        im = Image.open(ppm).convert("RGB")
    except OSError:
        return False
    w, h = im.size
    if w < 640:
        return False
    return all(im.getpixel((w - 20, y)) == (0, 128, 128) for y in (100, 200, 300)) and \
        im.getpixel((w // 2, h - 10)) == (192, 192, 192)


def page_signature(ppm):
    """a coarse fingerprint of a Setup wizard page (640x480, the dialog's title bar dark
    blue at y=70), or None when the screen is something else"""
    from PIL import Image
    try:
        im = Image.open(ppm).convert("RGB")
    except OSError:
        return None
    if im.size != (640, 480):
        return None
    r, g, b = im.getpixel((300, 70))
    if not (b > 100 and r < 40 and g < 40):
        return None
    return im.crop((76, 60, 562, 420)).resize((48, 36)).tobytes()


def install_86box(work, disk, fl, a):
    """Setup on 86Box: the BIOS's "Press F1" and the floppy's boot menu answered from the
    text screen, the floppy ejected once Setup runs from the hard disk (its menu would
    otherwise come back at every restart), the OEM wizard pages and the desktop detected
    as with QEMU"""
    sys.path.insert(0, str(HERE))
    from box86 import start_machine, press
    p, ctl = start_machine(work, disk, floppy=fl)
    def text():
        try:
            r = ctl("text")
        except RuntimeError:
            return ""
        return " ".join(bytes.fromhex(x).decode("cp437", "replace") for x in r.get("chars", []))
    t0 = time.time()
    n, last, menu_done, ejected, desktops = 0, 0, False, False, 0
    prev_sig, same_since = None, time.time()
    last_img, img_since = b"", time.time()
    try:
        while p.poll() is None and time.time() - t0 < a.timeout:
            time.sleep(2)
            s = text()
            if "Press F1" in s:
                press(ctl, "f1")
            if not menu_done and "Boot from CD-ROM" in s:
                press(ctl, "2")
                press(ctl, "ret")
                menu_done = True
            keys = work / "sendkeys"
            if keys.exists():
                for k in keys.read_text().split():
                    press(ctl, k)
                keys.unlink()
            if time.time() - last >= 30:
                last = time.time()
                n += 1
                now = work / "now.png"
                try:
                    ctl(f"screenshot {now}")
                    shutil.copy(now, work / "shots" / f"s{n:04d}.png")
                except RuntimeError:
                    continue
                sig = page_signature(now)
                if sig and not ejected:   # Setup's graphical part runs from C: now
                    ctl("fdd eject 0")
                    ejected = True
                if sig and sig == prev_sig and time.time() - same_since > 90:
                    press(ctl, "alt-a")
                    press(ctl, "ret")
                    same_since = time.time()
                elif sig != prev_sig:
                    prev_sig, same_since = sig, time.time()
                desktops = desktops + 1 if desktop_shown(now) else 0
                # any other screen that stays the same (the network logon box the PCnet card
                # brings, a "restart now?" box; the monitor in power-saving standby): Enter
                img = now.read_bytes()
                if not sig and not desktops and img == last_img and time.time() - img_since > 150:
                    press(ctl, "ret")
                    img_since = time.time()
                elif img != last_img:
                    last_img, img_since = img, time.time()
                if desktops >= 3:
                    time.sleep(60)
                    break
                if (work / "stop").exists():
                    break
    finally:
        print(f"{n} screenshots in {work}/shots")
        try:
            ctl("quit")
        except Exception:
            pass
        try:
            p.wait(30)
        except subprocess.TimeoutExpired:
            p.kill()
        subprocess.run([sys.executable, str(HERE / "fatclean.py"), str(disk), str(OFF)], capture_output=True)


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("--cd", default="/home/claude/w98/win98se.iso")
    ap.add_argument("--key", default="/home/claude/w98/productkey.txt")
    ap.add_argument("--out", default="/home/claude/vm/settled-cirrus-pcnet.img")
    ap.add_argument("--work", default="/home/claude/vm/mkbase")
    ap.add_argument("--size-mb", type=int, default=2048)
    ap.add_argument("--timeout", type=int, default=4 * 3600)
    ap.add_argument("--settle-only", action="store_true", help="only settle WORK/disk.img into --out")
    ap.add_argument("--emu", choices=("qemu", "86box"), default="qemu",
                    help="86box: install on tests/vm/box86.py's machine (ASUS P3B-F, i440BX)")
    a = ap.parse_args()
    work = Path(a.work)
    work.mkdir(parents=True, exist_ok=True)
    if a.settle_only:
        subprocess.run(["cp", "--sparse=always", str(settle(work / "disk.img", work, a.emu)), a.out], check=True)
        print(f"{a.out} written")
        return
    (work / "shots").mkdir(exist_ok=True)
    key = Path(a.key).read_text().strip()
    fl = make_floppy(a.cd, work)
    disk = make_disk(a.cd, key, work, a.size_mb)
    if a.emu == "86box":
        install_86box(work, disk, fl, a)
        subprocess.run(["cp", "--sparse=always", str(settle(disk, work, "86box")), a.out], check=True)
        print(f"{a.out} written")
        return
    mon = str(work / "mon.sock")
    if os.path.exists(mon):
        os.remove(mon)
    q = subprocess.Popen([rig.QEMU, "-M", "pc", "-cpu", "pentium2", "-m", "256",
                          "-rtc", "base=localtime", "-drive", f"file={disk},format=raw,if=ide,index=0",
                          "-drive", f"file={fl},format=raw,if=floppy", "-boot", "order=c,once=a",
                          "-nic", "user,model=pcnet", "-cdrom", a.cd, "-vga", "cirrus",
                          "-display", "none", "-monitor", f"unix:{mon},server,nowait"],
                         stderr=open(work / "qemu.err", "wb"), start_new_session=True)
    m = Monitor(mon)
    # the CD's floppy image starts with its own menu (1 hard disk, 2 CD-ROM, 10 s):
    # 2 continues with the floppy's DOS
    time.sleep(6)
    m.key("2", 0.5)
    m.key("ret", 0.5)
    t0 = time.time()
    n = 0
    try:
        last = 0
        prev_sig, same_since = None, time.time()
        desktops = 0
        while q.poll() is None and time.time() - t0 < a.timeout:
            time.sleep(2)
            keys = work / "sendkeys"      # one QEMU key name per line, e.g. "ret" (manual help)
            if keys.exists():
                for k in keys.read_text().split():
                    m.key(k, 0.5)
                keys.unlink()
            if time.time() - last >= 30:
                last = time.time()
                n += 1
                m.cmd(f"screendump {work}/shots/s{n:04d}.ppm")
                m.cmd(f"screendump {work}/now.ppm")
                # the OEM first-start wizard ignores MSBATCH's Display=0 for its pages (user
                # information, licence, product key, finish): a wizard page that has not
                # changed for 90 s gets Alt+A ("I accept", nothing elsewhere) and Enter
                sig = page_signature(work / "now.ppm")
                if sig and sig == prev_sig and time.time() - same_since > 90:
                    m.key("alt-a", 0.5)
                    m.key("ret", 0.5)
                    same_since = time.time()
                elif sig != prev_sig:
                    prev_sig, same_since = sig, time.time()
                # done: the teal desktop on three screenshots in a row (90 s)
                desk = desktop_shown(work / "now.ppm")
                desktops = desktops + 1 if desk else 0
                if desktops >= 3:
                    time.sleep(60)   # let the first logon's start-up items settle
                    break
            if (work / "stop").exists():
                break
    finally:
        print(f"{n} screenshots in {work}/shots; QEMU running: {q.poll() is None}")
    # Setup is done when the desktop has stayed up (the loop ends at WORK/stop or the
    # timeout); then the VM is switched off and settled
    if q.poll() is None:
        q.kill()
        q.wait()
    subprocess.run(["cp", "--sparse=always", str(settle(disk, work)), a.out], check=True)
    print(f"{a.out} written")


if __name__ == "__main__":
    main()

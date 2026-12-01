#!/usr/bin/env python3
"""End-to-end test of kexsdhc.mpd in QEMU (sdhci-pci + sd-card), phase by phase,
on a persistent disk so a power cycle (QEMU's first-start hang) loses nothing.

usage: sdtest.py PHASE [--mpd FILE]
  prep    : copy the base image, put kexsdhc.mpd/.inf where setup puts them
  install : boot; New Hardware finds the driver (put where setup puts it), restart
  boot    : start (power cycling the first-start hang), choose Normal, log on
  copy    : boot, copy every file from the card's drive to C:\\SDCOPY and one
            file back to the card, then shut the VM off
  check   : compare C:\\SDCOPY and the card's files with the originals (host)

Work files in /tmp/sdtest: disk.img, sd.img, debug.log, screenshots.
"""
import hashlib
import os
import subprocess
import sys
import time
from pathlib import Path

ROOT = Path(__file__).resolve().parents[2]
sys.path.insert(0, str(ROOT / "tests" / "bench"))
from drvtest import Vm  # noqa: E402

W = Path("/tmp/sdtest")
D = W / "disk.img"
I = f"{D}@@32256"
SOCK = str(W / "mon.sock")
VMDIR = Path("/home/claude/vm")
BASE = Path(os.environ.get("VM_BASE", str(VMDIR / "settled-cirrus-pcnet.img")))


def mt(*a):
    subprocess.run(list(a), check=True, capture_output=True)


def qemu(cd=False):
    # QEMU 8.2 does not resume SDMA paused at a buffer boundary (fixed in QEMU
    # master, autumn 2026), which kexsdhc relies on: set QEMU to a newer build
    # the machine settled-cirrus-pcnet.img was settled on (Cirrus, PCnet at 03.0, the
    # CD in its drive, so that drive letter is "ready" for the batch file): since
    # 2026-11-30 net-pci.img with -nodefaults and no NIC stops at start
    a = [os.environ.get("QEMU", "qemu-system-i386"), "-M", "pc", "-cpu", "pentium2", "-m", "256", "-rtc", "base=localtime",
         "-drive", f"file={D},format=raw,if=ide,index=0", "-boot", "c", "-vga", "cirrus",
         "-nic", "none", "-device", "pcnet,addr=03.0", "-cdrom", "/home/claude/w98/ko_win98_se_oem.iso",
         "-display", "none", "-monitor", f"unix:{SOCK},server,nowait",
         "-chardev", f"file,id=dbg,path={W / 'debug.log'},append=on", "-device", "isa-debugcon,chardev=dbg",
         "-device", "sdhci-pci", "-drive", f"if=none,id=sdcard,file={W / 'sd.img'},format=raw",
         "-device", "sd-card,drive=sdcard"]
    return subprocess.Popen(a, stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL, start_new_session=True)


def stop(q):
    q.kill()
    q.wait()
    subprocess.run([sys.executable, str(VMDIR / "fatclean.py"), str(D), "32256"], capture_output=True)


def menu_normal(vm, secs=60):
    for _ in range(secs // 2):
        time.sleep(2)
        vm.cmd("screendump /tmp/bt.ppm")   # where ismenu.py reads it
        if subprocess.run([sys.executable, str(VMDIR / "ismenu.py")],
                          capture_output=True).returncode == 0:
            vm.key("1", 0.5)
            vm.key("ret", 1)
            return


def hung(vm):
    e = [vm.eip() or 0 for _ in range(3) if not time.sleep(0.5)]
    return all(0xC0053B00 <= x < 0xC0053C00 for x in e)


def boot(cd=False):
    """start Windows to the desktop; power cycles QEMU's first-start hang"""
    for attempt in range(3):
        q = qemu(cd)
        time.sleep(2)
        if q.poll() is not None:
            raise SystemExit(f"QEMU exited at once ({q.returncode}): check its options")
        vm = Vm(SOCK)
        menu_normal(vm)
        time.sleep(100)
        if not hung(vm):
            vm.key("ret", 20)   # log-on box, if any
            return q, vm
        print("first-start hang: power cycle")
        stop(q)
    raise SystemExit("Windows did not start")


def shot(vm, name):
    vm.cmd(f'screendump {W / name}.ppm')


def main():
    phase = sys.argv[1]
    mpd = Path(sys.argv[sys.argv.index("--mpd") + 1]) if "--mpd" in sys.argv else Path("/tmp/kexstor-dbg/kexsdhc.mpd")
    if phase == "prep":
        W.mkdir(exist_ok=True)
        subprocess.run(["cp", "--sparse=always", str(BASE), str(D)], check=True)
        # as setup installs it (toolchain/infother.py): the driver in IOSUBSYS, the INF
        # without CopyFiles in the INF folder, the driver index deleted
        sys.path.insert(0, str(ROOT / "toolchain"))
        import infother
        st = W / "stage"
        (st / "drv").mkdir(parents=True, exist_ok=True)
        subprocess.run(["cp", str(mpd), str(st / "drv" / "kexsdhc.mpd")], check=True)
        subprocess.run(["cp", str(ROOT / "drivers/storage/sdhc/kexsdhc.inf"), str(st / "drv" / "kexsdhc.inf")], check=True)
        infother.process(st / "drv" / "kexsdhc.inf", st, st / "infother")
        mt("mcopy", "-o", "-i", I, str(mpd), "::/WINDOWS/SYSTEM/IOSUBSYS/KEXSDHC.MPD")
        mt("mcopy", "-o", "-i", I, str(st / "infother" / "kexsdhc.inf"), "::/WINDOWS/INF/KernelExExkexsdhc.inf")
        for f in ("DRVIDX.BIN", "DRVDATA.BIN"):
            subprocess.run(["mdel", "-i", I, f"::/WINDOWS/INF/{f}"], capture_output=True)
        (W / "debug.log").write_bytes(b"")
        if not (W / "sd.img").exists():
            raise SystemExit("make /tmp/sdtest/sd.img first (64 MB, one FAT16 partition at 1 MB with F1..F6.BIN)")
    elif phase == "install":
        q, vm = boot(cd=True)
        # New Hardware finds our INF in the INF folder: Next until it is done
        time.sleep(15)
        for n in range(7):
            vm.key("ret", 15)
            shot(vm, f"s{n:02d}")
        vm.key("y", 90)     # restart: Windows writes the registry while shutting down
        stop(q)
    elif phase == "boot":
        q, vm = boot()
        time.sleep(20)
        shot(vm, "b1")
        stop(q)
    elif phase == "copy":
        q, vm = boot()
        time.sleep(10)
        shot(vm, "c0")
        # the card is the last drive letter Windows gave; try D: to G:
        bat = ("@echo off\r\nfor %%d in (D E F G) do if exist %%d:\\F1.BIN set SD=%%d\r\n"
               "echo SD=%SD% > C:\\SDLOG.TXT\r\nmd C:\\SDCOPY\r\ncopy %SD%:\\*.BIN C:\\SDCOPY >> C:\\SDLOG.TXT\r\n"
               "copy C:\\WINDOWS\\EXPLORER.EXE %SD%:\\EXPL.EXE >> C:\\SDLOG.TXT\r\n"
               "dir %SD%:\\ >> C:\\SDLOG.TXT\r\necho done >> C:\\SDLOG.TXT\r\n")
        stop(q)
        (W / "sdcopy.bat").write_bytes(bat.encode())
        mt("mcopy", "-o", "-i", I, str(W / "sdcopy.bat"), "::/SDCOPY.BAT")
        q, vm = boot()
        time.sleep(10)
        vm.key("ctrl-esc", 2)
        vm.key("r", 3)
        vm.type("C:\\SDCOPY.BAT")
        vm.key("ret", 90)
        shot(vm, "c1")
        # let Windows write its cache out: shut down
        vm.key("ctrl-esc", 2)
        vm.key("r", 3)
        vm.type("rundll32 shell32.dll,SHExitWindowsEx 1")
        vm.key("ret", 40)
        stop(q)
    elif phase == "check":
        ok = True
        print(subprocess.run(["mtype", "-i", I, "::/SDLOG.TXT"], capture_output=True).stdout.decode("cp949", "replace"))
        for i in range(1, 7):
            name = f"F{i}.BIN"
            orig = (W / name).read_bytes()
            got = subprocess.run(["mtype", "-i", I, f"::/SDCOPY/{name}"], capture_output=True).stdout
            same = hashlib.md5(orig).digest() == hashlib.md5(got).digest()
            ok &= same
            print(f"{name}: {len(orig)} bytes, copy from the card {'identical' if same else 'DIFFERENT (%d bytes)' % len(got)}")
        expl = subprocess.run(["mtype", "-i", I, "::/WINDOWS/EXPLORER.EXE"], capture_output=True).stdout
        back = subprocess.run(["mtype", "-i", f"{W / 'sd.img'}@@1M", "::/EXPL.EXE"], capture_output=True).stdout
        same = len(expl) > 0 and expl == back
        ok &= same
        print(f"EXPLORER.EXE written to the card: {'identical' if same else 'DIFFERENT'}")
        fsck = subprocess.run(["sh", "-c", f"dd if={W / 'sd.img'} bs=1M skip=1 status=none of={W / 'part.img'} && "
                              f"fsck.fat -n {W / 'part.img'}; rm -f {W / 'part.img'}"], capture_output=True, text=True)
        print("fsck.fat:", fsck.stdout.strip().splitlines()[-1] if fsck.stdout else fsck.stderr)
        print("PASS" if ok else "FAIL")


if __name__ == "__main__":
    main()

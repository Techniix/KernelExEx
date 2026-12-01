#!/usr/bin/env python3
"""The E6510 case in QEMU: Windows 98 starts from a disk on an AHCI controller (through
the BIOS, MS-DOS compatibility mode) and met that controller before KernelExEx, without
a driver (problem 28). Setup's "boot disk through the AHCI driver" runs
kexinfo /reinstall /ahci; at the next start Windows meets the controller as new, installs
kexahci from our INF, and from then on the boot disk runs through kexahci.

  1 meet   : start from the AHCI disk without our driver; the New Hardware wizard ends
             without a driver (problem 28)
  2 forget : kexahci where setup puts it; kexinfo /reinstall /ahci at log-on (RunOnce),
             then restart
  3 install: the wizard installs kexahci for the "new" controller; restart
  4 check  : start again; kexahci (debugcon build) reads and writes the boot disk

usage: ahciboot.py [--mpd FILE]   (default: /tmp/kexstor-dbg/kexahci.mpd, a --debugcon
build). Work in /tmp/ahciboot."""
import os
import re
import subprocess
import sys
import time
from pathlib import Path

ROOT = Path(__file__).resolve().parents[2]
sys.path.insert(0, str(ROOT / "tests" / "bench"))
from drvtest import Vm  # noqa: E402

W = Path("/tmp/ahciboot")
D = W / "disk.img"
I = f"{D}@@32256"
SOCK = str(W / "mon.sock")
VM = Path("/home/claude/vm")
LOG = W / "debug.log"


def mt(*a):
    subprocess.run(list(a), check=True, capture_output=True)


def qemu():
    return subprocess.Popen(
        ["qemu-system-i386", "-M", "pc", "-cpu", "pentium2", "-m", "256", "-rtc", "base=localtime",
         "-device", "ahci,id=ahci,addr=05.0", "-drive", f"id=d0,file={D},format=raw,if=none",
         "-device", "ide-hd,drive=d0,bus=ahci.0", "-nic", "user,model=pcnet",
         "-cdrom", "/home/claude/w98/ko_win98_se_oem.iso", "-boot", "c", "-vga", "cirrus", "-display", "none",
         "-chardev", f"file,id=dbg,path={LOG},append=on", "-device", "isa-debugcon,iobase=0xe9,chardev=dbg",
         "-monitor", f"unix:{SOCK},server,nowait"],
        stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL, start_new_session=True)


def stop(q):
    q.kill()
    q.wait()
    subprocess.run([sys.executable, str(VM / "fatclean.py"), str(D), "32256"], capture_output=True)


def boot(tag, wait=150):
    q = qemu()
    time.sleep(2)
    if q.poll() is not None:
        raise SystemExit("QEMU did not start")
    vm = Vm(SOCK)
    for _ in range(30):
        time.sleep(2)
        vm.cmd("screendump /tmp/bt.ppm")
        if subprocess.run([sys.executable, str(VM / "ismenu.py")], capture_output=True).returncode == 0:
            vm.key("1", 0.5)
            vm.key("ret", 1)
            break
    time.sleep(wait)
    shot(vm, f"{tag}0")
    return q, vm


def shot(vm, name):
    vm.cmd(f"screendump {W / name}.ppm")
    time.sleep(1.5)


def wizard(vm, tag):
    for i in range(5):     # Next, Next (search), ..., Finish
        vm.key("ret", 15)
        shot(vm, f"{tag}{i + 1}")
    vm.key("y", 60)        # restart, if asked


def autoexec_add(lines):
    ae = subprocess.run(["mtype", "-i", I, "::/AUTOEXEC.BAT"], capture_output=True).stdout
    (W / "ae.bat").write_bytes(ae.rstrip(b"\r\n\x1a") + b"\r\n" + lines)
    mt("mcopy", "-o", "-i", I, str(W / "ae.bat"), "::/AUTOEXEC.BAT")


def main():
    mpd = Path(sys.argv[sys.argv.index("--mpd") + 1]) if "--mpd" in sys.argv else Path("/tmp/kexstor-dbg/kexahci.mpd")
    W.mkdir(exist_ok=True)
    LOG.unlink(missing_ok=True)
    subprocess.run(["cp", "--sparse=always", os.environ.get("VM_BASE", str(VM / "settled-cirrus-pcnet.img")), str(D)],
                   check=True)
    print("1 meet: the AHCI controller without a driver")
    q, vm = boot("m")
    wizard(vm, "m")
    stop(q)

    print("2 forget: kexahci where setup puts it, kexinfo /reinstall /ahci")
    sys.path.insert(0, str(ROOT / "toolchain"))
    import infother
    st = W / "stage"
    (st / "drv").mkdir(parents=True, exist_ok=True)
    subprocess.run(["cp", str(mpd), str(st / "drv" / "kexahci.mpd")], check=True)
    subprocess.run(["cp", str(ROOT / "drivers/storage/ahci/kexahci.inf"), str(st / "drv" / "kexahci.inf")], check=True)
    infother.process(st / "drv" / "kexahci.inf", st, st / "infother")
    mt("mcopy", "-o", "-i", I, str(mpd), "::/WINDOWS/SYSTEM/IOSUBSYS/KEXAHCI.MPD")
    mt("mcopy", "-o", "-i", I, str(st / "infother" / "kexahci.inf"), "::/WINDOWS/INF/KernelExExkexahci.inf")
    for f in ("DRVIDX.BIN", "DRVDATA.BIN"):
        subprocess.run(["mdel", "-i", I, f"::/WINDOWS/INF/{f}"], capture_output=True)
    mt("mcopy", "-o", "-i", I, "/home/claude/build/core/kexinfo.exe", "::/KEXINFO.EXE")
    (W / "re.bat").write_bytes(b"@C:\\KEXINFO.EXE /reinstall /ahci\r\n"
                               b"@C:\\WINDOWS\\RUNDLL32.EXE SHELL32.DLL,SHExitWindowsEx 2\r\n")
    mt("mcopy", "-o", "-i", I, str(W / "re.bat"), "::/RE.BAT")
    (W / "r.reg").write_bytes(b'REGEDIT4\r\n\r\n[HKEY_LOCAL_MACHINE\\Software\\Microsoft\\Windows\\CurrentVersion\\RunOnce]'
                              b'\r\n"KexRe"="C:\\\\RE.BAT"\r\n')
    mt("mcopy", "-o", "-i", I, str(W / "r.reg"), "::/R.REG")
    autoexec_add(b"IF EXIST C:\\R.REG C:\\WINDOWS\\REGEDIT.EXE /L:C:\\WINDOWS\\SYSTEM.DAT /R:C:\\WINDOWS\\USER.DAT C:\\R.REG\r\n"
                 b"IF EXIST C:\\R.REG DEL C:\\R.REG\r\n")
    q, vm = boot("f", wait=200)   # kexinfo, then Windows restarts by itself
    shot(vm, "f1")
    stop(q)
    rep = subprocess.run(["mtype", "-i", I, "::/KEXINFO.TXT"], capture_output=True).stdout.decode("latin-1")
    m = re.search(r"== Devices set up again.*?device\(s\)", rep, re.S)
    print(m.group(0) if m else "(no reinstall section in KEXINFO.TXT)")

    print("3 install: the wizard installs kexahci")
    q, vm = boot("i")
    wizard(vm, "i")
    stop(q)

    print("4 check: the boot disk through kexahci")
    n0 = LOG.stat().st_size if LOG.exists() else 0
    q, vm = boot("c")
    shot(vm, "end")
    stop(q)
    text = LOG.read_bytes()[n0:].decode("latin-1", "replace") if LOG.exists() else ""
    print("\n".join(text.splitlines()[-15:]))
    ok = re.search(r"kexahci", text) is not None
    print("PASS" if ok else "FAIL: no kexahci output in the last start")


if __name__ == "__main__":
    main()

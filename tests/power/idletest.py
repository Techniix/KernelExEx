#!/usr/bin/env python3
"""kexidle in QEMU: with KEXIDLE.VXD + kexidle.exe (Run key) the emulated CPU halts when
Windows is idle, so QEMU's host CPU use at the idle desktop drops well below 100%.

usage: idletest.py [--none]   (--none: the same without kexidle, for comparison)
Prints QEMU's CPU use over 30 s at the desktop; PASS below 30% (2026-11-30: 10% with
kexidle, 48% without). Work in /tmp/idletest."""
import os
import subprocess
import sys
import time
from pathlib import Path

ROOT = Path(__file__).resolve().parents[2]
sys.path.insert(0, str(ROOT / "tests" / "bench"))
from drvtest import Vm  # noqa: E402

W = Path("/tmp/idletest")
D = W / "disk.img"
I = f"{D}@@32256"
SOCK = str(W / "mon.sock")
VM = Path("/home/claude/vm")
CORE = Path("/home/claude/build/core")


def mt(*a):
    subprocess.run(list(a), check=True, capture_output=True)


def cpu_ticks(pid):
    f = open(f"/proc/{pid}/stat").read().rsplit(")", 1)[1].split()
    return int(f[11]) + int(f[12])


def main():
    none = "--none" in sys.argv
    W.mkdir(exist_ok=True)
    subprocess.run(["cp", "--sparse=always", os.environ.get("VM_BASE", str(VM / "settled-cirrus-pcnet.img")), str(D)],
                   check=True)
    if not none:
        mt("mcopy", "-o", "-i", I, str(CORE / "KEXIDLE.VXD"), "::/WINDOWS/SYSTEM/KEXIDLE.VXD")
        mt("mcopy", "-o", "-i", I, str(CORE / "kexidle.exe"), "::/WINDOWS/KEXIDLE.EXE")
        (W / "r.reg").write_bytes(b'REGEDIT4\r\n\r\n[HKEY_LOCAL_MACHINE\\Software\\Microsoft\\Windows\\CurrentVersion\\Run]\r\n'
                                  b'"KexIdle"="C:\\\\WINDOWS\\\\KEXIDLE.EXE"\r\n')
        mt("mcopy", "-o", "-i", I, str(W / "r.reg"), "::/R.REG")
        ae = subprocess.run(["mtype", "-i", I, "::/AUTOEXEC.BAT"], capture_output=True).stdout
        (W / "ae.bat").write_bytes(ae.rstrip(b"\r\n\x1a") + b"\r\nIF EXIST C:\\R.REG C:\\WINDOWS\\REGEDIT.EXE "
                                   b"/L:C:\\WINDOWS\\SYSTEM.DAT /R:C:\\WINDOWS\\USER.DAT C:\\R.REG\r\n"
                                   b"IF EXIST C:\\R.REG DEL C:\\R.REG\r\n")
        mt("mcopy", "-o", "-i", I, str(W / "ae.bat"), "::/AUTOEXEC.BAT")
    q = subprocess.Popen(["qemu-system-i386", "-M", "pc", "-cpu", "pentium2", "-m", "256", "-rtc", "base=localtime",
                          "-drive", f"file={D},format=raw,if=ide,index=0", "-nic", "user,model=pcnet",
                          "-cdrom", "/home/claude/w98/ko_win98_se_oem.iso", "-boot", "c", "-vga", "cirrus",
                          "-display", "none", "-monitor", f"unix:{SOCK},server,nowait"],
                         stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL, start_new_session=True)
    time.sleep(2)
    vm = Vm(SOCK)
    for _ in range(30):
        time.sleep(2)
        vm.cmd("screendump /tmp/bt.ppm")
        if subprocess.run([sys.executable, str(VM / "ismenu.py")], capture_output=True).returncode == 0:
            vm.key("1", 0.5)
            vm.key("ret", 1)
            break
    time.sleep(150)
    vm.key("ret", 30)
    t0, c0 = time.time(), cpu_ticks(q.pid)
    time.sleep(30)
    use = (cpu_ticks(q.pid) - c0) / os.sysconf("SC_CLK_TCK") / (time.time() - t0) * 100
    vm.cmd(f"screendump {W / 'end.ppm'}")
    time.sleep(1)
    q.kill()
    q.wait()
    D.unlink(missing_ok=True)
    print(f"QEMU CPU use at the idle desktop: {use:.0f}%")
    print(("PASS" if use < 30 else "FAIL") if not none else "(comparison)")


if __name__ == "__main__":
    main()

#!/usr/bin/env python3
"""kexinfo's graphics sections in QEMU (-vga std at 00:02.0 stands in for Intel
graphics with /intelforce): KEXDIAG.VXD loads and reads, KEXVBE.COM lists the
VESA modes, the video BIOS is saved, and kexinfo finishes. Work in /tmp/gfxtest.

usage: gfxtest.py   (QEMU=... for another QEMU)"""
import os
import subprocess
import sys
import time
from pathlib import Path

ROOT = Path(__file__).resolve().parents[2]
sys.path.insert(0, str(ROOT / "tests" / "bench"))
from drvtest import Vm  # noqa: E402

W = Path("/tmp/gfxtest")
D = W / "disk.img"
I = f"{D}@@32256"
SOCK = str(W / "mon.sock")
VM = Path("/home/claude/vm")
CORE = Path("/home/claude/build/core")


def mt(*a):
    subprocess.run(list(a), check=True, capture_output=True)


def main():
    W.mkdir(exist_ok=True)
    subprocess.run(["cp", str(VM / "net-pci.img"), str(D)], check=True)
    subprocess.run(["mmd", "-i", I, "::/KEXT"], capture_output=True)
    mt("mcopy", "-o", "-i", I, str(CORE / "kexinfo.exe"), "::/KEXT/KEXINFO.EXE")
    mt("mcopy", "-o", "-i", I, str(CORE / "KEXVBE.COM"), "::/KEXT/KEXVBE.COM")
    mt("mcopy", "-o", "-i", I, str(CORE / "KEXDIAG.VXD"), "::/WINDOWS/SYSTEM/KEXDIAG.VXD")
    # the bench's hardware: the base image was installed with it (with -nodefaults and
    # no network card it stops with a fatal exception 06 at start-up)
    args = [os.environ.get("QEMU", "qemu-system-i386"), "-M", "pc", "-cpu", "pentium2", "-nic", "user,model=pcnet",
            "-m", "256", "-rtc", "base=localtime", "-drive", f"file={D},format=raw,if=ide,index=0",
            "-boot", "c", "-vga", os.environ.get("VGA", "std"), "-display", "none",
            "-monitor", f"unix:{SOCK},server,nowait"]
    for attempt in range(3):
        q = subprocess.Popen(args, stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL, start_new_session=True)
        vm = Vm(SOCK)
        # after a power cycle the start-up menu offers Safe mode: Normal
        for _ in range(30):
            time.sleep(2)
            vm.cmd("screendump /tmp/bt.ppm")
            if subprocess.run([sys.executable, str(VM / "ismenu.py")], capture_output=True).returncode == 0:
                vm.key("1", 0.5)
                vm.key("ret", 1)
                break
        time.sleep(int(os.environ.get("BOOT_WAIT", "100")))
        e = [vm.eip() or 0 for _ in range(3) if not time.sleep(0.5)]
        if not all(0xC0053B00 <= x < 0xC0053C00 for x in e):
            break
        print("first-start hang: power cycle")
        q.kill()
        q.wait()
        subprocess.run([sys.executable, str(VM / "fatclean.py"), str(D), "32256"], capture_output=True)
    vm.key("n", 5)      # "restart to finish setting up new hardware?": no
    vm.key("ret", 20)   # log-on, if any
    vm.key("ctrl-esc", 2)
    vm.key("r", 3)
    vm.type("C:\\KEXT\\KEXINFO.EXE /q " + os.environ.get("KEXINFO_ARGS", "/intelforce"))
    vm.key("ret", 60)
    vm.cmd(f"screendump {W / 'end.ppm'}")
    q.kill()
    q.wait()
    subprocess.run([sys.executable, str(VM / "fatclean.py"), str(D), "32256"], capture_output=True)
    rep = subprocess.run(["mtype", "-i", I, "::/KEXINFO.TXT"], capture_output=True).stdout.decode("cp1252", "replace")
    a = rep.find("== Intel graphics")
    print(rep[a:rep.find("== KernelExEx driver")] if a >= 0 else "no Intel graphics section\n" + rep[-1500:])
    for f in ("KEXVBIOS.BIN", "KEXVBE.TXT"):
        r = subprocess.run(["mdir", "-b", "-i", I, f"::/{f}"], capture_output=True, text=True)
        print(f, "saved" if r.returncode == 0 else "missing")


if __name__ == "__main__":
    main()

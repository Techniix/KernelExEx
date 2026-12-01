#!/usr/bin/env python3
"""kextouch in QEMU (its PS/2 mouse: kextouch's wheel-mouse mode), and a DOS program
that calls the BIOS pointing-device interface (INT 15h AX=C201h reset, C202h rate,
C200h enable) the way DOS mouse drivers do. kextouch answers those calls itself;
without that, the BIOS reset would stop the mouse's reports under Windows.

PASS: the pointer moves before and after the DOS program (before the fix the DOS
program ended in fatal exception 0E in SHELL). --msmouse: the same with Windows' own
MSMOUSE.VXD; PLAIN=1: a DOS program without the BIOS calls; GDB=script: QEMU -s and
gdb -batch -x script while the DOS program runs.

usage: int15test.py [--vxd FILE]   (default /home/claude/build/core/KEXTOUCH.VXD)
Work in /tmp/int15test. Needs nasm."""
import os
import subprocess
import sys
import time
from pathlib import Path

ROOT = Path(__file__).resolve().parents[2]
sys.path.insert(0, str(ROOT / "tests" / "bench"))
from drvtest import Vm  # noqa: E402

W = Path("/tmp/int15test")
D = W / "disk.img"
I = f"{D}@@32256"
SOCK = str(W / "mon.sock")
VM = Path("/home/claude/vm")
DOSPROG = """org 100h
    mov ax, 0C201h
    int 15h
    mov ax, 0C202h
    mov bh, 5
    int 15h
    mov ax, 0C200h
    mov bh, 1
    int 15h
    mov ax, 4C00h
    int 21h
"""


def mt(*a):
    subprocess.run(list(a), check=True, capture_output=True)


def qemu():
    # the image's own Cirrus card, its PCnet NIC and the CD (it starts reliably so)
    return subprocess.Popen(["qemu-system-i386", "-M", "pc", "-cpu", "pentium2", "-m", "256",
                             "-rtc", "base=localtime", "-drive", f"file={D},format=raw,if=ide,index=0",
                             "-nic", "user,model=pcnet", "-cdrom", "/home/claude/w98/ko_win98_se_oem.iso",
                             "-boot", "c", "-vga", "cirrus", "-display", "none",
                             "-monitor", f"unix:{SOCK},server,nowait", "-debugcon", f"file:{W / 'e9.log'}"]
                            + (["-s"] if os.environ.get("GDB") else []),
                            stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL, start_new_session=True)


def stop(q):
    q.kill()
    q.wait()
    subprocess.run([sys.executable, str(VM / "fatclean.py"), str(D), "32256"], capture_output=True)


def shot(vm, name):
    from PIL import Image
    vm.cmd(f"screendump {W / name}.ppm")
    time.sleep(1.5)
    return Image.open(W / f"{name}.ppm").convert("RGB")


def moved(vm, tag, dx, dy):
    """the screen changes when the pointer is moved (only the pointer moves)"""
    from PIL import ImageChops
    a = shot(vm, f"{tag}a")
    for _ in range(5):
        vm.cmd(f"mouse_move {dx // 5} {dy // 5}")
        time.sleep(0.3)
    time.sleep(1)
    b = shot(vm, f"{tag}b")
    box = ImageChops.difference(a, b).getbbox()
    print(f"{tag}: pointer move -> screen change {box}")
    return box is not None


def main():
    vxd = Path(sys.argv[sys.argv.index("--vxd") + 1]) if "--vxd" in sys.argv else Path("/home/claude/build/core/KEXTOUCH.VXD")
    W.mkdir(exist_ok=True)
    # net-pci.img started once on this machine until Windows had set up all its new
    # hardware (Cirrus, PCnet, CD drive): /home/claude/vm/settled-cirrus-pcnet.img
    subprocess.run(["cp", "--sparse=always", os.environ.get("VM_BASE", str(VM / "settled-cirrus-pcnet.img")), str(D)],
                   check=True)
    # PLAIN=1: a DOS program that only exits (is it the DOS box or the BIOS calls?)
    (W / "t15.asm").write_text("org 100h\n    mov ax, 4C00h\n    int 21h\n" if os.environ.get("PLAIN") else DOSPROG)
    subprocess.run(["nasm", "-f", "bin", "-o", str(W / "T15.COM"), str(W / "t15.asm")], check=True)
    mt("mcopy", "-o", "-i", I, str(W / "T15.COM"), "::/T15.COM")
    ms = "--msmouse" in sys.argv     # the comparison: Windows' own mouse driver
    mt("mcopy", "-o", "-i", I, str(vxd), "::/WINDOWS/SYSTEM/KEXTOUCH.VXD")
    # as kextouch.inf sets it up: the mouse devnode's MouseDriver, VMOUSE alone in [386Enh]
    (W / "t.reg").write_bytes(b'REGEDIT4\r\n\r\n[HKEY_LOCAL_MACHINE\\System\\CurrentControlSet\\Services\\Class\\Mouse\\0000]\r\n'
                              b'"MouseDriver"="%s"\r\n' % (b"msmouse.vxd" if ms else b"kextouch.vxd"))
    mt("mcopy", "-o", "-i", I, str(W / "t.reg"), "::/T.REG")
    ae = subprocess.run(["mtype", "-i", I, "::/AUTOEXEC.BAT"], capture_output=True).stdout
    (W / "ae.bat").write_bytes(ae.rstrip(b"\r\n\x1a") + b"\r\nC:\\WINDOWS\\REGEDIT.EXE /L:C:\\WINDOWS\\SYSTEM.DAT "
                               b"/R:C:\\WINDOWS\\USER.DAT C:\\T.REG\r\n")
    mt("mcopy", "-o", "-i", I, str(W / "ae.bat"), "::/AUTOEXEC.BAT")
    ini = subprocess.run(["mtype", "-i", I, "::/WINDOWS/SYSTEM.INI"], capture_output=True).stdout
    if not os.environ.get("KEEPINI"):
        ini = ini.replace(b"mouse=*vmouse, msmouse.vxd", b"mouse=*vmouse")
    if ms or os.environ.get("KEEPINI"):
        ini = ini.replace(b"mouse=*vmouse\r", b"mouse=*vmouse, msmouse.vxd\r")
    (W / "system.ini").write_bytes(ini)
    mt("mcopy", "-o", "-i", I, str(W / "system.ini"), "::/WINDOWS/SYSTEM.INI")
    boot_and_check()


def boot_and_check():
    q = qemu()
    time.sleep(2)
    vm = Vm(SOCK)
    for _ in range(30):
        time.sleep(2)
        vm.cmd("screendump /tmp/bt.ppm")
        if subprocess.run([sys.executable, str(VM / "ismenu.py")], capture_output=True).returncode == 0:
            vm.key("1", 0.5)
            vm.key("ret", 1)
            break
    time.sleep(110)
    for _ in range(3):           # log-on box, the "restart for new hardware?" question: no
        vm.key("ret", 4)
        vm.key("n", 4)
    ok1 = moved(vm, "before", 100, 60)
    if os.environ.get("GDB"):   # GDB=script: gdb runs it against QEMU's gdbstub meanwhile
        g = subprocess.Popen(["gdb", "-batch", "-x", os.environ["GDB"]], stdout=open(W / "gdb.txt", "w"),
                             stderr=subprocess.STDOUT)
        time.sleep(5)
    vm.key("ctrl-esc", 2)
    vm.key("r", 3)
    vm.type("C:\\T15.COM")
    vm.key("ret", 15)
    shot(vm, "dos")
    if os.environ.get("GDB"):
        try:
            g.wait(30)
        except subprocess.TimeoutExpired:
            g.kill()
    ok2 = moved(vm, "after", -100, -60)
    stop(q)
    print("PASS" if ok1 and ok2 else "FAIL")


if __name__ == "__main__":
    main()

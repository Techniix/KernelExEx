#!/usr/bin/env python3
r"""vesamini (kexvesa.inf) in QEMU on the standard VGA (Bochs VBE): installed the
way setup does it (INF and files in the INF folder, driver index removed), the
display comes up in the INF's default mode (800x600) after the restart.

The base image was installed on the Cirrus VGA, so the standard VGA is a new
device at its first start. A test copy of the INF lists QEMU's 1234:1111 (the
real INF matches it only by class, as Windows' own VGA driver does).

usage: [VGADEV=ilk] [RES=WxH] [DUMPVRAM=1] vesatest.py [--winvbe] [--drv DIR]   (DIR with vesamini.drv/.vxd, default /tmp/vesabuild;
       with --winvbe WINVBE's Windows 9x files and WINVBE.INF, default /tmp/winvbe)
VGADEV=ilk: on ilk-vga (tests/display/ilk-vga.patch on QEMU, binary in $QEMU, default
/tmp/qemu-new), an Intel Ironlake look-alike with a 1366x768 panel the BIOS has no mode
for: RES=1366x768 then checks WINVBE's Intel native mode (drv/intel.c).
D3DTEST=1 (with --winvbe): Wine9x (toolchain/build_wine9x.sh, in $WINE9X, default
/home/claude/build/wine9x) as the KernelExEx component installs it, and
tests/display/d3dtest.c started from the Run key: Direct3D 9 through Wine9x and
WINVBE's OpenGL must draw (C:\D3D9.TXT, a red frame with a green triangle).
Work in /tmp/vesatest."""
import os
import subprocess
import sys
import time
from pathlib import Path

ROOT = Path(__file__).resolve().parents[2]
sys.path.insert(0, str(ROOT / "tests" / "bench"))
from drvtest import Vm  # noqa: E402

W = Path("/tmp/vesatest")
D = W / "disk.img"
I = f"{D}@@32256"
SOCK = str(W / "mon.sock")
VM = Path("/home/claude/vm")


def mt(*a):
    subprocess.run(list(a), check=True, capture_output=True)


def ilk_rom():
    """SeaVGABIOS (QEMU's standard VGA BIOS) with ilk-vga's PCI ID, else SeaBIOS
    does not run it"""
    out = Path("/tmp/ilkrom/vgabios-ilk.bin")
    if out.is_file():
        return
    import struct
    d = bytearray(Path("/usr/share/seabios/vgabios-stdvga.bin").read_bytes())
    p = struct.unpack_from("<H", d, 0x18)[0]
    assert d[p:p + 4] == b"PCIR"
    struct.pack_into("<HH", d, p + 4, 0x8086, 0x0046)
    n = d[2] * 512
    d[n - 1] = 0
    d[n - 1] = -sum(d[:n]) & 0xFF
    out.parent.mkdir(exist_ok=True)
    out.write_bytes(d)


def qemu():
    ilk = os.environ.get("VGADEV") == "ilk"
    # ilk-vga: an Intel Ironlake (8086:0046) look-alike with a 1366x768 LVDS panel,
    # tests/display/ilk-vga.patch on QEMU; its ROM is SeaVGABIOS with that PCI ID
    if ilk:
        ilk_rom()
    exe = [os.environ.get("QEMU", "/tmp/qemu-new"), "-L", "/tmp/ilkrom"] if ilk else ["qemu-system-i386"]
    pw, ph = os.environ.get("PANEL", "1366x768").split("x")
    vga = ["-vga", "none", "-device", f"ilk-vga,addr=02.0,panel-w={pw},panel-h={ph}"] if ilk else ["-vga", "std"]
    # the NIC where it is with -vga std (03.0): with -vga none it would take 02.0
    # (the image needs it; the minimal QEMU build has no user networking)
    nic = ["-nic", "none", "-device", "pcnet,addr=03.0"] if ilk else ["-nic", "user,model=pcnet"]
    return subprocess.Popen(exe + ["-M", "pc", "-cpu", "pentium2", ] + nic + [
                             "-m", "256", "-rtc", "base=localtime", "-drive", f"file={D},format=raw,if=ide,index=0",
                             "-cdrom", "/home/claude/w98/ko_win98_se_oem.iso",
                             "-boot", "c"] + vga + ["-display", "none", "-monitor", f"unix:{SOCK},server,nowait",
                             # a debug build (DBGPRINT=1) logs to COM1
                             "-serial", f"file:{W / 'com1.log'}", "-debugcon", f"file:{W / 'e9.log'}"],
                            stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL, start_new_session=True)


def stop(q):
    q.kill()
    q.wait()
    subprocess.run([sys.executable, str(VM / "fatclean.py"), str(D), "32256"], capture_output=True)


def shot(vm, name):
    vm.cmd(f"screendump {W / name}.ppm")
    time.sleep(1)
    from PIL import Image
    return Image.open(W / f"{name}.ppm")


def boot():
    """to the desktop, power cycling QEMU's first-start hang"""
    for _ in range(3):
        q = qemu()
        time.sleep(1)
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
        time.sleep(100)
        e = [vm.eip() or 0 for _ in range(3) if not time.sleep(0.5)]
        if not all(0xC0053B00 <= x < 0xC0053C00 for x in e):
            return q, vm
        print("first-start hang: power cycle")
        stop(q)
    raise SystemExit("Windows did not start")


WINVBE_SYS = ("winvbe.drv", "winvbe.386", "915patch.vxd", "wvbdd32.dll", "wvbgl32.dll", "wvbglx.dll", "wvbgls.dll")
WINVBE_WIN = ("winvbecf.exe", "wvbpower.scr")


def install_vesamini(drv):
    inf = Path("/home/claude/build/installer/stage/infother/kexvesa.inf").read_bytes()
    inf = inf.replace(b"%VESAPCI.DeviceDesc%=VESA, PCI\\CC_0300",
                      b"%VESAPCI.DeviceDesc%=VESA, PCI\\VEN_1234&DEV_1111\r\n%VESAPCI.DeviceDesc%=VESA, PCI\\CC_0300")
    (W / "kexvesa.inf").write_bytes(inf)
    mt("mcopy", "-o", "-i", I, str(W / "kexvesa.inf"), "::/WINDOWS/INF/KernelExExkexvesa.inf")
    for f in ("vesamini.drv", "vesamini.vxd"):
        mt("mcopy", "-o", "-i", I, str(drv / f), f"::/WINDOWS/SYSTEM/{f.upper()}")


def install_winvbe(drv):
    """WINVBE (ages2001, GPLv3) as setup would ship it: its INF without CopyFiles"""
    inf = (drv / "WINVBE.INF").read_bytes()
    inf = inf.replace(b"CopyFiles=WINVBE.Copy, WINVBE.CopyCF\r\n", b"")
    inf = inf.replace(b"%WINVBE.DeviceDesc%=WINVBE.Install, PCI\\CC_0300",
                      b"%WINVBE.DeviceDesc%=WINVBE.Install, PCI\\VEN_1234&DEV_1111\r\n"
                      b"%WINVBE.DeviceDesc%=WINVBE.Install, PCI\\CC_0300")
    assert b"CopyFiles" not in inf.split(b"[WINVBE.Install]")[1].split(b"[")[0]
    (W / "winvbe.inf").write_bytes(inf)
    mt("mcopy", "-o", "-i", I, str(W / "winvbe.inf"), "::/WINDOWS/INF/KernelExExwinvbe.inf")
    for f in WINVBE_SYS:
        mt("mcopy", "-o", "-i", I, str(drv / f.upper()), f"::/WINDOWS/SYSTEM/{f.upper()}")
    for f in WINVBE_WIN:
        mt("mcopy", "-o", "-i", I, str(drv / f.upper()), f"::/WINDOWS/{f.upper()}")


WINE9X = Path(os.environ.get("WINE9X", "/home/claude/build/wine9x"))


def install_wine9x():
    """the files where the installer's Wine9x section puts them (no DirectX 9 runtime on
    this image: the switcher then has only Wine), and d3dtest.exe in the Run key"""
    for f in ("wined3d.dll", "wined8.dll", "wined9.dll", "winedd.dll"):
        mt("mcopy", "-o", "-i", I, str(WINE9X / f), f"::/WINDOWS/SYSTEM/{f.upper()}")
    # KnownDLLs: "d3d9.dll" is our kexd3d9.dll whatever DirectX puts in d3d9.dll (here
    # a decoy, tests/display/d3ddecoy.c, standing in for Microsoft's)
    decoy = W / "decoy.dll"
    subprocess.run(["i686-w64-mingw32-gcc", "-shared", "-O2", "-o", str(decoy),
                    str(ROOT / "tests" / "display" / "d3ddecoy.c"), "-Wl,--kill-at"], check=True)
    for n in "89":
        mt("mcopy", "-o", "-i", I, str(WINE9X / f"d3d{n}_98.dll"), f"::/WINDOWS/SYSTEM/KEXD3D{n}.DLL")
        if not os.environ.get("NODX"):   # NODX=1: no DirectX runtime at all
            mt("mcopy", "-o", "-i", I, str(decoy), f"::/WINDOWS/SYSTEM/D3D{n}.DLL")
    exe = W / "d3dtest.exe"
    subprocess.run(["i686-w64-mingw32-gcc", "-O2", "-mwindows", "-o", str(exe),
                    str(ROOT / "tests" / "display" / "d3dtest.c"), "-ld3d9"], check=True)
    mt("mcopy", "-o", "-i", I, str(exe), "::/D3DTEST.EXE")
    with open(W / "res.reg", "ab") as f:
        f.write(b'\r\n[HKEY_LOCAL_MACHINE\\Software\\Microsoft\\Windows\\CurrentVersion\\Run]\r\n'
                b'"d3dtest"="C:\\\\D3DTEST.EXE"\r\n'
                b'\r\n[HKEY_LOCAL_MACHINE\\System\\CurrentControlSet\\Control\\SessionManager\\KnownDLLs]\r\n'
                b'"D3D8"="kexd3d8.dll"\r\n"D3D9"="kexd3d9.dll"\r\n')


def d3d_result(q, vm):
    # the monitor, new on WINVBE (Plug and Play monitor): its wizard comes before the Run key
    for i in range(5):
        shot(vm, f"w{i}")
        vm.key("ret", 15)
    time.sleep(90)   # Mesa's software rasteriser on an emulated CPU
    im = shot(vm, "d3d").convert("RGB")
    stop(q)
    log = subprocess.run(["mtype", "-i", I, "::/D3D9.TXT"], capture_output=True).stdout.decode("latin-1")
    print(log)
    for f in ("D9SWITCH.LOG",):
        print(subprocess.run(["mtype", "-i", I, f"::/{f}"], capture_output=True).stdout.decode("latin-1")[:2000])
    # d3dtest reads back its own render target (other windows may cover it on screen)
    import re
    m = re.search(r"format (\d+): pixel \(10,10\) ([0-9a-f]+), \(160,150\) ([0-9a-f]+)", log)
    want = {22: (0xFF0000, 0x00FF00), 21: (0xFF0000, 0x00FF00), 23: (0xF800, 0x07E0), 24: (0x7C00, 0x03E0)}
    ok = bool(m) and "frames ok" in log and "kexd3d9.dll loaded" in log and ("(decoy)" in log or bool(os.environ.get("NODX"))) and want.get(int(m.group(1))) == (
        int(m.group(2), 16) & 0xFFFFFF, int(m.group(3), 16) & 0xFFFFFF)
    print("PASS" if ok else "FAIL")


def main():
    winvbe = "--winvbe" in sys.argv
    dflt = "/tmp/winvbe" if winvbe else "/tmp/vesabuild"
    drv = Path(sys.argv[sys.argv.index("--drv") + 1]) if "--drv" in sys.argv else Path(dflt)
    W.mkdir(exist_ok=True)
    subprocess.run(["cp", str(VM / "net-pci.img"), str(D)], check=True)
    # as setup installs it: the INF from toolchain/infother.py (no file copying) in the
    # INF folder, the files already where the INF would have put them (SYSTEM)
    (install_winvbe if winvbe else install_vesamini)(drv)
    for f in ("DRVIDX.BIN", "DRVDATA.BIN"):
        subprocess.run(["mdel", "-i", I, f"::/WINDOWS/INF/{f}"], capture_output=True)

    # first start on the standard VGA: Windows finds it and our driver for it
    q, vm = boot()
    for i in range(6):
        shot(vm, f"a{i}")
        vm.key("ret", 15)   # log-on; wizard pages if any; "restart now?": yes
    vm.key("y", 90)
    stop(q)
    # Windows keeps the Cirrus driver's 640x480x8 in Config\0001\Display\Settings:
    # ask for 800x600x16, which only a working vesamini can give on this card
    rw, rh = (int(x) for x in os.environ.get("RES", "800x600").split("x"))
    (W / "res.reg").write_bytes(b'REGEDIT4\r\n\r\n[HKEY_LOCAL_MACHINE\\Config\\0001\\Display\\Settings]\r\n'
                                b'"Resolution"="%d,%d"\r\n"BitsPerPixel"="16"\r\n' % (rw, rh))
    if winvbe:   # WINVBE's log to port E9h (QEMU -debugcon)
        ini = subprocess.run(["mtype", "-i", I, "::/WINDOWS/SYSTEM.INI"], capture_output=True).stdout
        (W / "system.ini").write_bytes(ini.rstrip(b"\r\n\x1a") + b"\r\n\r\n[WINVBE]\r\nDebug=1\r\n")
        mt("mcopy", "-o", "-i", I, str(W / "system.ini"), "::/WINDOWS/SYSTEM.INI")
    if os.environ.get("D3DTEST"):
        install_wine9x()
    mt("mcopy", "-o", "-i", I, str(W / "res.reg"), "::/RES.REG")
    ae = subprocess.run(["mtype", "-i", I, "::/AUTOEXEC.BAT"], capture_output=True).stdout
    # the image was installed on a Cirrus card: its detected (root) devnode stays, the VDD
    # picks it as the display and its miniVDD fails without the card; remove it, as a
    # machine that never had that card
    rg = b"C:\\WINDOWS\\REGEDIT.EXE /L:C:\\WINDOWS\\SYSTEM.DAT /R:C:\\WINDOWS\\USER.DAT "
    (W / "ae.bat").write_bytes(ae + rg + b"C:\\RES.REG\r\n" + rg + b"/D HKEY_LOCAL_MACHINE\\Enum\\Root\\*PNP0905\r\n")
    mt("mcopy", "-o", "-i", I, str(W / "ae.bat"), "::/AUTOEXEC.BAT")
    # with the driver
    q, vm = boot()
    vm.key("ret", 30)
    im = shot(vm, "end")
    if os.environ.get("D3DTEST"):
        return d3d_result(q, vm)
    if os.environ.get("DUMPVRAM"):   # the frame buffer as the driver wrote it (ilk-vga: BAR0)
        import socket
        m = socket.socket(socket.AF_UNIX)
        m.connect(SOCK)
        m.sendall(f'pmemsave 0xFD000000 0x400000 "{W / "vram.bin"}"\n'.encode())
        time.sleep(8)
        m.close()
    stop(q)
    print(f"screen after the restart: {im.size[0]}x{im.size[1]}")
    print("PASS" if im.size == (rw, rh) else "FAIL")


if __name__ == "__main__":
    main()

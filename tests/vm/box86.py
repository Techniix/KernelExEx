#!/usr/bin/env python3
"""box86.py: run a test image in 86Box (period hardware, README decision 1) and drive it
through kexguest, the way tests/vm/guestvm.py does with QEMU.

    from box86 import Box86
    with Box86("/tmp/b86", base="/home/claude/vm/kexex-installed.img") as b:
        b.agent.put(...); b.agent.run(...)

86Box is built from source with its automation socket (toolchain/setup_env.sh step
86box: master, -DAUTOMATION=ON, SDL3 built first on Ubuntu 24.04) and runs headless
(Qt offscreen). The socket gives screenshots, keys, resets and, with
serial1_device = automation, the guest's COM1: a small bridge here turns that into a
UNIX socket, so tools/kexguest_host.Agent talks to kexguest unchanged.

Machine (MACHINE below): ASUS P3B-F (i440BX, the classic Windows 98 board), Pentium II
300, 256 MB, Cirrus GD5446 PCI and PCnet-PCI (the same chips as our QEMU rig, so the
image needs no new display or network drivers), Ensoniq AudioPCI ES1371 (a sound card,
which the QEMU rig lacks), PS/2 mouse, the disk on the primary IDE channel, the CD on
the secondary. The i440BX/PIIX4 chipset and the ES1371 are new hardware to an image
made in QEMU: the first start goes through Windows' New Hardware wizards (answered).

CLI: box86.py [IMAGE] [--shot PNG]: boot, wait for kexguest, print kexinfo's device
problems, take a screenshot.
"""
import json
import os
import shutil
import socket
import subprocess
import sys
import threading
import time
from pathlib import Path

ROOT = Path(__file__).resolve().parents[2]
sys.path.insert(0, str(ROOT / "tools"))
from kexguest_host import Agent  # noqa: E402

BOX = Path(os.environ.get("BOX86", "/home/claude/thirdparty/86box/build/src/86Box"))
ROMS = Path(os.environ.get("BOX86_ROMS", "/home/claude/thirdparty/86box-roms"))
CD = "/home/claude/w98/win98se.iso"
KEXGUEST = Path("/home/claude/build/core/kexguest.exe")
OFF = 32256

MACHINE = {
    "Machine": {"machine": "p3bf", "cpu_family": "pentium2_deschutes", "cpu_speed": "300000000",
                "cpu_multi": "3", "cpu_use_dynarec": "1", "fpu_type": "internal", "mem_size": "262144"},
    "Video": {"gfxcard": "cl_gd5446_pci"},
    "Input devices": {"mouse_type": "ps2"},
    "Sound": {"sndcard": "es1371"},
    "Network": {"net_01_card": "pcnetpci", "net_01_net_type": "slirp", "net_01_link": "0"},
    "Storage controllers": {"hdc": "internal"},
    "Ports (COM & LPT)": {"serial1_enabled": "1", "serial1_device": "automation"},
}


class Control:
    """86Box's automation socket: one JSON line per request"""

    def __init__(self, path, timeout=120):
        t0 = time.time()
        while True:
            try:
                self.s = socket.socket(socket.AF_UNIX)
                self.s.connect(path)
                break
            except OSError:
                if time.time() - t0 > timeout:
                    raise
                time.sleep(0.5)
        self.f = self.s.makefile("rb")
        self.lock = threading.Lock()

    def __call__(self, line):
        with self.lock:
            self.s.sendall(line.encode() + b"\n")
            r = json.loads(self.f.readline())
        if not r.get("ok"):
            raise RuntimeError(f"86Box: {line}: {r.get('error')}")
        return r


class SerialBridge(threading.Thread):
    """COM1 of the guest (86Box serial automation backend) <-> a UNIX socket for Agent"""

    def __init__(self, ctl, path):
        super().__init__(daemon=True)
        self.ctl, self.path, self.pos, self.stop = ctl, path, 0, False
        if os.path.exists(path):
            os.remove(path)
        self.srv = socket.socket(socket.AF_UNIX)
        self.srv.bind(path)
        self.srv.listen(1)

    def run(self):
        while not self.stop:
            c, _ = self.srv.accept()
            c.setblocking(False)
            self.pos = self.ctl("serial read 1 0 1")["pos"]   # only what comes after the connection
            try:
                while not self.stop:
                    busy = False
                    try:
                        d = c.recv(16384)
                        if not d:
                            break
                        # 1 KB per write: 86Box takes request lines up to 4096 characters
                        # (REQ_MAX), and the data goes as hex
                        for i in range(0, len(d), 1024):
                            # 86Box queues 64 KB for the guest, which takes it at its UART's
                            # speed: when full, pass on what the guest sent and try again
                            while True:
                                try:
                                    self.ctl("serial write 1 " + d[i:i + 1024].hex())
                                    break
                                except RuntimeError as e:
                                    if "queue full" not in str(e):
                                        raise
                                    r = self.ctl(f"serial read 1 {self.pos} 65536")
                                    if r.get("data"):
                                        c.setblocking(True)
                                        c.sendall(bytes.fromhex(r["data"]))
                                        c.setblocking(False)
                                    self.pos = r.get("next", self.pos)
                                    time.sleep(0.05)
                        busy = True
                    except BlockingIOError:
                        pass
                    r = self.ctl(f"serial read 1 {self.pos} 65536")
                    if r.get("data"):
                        c.setblocking(True)
                        c.sendall(bytes.fromhex(r["data"]))
                        c.setblocking(False)
                        busy = True
                    self.pos = r.get("next", self.pos)
                    if not busy:
                        time.sleep(0.02)
            except (OSError, ValueError):   # 86Box went away (quit): its socket closed
                pass
            finally:
                c.close()


def ini(sections):
    out = []
    for name, kv in sections.items():
        out.append(f"[{name}]")
        out += [f"{k} = {v}" for k, v in kv.items()]
        out.append("")
    return "\n".join(out)


def start_machine(work, disk, floppy=None, extra=None, cd=CD):
    """write WORK/86box.cfg for MACHINE with DISK (and FLOPPY in drive A:, which the
    BIOS boots first), start 86Box headless with its automation socket, release the GDB
    stub; returns (process, Control)"""
    work = Path(work)
    size = Path(disk).stat().st_size
    cyl = size // (128 * 63 * 512)   # the BIOS geometry the image was partitioned for
    cfg = {k: dict(v) for k, v in MACHINE.items()}
    cfg["General"] = {"vid_renderer": "qt_software", "confirm_exit": "0", "confirm_reset": "0",
                      "confirm_save": "0", "sound_type": "float"}
    cfg["Hard disks"] = {"hdd_01_parameters": f"63, 128, {cyl}, 0, ide",
                         "hdd_01_fn": str(disk), "hdd_01_ide_channel": "0:0"}
    # the drive is always there (empty without FLOPPY): with none, the P3B-F's POST stops at
    # "Floppy disk(s) fail, Press F1" (its CMOS says A: is a 1.44 MB drive)
    fdd = {"fdd_01_type": "35_2hd", "fdd_01_fn": str(floppy)} if floppy else {"fdd_01_type": "35_2hd"}
    cfg["Floppy and CD-ROM drives"] = dict(fdd, fdd_02_type="none", cdrom_01_parameters="1, atapi",
                                           cdrom_01_ide_channel="1:0", cdrom_01_image_path=cd)
    for k, v in (extra or {}).items():
        cfg.setdefault(k, {}).update(v)
    (work / "86box.cfg").write_text(ini(cfg))
    # the BIOS settings (defaults accepted once): a fresh NVRAM stops POST at "CMOS
    # checksum error, Press F1", a screen that cannot be read as text to answer it
    nvr = work / "nvr" / "p3bf.nvr"
    if not nvr.exists():
        nvr.parent.mkdir(exist_ok=True)
        shutil.copy(Path(__file__).resolve().parent / "86box" / "p3bf.nvr", nvr)
    sock = str(work / "auto.sock")
    env = dict(os.environ, QT_QPA_PLATFORM="offscreen", XDG_RUNTIME_DIR="/tmp/runtime-root")
    p = subprocess.Popen([str(BOX), "-P", str(work), "-R", str(ROMS), "-N", "-L", str(work / "86box.log"),
                          "--automation", f"unix:{sock}", "--fast-forward"],
                         stdout=subprocess.DEVNULL, stderr=open(work / "86box.err", "wb"),
                         env=env, start_new_session=True)
    ctl = Control(sock)
    # the release can come before the stub listens for real (then the CPU stays stopped
    # and no frame is ever drawn): repeat it until the machine draws
    for _ in range(5):
        release_gdbstub(work)
        for _ in range(20):
            try:
                ctl(f"screenshot {work / 'first.png'}")
                return p, ctl
            except RuntimeError:
                time.sleep(1)
    return p, ctl


def release_gdbstub(work):
    """A build with the GDB stub starts with the CPU stopped, waiting for a debugger;
    it runs once every client has disconnected: connect once and leave. The stub's
    port (in the log, normally 12345) stays open for gdb later."""
    port = None
    log = Path(work) / "86box.log"
    for _ in range(60):
        text = log.read_text(errors="replace") if log.exists() else ""
        if "GDB Stub: Listening on port" in text:
            port = int(text.split("GDB Stub: Listening on port")[1].split()[0])
            break
        if "GDB Stub: Failed" in text:
            return None
        time.sleep(0.5)
    if port:
        # a bare connect and close does not always start it; gdb's detach packet does
        s = socket.create_connection(("127.0.0.1", port), timeout=5)
        try:
            s.sendall(b"+$D#44")
            time.sleep(1)
            try:
                s.recv(64)   # "+$OK#9a"
            except OSError:
                pass
        finally:
            s.close()
    return port


# set-1 scancodes for the keys the installers press (QEMU sendkey names)
SCAN = {"ret": 0x1C, "esc": 0x01, "tab": 0x0F, "spc": 0x39, "f1": 0x3B, "f8": 0x42, "up": 0x148,
        "down": 0x150, "left": 0x14B, "right": 0x14D, "alt": 0x38, "shift": 0x2A, "ctrl": 0x1D,
        **{str(i): 0x02 + (i - 1) for i in range(1, 10)}, "0": 0x0B,
        **{c: v for c, v in zip("qwertyuiop", range(0x10, 0x1A))},
        **{c: v for c, v in zip("asdfghjkl", range(0x1E, 0x27))},
        **{c: v for c, v in zip("zxcvbnm", range(0x2C, 0x33))}}


def press(ctl, name):
    """a QEMU-style key name ("ret", "alt-a", "2") as scancodes through the automation socket"""
    parts = name.split("-")
    codes = [SCAN[p] for p in parts]
    for c in codes:
        ctl(f"key down {c:#x}")
    for c in reversed(codes):
        ctl(f"key up {c:#x}")


class Box86:
    def __init__(self, work, base="/home/claude/vm/settled-cirrus-pcnet.img", run=None, keep=False, extra=None,
                 files=None):
        self.work = Path(work)
        self.work.mkdir(parents=True, exist_ok=True)
        self.disk = self.work / "disk.img"
        self.keep = keep
        subprocess.run(["cp", "--sparse=always", str(base), str(self.disk)], check=True)
        img = f"{self.disk}@@{OFF}"
        subprocess.run(["mcopy", "-o", "-i", img, str(KEXGUEST), "::/WINDOWS/KEXGUEST.EXE"], check=True)
        # files into the image before it starts: the serial line carries about 3 KB/s here
        for local, guest in (files or {}).items():
            dest = "::/" + guest.replace("C:\\", "").replace("\\", "/")
            subprocess.run(["mcopy", "-o"] + (["-s"] if Path(local).is_dir() else []) + ["-i", img, str(local), dest],
                           check=True)
        # /any: kexguest leaves serial ports alone when the CPU reports no hypervisor (real
        # hardware), and 86Box's Pentium II reports none
        keys = {"KexGuest": "C:\\WINDOWS\\KEXGUEST.EXE /any"}
        keys.update(run or {})
        reg = "REGEDIT4\r\n\r\n[HKEY_LOCAL_MACHINE\\Software\\Microsoft\\Windows\\CurrentVersion\\Run]\r\n" + \
            "".join(f'"{k}"="{v.replace(chr(92), chr(92) * 2)}"\r\n' for k, v in keys.items())
        (self.work / "g.reg").write_text(reg)
        subprocess.run(["mcopy", "-o", "-i", img, str(self.work / "g.reg"), "::/G.REG"], check=True)
        ae = subprocess.run(["mtype", "-i", img, "::/AUTOEXEC.BAT"], capture_output=True).stdout
        if b"G.REG" not in ae:
            ae = ae.rstrip(b"\r\n\x1a") + b"\r\nIF EXIST C:\\G.REG C:\\WINDOWS\\REGEDIT.EXE /L:C:\\WINDOWS\\SYSTEM.DAT " \
                b"/R:C:\\WINDOWS\\USER.DAT C:\\G.REG\r\nIF EXIST C:\\G.REG DEL C:\\G.REG\r\n"
            (self.work / "ae.bat").write_bytes(ae)
            subprocess.run(["mcopy", "-o", "-i", img, str(self.work / "ae.bat"), "::/AUTOEXEC.BAT"], check=True)
        self.p, self.ctl = start_machine(self.work, self.disk, extra=extra)
        self.sock = str(self.work / "auto.sock")
        self.kxg = str(self.work / "kxg.sock")
        self.bridge = SerialBridge(self.ctl, self.kxg)
        self.bridge.start()
        self.agent = None
        self.wait_agent()

    def key(self, *codes):
        """press and release set-1 scancodes (0x1C Enter, 0x01 Esc ...)"""
        for c in codes:
            self.ctl(f"key down {c:#x}")
            self.ctl(f"key up {c:#x}")

    def release_gdbstub(self):
        self.gdb_port = release_gdbstub(self.work)
        return self.gdb_port

    def text_has(self, s):
        """the text-mode screen contains s (False in graphics modes)"""
        try:
            r = self.ctl("text")
        except RuntimeError:
            return False
        return any(s.encode() in bytes.fromhex(row) for row in r.get("chars", []))

    def screenshot(self, png):
        self.ctl(f"screenshot {png}")
        return png

    def wait_agent(self, timeout=2400, wizards=True):
        """Windows up and kexguest answering; Enter answers New Hardware wizards meanwhile"""
        t0 = time.time()
        last_key = time.time()
        while time.time() - t0 < timeout:
            if self.p.poll() is not None:
                raise RuntimeError("86Box stopped: " + (self.work / "86box.err").read_text()[-500:])
            a = None
            try:
                a = Agent(sock=self.kxg, timeout=20)
                a.codepage = "cp1252"
                a.time_scale = 6   # the emulated Pentium II runs well behind real time
                print("guest:", a.ping(wait=10))
                self.agent = a
                return a
            except (TimeoutError, OSError, ConnectionError):
                # close it: SerialBridge serves one connection at a time, and would keep
                # serving this abandoned one while the next attempt waits unanswered
                if a:
                    try:
                        a.close()
                    except OSError:
                        pass
            try:
                self.screenshot(str(self.work / "now.png"))   # for a person watching the run
            except Exception as e:
                print("screenshot:", e)
            if self.text_has("Press F1"):   # a fresh NVRAM: "CMOS checksum error, Press F1"
                self.key(0x3B)
            if wizards and time.time() - t0 > 240 and time.time() - last_key > 60:
                # keep what each Enter answered: a wizard that went wrong is seen afterwards
                shots = self.work / "shots"
                shots.mkdir(exist_ok=True)
                self.nshot = getattr(self, "nshot", 0) + 1
                try:
                    shutil.copy(self.work / "now.png", shots / f"w{self.nshot:03d}.png")
                except OSError:
                    pass
                self.key(0x1C)   # Enter: Next/Finish in the wizards, OK in "restart now?"
                last_key = time.time()
            time.sleep(5)
        raise TimeoutError("kexguest did not answer in 86Box")

    def restart(self):
        """restart Windows through the agent and wait for it to answer again"""
        self.agent.restart()
        time.sleep(20)
        try:
            self.agent.close()   # the bridge serves one connection at a time
        except OSError:
            pass
        self.agent = None
        return self.wait_agent()

    def close(self):
        self.bridge.stop = True
        try:
            self.ctl("quit")
        except Exception:
            pass
        try:
            self.p.wait(20)
        except subprocess.TimeoutExpired:
            self.p.kill()
        subprocess.run([sys.executable, str(Path(__file__).resolve().parent / "fatclean.py"), str(self.disk), str(OFF)],
                       capture_output=True)
        if not self.keep:
            self.disk.unlink(missing_ok=True)

    def __enter__(self):
        return self

    def __exit__(self, *e):
        self.close()


def main():
    args = [a for a in sys.argv[1:] if not a.startswith("--")]
    base = args[0] if args else "/home/claude/vm/settled-cirrus-pcnet.img"
    with Box86("/tmp/box86", base=base, keep="--keep" in sys.argv) as b:
        a = b.agent
        a.put("/home/claude/build/core/kexinfo.exe", "C:\\KEXINFO.EXE")
        a.run("C:\\KEXINFO.EXE /q", timeout_ms=120000)
        rep = a.get("C:\\KEXINFO.TXT").decode("cp1252", "replace")
        Path("/tmp/box86-kexinfo.txt").write_text(rep)
        print(rep[:3000])
        print(b.screenshot("/tmp/box86.png"))
    print("PASS")


if __name__ == "__main__":
    main()

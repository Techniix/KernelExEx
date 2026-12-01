#!/usr/bin/env python3
"""A Windows 98 test VM driven through kexguest (tools/kexguest_host.py) instead of
disk-image edits and restarts: copy files in, run programs, read results, restart.

    from guestvm import GuestVM
    with GuestVM("/tmp/mytest") as g:          # settled base image, kexguest on COM1
        g.agent.put("/tmp/x.exe", "C:\\X.EXE")
        code, out = g.agent.run("C:\\X.EXE /test", capture=True)

GuestVM(work, base=..., qemu=..., extra=[qemu args], files={local: guest path},
        run={name: command line for the Run key}): the image is prepared offline once
(mtools), then everything goes through the agent. agent.restart() + g.wait_agent()
gives a fresh Windows when a test needs one.
"""
import os
import subprocess
import sys
import time
from pathlib import Path

ROOT = Path(__file__).resolve().parents[2]
sys.path.insert(0, str(ROOT / "tools"))
sys.path.insert(0, str(ROOT / "tests" / "bench"))
from kexguest_host import Agent  # noqa: E402
from drvtest import Vm  # noqa: E402

VMDIR = Path("/home/claude/vm")
BASE = VMDIR / "settled-cirrus-pcnet.img"
KEXGUEST = Path("/home/claude/build/core/kexguest.exe")


def mt(*a):
    subprocess.run([str(x) for x in a], check=True, capture_output=True)


class GuestVM:
    def __init__(self, work, base=BASE, qemu="qemu-system-i386", extra=(), files=None, run=None, cpu="pentium2",
                 mem=256, keep=False):
        self.work = Path(work)
        self.work.mkdir(parents=True, exist_ok=True)
        self.disk = self.work / "disk.img"
        self.img = f"{self.disk}@@32256"
        self.mon = str(self.work / "mon.sock")
        self.kxg = str(self.work / "kxg.sock")
        self.keep = keep
        subprocess.run(["cp", "--sparse=always", str(base), str(self.disk)], check=True)
        mt("mcopy", "-o", "-i", self.img, KEXGUEST, "::/WINDOWS/KEXGUEST.EXE")
        for local, guest in (files or {}).items():
            mt("mcopy", "-o", "-i", self.img, local, "::/" + guest.replace("C:\\", "").replace("\\", "/"))
        keys = {"KexGuest": "C:\\WINDOWS\\KEXGUEST.EXE"}
        keys.update(run or {})
        reg = b"REGEDIT4\r\n\r\n[HKEY_LOCAL_MACHINE\\Software\\Microsoft\\Windows\\CurrentVersion\\Run]\r\n"
        for k, v in keys.items():
            reg += f'"{k}"="{v.replace(chr(92), chr(92) * 2)}"\r\n'.encode("latin-1")
        (self.work / "g.reg").write_bytes(reg)
        mt("mcopy", "-o", "-i", self.img, self.work / "g.reg", "::/G.REG")
        ae = subprocess.run(["mtype", "-i", self.img, "::/AUTOEXEC.BAT"], capture_output=True).stdout
        (self.work / "ae.bat").write_bytes(ae.rstrip(b"\r\n\x1a") + b"\r\nIF EXIST C:\\G.REG C:\\WINDOWS\\REGEDIT.EXE "
                                           b"/L:C:\\WINDOWS\\SYSTEM.DAT /R:C:\\WINDOWS\\USER.DAT C:\\G.REG\r\n"
                                           b"IF EXIST C:\\G.REG DEL C:\\G.REG\r\n")
        mt("mcopy", "-o", "-i", self.img, self.work / "ae.bat", "::/AUTOEXEC.BAT")
        for s in (self.mon, self.kxg):
            if os.path.exists(s):
                os.remove(s)
        self.q = subprocess.Popen([qemu, "-M", "pc", "-cpu", cpu, "-m", str(mem), "-rtc", "base=localtime",
                                   "-drive", f"file={self.disk},format=raw,if=ide,index=0", "-nic", "user,model=pcnet",
                                   "-cdrom", "/home/claude/w98/ko_win98_se_oem.iso", "-boot", "c", "-vga", "cirrus",
                                   "-display", "none", "-monitor", f"unix:{self.mon},server,nowait",
                                   "-chardev", f"socket,id=kxg,path={self.kxg},server=on,wait=off",
                                   "-serial", "chardev:kxg", *extra],
                                  stdout=subprocess.DEVNULL, stderr=open(self.work / "qemu.err", "wb"),
                                  start_new_session=True)
        self.vm = Vm(self.mon)
        self.agent = None
        self.wait_agent()

    def wait_agent(self, timeout=400):
        """Windows started (start-up menu answered) and kexguest answering"""
        t0 = time.time()
        while time.time() - t0 < timeout:
            if self.q.poll() is not None:
                raise RuntimeError("QEMU stopped")
            self.vm.cmd(f"screendump {self.work}/bt.ppm")
            if subprocess.run([sys.executable, str(VMDIR / "ismenu.py")], capture_output=True).returncode == 0:
                self.vm.key("1", 0.5)
                self.vm.key("ret", 1)
            try:
                if self.agent is None:
                    self.agent = Agent(sock=self.kxg, timeout=30)
                print("guest:", self.agent.ping(wait=10))
                return self.agent
            except (TimeoutError, OSError, ConnectionError):
                self.agent = None
                time.sleep(5)
        raise TimeoutError("kexguest did not answer")

    def close(self):
        if self.q.poll() is None:
            self.q.kill()
            self.q.wait()
        subprocess.run([sys.executable, str(VMDIR / "fatclean.py"), str(self.disk), "32256"], capture_output=True)
        if not self.keep:
            self.disk.unlink(missing_ok=True)

    def __enter__(self):
        return self

    def __exit__(self, *e):
        self.close()

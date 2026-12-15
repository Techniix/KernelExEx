#!/usr/bin/env python3
"""A Windows 98 test VM driven through kexguest (tools/kexguest_host.py) instead of
disk-image edits and restarts: copy files in, run programs, read results, restart.

    from guestvm import GuestVM
    with GuestVM("/tmp/mytest") as g:          # settled base image, kexguest on COM1
        g.agent.put("/tmp/x.exe", "C:\\X.EXE")
        code, out = g.agent.run("C:\\X.EXE /test", capture=True)

GuestVM(work, base=..., qemu=..., extra=[qemu args], files={local: guest path},
        run={name: command line for the Run key}, env={NAME: value} (SET in AUTOEXEC.BAT)): the image is prepared offline once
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
sys.path.insert(0, str(Path(__file__).resolve().parent))
import rig  # noqa: E402

VMDIR = Path("/home/claude/vm")
BASE = VMDIR / "settled-cirrus-pcnet.img"
KEXGUEST = Path("/home/claude/build/core/kexguest.exe")


def mt(*a):
    subprocess.run([str(x) for x in a], check=True, capture_output=True)


class GuestVM:
    def __init__(self, work, base=BASE, qemu=None, extra=(), files=None, run=None, cpu="pentium2",
                 mem=256, keep=False, drivers=None, wizards=False, env=None):
        self.work = Path(work)
        self.work.mkdir(parents=True, exist_ok=True)
        self.disk = self.work / "disk.img"
        self.img = f"{self.disk}@@32256"
        self.mon = str(self.work / "mon.sock")
        self.kxg = str(self.work / "kxg.sock")
        self.keep = keep
        subprocess.run(["cp", "--sparse=always", str(base), str(self.disk)], check=True)
        mt("mcopy", "-o", "-i", self.img, KEXGUEST, "::/WINDOWS/KEXGUEST.EXE")
        if drivers:   # driver files + INFs, installed as setup installs them (bench/drvtest)
            from drvtest import install_like_setup
            install_like_setup(self.disk, [Path(f) for f in drivers], self.work)
            for n in ("DRVIDX.BIN", "DRVDATA.BIN"):
                subprocess.run(["mdel", "-i", self.img, f"::/WINDOWS/INF/{n}"], capture_output=True)
        self.wizards = wizards or bool(drivers)
        for local, guest in (files or {}).items():
            dest = "::/" + guest.replace("C:\\", "").replace("\\", "/")
            if Path(local).is_dir():   # a folder: copied as guest path's parent/<folder name>
                mt("mcopy", "-s", "-o", "-i", self.img, local, dest)
            else:
                mt("mcopy", "-o", "-i", self.img, local, dest)
        keys = {"KexGuest": "C:\\WINDOWS\\KEXGUEST.EXE"}
        keys.update(run or {})
        reg = b"REGEDIT4\r\n\r\n[HKEY_LOCAL_MACHINE\\Software\\Microsoft\\Windows\\CurrentVersion\\Run]\r\n"
        for k, v in keys.items():
            reg += f'"{k}"="{v.replace(chr(92), chr(92) * 2)}"\r\n'.encode("latin-1")
        (self.work / "g.reg").write_bytes(reg)
        mt("mcopy", "-o", "-i", self.img, self.work / "g.reg", "::/G.REG")
        ae = subprocess.run(["mtype", "-i", self.img, "::/AUTOEXEC.BAT"], capture_output=True).stdout
        sets = "".join(f"SET {k}={v}\r\n" for k, v in (env or {}).items()).encode("latin-1")   # environment for every program
        (self.work / "ae.bat").write_bytes(ae.rstrip(b"\r\n\x1a") + b"\r\nIF EXIST C:\\G.REG C:\\WINDOWS\\REGEDIT.EXE "
                                           b"/L:C:\\WINDOWS\\SYSTEM.DAT /R:C:\\WINDOWS\\USER.DAT C:\\G.REG\r\n"
                                           b"IF EXIST C:\\G.REG DEL C:\\G.REG\r\n" + sets)
        mt("mcopy", "-o", "-i", self.img, self.work / "ae.bat", "::/AUTOEXEC.BAT")
        for s in (self.mon, self.kxg):
            if os.path.exists(s):
                os.remove(s)
        self.args = [qemu or rig.QEMU, "-M", "pc", "-cpu", cpu, "-m", str(mem), "-rtc", "base=localtime",
                                   "-drive", f"file={self.disk},format=raw,if=ide,index=0", "-nic", "user,model=pcnet",
                                   "-cdrom", "/home/claude/w98/win98se.iso", "-boot", "c", "-vga", "cirrus",
                                   "-display", "none", "-monitor", f"unix:{self.mon},server,nowait",
                                   "-chardev", f"socket,id=kxg,path={self.kxg},server=on,wait=off",
                                   "-serial", "chardev:kxg", *extra]
        self._start()
        self.vm = Vm(self.mon)
        self.agent = None
        self.wait_agent()

    def _start(self):
        for sk in (self.mon, self.kxg):
            if os.path.exists(sk):
                os.remove(sk)
        self.q = subprocess.Popen(self.args, stdout=subprocess.DEVNULL, stderr=open(self.work / "qemu.err", "ab"),
                                  start_new_session=True)
        time.sleep(1)

    def hang_report(self):
        """what the CPU sits in at a start hang, kept beside the VM for later study
        (registers, both PICs, the code around EIP): returns the file name"""
        self.hangs = getattr(self, "hangs", 0) + 1
        f = Path(self.work) / f"hang{self.hangs}.txt"
        out = []
        # code bytes rather than x/i: QEMU builds without a disassembler print none
        for c in ("info registers", "info pic", "info lapic", "x/64xb $eip-32", "x/16xw $esp", "info irq"):
            try:
                out.append(f"### {c}\n{self.vm.cmd(c)}")
            except Exception as e:   # a report must not stop the power cycle
                out.append(f"### {c}: {e}")
        # the callers: code before each return address on the stack (VMM's own code
        # lives at C0000000-C00FFFFF)
        import re
        stack = next((o for o in out if o.startswith("### x/16xw")), "")
        for w in re.findall(r"0x(c00[0-9a-f]{5})\b", stack)[:4]:
            try:
                out.append(f"### caller before {w}\n" + self.vm.cmd(f"x/64xb 0x{int(w, 16) - 48:x}"))
            except Exception as e:
                out.append(f"### caller {w}: {e}")
        f.write_text("\n".join(out))
        # a QEMU trace (-D WORK/trace.log) of the hung start, before the power cycle
        # starts a new one over it
        tr = Path(self.work) / "trace.log"
        if tr.exists():
            import shutil
            shutil.copy(tr, Path(self.work) / f"hang{self.hangs}-trace.log")
        return str(f)

    def power_cycle(self):
        """switch the VM off and on (the disk marked clean first), as a user would"""
        if self.agent:
            self.agent.close()
            self.agent = None
        self.q.kill()
        self.q.wait()
        subprocess.run([sys.executable, str(VMDIR / "fatclean.py"), str(self.disk), "32256"], capture_output=True)
        self._start()

    def hung_at_start(self):
        """QEMU's first-start hang: Windows' ISA PnP delay loop with a frozen timer
        (EIP in C0053Bxx, docs/WIN98.md); it can follow any restart after a device install"""
        hits = sum(1 for _ in range(6) if 0xC0053B00 <= (self.vm.eip() or 0) < 0xC0053C00 and not time.sleep(0.5))
        return hits >= 5

    def wait_agent(self, timeout=900):
        """Windows started (start-up menu answered) and kexguest answering"""
        t0 = time.time()
        while time.time() - t0 < timeout:
            if self.q.poll() is not None:
                raise RuntimeError("QEMU stopped")
            self.vm.cmd(f"screendump {self.work}/bt.ppm")
            if subprocess.run([sys.executable, str(VMDIR / "ismenu.py"), f"{self.work}/bt.ppm"], capture_output=True).returncode == 0:
                self.vm.key("1", 0.5)
                self.vm.key("ret", 1)
            elif time.time() - t0 > 120 and self.hung_at_start():
                print("first-start hang: power cycle", self.hang_report(), flush=True)
                self.power_cycle()
                t0 = time.time()
                continue
            elif self.wizards and time.time() - t0 > 90:
                self.vm.key("ret", 0.5)   # New Hardware wizards: Next ... Finish; "restart now?": yes
            try:
                if self.agent is None:
                    self.agent = Agent(sock=self.kxg, timeout=30)
                    self.agent.codepage = "cp1252"   # the test image is English Windows 98 SE
                print("guest:", self.agent.ping(wait=10))
                return self.agent
            except (TimeoutError, OSError, ConnectionError):
                self.agent = None
                time.sleep(5)
        raise TimeoutError("kexguest did not answer")

    def screenshot(self, png):
        """the guest screen as a PNG on the host"""
        ppm = f"{self.work}/shot.ppm"
        self.vm.cmd(f"screendump {ppm}")
        time.sleep(1)
        from PIL import Image
        Image.open(ppm).save(png)
        return png

    def plug_usbredir(self, port, name="redir0", bus=None):
        """hot-plug a usbredir device served on 127.0.0.1:port (a simulated device such
        as usb-wdm-free's uvcsim.py or midiemu.py), as a user plugs a device in once
        Windows is up; bus: e.g. "ehci.0" (default: the machine's first USB bus)"""
        self.vm.cmd(f"chardev-add socket,id={name},host=127.0.0.1,port={port}")
        self.vm.cmd(f"device_add usb-redir,chardev={name},id={name}d" + (f",bus={bus}" if bus else ""))

    def answer_wizards(self, seconds=150, quiet=25):
        """New Hardware wizards that come up while Windows runs (a hot-plugged device):
        press Enter (Next ... Finish) while one is on screen; returns once none has been
        seen for 'quiet' seconds, or after 'seconds'. Wizard titles: "Wizard" in English
        Windows, "마법사" in the Korean test image."""
        t0 = last = time.time()
        while time.time() - t0 < seconds and time.time() - last < quiet:
            w = self.agent.windows()
            if "Wizard" in w or "마법사" in w:
                last = time.time()
                self.vm.key("ret", 0.5)
            time.sleep(3)

    def restart(self):
        """restart Windows through the agent and wait for it to answer again"""
        self.agent.restart()
        time.sleep(20)
        self.agent.close()   # QEMU's socket takes one client at a time
        self.agent = None
        return self.wait_agent()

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

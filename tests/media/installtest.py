#!/usr/bin/env python3
"""A whole install from the KernelExEx USB stick, in QEMU, as a user does it:

  1. the stick image is made on the host from the CD and the USB maker's payload
     (media/win/mkimage.c through tests/media/mkhost.c, as KernelExEx-USB-Maker.exe does);
  2. the PC starts from the stick: KEXPREP lists the disks, the test types the target's
     number and ERASE; the PC restarts, still from the stick, which copies Windows 98 and
     KernelExEx onto the disk and asks for the stick to come out;
  3. the PC starts from its disk alone: Windows 98 Setup runs unattended (MSBATCH.INF),
     restarts, and at the first logon KernelExEx's setup wizard comes up (RunOnce): the
     test presses Enter through it;
  4. checks on the disk afterwards: Windows and KernelExEx installed, KEXMEM in CONFIG.SYS.

The product key and the user's name are what a user types at Setup; the test writes
them into the MSBATCH.INF copied onto the disk (the key from
/home/claude/w98/productkey.txt, never the repo). Other pages get their default (Enter).

usage: installtest.py [MAKER.EXE] [--cpu=pentium2] [--mem=512]
  MAKER.EXE: KernelExEx-USB-Maker.exe (default: the newest /home/claude/pkg/tb*/).
Work folder: /tmp/installtest (stick.img, disk.img, shots/). GPLv2.
"""
import glob
import os
import re
import subprocess
import sys
import time
from pathlib import Path

HERE = Path(__file__).resolve().parent
ROOT = HERE.parents[1]
sys.path.insert(0, str(ROOT / "tests/vm"))
from mkbase import Monitor, desktop_shown, page_signature  # noqa: E402
import rig  # noqa: E402

ISO = "/home/claude/w98/win98se.iso"
KEY = Path("/home/claude/w98/productkey.txt").read_text().strip()
W = Path(os.environ.get("INSTALLTEST_WORK", "/tmp/installtest"))
args = [a for a in sys.argv[1:] if not a.startswith("--")]
opt = dict(a[2:].split("=", 1) for a in sys.argv[1:] if a.startswith("--") and "=" in a)
CPU, MEM = opt.get("cpu", "pentium2"), opt.get("mem", "512")
maker = args[0] if args else sorted(glob.glob("/home/claude/pkg/tb*/KernelExEx-USB-Maker.exe"),
                                    key=lambda p: int(re.search(r"tb(\d+)", p).group(1)))[-1]
results = []


def check(name, ok, detail=""):
    results.append(ok)
    print(("PASS " if ok else "FAIL ") + name + ("" if ok else f": {detail}"), flush=True)


def run(*a, **kw):
    return subprocess.run(a, check=True, **kw)


def qemu(drives, tag):
    mon = W / f"{tag}.sock"
    if mon.exists():
        mon.unlink()
    cmd = [rig.QEMU, "-M", "pc", "-cpu", CPU, "-m", MEM, "-rtc", "base=localtime",
           "-vga", "cirrus", "-nic", "user,model=pcnet", "-display", "none",
           "-monitor", f"unix:{mon},server,nowait"]
    for i, d in enumerate(drives):
        cmd += ["-drive", f"file={d},format=raw,if=ide,index={i}"]
    q = subprocess.Popen(cmd, stderr=open(W / f"{tag}.err", "wb"), start_new_session=True)
    return q, Monitor(str(mon))


def screen_text(m):
    """the text-mode screen (80x25 at B8000h) as lines"""
    f = W / "text.bin"
    m.cmd(f'pmemsave 0xb8000 4000 "{f}"')   # quoted: the monitor reads a bare path as an expression
    time.sleep(0.3)
    b = f.read_bytes()[::2] if f.exists() else b""
    return [b[i:i + 80].decode("cp437", "replace").rstrip() for i in range(0, len(b), 80)]


def wait_text(m, q, want, timeout, every=3):
    t0 = time.time()
    while time.time() - t0 < timeout and q.poll() is None:
        s = "\n".join(screen_text(m))
        if want in s:
            return s
        time.sleep(every)
    return None


def type_line(m, text):
    for ch in text:
        m.key({" ": "spc"}.get(ch, ch.lower() if not ch.isupper() else "shift-" + ch.lower()), 0.15)
    m.key("ret", 0.5)


def same_screen(a, b):
    """two screendumps (PPM) alike but for a blinking cursor: under 0.1% of bytes differ"""
    if not a or len(a) != len(b):
        return False
    diff = sum(x != y for x, y in zip(a[::7], b[::7]))
    return diff < len(a) // 7 // 1000


def same_page(a, b):
    """two page signatures of the same wizard page: the licence box's blinking caret and
    the mouse pointer change a few of the 48x36 cells, so exact equality never held and
    the licence page waited for ever (2026-12-14)"""
    if not a or not b or len(a) != len(b):
        return False
    return sum(1 for x, y in zip(a, b) if abs(x - y) > 24) < 30


def text_mode(ppm):
    """a text-mode screen (QEMU's screendump of 80x25 text is 720x400)"""
    from PIL import Image
    try:
        return Image.open(ppm).size == (720, 400)
    except OSError:
        return False


def hung_at_start(m):
    """the CPU stays in Windows' ISA PnP delay loop (EIP C0053Bxx) with its timer frozen:
    QEMU's first-start hang, as tests/vm/guestvm.py detects it"""
    hits = 0
    for _ in range(6):
        r = re.search(r"EIP=([0-9a-fA-F]{8})", m.cmd("info registers"))
        if r and 0xC0053B00 <= int(r.group(1), 16) < 0xC0053C00:
            hits += 1
        time.sleep(0.5)
    return hits >= 5


def stop(q):
    if q.poll() is None:
        q.kill()
        q.wait()


W.mkdir(parents=True, exist_ok=True)
(W / "shots").mkdir(exist_ok=True)
t0 = time.time()

# --resume: phase 3 again on the disk as the last run left it (after a test-side stop)
RESUME = "--resume" in sys.argv
stick, disk = W / "stick.img", W / "disk.img"
if not RESUME:
    # 1. the stick, made as the USB maker makes it
    mk = W / "mkhost"
    run("gcc", "-std=c99", "-O2", "-o", str(mk), str(HERE / "mkhost.c"), str(ROOT / "media/win/mkimage.c"))
    stick, disk = W / "stick.img", W / "disk.img"
    out = subprocess.run([str(mk), ISO, maker, str(stick)], capture_output=True, text=True)
    check("the stick image is made from the CD and " + Path(maker).parent.name + "'s maker", out.returncode == 0,
          out.stdout[-300:] + out.stderr[-300:])
    if disk.exists():
        disk.unlink()
    run("truncate", "-s", "4G", str(disk))

    # 2. from the stick: KEXPREP, then the copy
    q, m = qemu([stick, disk], "stick")
    try:
        s = wait_text(m, q, "Disks:", 600)
        check("the stick starts and KEXPREP lists the disks", s is not None, "\n".join(screen_text(m)))
        if s is None:
            sys.exit(1)
        time.sleep(3)
        s = "\n".join(screen_text(m))
        disks = [l for l in s.splitlines() if re.match(r"\s+\d\)", l)]
        print("\n".join(disks), flush=True)
        if "Which disk" in s:   # more than one disk offered (the stick itself never is)
            type_line(m, next((l.split(")")[0].strip() for l in disks if "4" in l.split("(")[0]), "1"))
        check("KEXPREP asks for ERASE", wait_text(m, q, "Type ERASE", 60) is not None, "\n".join(screen_text(m)))
        type_line(m, "ERASE")
        check("the disk is prepared (restart notice)", wait_text(m, q, "comes back here", 300) is not None,
              "\n".join(screen_text(m)))
        m.key("ret", 1)
        s = wait_text(m, q, "Take out the USB stick or disc now", 1800, every=10)
        check("after the restart the stick copies Windows 98 onto the disk", s is not None, "\n".join(screen_text(m)))
        time.sleep(10)
    finally:
        stop(q)
    if not all(results):
        sys.exit(1)

# the product key, which a user types at Setup
# the partition KEXPREP made (its start from the MBR's first entry)
import struct  # noqa: E402
start = struct.unpack("<I", disk.open("rb").read(512)[0x1BE + 8:0x1BE + 12])[0]
print(f"partition at sector {start}", flush=True)
mt = ["-i", f"{disk}@@{start * 512}"]
os.environ["MTOOLS_SKIP_CHECK"] = "1"
if not RESUME:
    inf = subprocess.run(["mtype"] + mt + ["::/KEXINST/MSBATCH.INF"], capture_output=True).stdout
    inf = inf.replace(b"[Setup]\r\n", b"[Setup]\r\nProductKey=\"" + KEY.encode() + b"\"\r\n", 1)
    inf += b"\r\n[NameAndOrg]\r\nName=\"KernelExEx test\"\r\nOrg=\"\"\r\nDisplay=0\r\n"   # the name a user types
    (W / "MSBATCH.INF").write_bytes(inf)
    run("mcopy", "-o", *mt, str(W / "MSBATCH.INF"), "::/KEXINST/MSBATCH.INF")

# 3. from the disk alone: Setup, its restarts, the first logon with KernelExEx's wizard
if RESUME:
    run(sys.executable, str(ROOT / "tests/vm/fatclean.py"), str(disk), str(start * 512))
q, m = qemu([disk], "disk")
n, last, prev_sig, same_since, desktops, enters = 0, 0, None, time.time(), 0, 0
last_img, img_since = b"", time.time()
last_any, same_since_any = b"", time.time()
last_text = True
try:
    while q.poll() is None and time.time() - t0 < 14000:
        time.sleep(2)
        if time.time() - last < (8 if last_text else 30):   # text screens: the start-up menu counts down 30 s
            continue
        last = time.time()
        n += 1
        now = W / "now.ppm"
        m.cmd(f"screendump {W}/shots/s{n:04d}.ppm")
        m.cmd(f"screendump {now}")
        last_text = text_mode(now)
        if last_text and "Startup Menu" in "\n".join(screen_text(m)):   # ismenu.py's bar test misses
            # a short highlighted choice ("3. Safe mode")
            # the start-up menu after a start that did not finish (the hang below): its
            # default is Safe mode; a user takes 1, Normal
            m.key("1", 0.5)
            m.key("ret", 1)
            img_since = time.time()
            continue
        if time.time() - same_since_any > 150 and hung_at_start(m):
            # QEMU's first-start hang (docs/WIN98.md): switch off and on, as a user would
            print("first-start hang: power cycle", flush=True)
            stop(q)
            run(sys.executable, str(ROOT / "tests/vm/fatclean.py"), str(disk), str(start * 512))
            q, m = qemu([disk], "disk")
            img_since = same_since_any = time.time()
            continue
        # Setup's own pages the stick leaves to the user (location, keyboard, time zone...):
        # a screen unchanged for two minutes gets Enter, its default button
        img = now.read_bytes() if now.exists() else b""
        if not same_screen(img, last_any):   # unlike img_since, not reset by the Enter below
            last_any, same_since_any = img, time.time()
        if same_screen(img, last_img) and time.time() - img_since > 120 and not desktop_shown(now):
            m.key("ret", 1)
            img_since = time.time()
        elif not same_screen(img, last_img):
            last_img, img_since = img, time.time()
        sig = page_signature(now)
        if sig and same_page(sig, prev_sig) and time.time() - same_since > 90:   # an OEM first-start page
            m.key("alt-a", 0.5)
            m.key("ret", 0.5)
            same_since = time.time()
        elif not same_page(sig, prev_sig):
            prev_sig, same_since = sig, time.time()
        if desktop_shown(now):
            desktops += 1
            # KernelExEx's wizard (and its welcome, and Windows' network logon box) on the
            # desktop: Enter takes each default button (Next, Install, Finish, OK)
            if desktops >= 2 and enters < 20:
                m.key("ret", 1)
                enters += 1
            if enters >= 20 and desktops >= 16:
                break
        else:
            desktops = 0 if desktops < 2 else desktops
finally:
    print(f"{n} screenshots in {W}/shots", flush=True)
    stop(q)

# 4. what is on the disk now
def exists(p):
    return subprocess.run(["mdir", "-a"] + mt + [p], capture_output=True).returncode == 0   # -a: hidden files (SYSTEM.DAT)


check("Windows 98 installed (WIN.COM, SYSTEM.DAT)", exists("::/WINDOWS/WIN.COM") and exists("::/WINDOWS/SYSTEM.DAT"))
check("KernelExEx installed (KERNELEX/KERNELEX.DLL, kexbases, dnsapi)",
      all(exists("::/WINDOWS/KERNELEX/" + f) for f in ("KERNELEX.DLL", "KEXBASES.DLL", "DNSAPI.DLL")))
cfg = subprocess.run(["mtype"] + mt + ["::/CONFIG.SYS"], capture_output=True).stdout.decode("latin-1")
check("KEXMEM.SYS in CONFIG.SYS", "KEXMEM" in cfg.upper(), cfg)
print(f"{time.time() - t0:.0f} s")
print("PASS" if all(results) else "FAIL")
sys.exit(0 if all(results) else 1)

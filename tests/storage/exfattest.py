#!/usr/bin/env python3
"""exFAT in Windows 98 SE (KEXFAT.VXD), as a user gets it: a clean 98 in QEMU with a
second disk holding one MBR partition of type 07 formatted exFAT (mkfs.exfat), files put
on it by the portable core (tests/exfat/exfat_put.c); KernelExEx setup /S /EXFAT (the
component is unticked by default), a restart, then through kexguest: the drive has a
letter, DIR lists the files with their long names, a subfolder opens, and every file
reads back byte for byte (a small text, a name with non-ASCII letters, 3 MB of random
data). With --write, also the stage-3 writes (copy onto the drive, rename, delete, a
folder) and fsck.exfat on the image afterwards.

usage: exfattest.py [SETUP.EXE] [--write] [--keep]   Exit 0 and "PASS" when all passed.
Work in /tmp/exfattest. GPLv2."""
import hashlib
import os
import subprocess
import sys
import time
from pathlib import Path

ROOT = Path(__file__).resolve().parents[2]
sys.path.insert(0, str(ROOT / "tests/vm"))
from guestvm import GuestVM  # noqa: E402

W = Path("/tmp/exfattest")
args = [a for a in sys.argv[1:] if not a.startswith("--")]
setup = args[0] if args else "/home/claude/build/installer/KernelExEx-setup.exe"
WRITE = "--write" in sys.argv
results = []


def check(name, ok, detail=""):
    results.append(ok)
    print(("PASS " if ok else "FAIL ") + name + ("" if ok else f": {str(detail)[:800]}"), flush=True)


def run(*c, **k):
    return subprocess.run([str(x) for x in c], check=True, **k)


# the disk: 256 MiB, one partition at 1 MiB, type 07, exFAT inside
W.mkdir(exist_ok=True)
put = W / "exfat_put"
run("cc", "-O1", "-o", put, ROOT / "tests/exfat/exfat_put.c", ROOT / "fs/exfat/exfat.c")
disk, part = W / "exfat.img", W / "part.img"
for f in (disk, part):
    f.unlink(missing_ok=True)
run("truncate", "-s", "256M", disk)
run("sfdisk", "-q", disk, input=b"label: dos\nstart=2048, type=07\n")
run("truncate", "-s", "255M", part)   # the partition: 1 MiB to the end
run("mkfs.exfat", "-q", "-L", "KEXEXFAT", part)
files = {
    "KEXEXFAT.TAG": b"KernelExEx exFAT test 42\r\n",   # a name only this disk has (the CD has a README)
    "Gr\u00fc\u00dfe aus M\u00fcnchen.txt": "Umlaute: \u00e4\u00f6\u00fc \u00df\r\n".encode("cp1252"),
    "Folder with a long name/inner file.bin": os.urandom(4096),
    "big.bin": os.urandom(3 * 1024 * 1024),
}
run(put, part, 0, "mkdir", "Folder with a long name")
for name, data in files.items():
    (W / "f.tmp").write_bytes(data)
    run(put, part, 0, "put", W / "f.tmp", name)
run("dd", f"if={part}", f"of={disk}", "bs=1M", "seek=1", "conv=notrunc,sparse", "status=none")
run("fsck.exfat", "-n", part, capture_output=True)

t0 = time.time()
with GuestVM(str(W / "vm"), files={setup: "C:\\KEXSETUP.EXE"}, keep="--keep" in sys.argv,
             extra=["-drive", f"file={disk},format=raw,if=ide,index=1",
                    "-chardev", f"file,id=dbg,path={W / 'debugcon.log'},append=on", "-device", "isa-debugcon,chardev=dbg"]) as g:
    a = g.agent
    a.codepage = "cp1252"
    code, _ = a.run("C:\\KEXSETUP.EXE /S /EXFAT", timeout_ms=900000)
    check("KernelExEx setup /S /EXFAT", code == 0, f"exit {code:#x}")
    a = g.restart()
    a.codepage = "cp1252"
    letter = None
    for d in "DEFGHIJ":
        try:
            if "KEXEXFAT.TAG" in a.ls(f"{d}:\\").upper():
                letter = d
                break
        except Exception:
            continue
    check("the exFAT partition has a drive letter", letter is not None)
    if letter:
        listing = a.ls(f"{letter}:\\")
        print(listing.strip(), flush=True)
        check("DIR lists the long names", "Folder with a long name" in listing and "big.bin" in listing, listing)
        for name, data in files.items():
            path = f"{letter}:\\" + name.replace("/", "\\")
            try:
                got = a.get(path)
            except Exception as e:
                got = repr(e).encode()
            check(f"{name} reads back ({len(data)} bytes)", got == data,
                  f"{len(got)} bytes, sha1 {hashlib.sha1(got).hexdigest()[:12]}")
        if WRITE:
            a.put(b"written by Windows 98\r\n", f"{letter}:\\NEW.TXT")
            a.run(f"C:\\COMMAND.COM /C MD {letter}:\\NEWDIR", timeout_ms=60000)
            a.run(f"C:\\COMMAND.COM /C REN {letter}:\\KEXEXFAT.TAG KEXEXFAT.OLD", timeout_ms=60000)
            a.run(f"C:\\COMMAND.COM /C DEL {letter}:\\BIG.BIN", timeout_ms=60000)
            listing = a.ls(f"{letter}:\\")
            check("writes: new file, folder, rename, delete",
                  "NEW.TXT" in listing.upper() and "NEWDIR" in listing.upper()
                  and "KEXEXFAT.OLD" in listing.upper() and "BIG.BIN" not in listing.upper(), listing)
            a.restart(shutdown=True)
            time.sleep(30)
if WRITE:
    run("dd", f"if={disk}", f"of={part}", "bs=1M", "skip=1", "count=255", "status=none")
    fsck = subprocess.run(["fsck.exfat", "-n", str(part)], capture_output=True, text=True)
    check("fsck.exfat finds the volume clean after the writes", fsck.returncode == 0, fsck.stdout + fsck.stderr)
print(f"{time.time() - t0:.0f} s")
print("PASS" if all(results) else "FAIL")
sys.exit(0 if all(results) else 1)

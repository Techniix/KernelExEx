#!/usr/bin/env python3
"""fetch_usbwdm.py OUTDIR: the usb-wdm-free class drivers KernelExEx ships for Windows 98 SE
(https://github.com/yeokm1/usb-wdm-free, GPL-2.0-or-later), from a pinned commit, each file
checked against the project's own SHA256.TXT. The project commits its built drivers under
free/ (its build needs Microsoft's old compilers, which we do not use; porting its sources
to our toolchain is a later step), so we take those, unchanged, as a separate component.

OUTDIR/<driver>/ gets each driver's Windows 98 SE files, plus LICENSE.TXT and README.TXT."""
import hashlib
import re
import shutil
import subprocess
import sys
from pathlib import Path

REPO = "https://github.com/yeokm1/usb-wdm-free"
REV = "8f8ad83"   # 0.1.12, 2026-11-21
# driver -> its free/ folder for 98 SE. Left out: uac1 (for virtual machines only, its
# README says), noaud, usbflop (needs NUSB's storage drivers), cdcnet (our kexcdce and
# kexrndis), xpad98 (our kexpad; compare first).
DRIVERS = {
    "usbcom": "serial/usbcom/w98se-me",
    "usbprn": "print/usbprn/w98se",
    "rtl815x": "net/rtl815x/w98se-me",
    "ax88179": "net/ax88179/w98se-me",
    "ax88772": "net/ax88772/w98se-me",
    "sr9700": "net/sr9700/w98se-me",
    "uvc98": "video/uvc98/w98se-me",
    "uac2": "audio/uac2/w98se-me",
    "usbmidi": "audio/usbmidi/w98se",
    "absptr": "hid/absptr/w98se-me",
    "libusb0": "generic/libusb0/w98se-me",
}


def main():
    out = Path(sys.argv[1]).resolve()
    src = out.parent / (out.name + ".src")
    if not (src / ".git").is_dir():
        subprocess.run(["git", "clone", "-q", REPO, str(src)], check=True)
    subprocess.run(["git", "-C", str(src), "checkout", "-q", "-f", REV], check=True)
    sums = {}
    for line in (src / "SHA256.TXT").read_text("latin-1").splitlines():
        m = re.match(r"([0-9a-fA-F]{64})\s+\*?(.+)", line.strip())
        if m:
            sums[m.group(2).replace("\\", "/")] = m.group(1).lower()
    shutil.rmtree(out, ignore_errors=True)
    for name, folder in DRIVERS.items():
        (out / name).mkdir(parents=True)
        for f in sorted((src / "free" / folder).iterdir()):
            rel = f"free/{folder}/{f.name}"
            if rel not in sums:
                raise SystemExit(f"{rel}: not in SHA256.TXT")
            if hashlib.sha256(f.read_bytes()).hexdigest() != sums[rel]:
                raise SystemExit(f"{rel}: SHA-256 differs from SHA256.TXT")
            shutil.copy(f, out / name / f.name)
    shutil.copy(src / "LICENSE", out / "LICENSE.TXT")
    rev = subprocess.run(["git", "-C", str(src), "rev-parse", "HEAD"], capture_output=True, text=True).stdout.strip()
    (out / "README.TXT").write_bytes(f"""usb-wdm-free USB class drivers, as shipped with KernelExEx
==========================================================

By yeokm1 and contributors: {REPO}
Free software under the GNU General Public License, version 2 or later
(LICENSE.TXT). Source: commit {rev} (release 0.1.12). These drivers
are built by KernelExEx from that source (toolchain/wdm/build_usbwdm.py, clang, no
Microsoft tools): usbcom, absptr, uvcm2 (uvc98), usbmidi, the libusb0 driver and
uac2wdm (uac2). The others are the project's own builds, unchanged, each checked
against its SHA256.TXT.

usbcom   USB serial adapters (CDC-ACM and common chips) as COM ports
usbprn   USB printers and USB-to-parallel cables (ports USB001, ...)
rtl815x  Realtek RTL8152/8153/8156/8157 USB Ethernet
ax88179  ASIX AX88179/AX88178A USB Gigabit Ethernet
ax88772  ASIX AX88772B/C, CoreChips SR9800 USB Fast Ethernet
sr9700   CoreChips SR9700 USB Ethernet
uvc98    USB webcams (UVC)
uac2     USB Audio Class 2.0
usbmidi  USB MIDI
absptr   absolute pointing devices (virtual machines' USB tablet)
libusb0  libusb-win32 0.1.12.2 (driver and library, for programs that use it)

Webcams and USB audio need isochronous transfers. They work on Windows' own USB
drivers (UHCI/OHCI ports) and, for USB 2.0 (high-speed) devices, on KernelExEx's
USB 2.0 driver (tested in the emulator). USB 1.1 audio devices plugged into a USB 2.0
port through a hub are not tested on real hardware yet.
Known issues and everything else: {REPO}
""".replace("\n", "\r\n").encode())
    print(f"{out}: {len(DRIVERS)} drivers from {rev}")


if __name__ == "__main__":
    main()

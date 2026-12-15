#!/usr/bin/env python3
"""Our drivers in 86Box (README decision 1: a release is tested in 86Box too), on a
device 86Box has and QEMU's rig does not use, set up the way a user does it: the device
is in the machine, KernelExEx setup /S runs on the settled 86Box image (English 98 SE,
ASUS P3B-F), setup's "Recommended" picks the driver for the hardware it finds, Windows
restarts and installs it, then the device is used.

Cases:
  rl   Realtek RTL8139C+ PCI (86Box "rtl8139c+", SLiRP) with kexrl.sys + kexbsd.sys:
       setup selects KexRl; after the restarts the card has no Device Manager problem,
       gets an address by DHCP and pings the SLiRP gateway (10.0.2.2).

usage: drv86.py CASE [SETUP.EXE] [--keep]   Exit 0 and "PASS" when all passed. GPLv2."""
import subprocess
import sys
import time
from pathlib import Path

HERE = Path(__file__).resolve().parent
sys.path.insert(0, str(HERE))
from box86 import Box86  # noqa: E402
import proberun  # noqa: E402

CASES = {
    "rl": {
        "what": "kexrl.sys (Realtek RTL8139C+) in 86Box",
        "cfg": {"Network": {"net_01_card": "rtl8139c+", "net_01_net_type": "slirp", "net_01_link": "0"}},
        "component": "KexRl",
        "dev": "VEN_10EC&DEV_8139",
        "net": True,
    },
}

args = [a for a in sys.argv[1:] if not a.startswith("--")]
if not args or args[0] not in CASES:
    sys.exit(__doc__)
case = CASES[args[0]]
setup = args[1] if len(args) > 1 else "/home/claude/build/installer/KernelExEx-setup.exe"
results = []


def check(name, ok, detail=""):
    results.append(ok)
    print(("PASS " if ok else "FAIL ") + name + ("" if ok else f": {str(detail)[:800]}"), flush=True)


def components(a):
    """setup's record of what it installed (HKLM\\Software\\KernelEx\\Components)"""
    a.run("C:\\WINDOWS\\REGEDIT.EXE /E C:\\KC.REG HKEY_LOCAL_MACHINE\\Software\\KernelEx\\Components",
          timeout_ms=300000)
    return a.get("C:\\KC.REG").decode("cp1252", "replace")


def problems(a):
    """kexinfo's report of devices with a problem (Device Manager's yellow marks)"""
    a.run("C:\\WINDOWS\\KERNELEX\\KEXINFO.EXE /q", timeout_ms=600000)
    for name in ("C:\\KEXINFO.TXT", "C:\\WINDOWS\\KEXINFO.TXT"):
        try:
            return a.get(name).decode("cp1252", "replace")
        except Exception:
            continue
    return ""


t0 = time.time()
print(case["what"], flush=True)
files = {setup: "C:\\KEXSETUP.EXE"}
if case.get("net"):
    files[str(proberun.build("netprobe", False))] = "C:\\NETPROBE.EXE"
b = Box86(f"/tmp/drv86-{args[0]}", base="/home/claude/vm/settled-86box.img", keep="--keep" in sys.argv,
          extra=case["cfg"], files=files)
try:
    a = b.agent
    a.codepage = "cp1252"
    code, _ = a.run("C:\\KEXSETUP.EXE /S", timeout_ms=1800000)
    check("setup /S", code == 0, f"exit {code}")
    comps = components(a)
    check(f"setup chose {case['component']} for the device it found", case["component"] in comps, comps[-400:])
    a = b.restart()   # Windows installs the driver for the device at this start
    a = b.restart()   # and the device starts with it after this one
    a.codepage = "cp1252"
    rep = problems(a)
    dev = [l for l in rep.splitlines() if case["dev"] in l.upper()]
    print("\n".join(dev), flush=True)
    check("the device is there without a Device Manager problem (kexinfo)",
          dev and not any("PROBLEM" in l for l in dev), rep[-1500:])
    if case.get("net"):
        a.run("C:\\NETPROBE.EXE", timeout_ms=300000)
        np = a.get("C:\\NETPROBE.TXT").decode("cp1252", "replace")
        print(np.strip(), flush=True)
        check("the card is up with an IPv4 address from DHCP (GetAdaptersAddresses)", "10.0.2." in np, np)
        a.run("C:\\COMMAND.COM /C PING -n 4 10.0.2.2 > C:\\PING.TXT", timeout_ms=300000)
        ping = a.get("C:\\PING.TXT").decode("cp1252", "replace")
        check("ping 10.0.2.2 (86Box's SLiRP gateway) answers", "Reply from 10.0.2.2" in ping, ping)
finally:
    b.close()
print(f"{time.time() - t0:.0f} s")
print("PASS" if all(results) else "FAIL")
sys.exit(0 if all(results) else 1)

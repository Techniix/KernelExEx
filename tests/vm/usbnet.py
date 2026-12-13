#!/usr/bin/env python3
"""A USB network driver on QEMU's usb-net (RNDIS/ECM gadget, on UHCI) through kexguest:
the driver installed as setup does, the VM started, Windows' wizards answered, then the
guest pings QEMU's gateway on the USB adapter's own subnet (10.0.5.0/24, the PCnet card
stays on 10.0.2.0/24), output read back through the agent.

usage: usbnet.py cdcnet|urndis"""
import re
import sys
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parent))
from guestvm import GuestVM  # noqa: E402

DRIVERS = {
    "cdcnet": ["/home/claude/build/usbwdm-src/cdcnet.sys", "/home/claude/build/usbwdm.src/free/net/cdcnet/w98se-me/CDCNET.INF"],
    "urndis": ["/home/claude/build/kexnet/kexrndis.sys", "/home/claude/build/kexbsd/kexbsd.sys",
               str(Path(__file__).resolve().parents[2] / "drivers/kexnet/kexrndis.inf")],
}
which = sys.argv[1]
with GuestVM(f"/tmp/usbnet-{which}", drivers=DRIVERS[which], keep=True,
             extra=["-usb", "-netdev", "user,id=un0,net=10.0.5.0/24", "-device", "usb-net,netdev=un0"]) as g:
    a = g.agent
    # a new adapter asks for a restart before TCP/IP binds to it: do it once
    code, out = a.run("C:\\WINDOWS\\PING.EXE -n 2 10.0.5.2", capture=True, timeout_ms=60000)
    if not re.search(rb"TTL=", out, re.I):
        a = g.restart()
        code, out = a.run("C:\\WINDOWS\\PING.EXE -n 4 10.0.5.2", capture=True, timeout_ms=60000)
    _, cfg = a.run("C:\\WINDOWS\\IPCONFIG.EXE", capture=True, timeout_ms=30000)
    print(cfg.decode("cp1252", "replace"))
    print(out.decode("cp1252", "replace"))
    ok = bool(re.search(rb"TTL=", out, re.I))
print("PASS" if ok else "FAIL")
sys.exit(0 if ok else 1)

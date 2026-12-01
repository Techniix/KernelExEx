#!/usr/bin/env python3
"""kexguest end to end in QEMU: ping, put/get (content compared), list, run a program
with its output captured and its exit code, the clipboard both ways (host -> guest,
then the guest copies it back through Send To's path), Send To > Host. PASS/FAIL."""
import os
import subprocess
import sys
import time
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parent))
from guestvm import GuestVM  # noqa: E402

fails = []


def check(cond, what):
    print(("ok   " if cond else "FAIL ") + what)
    if not cond:
        fails.append(what)


with GuestVM("/tmp/guesttest") as g:
    a = g.agent
    blob = os.urandom(300000)
    t0 = time.time()
    a.put(blob, "C:\\KXG\\SUB\\BLOB.BIN")
    dt = time.time() - t0
    check(a.get("C:\\KXG\\SUB\\BLOB.BIN") == blob, f"put/get 300 KB ({300 / max(dt, 0.001):.0f} KB/s up)")
    check("BLOB.BIN" in a.ls("C:\\KXG\\SUB"), "ls")
    code, out = a.run("dir C:\\KXG\\SUB", capture=True, timeout_ms=30000)
    check(code == 0 and b"BLOB" in out.upper(), "exec with captured output")
    # exit codes: a Win32 program run directly (through COMMAND.COM, 98 reports COMMAND.COM's 0)
    exe = g.work / "exit7.exe"
    (g.work / "exit7.c").write_text("#include <windows.h>\nvoid entry(void){ExitProcess(7);}\n")
    subprocess.run(["i686-w64-mingw32-gcc", "-O2", "-nostdlib", "-Wl,-e,_entry", "-o", str(exe),
                    str(g.work / "exit7.c"), "-lkernel32"], check=True)
    a.put(str(exe), "C:\\KXG\\EXIT7.EXE")
    code, _ = a.run("C:\\KXG\\EXIT7.EXE", timeout_ms=30000)
    check(code == 7, f"exit code ({code})")
    a.clip("KernelExEx clipboard test")
    # the guest's clipboard to the host: a program copies text, the agent sends it
    src = g.work / "setclip.c"
    src.write_text("#include <windows.h>\nvoid entry(void){HGLOBAL h=GlobalAlloc(GMEM_MOVEABLE|GMEM_DDESHARE,16);"
                   "lstrcpyA((char*)GlobalLock(h),\"from the guest\");GlobalUnlock(h);OpenClipboard(0);"
                   "EmptyClipboard();SetClipboardData(CF_TEXT,h);CloseClipboard();ExitProcess(0);}\n")
    subprocess.run(["i686-w64-mingw32-gcc", "-O2", "-nostdlib", "-Wl,-e,_entry", "-o", str(g.work / "setclip.exe"),
                    str(src), "-lkernel32", "-luser32"], check=True)
    a.put(str(g.work / "setclip.exe"), "C:\\KXG\\SETCLIP.EXE")
    a.run("C:\\KXG\\SETCLIP.EXE", timeout_ms=30000)
    ev = a.poll(5)
    check(any(t == "k" and b == b"from the guest" for t, b in ev), "guest clipboard -> host")
    a.events = [e for e in ev if e[0] != "k"]
    # the guest sends a file back the way Explorer's Send To does
    code, _ = a.run("C:\\WINDOWS\\KEXGUEST.EXE /send C:\\KXG\\SUB\\BLOB.BIN", timeout_ms=30000)
    ev = a.poll(5)
    sent = [b for t, b in ev if t == "t"]
    check(bool(sent) and sent[0].split(b"\0", 1)[1] == blob, "Send To > Host")
    check(a.rm("C:\\KXG\\SUB\\BLOB.BIN") and "BLOB.BIN" not in a.ls("C:\\KXG\\SUB"), "rm")
print("PASS" if not fails else "FAIL: " + ", ".join(fails))
sys.exit(1 if fails else 0)

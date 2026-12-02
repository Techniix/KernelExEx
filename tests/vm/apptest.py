#!/usr/bin/env python3
"""apptest.py: run current applications on Windows 98 SE + KernelExEx in QEMU, through
kexguest. Base image: tests/vm/kexbase.py's kexex-installed.img (KernelExEx installed).
Fresh API libraries from the build directories are copied over the installed ones, so a
fix is tested without rebuilding the image.

usage: apptest.py [7zip] [vlc] [--keep] [--cpu=QEMU CPU model (default pentium2)]
  7zip  7-Zip 26.06: silent install, 7z.exe archives and tests a file, 7zFM.exe and
        7zG.exe start and stay running
  vlc   VLC 3.0.24 (the win32 zip, unpacked): vlc.exe --version, then the Qt interface
        starts and stays running, then it plays a generated WAV file to its end

Downloads (checked by SHA-256) go to /home/claude/apps.
"""
import hashlib
import os
import struct
import subprocess
import sys
import time
import math
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parent))
from guestvm import GuestVM  # noqa: E402

APPS = Path("/home/claude/apps")
BASE = os.environ.get("APPTEST_BASE", "/home/claude/vm/kexex-installed.img")
STILL_RUNNING = 0xFFFFFFFD
APP = {
    "7zip": ("7z2606.exe", "https://github.com/ip7z/7zip/releases/download/26.06/7z2606.exe",
             "5e38f80c3752de43887e7a99ad10668c14bf64dcc929a636510b54616ea7dec7"),
    "npp": ("npp.7.9.2.portable.zip",
            "https://github.com/notepad-plus-plus/notepad-plus-plus/releases/download/v7.9.2/npp.7.9.2.portable.zip",
            None),
    "mypal": ("mypal-68.14.0.en-US.win32.zip",
              "https://github.com/Feodor2/Mypal68/releases/download/68.14.0b/mypal-68.14.0.en-US.win32.zip", None),
    "vlc": ("vlc-3.0.24-win32.zip", "https://download.videolan.org/pub/videolan/vlc/3.0.24/win32/vlc-3.0.24-win32.zip",
            "8511356afd680817f3aea624c63032d0936f3d77b2175fb36c8fc16adf9744e8"),
}
FRESH = {  # built file -> installed path
    "/home/claude/build/win9x/kexrt.dll": "C:\\WINDOWS\\KernelEx\\kexrt.dll",
    "/home/claude/build/core/kexbases.dll": "C:\\WINDOWS\\KernelEx\\kexbases.dll",
    "/home/claude/build/core/kexbasen.dll": "C:\\WINDOWS\\KernelEx\\kexbasen.dll",
    "/home/claude/build/win9x/dbghelp.dll": "C:\\WINDOWS\\KernelEx\\dbghelp.dll",
    "/home/claude/build/win9x/kextls.dll": "C:\\WINDOWS\\KernelEx\\kextls.dll",
    "/home/claude/build/win9x/bcrypt.dll": "C:\\WINDOWS\\KernelEx\\bcrypt.dll",
    "/home/claude/build/win9x/winhttp.dll": "C:\\WINDOWS\\KernelEx\\winhttp.dll",
    "/home/claude/build/win9x/normaliz.dll": "C:\\WINDOWS\\KernelEx\\normaliz.dll",
    "/home/claude/build/core/auxiliary/psapi.dll": "C:\\WINDOWS\\KernelEx\\psapi.dll",
    "/home/claude/build/core/auxiliary/uxtheme.dll": "C:\\WINDOWS\\KernelEx\\uxtheme.dll",
    "/home/claude/build/core/auxiliary/wtsapi32.dll": "C:\\WINDOWS\\KernelEx\\wtsapi32.dll",
    "/home/claude/build/core/KernelEx.dll": "C:\\WINDOWS\\KernelEx\\KernelEx.dll",
}
import os
if os.environ.get("KEXDBG"):   # debug KernelEx core: its log (unresolved imports...) to /tmp/apptest-debugcon.log
    for n in ("KernelEx.dll", "kexbases.dll", "kexbasen.dll"):
        FRESH["/home/claude/build/core-dbg/" + n] = "C:\\WINDOWS\\KernelEx\\" + n
# KEXAPIHOOK=1: KernelEx core with its API hook and kexApiHook.dll (build_core.py --apihook,
# /home/claude/build/core-apihook): Mypal's API calls logged to C:\MYPAL\*.log
APIHOOK = bool(os.environ.get("KEXAPIHOOK"))
if APIHOOK:
    for n in ("KernelEx.dll", "kexApiHook.dll"):
        FRESH["/home/claude/build/core-apihook/" + n] = "C:\\WINDOWS\\KernelEx\\" + n
APISETS = Path("/home/claude/build/apisets")   # net/apisets/gen_apisets.py
for f in sorted(APISETS.glob("api-ms-win-*.dll")):
    FRESH[str(f)] = "C:\\WINDOWS\\KernelEx\\" + f.name
# what setup registers for the DLLs above (KernelEx's own KnownDLLs), as a .reg
KNOWN = """REGEDIT4

[HKEY_LOCAL_MACHINE\\Software\\KernelEx\\KnownDLLs]
"DBGHELP"="DBGHELP.DLL"
"NORMALIZ"="NORMALIZ.DLL"
""" + "".join(f'"{f.stem.upper()}"="{f.name}"\n' for f in sorted(APISETS.glob("api-ms-win-*.dll"))) + """
[HKEY_LOCAL_MACHINE\\Software\\KernelEx\\AppSettings\\Configs]
"*\\\\DLLLOAD.EXE"="WINXP"
""" + ("""
[HKEY_LOCAL_MACHINE\\Software\\KernelEx\\AppSettings\\Configs]
"C:\\\\MYPAL\\\\MYPAL.EXE"="WINXP"

[HKEY_LOCAL_MACHINE\\Software\\KernelEx\\AppSettings\\Flags]
"C:\\\\MYPAL\\\\MYPAL.EXE"=dword:00000008
""" if APIHOOK else "")   # an exact path's Flags entry hides the wildcard Configs entry: both given


def fetch(name):
    f, url, sha = APP[name]
    p = APPS / f
    if not p.exists():
        APPS.mkdir(parents=True, exist_ok=True)
        subprocess.run(["curl", "-sL", "-o", str(p), url], check=True)
    if sha and hashlib.sha256(p.read_bytes()).hexdigest() != sha:
        sys.exit(f"{p}: SHA-256 mismatch")
    return p


def wav(path, seconds=3):
    rate = 22050
    data = b"".join(struct.pack("<h", int(8000 * math.sin(2 * math.pi * 440 * i / rate)))
                    for i in range(rate * seconds))
    Path(path).write_bytes(b"RIFF" + struct.pack("<I", 36 + len(data)) + b"WAVEfmt " +
                           struct.pack("<IHHIIHH", 16, 1, 1, rate, rate * 2, 2, 16) + b"data" +
                           struct.pack("<I", len(data)) + data)


results = []


def check(name, ok, detail=""):
    results.append((name, ok))
    print(f"{'PASS' if ok else 'FAIL'} {name}{': ' + detail if detail else ''}", flush=True)


def crash_box(a):
    """the text of an error or "illegal operation" box on screen, or "" """
    w = a.windows()
    # a top-level dialog (child dialogs inside a program's own window are indented)
    tops = [l for l in w.splitlines() if l.startswith('"') and l.rstrip().endswith("[#32770]")]
    return w if tops else ""


def stays_running(a, cmd, secs=20):
    """started and still running after secs, with no error box on screen"""
    code, _ = a.run(cmd, timeout_ms=secs * 1000)
    box = crash_box(a)
    if box:
        print(box)
    return code == STILL_RUNNING and not box, code


SHOTS = Path("/tmp/apptest-shots")
G = None


def shot(name):
    SHOTS.mkdir(exist_ok=True)
    return G.screenshot(str(SHOTS / f"{name}.png"))


def apply_settings(a):
    """the repository's per-program KernelEx modes (apilibs/settings.reg), as setup imports them"""
    a.put(str(Path(__file__).resolve().parents[2] / "apilibs/settings.reg"), "C:\\KXSET.REG")
    a.run("C:\\WINDOWS\\REGEDIT.EXE /s C:\\KXSET.REG", timeout_ms=60000)
    Path("/tmp/apptest-known.reg").write_text(KNOWN.replace("\n", "\r\n"))
    a.put("/tmp/apptest-known.reg", "C:\\KXKNOWN.REG")
    a.run("C:\\WINDOWS\\REGEDIT.EXE /s C:\\KXKNOWN.REG", timeout_ms=60000)


def test_7zip(a):
    a.put(str(fetch("7zip")), "C:\\7ZSETUP.EXE")
    code, _ = a.run("C:\\7ZSETUP.EXE /S /D=C:\\7ZIP", timeout_ms=300000)
    check("7-Zip silent install", code == 0 and "7Z.EXE" in a.ls("C:\\7ZIP").upper(), f"exit {code}")
    a.put(__file__, "C:\\SAMPLE.TXT")
    code, out = a.run("C:\\7ZIP\\7z.exe a C:\\T.7Z C:\\SAMPLE.TXT", capture=True, timeout_ms=120000)
    # output captured through COMMAND.COM: its exit code is always 0 on 98, so check the text
    check("7z.exe a (create .7z)", b"Everything is Ok" in out, f"{out[-200:]!r}")
    code, out = a.run("C:\\7ZIP\\7z.exe t C:\\T.7Z", capture=True, timeout_ms=120000)
    check("7z.exe t (test archive)", b"Everything is Ok" in out, f"{out[-200:]!r}")
    code, out = a.run("C:\\7ZIP\\7z.exe a -tzip C:\\T.ZIP C:\\SAMPLE.TXT", capture=True, timeout_ms=120000)
    check("7z.exe a -tzip", b"Everything is Ok" in out, f"{out[-200:]!r}")
    try:
        got = a.get("C:\\T.7Z")
    except FileNotFoundError:
        got = b""
    check("archive readable on the host", got[:6] == b"7z\xbc\xaf\x27\x1c", f"{len(got)} bytes")
    ok, code = stays_running(a, "C:\\7ZIP\\7zFM.exe")
    check("7zFM.exe (File Manager) starts", ok, f"exit {code:#x}, {shot('7zfm')}")
    code, _ = a.run("C:\\7ZIP\\7zG.exe a C:\\T2.7Z C:\\SAMPLE.TXT", timeout_ms=120000)  # progress window
    check("7zG.exe (GUI) compresses and exits", code == 0 and "T2.7Z" in a.ls("C:\\").upper(), f"exit {code:#x}")


def test_npp(a):
    d = "C:\\NPP"
    ok, code = stays_running(a, d + "\\notepad++.exe C:\\KXSET.REG", 60)
    w = a.windows()
    check("Notepad++ 7.9.2 starts and opens a file", ok and "Notepad++" in w and "[Scintilla] REGEDIT4" in w,
          f"exit {code:#x}, {shot('npp')}\n{w[:800]}")
    a.kill("notepad++.exe")


def test_mypal(a):
    exe = "C:\\MYPAL\\mypal.exe"
    try:
        code, _ = a.run(exe + " about:blank", timeout_ms=180000)
    except TimeoutError:
        check("Mypal 68 starts (a browser window, no error box)", False,
              f"the VM stopped answering: {shot('mypal-hang')}, EIP {G.vm.eip() or 0:#x}")
        return
    w = a.windows()
    box = crash_box(a)
    check("Mypal 68 starts (a browser window, no error box)", code == STILL_RUNNING and "Mypal" in w and not box,
          f"exit {code:#x}, {shot('mypal')}\n{w[:1500]}")
    a.kill("mypal.exe")
    if APIHOOK:   # the API logs, to /tmp/apptest-apilog
        out = Path("/tmp/apptest-apilog")
        out.mkdir(exist_ok=True)
        for line in a.ls("C:\\MYPAL").splitlines():
            n = line.split()[-1] if line.split() else ""
            if n.upper().endswith(".LOG"):
                (out / n).write_bytes(a.get("C:\\MYPAL\\" + n))
                print("API log:", out / n)
    if box:   # which DLL does not load, and why
        a.put("/home/claude/build/core/dllload.exe", "C:\\DLLLOAD.EXE")
        for dll in ("xul.dll",):
            code, _ = a.run(f"C:\\DLLLOAD.EXE C:\\MYPAL\\{dll}", timeout_ms=60000)
            print(f"  {dll}: exit {code}", a.get("C:\\DLLLOAD.TXT").decode("latin-1").strip())
            w = crash_box(a)
            if w:
                print(w)
                a.kill("dllload.exe")


def vlc_log(a, name):
    try:
        data = a.get("C:\\VLC.LOG")
        Path(f"/tmp/apptest-{name}.log").write_bytes(data)
        a.rm("C:\\VLC.LOG")
        return data.decode("cp949", "replace")
    except FileNotFoundError:
        return ""


def test_vlc(a):
    d = "C:\\vlc-3.0.24"
    v = d + "\\vlc.exe"
    log = "--file-logging --logfile=C:\\VLC.LOG --verbose=2"
    code, _ = a.run(f"{d}\\vlc-cache-gen.exe {d}\\plugins", timeout_ms=600000)
    check("vlc-cache-gen (plugin cache)", code == 0 and "PLUGINS.DAT" in a.ls(d + "\\plugins").upper(), f"exit {code:#x}")
    code, _ = a.run(f"{v} --no-qt-privacy-ask", timeout_ms=90000)
    w = a.windows()
    check("VLC Qt interface starts", code == STILL_RUNNING and "VLC" in w.upper() and not crash_box(a),
          f"exit {code:#x}, {shot('vlc-qt')}\n{w[:600]}")
    a.kill("vlc.exe")
    wav("/tmp/apptest-tone.wav")
    a.put("/tmp/apptest-tone.wav", "C:\\TONE.WAV")
    code, _ = a.run(f"{v} -I dummy --play-and-exit {log} C:\\TONE.WAV", timeout_ms=120000)
    box = crash_box(a)
    text = vlc_log(a, "vlc-wav")
    check("VLC decodes a WAV to its end and exits", code == 0 and not box and 'using audio decoder module "araw"' in text,
          f"exit {code:#x}\n{box}")
    subprocess.run(["ffmpeg", "-y", "-loglevel", "error", "-f", "lavfi", "-i", "testsrc=size=320x240:rate=25:duration=30",
                    "-c:v", "libx264", "-pix_fmt", "yuv420p", "-preset", "ultrafast", "/tmp/apptest-clip.mp4"], check=True)
    a.put("/tmp/apptest-clip.mp4", "C:\\CLIP.MP4")
    code, _ = a.run(f"{v} -I dummy --play-and-exit {log} C:\\CLIP.MP4", timeout_ms=5000)
    img = None
    for _ in range(60):   # the video window appears once the first picture is decoded
        if "VLC (" in a.windows():
            time.sleep(3)
            img = shot("vlc-video")
            break
        time.sleep(2)
    for _ in range(90):   # 30 s of video on an emulated CPU
        if "VLC (" not in a.windows():
            break
        time.sleep(2)
    box = crash_box(a)
    a.kill("vlc.exe")
    text = vlc_log(a, "vlc-mp4")
    used = [l.split(" debug: ")[1] for l in text.splitlines() if 'using vout display module' in l
            or 'using video decoder module' in l]
    check("VLC plays an H.264 MP4 to its end (video window)",
          not box and img and "Received first picture" in text and "EOF reached" in text,
          f"{img}; {'; '.join(sorted(set(used)))}\n{box}")


def main():
    which = [x for x in sys.argv[1:] if not x.startswith("--")] or ["7zip", "vlc"]
    # APPTEST_NOFRESH=1: test exactly what setup installed in APPTEST_BASE
    files = {} if os.environ.get("APPTEST_NOFRESH") else {k: v for k, v in FRESH.items() if Path(k).exists()}
    if "npp" in which:
        d = Path("/tmp/apptest-npp/NPP")   # copied in as C:\\NPP
        if not d.exists():
            d.mkdir(parents=True)
            subprocess.run(["unzip", "-qo", str(fetch("npp")), "-d", str(d)], check=True)
        files[str(d)] = "C:\\"
    if "mypal" in which:
        d = Path("/tmp/apptest-mypal/MYPAL")   # copied in as C:\\MYPAL
        if not d.exists():
            d.parent.mkdir(parents=True, exist_ok=True)
            subprocess.run(["unzip", "-qo", str(fetch("mypal")), "-d", str(d.parent)], check=True)
            (d.parent / "mypal").rename(d)
        files[str(d)] = "C:\\"
    if "vlc" in which:
        d = Path("/tmp/apptest-vlc")
        if not (d / "vlc-3.0.24").exists():
            d.mkdir(parents=True, exist_ok=True)
            subprocess.run(["unzip", "-qo", str(fetch("vlc")), "-d", str(d)], check=True)
        files[str(d / "vlc-3.0.24")] = "C:\\"
    cpu = next((x.split("=", 1)[1] for x in sys.argv if x.startswith("--cpu=")), "pentium2")
    extra = ["-debugcon", "file:/tmp/apptest-debugcon.log"] if os.environ.get("KEXDBG") else []
    with GuestVM("/tmp/apptest", base=BASE, files=files, keep="--keep" in sys.argv, mem=256, cpu=cpu,
                 extra=extra) as g:
        g.agent.codepage = "cp949"   # the test image is Korean Windows 98 SE
        t0 = time.time()
        global G
        G = g
        apply_settings(g.agent)
        a = g.restart()   # KernelEx reads the per-program modes when Windows starts
        a.codepage = "cp949"
        for name in which:
            {"7zip": test_7zip, "vlc": test_vlc, "npp": test_npp, "mypal": test_mypal}[name](a)
        print(f"{time.time() - t0:.0f} s")
    bad = [n for n, ok in results if not ok]
    print("PASS" if not bad else "FAIL: " + ", ".join(bad))
    sys.exit(1 if bad else 0)


if __name__ == "__main__":
    main()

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
  python  Python 3.4.4 (the MSI's files, unpacked on the host with msiextract: Windows 98
        has no Windows Installer 2): python.exe runs a script that checks the version,
        os/sys, hashlib + random (os.urandom = RtlGenRandom), threading, json, zlib,
        sqlite3, ctypes, socket and subprocess; then tkinter (Tcl/Tk 8.6) opens a window
  sdl2  SDL2 2.32.10 (official SDL2.dll) with tests/apps/sdl2test.c: init, a window and
        software renderer read back, timers, events, threads, audio subsystem, joysticks
  (npp, mypal: see test_npp, test_mypal)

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
# APPTEST_SOUND=1: an HD Audio device in the VM, its output captured; needs a base where
# KernelExEx set the device up (tests/bench/audiotest.py --keep leaves one)
SOUND = bool(os.environ.get("APPTEST_SOUND"))
SOUND_WAV = Path("/tmp/apptest-sound.wav")
sys.path.insert(0, str(Path(__file__).resolve().parent.parent / "bench"))
import wavcheck  # noqa: E402
STILL_RUNNING = 0xFFFFFFFD
APP = {
    "7zip": ("7z2606.exe", "https://github.com/ip7z/7zip/releases/download/26.06/7z2606.exe",
             "5e38f80c3752de43887e7a99ad10668c14bf64dcc929a636510b54616ea7dec7"),
    "npp": ("npp.7.9.2.portable.zip",
            "https://github.com/notepad-plus-plus/notepad-plus-plus/releases/download/v7.9.2/npp.7.9.2.portable.zip",
            None),
    "mypal": ("mypal-68.14.0.en-US.win32.zip",
              "https://github.com/Feodor2/Mypal68/releases/download/68.14.0b/mypal-68.14.0.en-US.win32.zip", None),
    "python": ("python-3.4.4.msi", "https://www.python.org/ftp/python/3.4.4/python-3.4.4.msi",
               "46c8f9f63cf02987e8bf23934b2f471e1868b24748c5bb551efcf4863b43ca6c"),
    "sdl2": ("SDL2-2.32.10-win32-x86.zip",
             "https://github.com/libsdl-org/SDL/releases/download/release-2.32.10/SDL2-2.32.10-win32-x86.zip",
             "d72b0728a315ab25ad43123b89baa2ab6fd7c335a43f737213685d29fd2aa4fe"),
    "sdl2dev": ("SDL2-devel-2.32.10-mingw.tar.gz",
                "https://github.com/libsdl-org/SDL/releases/download/release-2.32.10/SDL2-devel-2.32.10-mingw.tar.gz",
                "83a5d74012311edc3c0d40ea6faecbe57ad692aa033fa5dc273cc937e3938ff2"),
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
    "/home/claude/build/win9x/dnsapi.dll": "C:\\WINDOWS\\KernelEx\\dnsapi.dll",
    "/home/claude/build/core/auxiliary/psapi.dll": "C:\\WINDOWS\\KernelEx\\psapi.dll",
    "/home/claude/build/core/auxiliary/uxtheme.dll": "C:\\WINDOWS\\KernelEx\\uxtheme.dll",
    "/home/claude/build/core/auxiliary/wtsapi32.dll": "C:\\WINDOWS\\KernelEx\\wtsapi32.dll",
    "/home/claude/build/core/KernelEx.dll": "C:\\WINDOWS\\KernelEx\\KernelEx.dll",
    str(Path(__file__).resolve().parents[2] / "apilibs/CORE.INI"): "C:\\WINDOWS\\KernelEx\\core.ini",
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
# in setup's layout ($INSTDIR\apisets, KnownDLLs value "apisets\name"): the .reg below is
# imported in NOFRESH runs too, so it must say what setup says
for f in sorted(APISETS.glob("api-ms-win-*.dll")):
    FRESH[str(f)] = "C:\\WINDOWS\\KernelEx\\apisets\\" + f.name
# what setup registers for the DLLs above (KernelEx's own KnownDLLs), as a .reg
KNOWN = """REGEDIT4

[HKEY_LOCAL_MACHINE\\Software\\KernelEx\\KnownDLLs]
"DBGHELP"="DBGHELP.DLL"
"NORMALIZ"="NORMALIZ.DLL"
"DNSAPI"="DNSAPI.DLL"
""" + "".join(f'"{f.stem.upper()}"="apisets\\\\{f.name}"\n' for f in sorted(APISETS.glob("api-ms-win-*.dll"))) + """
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
    if tops and "&Details>>" in w and G is not None:
        # Windows' "illegal operation" box: open its details (module, address, registers)
        # so the log says where the program failed
        G.vm.key("alt-d", 2)
        w = a.windows()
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



def net_servers():
    """an http (8780) and an https (8781, kextest.lan, from a local test CA) server on the
    host, which the guest reaches as 10.0.2.2 (QEMU user networking); each page's script
    puts "<name> 42" in the title. Returns (CA certificate PEM path, stop function)."""
    import datetime
    import http.server
    import ssl
    import tempfile
    import threading
    from cryptography import x509
    from cryptography.hazmat.primitives import hashes, serialization
    from cryptography.hazmat.primitives.asymmetric import ec
    from cryptography.x509.oid import NameOID
    tmp = Path(tempfile.mkdtemp(prefix="apptest-net-"))
    now = datetime.datetime.now(datetime.timezone.utc)

    def cert(cn, issuer=None, ca=False):
        key = ec.generate_private_key(ec.SECP256R1())
        name = x509.Name([x509.NameAttribute(NameOID.COMMON_NAME, cn)])
        b = (x509.CertificateBuilder().subject_name(name).issuer_name(issuer[0].subject if issuer else name)
             .public_key(key.public_key()).serial_number(x509.random_serial_number())
             # from two days ago: the guest's clock may run hours behind the host's
             .not_valid_before(now - datetime.timedelta(days=2)).not_valid_after(now + datetime.timedelta(days=30)))
        if ca:
            b = b.add_extension(x509.BasicConstraints(ca=True, path_length=None), critical=True)
            b = b.add_extension(x509.KeyUsage(False, False, False, False, False, True, True, False, False),
                                critical=True)
        else:
            b = b.add_extension(x509.SubjectAlternativeName([x509.DNSName(cn)]), critical=False)
        return b.sign(issuer[1] if issuer else key, hashes.SHA256()), key

    ca = cert("KernelExEx test CA", ca=True)
    srv = cert("kextest.lan", ca)
    (tmp / "ca.pem").write_bytes(ca[0].public_bytes(serialization.Encoding.PEM))
    (tmp / "srv.pem").write_bytes(srv[0].public_bytes(serialization.Encoding.PEM))
    (tmp / "srv.key").write_bytes(srv[1].private_bytes(serialization.Encoding.PEM, serialization.PrivateFormat.PKCS8,
                                                       serialization.NoEncryption()))

    # media: a 4 s VP8 clip without sound, and one with Vorbis sound (WebM; Firefox decodes
    # both itself). The page's title says when playback has passed one second.
    media = {}
    for n, a in (("v.webm", ["-an"]), ("av.webm", ["-f", "lavfi", "-i", "sine=frequency=440:duration=4",
                                                    "-c:a", "libvorbis"])):
        f = tmp / n
        subprocess.run(["ffmpeg", "-loglevel", "error", "-y", "-f", "lavfi", "-i", "testsrc=size=320x240:rate=25:duration=4"]
                       + (a if n == "av.webm" else []) + ["-c:v", "libvpx", "-b:v", "300k"]
                       + (["-an"] if n == "v.webm" else []) + [str(f)], check=True)
        media["/" + n] = f.read_bytes()

    def video_page(src, muted=True):
        return (f"<html><head><title>KexVideo</title></head><body style='background:#202020'>"
                f"<video id='v' src='{src}' autoplay{' muted' if muted else ''} width='320' height='240'></video>"
                "<script>var v=document.getElementById('v');"
                "v.addEventListener('timeupdate',function(){if(v.currentTime>1)document.title='KexVideo '+(6*7);});"
                "v.addEventListener('error',function(){document.title='KexVideo error '+(v.error?v.error.code:'?');});"
                "</script></body></html>").encode()

    class Page(http.server.BaseHTTPRequestHandler):
        def do_GET(self):
            name = "KexTLS" if isinstance(self.connection, ssl.SSLSocket) else "KexNet"
            if self.path in media:
                body, ctype = media[self.path], "video/webm"
            elif self.path in ("/video", "/avideo"):
                # with a sound device the clip plays audibly (autoplay allowed by the test's
                # pref, see test_mypal); without one it stays muted as before
                body, ctype = video_page("/v.webm" if self.path == "/video" else "/av.webm",
                                         muted=not (SOUND and self.path == "/avideo")), "text/html"
            else:
                body, ctype = None, "text/html"
            if body is not None:
                self.send_response(200)
                self.send_header("Content-Type", ctype)
                self.send_header("Content-Length", str(len(body)))
                self.end_headers()
                self.wfile.write(body)
                return
            body = (f"<html><head><title>{name}</title></head><body style='background:#3060c0'>"
                    f"<h1 style='color:white'>{name} over the network</h1>"
                    f"<script>document.title='{name} '+(6*7);</script></body></html>").encode()
            self.send_response(200)
            self.send_header("Content-Type", "text/html")
            self.send_header("Content-Length", str(len(body)))
            self.end_headers()
            self.wfile.write(body)

        def log_message(self, *a):
            pass

    plain = http.server.ThreadingHTTPServer(("0.0.0.0", 8780), Page)
    tls = http.server.ThreadingHTTPServer(("0.0.0.0", 8781), Page)
    ctx = ssl.SSLContext(ssl.PROTOCOL_TLS_SERVER)
    ctx.load_cert_chain(tmp / "srv.pem", tmp / "srv.key")
    tls.socket = ctx.wrap_socket(tls.socket, server_side=True)
    for s in (plain, tls):
        threading.Thread(target=s.serve_forever, daemon=True).start()

    def stop():
        for s in (plain, tls):
            s.shutdown()
            s.server_close()
    return tmp / "ca.pem", stop


def mypal_page(a, exe, url, want, shot_name):
    """open url in a fresh Mypal; (title found, window text)"""
    code, _ = a.run(f"{exe} {url}", timeout_ms=60000)
    for _ in range(12):
        time.sleep(10)
        w = a.windows()
        if want in w or crash_box(a):
            break
    shot(shot_name)
    if os.environ.get("MYPAL_MOZLOG") and G is not None:
        # closed as a user closes it, so Mypal writes out its logs (killing loses them)
        G.vm.key("alt-f4", 1)
        time.sleep(20)
    a.kill("mypal.exe")
    time.sleep(5)
    return want in w and not crash_box(a), w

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
    if code == STILL_RUNNING and not box:
        # a local page: its title reaches the window only once the page (content process,
        # layout, script) has run
        Path("/tmp/apptest-kexpage.htm").write_text(
            "<html><head><title>KexPage</title></head><body style='background:#c03030'>"
            "<h1 style='color:white'>KernelExEx</h1><script>document.title='KexPage '+(6*7);</script>"
            "</body></html>\n")
        a.put("/tmp/apptest-kexpage.htm", "C:\\KEXPAGE.HTM")
        code2, _ = a.run(exe + " file:///C:/KEXPAGE.HTM", timeout_ms=60000)
        time.sleep(30)
        w = a.windows()
        box = crash_box(a)
        check("Mypal 68 shows a local page (title set by its script)", "KexPage 42" in w and not box,
              f"exit {code2:#x}, {shot('mypal-page')}\n{w[:1500]}")
        for pid, parent, threads, path in a.processes():   # content processes: mypal.exe -contentproc
            if "MYPAL" in path.upper():
                print(f"  process {pid:08x} parent {parent:08x} threads {threads} {path}")
        a.kill("mypal.exe")
        # the network: http, then https with a certificate from a CA given to Mypal
        # through Firefox's enterprise policies (distribution\policies.json)
        ca, stop = net_servers()
        try:
            a.put(str(ca), "C:\\KEXCA.PEM")
            Path("/tmp/apptest-policies.json").write_text(
                '{"policies": {"Certificates": {"Install": ["C:\\\\KEXCA.PEM"]}}}\n')
            a.run("C:\\COMMAND.COM /C MD C:\\MYPAL\\DISTRIBUTION", timeout_ms=30000)
            a.put("/tmp/apptest-policies.json", "C:\\MYPAL\\distribution\\policies.json")
            if SOUND:   # Firefox 68 blocks audible autoplay by default; this test's page needs it
                a.run("C:\\COMMAND.COM /C MD C:\\MYPAL\\DEFAULTS\\PREF", timeout_ms=30000)
                a.put(b'pref("media.autoplay.default", 0);\r\n', "C:\\MYPAL\\defaults\\pref\\kextest.js")
            Path("/tmp/apptest-hosts").write_bytes(b"127.0.0.1 localhost\r\n10.0.2.2 kextest.lan\r\n")
            a.put("/tmp/apptest-hosts", "C:\\WINDOWS\\HOSTS")
            ok, w = mypal_page(a, exe, "http://10.0.2.2:8780/", "KexNet 42", "mypal-http")
            check("Mypal 68 loads an http page from the network", ok, w[:1500])
            ok, w = mypal_page(a, exe, "https://kextest.lan:8781/", "KexTLS 42", "mypal-https")
            check("Mypal 68 loads an https page (TLS, local CA)", ok, w[:1500])
            ok, w = mypal_page(a, exe, "http://10.0.2.2:8780/video", "KexVideo 42", "mypal-video")
            check("Mypal 68 plays a VP8 video (WebM)", ok, w[:1500])
            before = SOUND_WAV.stat().st_size if SOUND and SOUND_WAV.exists() else 0
            ok, w = mypal_page(a, exe, "http://10.0.2.2:8780/avideo", "KexVideo 42", "mypal-avideo")
            check("Mypal 68 plays a VP8 + Vorbis video" + ("" if SOUND else " (no sound card in the VM)"),
                  ok, w[:1500])
            if SOUND:   # the clip's sound is a 440 Hz sine: did it reach the speakers?
                time.sleep(10)
                good, got = wavcheck.has_tone(SOUND_WAV, before)
                check(f"Mypal 68: the video's sound comes out of the HD Audio device {got}", good)
        finally:
            stop()
        if os.environ.get("MYPAL_MOZLOG"):   # Mozilla's own log (MOZ_LOG) of both processes
            out = Path("/tmp/apptest-mozlog")
            out.mkdir(exist_ok=True)
            for line in a.ls("C:\\").splitlines():
                n = line.split()[-1] if line.split() else ""
                if n.upper().startswith("MOZLOG"):
                    (out / n).write_bytes(a.get("C:\\" + n))
                    print("MOZ_LOG:", out / n)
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
        return data.decode("cp1252", "replace")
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


PYSCRIPT = r"""
import sys, os
out = open(r"C:\PYTEST.TXT", "w")
def check(name, f):
    try:
        r = f()
        out.write("ok %s %s\n" % (name, r))
    except Exception as e:
        out.write("FAILED %s %r\n" % (name, e))
    out.flush()
check("version", lambda: sys.version.split()[0])
check("platform", lambda: (sys.platform, sys.getwindowsversion()[:3], os.name))
check("os", lambda: (len(os.listdir("C:\\")) > 0, os.getcwd(), os.environ.get("WINDIR")))
import hashlib, random
check("hashlib", lambda: hashlib.sha256(b"abc").hexdigest()[:16] == "ba7816bf8f01cfea" or 1 / 0)
check("urandom", lambda: len(os.urandom(32)) == 32 or 1 / 0)
check("random", lambda: random.SystemRandom().randint(1, 6) in range(1, 7) or 1 / 0)
def th():
    import threading, queue
    q = queue.Queue()
    ts = [threading.Thread(target=lambda i=i: q.put(i * i)) for i in range(8)]
    [t.start() for t in ts]; [t.join() for t in ts]
    return sorted(q.get() for _ in range(8)) == [i * i for i in range(8)] or 1 / 0
check("threading", th)
import json, zlib
check("json+zlib", lambda: json.loads(zlib.decompress(zlib.compress(json.dumps({"a": [1, 2]}).encode())).decode()) == {"a": [1, 2]} or 1 / 0)
def sq():
    import sqlite3
    c = sqlite3.connect(":memory:"); c.execute("create table t(x)"); c.executemany("insert into t values(?)", [(i,) for i in range(100)])
    return c.execute("select sum(x) from t").fetchone()[0] == 4950 or 1 / 0
check("sqlite3", sq)
def ct():
    import ctypes
    return ctypes.windll.kernel32.GetTickCount() > 0 or 1 / 0
check("ctypes", ct)
def so():
    import socket
    a, b = socket.socket(), socket.socket()
    a.bind(("127.0.0.1", 0)); a.listen(1); b.connect(a.getsockname()); c, _ = a.accept()
    b.sendall(b"ping"); return c.recv(4) == b"ping" or 1 / 0
check("socket", so)
def sp():
    import subprocess
    return subprocess.call([sys.executable, "-c", "import sys; sys.exit(7)"]) == 7 or 1 / 0
check("subprocess", sp)
out.write("DONE\n"); out.close()
"""

TKSCRIPT = r"""
import tkinter
r = tkinter.Tk(); r.title("PyTk98"); tkinter.Label(r, text="Python 3.4 on Windows 98").pack()
r.after(30000, r.destroy); r.mainloop()
open(r"C:\PYTK.TXT", "w").write("tk %s\n" % tkinter.TkVersion)
"""


def unpack_python(a):
    """C:\\PY34.ZIP -> C:\\PY34 with 7-Zip in the guest (installed first if needed)"""
    try:
        have = "7Z.EXE" in a.ls("C:\\7ZIP").upper()
    except (FileNotFoundError, OSError):
        have = False
    if not have:
        a.run("C:\\7ZSETUP.EXE /S /D=C:\\7ZIP", timeout_ms=300000)
    code, out = a.run("C:\\7ZIP\\7z.exe x -y -oC:\\ C:\\PY34.ZIP", capture=True, timeout_ms=1800000)
    ok = b"Everything is Ok" in out
    check("Python 3.4 unpacked in the guest (7-Zip)", ok, f"{out[-300:]!r}")
    return ok


def test_python(a):
    if not unpack_python(a):
        return
    Path("/tmp/apptest-py.py").write_text(PYSCRIPT)
    a.put("/tmp/apptest-py.py", "C:\\PYTEST.PY")
    try:
        code, _ = a.run("C:\\PY34\\python.exe C:\\PYTEST.PY", timeout_ms=600000)
    except TimeoutError:
        code = None
    try:
        rep = a.get("C:\\PYTEST.TXT").decode("cp1252", "replace")
    except FileNotFoundError:
        rep = ""
    box = crash_box(a)
    print(rep)
    for l in rep.splitlines():
        if l.startswith(("ok ", "FAILED ")):
            name = l.split()[1]
            check(f"Python 3.4 {name}", l.startswith("ok "), l)
    check("Python 3.4 runs the script to its end", code == 0 and "DONE" in rep and not box, f"exit {code}\n{box}")
    Path("/tmp/apptest-tk.py").write_text(TKSCRIPT)
    a.put("/tmp/apptest-tk.py", "C:\\PYTK.PY")
    code, _ = a.run("C:\\PY34\\pythonw.exe C:\\PYTK.PY", timeout_ms=15000)
    time.sleep(10)
    w = a.windows()
    img = shot("python-tk")
    box = crash_box(a)
    check("Python 3.4 tkinter window (Tcl/Tk 8.6)", "PyTk98" in w and not box, f"exit {code:#x}, {img}\n{box or w[:600]}")
    a.kill("pythonw.exe")


def build_sdl2test():
    """tests/apps/sdl2test.c against the official SDL2 import library (no C runtime)"""
    exe = Path("/home/claude/build/sdl2test.exe")
    dev = Path("/tmp/apptest-sdl2dev")
    if not dev.exists():
        dev.mkdir(parents=True)
        subprocess.run(["tar", "-xzf", str(fetch("sdl2dev")), "-C", str(dev)], check=True)
    d = next(dev.glob("SDL2-*")) / "i686-w64-mingw32"
    sdk = Path("/home/claude/build/sdk")
    mi = (sdk / "MINGW_INCLUDE").read_text().strip()
    res = subprocess.run(["clang", "-print-resource-dir"], capture_output=True, text=True).stdout.strip()
    src = Path(__file__).resolve().parents[1] / "apps/sdl2test.c"
    subprocess.run(["clang", "--target=i686-w64-windows-gnu", "-march=i586", "-O2", "-ffreestanding", "-fno-builtin",
                    "-fno-stack-protector", "-nostdinc", "-isystem", f"{res}/include", "-isystem", f"{sdk}/include",
                    "-isystem", f"{mi}/../crt", "-isystem", mi, "-I", f"{d}/include/SDL2", "-c", str(src),
                    "-o", "/tmp/apptest-sdl2test.o"], check=True)
    subprocess.run(["ld.lld", "-m", "i386pe", "--subsystem", "windows", "-e", "_entrypoint", "/tmp/apptest-sdl2test.o",
                    f"{d}/lib/libSDL2.dll.a", f"-L{sdk}/lib", "-lkernel32", "-luser32", "-o", str(exe)], check=True)
    return exe


def test_sdl2(a):
    try:
        code, _ = a.run("C:\\SDL2\\SDL2TEST.EXE C:\\SDL2TEST.TXT", timeout_ms=180000)
    except TimeoutError:
        code = None
    try:
        rep = a.get("C:\\SDL2TEST.TXT").decode("cp1252", "replace")
    except FileNotFoundError:
        rep = ""
    box = crash_box(a)
    print(rep)
    for l in rep.splitlines():
        if ": ok" in l or ": FAILED" in l:
            check(f"SDL2 {l.split(':')[0]}", ": ok" in l, l)
    check("SDL2 test program runs to its end", code == 0 and "RESULT: PASS" in rep and not box, f"exit {code}\n{box}")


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
    if "python" in which:
        # Unpacked in the guest by 7-Zip (test_python), not copied in with mtools: mtools
        # gives names that fit 8.3 (codecs.py, _socket.pyd) no long-name entry, and Windows
        # 98 ignores the NT case bits it sets instead, so they list as CODECS.PY and
        # Python's case-sensitive importer misses them (2026-12-13). Files Windows writes
        # keep their case, as on a user's machine.
        d = Path("/tmp/apptest-py/PY34")
        if not d.exists():
            d.mkdir(parents=True)
            subprocess.run(["msiextract", "-C", str(d), str(fetch("python"))], check=True, capture_output=True)
        z = Path("/tmp/apptest-py/PY34.ZIP")
        if not z.exists():
            subprocess.run(["zip", "-qr0", str(z), "PY34", "-x", "PY34/Lib/test/*", "PY34/Doc/*"],
                           cwd=d.parent, check=True)
        files[str(z)] = "C:\\PY34.ZIP"
        files[str(fetch("7zip"))] = "C:\\7ZSETUP.EXE"
    if "sdl2" in which:
        d = Path("/tmp/apptest-sdl2/SDL2")   # copied in as C:\\SDL2
        d.mkdir(parents=True, exist_ok=True)
        subprocess.run(["unzip", "-qo", str(fetch("sdl2")), "-d", str(d)], check=True)
        import shutil
        shutil.copy(build_sdl2test(), d / "SDL2TEST.EXE")
        files[str(d)] = "C:\\"
    if "vlc" in which:
        d = Path("/tmp/apptest-vlc")
        if not (d / "vlc-3.0.24").exists():
            d.mkdir(parents=True, exist_ok=True)
            subprocess.run(["unzip", "-qo", str(fetch("vlc")), "-d", str(d)], check=True)
        files[str(d / "vlc-3.0.24")] = "C:\\"
    # SDL2 2.32 and Mypal need SSE/SSE2, which the default Pentium II lacks
    cpu = next((x.split("=", 1)[1] for x in sys.argv if x.startswith("--cpu=")),
               "core2duo" if ("sdl2" in which or "mypal" in which) else "pentium2")
    extra = ["-debugcon", "file:/tmp/apptest-debugcon.log"] if os.environ.get("KEXDBG") else []
    if SOUND:   # QEMU's HD Audio with an output codec captured to a WAV file
        SOUND_WAV.unlink(missing_ok=True)
        extra += ["-audiodev", f"wav,id=snd0,path={SOUND_WAV}", "-device", "intel-hda",
                  "-device", "hda-output,audiodev=snd0"]
    if os.environ.get("APPTEST_GDB"):   # QEMU's gdb stub on this TCP port (Windows keeps running)
        extra += ["-gdb", f"tcp:127.0.0.1:{os.environ['APPTEST_GDB']}"]
    env = None
    if "mypal" in which:
        # the test ends Mypal by killing it, which Firefox counts as start-up crashes: after a
        # few it opens its Safe Mode prompt instead of the page
        env = {"MOZ_DISABLE_AUTO_SAFE_MODE": "1"}
    if "mypal" in which and os.environ.get("MYPAL_E10S") == "0":
        # one process: content in the main process (Firefox 68 honours this variable)
        env = dict(env, MOZ_FORCE_DISABLE_E10S="1")
    if "mypal" in which and os.environ.get("MYPAL_MOZLOG"):
        env = dict(env or {}, MOZ_LOG=os.environ["MYPAL_MOZLOG"], MOZ_LOG_FILE="C:\\MOZLOG.TXT")
    if "--emu=86box" in sys.argv:
        # 86Box (ASUS P3B-F, Pentium II: no SSE, so not SDL2 or Mypal) on the image from
        # tests/vm/kexbase86.py; files go in before it starts (its serial line is slow)
        from box86 import Box86
        vm = Box86(os.environ.get("APPTEST_WORK", "/tmp/apptest-86box"),
                   base=os.environ.get("APPTEST_BASE86", "/home/claude/vm/kexex-installed-86box.img"),
                   files=files, keep="--keep" in sys.argv)
    else:
        vm = GuestVM(os.environ.get("APPTEST_WORK", "/tmp/apptest"), base=BASE, files=files, keep="--keep" in sys.argv,
                     mem=256, cpu=cpu, extra=extra, env=env)
    with vm as g:
        g.agent.codepage = "cp1252"   # the test image is English Windows 98 SE
        t0 = time.time()
        global G
        G = g
        apply_settings(g.agent)
        a = g.restart()   # KernelEx reads the per-program modes when Windows starts
        a.codepage = "cp1252"
        for name in which:
            {"7zip": test_7zip, "vlc": test_vlc, "npp": test_npp, "mypal": test_mypal, "python": test_python,
             "sdl2": test_sdl2}[name](a)
        print(f"{time.time() - t0:.0f} s")
    bad = [n for n, ok in results if not ok]
    print("PASS" if not bad else "FAIL: " + ", ".join(bad))
    sys.exit(1 if bad else 0)


if __name__ == "__main__":
    main()

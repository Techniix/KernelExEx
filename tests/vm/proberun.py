#!/usr/bin/env python3
"""Build probes from tests/apps and run them on the KernelExEx test image through kexguest.

    python3 tests/vm/proberun.py mapprobe [vqprobe ...] [--plain98] [--cpu=core2duo]

Each probe is a CRT-free C program with an `entrypoint` that writes C:\\<NAME>.TXT
(upper case). The freshly built KernelExEx libraries (apptest.FRESH) are copied in
first, so a probe shows the API state of the working tree. --plain98 links for
subsystem 4.0, which plain Windows 98 needs (WIN98.md). Base image: APPTEST_BASE or
tests/vm/kexbase.py's kexex-installed.img; work folder PROBE_WORK (/tmp/proberun).
"""
import os
import subprocess
import sys
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parent))
from guestvm import GuestVM  # noqa: E402
import apptest  # noqa: E402

ROOT = Path(__file__).resolve().parents[2]
SDK = Path("/home/claude/build/sdk")


def build(name, plain98):
    src = ROOT / "tests/apps" / f"{name}.c"
    obj, exe = Path(f"/tmp/proberun-{name}.o"), Path(f"/tmp/proberun-{name}.exe")
    mi = (SDK / "MINGW_INCLUDE").read_text().strip()
    res = subprocess.run(["clang", "-print-resource-dir"], capture_output=True, text=True).stdout.strip()
    subprocess.run(["clang", "--target=i686-w64-windows-gnu", "-march=i586", "-O2", "-ffreestanding",
                    "-fno-builtin", "-fno-stack-protector", "-nostdinc", "-isystem", f"{res}/include",
                    "-isystem", f"{SDK}/include", "-isystem", f"{mi}/../crt", "-isystem", mi, "-c", str(src),
                    "-o", str(obj)], check=True)
    sub = ["--subsystem", "windows:4.0", "--major-os-version", "4", "--minor-os-version", "0"] if plain98 \
        else ["--subsystem", "windows"]
    subprocess.run(["ld.lld", "-m", "i386pe", *sub, "-e", "_entrypoint", str(obj), f"-L{SDK}/lib",
                    "-lkernel32", "-luser32", "-ladvapi32", "-o", str(exe)], check=True)
    return exe


def main():
    names = [a for a in sys.argv[1:] if not a.startswith("--")]
    plain98 = "--plain98" in sys.argv
    cpu = next((a.split("=", 1)[1] for a in sys.argv if a.startswith("--cpu=")), "pentium2")
    files = {f: g for f, g in apptest.FRESH.items() if Path(f).exists()}
    for n in names:
        files[str(build(n, plain98))] = f"C:\\{n.upper()}.EXE"
    with GuestVM(os.environ.get("PROBE_WORK", "/tmp/proberun"), base=apptest.BASE, files=files, cpu=cpu) as g:
        a = g.wait_agent()
        for n in names:
            code, _ = a.run(f"C:\\{n.upper()}.EXE", timeout_ms=60000)
            print(f"== {n}: exit {code:#x}")
            try:
                print(a.get(f"C:\\{n.upper()}.TXT").decode("cp1252", "replace"))
            except Exception as e:   # the probe died before writing
                print(f"(no output: {e})")
            box = apptest.crash_box(a)
            if box:
                print(box)


if __name__ == "__main__":
    main()

#!/usr/bin/env python3
"""Fetch Velocity9x's Intel GMA / HD Graphics package (Michael Dale,
https://github.com/michaeldale/velocity9x, GPL-3.0): an accelerated display driver
for Windows 98 SE (DirectDraw, Direct3D, OpenGL, Glide on the chip's own engines).
It builds only with Microsoft's Windows 98 DDK, which KernelExEx's builds do not
use, so we ship the project's own release zip, pinned and checked against its
published SHA-256, as a separate program beside ours (as WINVBE).

usage: fetch_velocity9x.py [--out DIR]   (default ../build/velocity9x)
"""
import argparse
import hashlib
import shutil
import subprocess
import sys
import tempfile
import zipfile
from pathlib import Path

ROOT = Path(__file__).resolve().parent.parent
REPO = "https://github.com/michaeldale/velocity9x"
REV = "905b6145facacab6a6b8847ab25b79495b7a13bc"   # 2026-12-01, release 1.2.0
ZIP = "releases/1.2.0/velocity9x-1.2.0-intel-gma.zip"
SHA256 = "32c93d8c7f01f58d9329828de51f6c2a439ccb6bd4026730346ec83bb3bfffe7"   # releases/1.2.0/SHA256SUMS.txt


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("--out", type=Path, default=ROOT.parent / "build" / "velocity9x")
    a = ap.parse_args()
    with tempfile.TemporaryDirectory() as t:
        src = Path(t) / "v9x"
        # no blobs but the one zip: the repository is over 1 GB
        subprocess.run(["git", "clone", "-q", "--filter=blob:none", "--no-checkout", REPO, str(src)], check=True)
        subprocess.run(["git", "-C", str(src), "-c", "gc.auto=0", "checkout", "-q", REV, "--", ZIP], check=True)
        data = (src / ZIP).read_bytes()
        got = hashlib.sha256(data).hexdigest()
        if got != SHA256:
            sys.exit(f"{ZIP}: SHA-256 {got}, expected {SHA256}")
        shutil.rmtree(a.out, ignore_errors=True)
        a.out.mkdir(parents=True)
        with zipfile.ZipFile(src / ZIP) as z:
            z.extractall(a.out)
    (a.out / "SOURCE.TXT").write_text(
        f"Velocity9x by Michael Dale, GPL-3.0 (NOTICES.TXT): {REPO}\r\n"
        f"Release 1.2.0, Intel GMA / HD Graphics package, from commit {REV}\r\n"
        f"(the source of this build: commit edec4f10 of the same repository).\r\n")
    print(f"{a.out}: {len(list(a.out.iterdir()))} files")


if __name__ == "__main__":
    main()

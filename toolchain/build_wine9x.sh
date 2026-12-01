#!/bin/sh
# build_wine9x.sh OUTDIR: Direct3D 8 and 9 for Windows 98 through OpenGL: JHRobotics'
# Wine9x (https://github.com/JHRobotics/wine9x), a port of Wine 1.7.55's WineD3D,
# LGPL-2.1-or-later (nocrt: MIT-0, pthread9x: mingw-w64 licence), built from a pinned
# commit with our mingw. On Windows 98 it draws through the display driver's OpenGL
# (WINVBE's Mesa ICD, OpenGL 2.1). Shipped as its own component; source: this script.
set -e
OUT=$(realpath -m "$1")
REV=3fbe3fd43e6c9466a9fbb03941e96e2a8c620a7c
WORK=${WINE9X_WORK:-$OUT.work}
[ -d "$WORK/.git" ] || git clone -q https://github.com/JHRobotics/wine9x "$WORK"
git -C "$WORK" fetch -q --depth 1 origin "$REV" 2>/dev/null || true
git -C "$WORK" checkout -q -f "$REV"
git -C "$WORK" submodule update -q --init --depth 1
cd "$WORK"
cp config.mk-sample config.mk
make -j2 > "$WORK/build.log" 2>&1 || { tail -20 "$WORK/build.log"; exit 1; }
mkdir -p "$OUT"
for f in wined3d.dll wined8.dll wined9.dll winedd.dll d3d8_98.dll d3d9_98.dll ddraw_98.dll; do cp "$f" "$OUT/"; done
cp LICENSE "$OUT/LICENSE.TXT"
cp nocrt/licence.txt "$OUT/NOCRT.TXT"
cp pthread9x/licence.txt "$OUT/PTHREAD9X.TXT"
echo "$OUT: Wine9x $REV"

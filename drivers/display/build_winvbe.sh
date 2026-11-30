#!/bin/sh
# build_winvbe.sh OUTDIR: builds the display driver KernelExEx ships for VESA graphics:
# WINVBE by ages2001 (https://github.com/ages2001/WINVBE, GPLv3), a DIB engine display
# driver with a DirectDraw HAL, a software Direct3D 7 HAL and an OpenGL 2.1 ICD (Mesa
# 7.8.2, MIT), plus KernelExEx's addition in winvbe/kex-intel.patch: the native
# resolution of Intel HD graphics laptop panels (drv/intel.c, MIT, from our vmdisp9x work).
#
# WINVBE is GPLv3: it ships as a separate program beside the GPLv2 KernelExEx (mere
# aggregation), with its licence and this script and patch as its corresponding source.
# Built without Microsoft's files: WINVBE's Windows 9x driver carries no stock resources.
#
# Needs: WATCOM (Open Watcom 2), nasm, python3, i686-w64-mingw32-gcc, git.
set -e
HERE=$(dirname "$(realpath "$0")")
OUT=$(realpath -m "$1")
REV=aca0a2c602f393c73e80c328ceea1a1f67ceda41   # WINVBE 1.3, tested with KernelExEx
MESA_TAG=mesa-7.8.2
WORK=${WINVBE_WORK:-$OUT.work}
: "${WATCOM:?set WATCOM to Open Watcom 2}"

[ -d "$WORK/WINVBE/.git" ] || git clone -q https://github.com/ages2001/WINVBE "$WORK/WINVBE"
git -C "$WORK/WINVBE" fetch -q --depth 1 origin "$REV" 2>/dev/null || true
git -C "$WORK/WINVBE" checkout -q -f "$REV"
rm -rf "$WORK/src"
cp -r "$WORK/WINVBE/SRC" "$WORK/src"
# the patch's paths are SRC/...
ln -sfn src "$WORK/SRC"
(cd "$WORK" && patch -s -p1 < "$HERE/winvbe/kex-intel.patch")
[ -d "$WORK/mesa-src/src" ] ||
    git clone -q --depth 1 --branch "$MESA_TAG" https://github.com/mirror/mesa "$WORK/mesa-src"
ln -sfn "$WORK/mesa-src" "$WORK/src/gl/mesa-src"

# WINVBE's link files name /opt/watcom
[ "$(realpath -m /opt/watcom)" = "$(realpath "$WATCOM")" ] || ln -sfn "$WATCOM" /opt/watcom
cd "$WORK/src"
for s in drv/build.sh vxd/build.sh cfg/build.sh patch/build.sh dd9x/build.sh "gl/build.sh" "gl/build.sh sse2"; do
    echo "== $s"
    sh $s > "$WORK/$(echo "$s" | tr '/ ' '__').log" 2>&1 || { tail -20 "$WORK/$(echo "$s" | tr '/ ' '__').log"; exit 1; }
done
python3 tools/mkinf.py "$WORK/inf" > /dev/null

mkdir -p "$OUT"
cp drv/obj/winvbe9x.drv "$OUT/WINVBE.DRV"
cp vxd/obj/winvbe.386 "$OUT/WINVBE.386"
cp patch/obj/915patch.vxd "$OUT/915PATCH.VXD"
cp dd9x/obj/wvbdd32.dll "$OUT/WVBDD32.DLL"
cp gl/obj/wvbgl32.dll "$OUT/WVBGL32.DLL"
cp gl/obj/wvbglx.dll "$OUT/WVBGLX.DLL"
cp gl/objsse/wvbgls.dll "$OUT/WVBGLS.DLL"
cp cfg/obj/winvbecf.exe "$OUT/WINVBECF.EXE"
cp cfg/obj/wvbpower.scr "$OUT/WVBPOWER.SCR"
cp "$WORK/inf/WIN9X/WINVBE.INF" "$OUT/WINVBE.INF"
cp "$WORK/WINVBE/LICENSE" "$OUT/LICENSE.TXT"
cp "$WORK/WINVBE/MESA.TXT" "$OUT/MESA.TXT"
cp "$WORK/WINVBE/X86EMU.TXT" "$OUT/X86EMU.TXT"
sed "s/\$/\r/" "$HERE/winvbe/README.TXT" > "$OUT/README.TXT"
echo "$OUT: WINVBE $REV with kex-intel.patch"

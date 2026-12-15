#!/bin/sh
# setup_env.sh: rebuild the KernelExEx build and test machine from nothing (a fresh
# cloud session keeps no files between sessions). Run from the repository:
#
#   sh toolchain/setup_env.sh [STEP ...]     steps: apt sdk watcom core net drivers
#                                            usbwdm display nsis installer vm all (default)
#
# Leaves everything where CLAUDE.md and docs/WIN98.md expect it:
#   /home/claude/build/sdk, /home/claude/build/<component>, /home/claude/ow (+ /opt/watcom),
#   /home/claude/build/nsis, /home/claude/thirdparty (mingw-w64, NSIS, SCons sources),
#   /home/claude/vm (fatclean.py/ismenu.py linked from tests/vm).
# The Windows 98 CD and the test images are separate (no Microsoft files are fetched by
# this script): put the CD at /home/claude/w98/win98se.iso and its key in
# /home/claude/w98/productkey.txt, then tests/vm/mkbase.py makes the settled base image
# (about 45 minutes under TCG) and tests/vm/kexbase.py the KernelExEx-installed one.
set -e
ROOT=$(cd "$(dirname "$0")/.." && pwd)
H=/home/claude
B=$H/build
SRC=$H/src
mkdir -p "$B" "$SRC" $H/thirdparty
STEPS=${*:-all}
want() { case " $STEPS " in *" all "*|*" $1 "*) return 0;; esac; return 1; }

if want apt; then
  export DEBIAN_FRONTEND=noninteractive
  apt-get update -qq
  apt-get install -y -qq qemu-system-x86 qemu-utils fdisk dosfstools gcc-mingw-w64-i686 g++-mingw-w64-i686 \
    binutils-mingw-w64-i686 clang lld llvm nasm mtools p7zip-full xorriso ninja-build meson \
    pkg-config libglib2.0-dev libpixman-1-dev libslirp-dev libusbredirparser-dev \
    libusbredirhost-dev libusb-1.0-0-dev zlib1g-dev scons gdb python3-pil imagemagick \
    cmake libsdl2-dev libfreetype-dev libpng-dev libopenal-dev libsndfile1-dev librtmidi-dev \
    libslirp-dev libevdev-dev msitools unzip exfatprogs ffmpeg >/dev/null
  pip install -q --break-system-packages pefile pillow
fi

if want sdk; then   # mingw-w64 headers (master; v12.0.0's swprintf.inl does not build here)
  [ -d $H/thirdparty/mingw-w64/.git ] || git clone -q --depth 1 https://github.com/mingw-w64/mingw-w64 $H/thirdparty/mingw-w64
  python3 "$ROOT/net/tools/prepare_sdk.py" $H/thirdparty/mingw-w64 $B/sdk
fi

if want watcom; then   # Open Watcom 2 snapshot
  if [ ! -x $H/ow/binl64/wcc ]; then
    mkdir -p $H/ow
    curl -sSL https://github.com/open-watcom/open-watcom-v2/releases/download/Current-build/ow-snapshot.tar.xz \
      | tar -xJ -C $H/ow
  fi
  ln -sfn $H/ow /opt/watcom
fi

if want core; then
  python3 "$ROOT/toolchain/build_core.py" --sdk $B/sdk --out $B/core -j 2
fi

if want net; then
  python3 "$ROOT/net/tools/build_win9x.py" --sdk $B/sdk --out $B/win9x -j 2
  python3 "$ROOT/net/apisets/gen_apisets.py" $B/apisets
fi

if want drivers; then
  for d in kexbsd kexnet kexaudio kexpad kexstor kexusb; do
    python3 "$ROOT/toolchain/wdm/build_$d.py" --sdk $B/sdk --out $B/$d
  done
fi

if want usbwdm; then   # exits 1 when imports differ from upstream's builds: expected (docs/WIN98.md)
  python3 "$ROOT/toolchain/fetch_usbwdm.py" $B/usbwdm
  python3 "$ROOT/toolchain/wdm/build_usbwdm.py" --sdk $B/sdk --out $B/usbwdm-src || true
  python3 "$ROOT/toolchain/fetch_velocity9x.py"
fi

if want display; then
  WATCOM=$H/ow PATH=$H/ow/binl64:$PATH sh "$ROOT/drivers/display/build_winvbe.sh" $B/winvbe
  sh "$ROOT/toolchain/build_wine9x.sh" $B/wine9x
fi

if want nsis; then   # NSIS master + SCons 4.8.1, stubs and plug-ins cross-built for 9x
  [ -d $H/thirdparty/nsis/.git ] || git clone -q --depth 1 https://github.com/kichik/nsis $H/thirdparty/nsis
  [ -d $H/thirdparty/scons/.git ] || git clone -q --depth 1 --branch 4.8.1 https://github.com/SCons/scons $H/thirdparty/scons
  python3 "$ROOT/toolchain/nsis/build_nsis.py" --nsis-src $H/thirdparty/nsis --scons-src $H/thirdparty/scons \
    --sdk $B/sdk --core-lib $B/core/lib --work $B/nsis.work --prefix $B/nsis -j 2
fi

if want installer; then
  python3 "$ROOT/toolchain/build_installer.py" --core $B/core --net $B/win9x --nsis $B/nsis --out $B/installer
fi

if want qemu; then   # QEMU 8.2.2 with tests/vm/qemu-apic-reset.patch (docs/WIN98.md: start hang); tests/vm/rig.py uses it
  [ -d $H/thirdparty/qemu-8.2.2 ] || git clone -q --depth 1 -b v8.2.2 https://github.com/qemu/qemu.git $H/thirdparty/qemu-8.2.2
  cd $H/thirdparty/qemu-8.2.2
  git apply --check "$ROOT/tests/vm/qemu-apic-reset.patch" 2>/dev/null && git apply "$ROOT/tests/vm/qemu-apic-reset.patch"
  mkdir -p build && cd build
  ../configure --python=/usr/bin/python3 --target-list=i386-softmmu --prefix=$B/qemu --enable-slirp --disable-docs \
    --disable-werror --disable-gtk --disable-sdl --disable-vnc --disable-spice --disable-opengl --disable-tools >/dev/null
  ninja >/dev/null && ninja install >/dev/null
  cd "$ROOT"
fi

if want vm; then
  mkdir -p $H/vm $H/w98
  ln -sfn "$ROOT/tests/vm/fatclean.py" $H/vm/fatclean.py
  ln -sfn "$ROOT/tests/vm/ismenu.py" $H/vm/ismenu.py
  [ -e $H/w98/win98se.iso ] || echo "put the Windows 98 SE CD at $H/w98/win98se.iso (and its key in $H/w98/productkey.txt)"
fi

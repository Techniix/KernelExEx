#!/bin/sh
# tests/release.sh: the checks a test build passes before it is published (README
# decision 1: QEMU and 86Box; real hardware is the user's). Runs them one after another on
# the installer in /home/claude/build/installer, writes each log to /tmp/release-NAME.log
# and ends with a summary; exit 0 when every check passed. GPLv2.
#
#   QEMU:  kexbase (setup on a clean 98, writes kexex-installed.img), apptest NOFRESH
#          (7-Zip, Python, SDL2, Mypal), audiotest (HD Audio: setup, restarts, tones),
#          ntptest (clock sync), installtest (the install stick, stick to desktop)
#   86Box: kexbase86 (setup, 7-Zip, writes kexex-installed-86box.img), apptest --emu=86box
#          (7-Zip, Python)
# Set SKIP="name name" to leave checks out (installtest takes about an hour).
cd "$(dirname "$0")/.." || exit 2
MAKER=${MAKER:-}
ok=""; bad=""
run() {   # NAME COMMAND...
	name=$1; shift
	case " $SKIP " in *" $name "*) echo "skip $name"; return;; esac
	echo "== $name: $*"
	if "$@" > /tmp/release-$name.log 2>&1; then ok="$ok $name"; else bad="$bad $name"; fi
	grep -E "^(PASS|FAIL)" /tmp/release-$name.log | tail -n 40
}
run kexbase python3 -u tests/vm/kexbase.py
run apptest env APPTEST_NOFRESH=1 python3 -u tests/vm/apptest.py 7zip python sdl2 mypal
run audiotest python3 -u tests/bench/audiotest.py
run ntptest python3 -u tests/net/ntptest.py
[ -n "$MAKER" ] && run installtest python3 -u tests/media/installtest.py "$MAKER"
run kexbase86 python3 -u tests/vm/kexbase86.py
run apptest86 python3 -u tests/vm/apptest.py 7zip python --emu=86box
echo "passed:$ok"
echo "failed:$bad"
[ -z "$bad" ]

"""Shared settings of the test rig. GPLv2.

QEMU: the emulator the tests start. toolchain/setup_env.sh builds QEMU 8.2.2 with
tests/vm/qemu-apic-reset.patch into /home/claude/build/qemu: the distribution's QEMU
lets Windows 98 hang at the start after a restart (VTD's timer loop; docs/WIN98.md).
Another one with QEMU=... in the environment.
"""
import os
from pathlib import Path

_PATCHED = Path("/home/claude/build/qemu/bin/qemu-system-i386")
QEMU = os.environ.get("QEMU") or (str(_PATCHED) if _PATCHED.exists() else "qemu-system-i386")

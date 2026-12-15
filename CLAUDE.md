# KernelExEx: working rules

KernelExEx continues KernelEx for Windows 98 SE / ME on current hardware (first target: a
Dell Latitude E6510). Branch `renaissance`, pushed as `main`.

## What we are building (the philosophy; user's rule, 2026-12-13)

From README.md's Decisions, docs/KEDCL.md, docs/research/oss.md and the owner's notes.
Every piece of work answers to these.

1. **The goal is a stable, feature-complete Windows 98 SE/ME on modern hardware**: a
   system people can install on a current-ish PC (Dell Latitude E6510 first) and use
   every day: modern programs, modern hardware, the modern internet, era games. Stable
   comes first: a feature ships only when it works on every path we can test, and a
   component that can stop Windows from starting is never ticked by default (the disk
   driver, kexpatch's memory options).
2. **Feature complete, not "loads"**: implement APIs and drivers fully, the way the
   programs and devices really use them. A stub (docs/API.md `stub`) is a stopgap that
   is recorded as such and replaced; a driver is done when its device class works end to
   end (install, use, restart, shutdown, unplug), not when it binds.
3. **Reuse before writing.** Before anything new, look for open-source work to pull
   from, and search again each time (docs/research/oss.md is the start, not the limit):
   Wine and ReactOS for Windows APIs; FreeBSD/OpenBSD for drivers (through kexbsd, the
   way Haiku runs FreeBSD's); Linux as the reference for hardware behaviour and quirks;
   the Windows 9x community: ages2001 (WINVBE, WINUSB, AHCINT, MMCSDNT...), JHRobotics
   (vmdisp9x, Wine9x, patcher9x, softgpu), yeokm1 (xhci98, usb-wdm-free), WDMHDA,
   Velocity9x, Rudolph Loew's PATCHMEM; plus libraries such as Mbed TLS, ACPICA,
   OpenNTPD, libsmb2, libarchive. Take it, adapt it to the 9x kernel, improve it, credit
   it (CREDITS.md + file headers), and keep our changes as patches where it is a
   separate program. Licences decide how (see Rules).
4. **Every piece makes the next one easier**: shared layers (KEDCL `kexos`, the
   OpenBSD and Linux personalities, toolchain/wdm, infother, the test harnesses) grow
   with each driver and program, so porting becomes mechanical.
5. **Leave Windows intact and the user in control**: drop-in over KernelEx 4.5.2,
   in-memory patching (no system files changed on disk), KnownDLLs instead of
   overwriting Microsoft DLLs, every optional feature a setup checkbox and switchable
   per program, uninstall restores what was there, Device Manager tells the truth.
6. **Open, reproducible build**: everything builds on Linux with open tools
   (clang/lld/mingw headers/Open Watcom/NSIS); no Microsoft files, compilers or DDKs.
   A fresh session rebuilds the whole machine with toolchain/setup_env.sh.
7. **Honest test states**: built, in setup, emulator-tested (QEMU, 86Box), hardware-
   tested; each claim names where it was shown. README decision 1: a release is tested
   in 86Box and on real hardware before it is tagged. Emulators are improved (patches in
   tests/) whenever they lack a device we need to test.
8. **Security is not traded for compatibility** (Rules: Security).

## Before you work

0. Read `docs/INVENTORY.md`: everything KernelExEx already has and how far each part is.
   Never propose something as new without checking it there. Update it in the same
   commit whenever a component is added, ships, passes a test or gets a hardware result
   (user's rule, 2026-12-01).
1. Read `docs/WIN98.md`, the project's memory of how Windows 98 behaves and how our
   toolchain and test rig work, at least the sections for the area you touch. Add every
   new confirmed finding to it as you go (short, with where it was shown). This is how we
   stop rediscovering things.
2. Read `docs/NEXT.md` (state, open questions) and, for outside code, `docs/research/oss.md`.
3. Look for an existing open-source project before writing anything new (oss.md, then
   search); reuse, adapt and improve it, and credit it in CREDITS.md.

## Rules

- Missing Windows APIs: port them from Wine (LGPL) or ReactOS (GPL-2.0-or-later/LGPL)
  by default, adapted to the 9x kernel, with credit; write our own only where neither
  has it or theirs needs NT kernel services 98 lacks. tools/appcheck.py measures a
  program's gap first (user's rule, 2026-12-01).
- Every new driver makes the next one easier: shared code goes into the common layers
  (KEDCL `drivers/kedcl`, kexbsd, toolchain/wdm, infother, tests/bench) rather than into
  one driver; a new test feature goes into the shared test tools.
- Security: never disable certificate validation, accept invalid certificates, downgrade
  TLS, enable obsolete ciphers by default, ignore hostname mismatches or hard-code
  insecure crypto.
- Licence: KernelExEx is GPLv2 (the KernelEx core and the Linux-derived touchpad code are
  GPLv2-only). Code from GPLv2-compatible licences (GPL-2.0-or-later, LGPL, MIT, BSD-2/3,
  ISC, zlib, MPL-2.0) may go in. Not Apache-2.0, GPLv3, BSD-4: GPLv3 programs only as
  separate programs beside ours (WINVBE), their ideas rewritten.
- No Microsoft files shipped; no pirated or proprietary Microsoft tools in our builds.
- PATCHMEM: credit Rudolph R. Loew, with the takedown promise.
- Disk space: delete only temporary files you made; ask before deleting anything else.
- Commits end with the trailer lines the session asks for.

## Build and ship

- Core/VxDs/tools: `python3 toolchain/build_core.py --sdk /home/claude/build/sdk --out
  /home/claude/build/core [--only NAME] [--debugcon]`; WDM: `toolchain/wdm/build_*.py`;
  display: `drivers/display/build_winvbe.sh`; Direct3D 8/9: `toolchain/build_wine9x.sh OUT`; usb-wdm-free: `toolchain/fetch_usbwdm.py`.
- Installer: `toolchain/build_installer.py --core ... --net /home/claude/build/win9x --nsis
  /home/claude/build/nsis --out /home/claude/build/installer --testbuild N`.
- Before publishing: `tests/release.sh` (MAKER=... for the stick test): kexbase, apptest,
  audiotest, ntptest, installtest in QEMU and kexbase86 + apptest in 86Box, all PASS or
  explained in the README section (README decision 1; added 2026-12-15).
- Test builds: package in /home/claude/pkg/tbNN (copy the previous one, new README section
  on top), then `toolchain/publish_testbuild.py ZIP N "msg"`.
- Tests: see the "Test rig" section of docs/WIN98.md.
- **Drive test VMs through kexguest** (tests/vm/guestvm.py: GuestVM boots the settled
  image with kexguest on COM1): put files in, run programs (output captured), read
  results, restart Windows, all while it runs. Use it instead of mtools edits plus a
  restart per check wherever the test does not need Windows' first-start/device-install
  path; new test tools go there too (user's rule, 2026-12-01).
- **Use our own VM integration to test faster** (user's rule, 2026-12-13): kexguest
  (files both ways, run programs, window text, clipboard, `kexguest_host.py sync`
  drop/inbox folders), mouse integration (kexvmm: QEMU's absolute pointer, so the
  monitor's `mouse_move`/`mouse_button` click exact screen positions instead of key
  guessing), virtio-net (kexvio) where a test needs networking but not a specific NIC.
  The base image is made by tests/vm/mkbase.py (English 98 SE).

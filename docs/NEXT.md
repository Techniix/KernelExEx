# Handoff (after test build 52, 2026-12-15)

Machine: a fresh session runs `sh toolchain/setup_env.sh`, puts the English 98 SE CD at
/home/claude/w98/win98se.iso (key in productkey.txt beside it), then tests/vm/mkbase.py
and tests/vm/kexbase.py. The rig is English 98 SE since 2026-12-13 (docs/WIN98.md).

Waiting for: E6510 results for builds 44-52 (Wi-Fi switch, KEXRES /L report, programs,
USB webcam/MIDI/floppy/UAC2 audio, Mypal with real sites: build 50).

Next, in order:
-1. Build 52 work (2026-12-15), see docs/WIN98.md for each:
   - Test rig: QEMU 8.2.2 + tests/vm/qemu-apic-reset.patch ends the start hang
     (setup_env.sh step qemu, tests/vm/rig.py); GuestVM writes hang reports.
   - winmm: mono float / maskless mono through KMixer (kexbasen wavefix.c).
   - kexntp log fix + tests/net/ntptest.py; KEXRAM test (tests/storage/ramtest.py) and
     the RAM disk in kexinfo; KEXFAT 64 KB requests + tests/storage/exfattest.py.
   - 86Box: tests/vm/drv86.py; tests/release.sh runs every check before publishing.
   Build 52 published 2026-12-15 (tests/release.sh: kexbase, apptest, ntptest, kexbase86,
   apptest86 PASS; audiotest hung once at a restart, black screen, the rerun passed all 16).
   Open, in order: Mypal's video with mono sound still stalls (no sound reaches the
   device; get cubeb's log: the test kills Mypal before it is written); RTL8139 first
   install "Error code 137" (QEMU and 86Box; second reinstall works); exFAT reads hang
   intermittently, writes untested; KEXRAM paging crash (ramtest memhog); a restart that
   stays black (audiotest, once); occasional "Windows protection error" at a start
   (seen 2 of ~25 starts on the patched QEMU, 0 in a 16-start loop).
0. Sound (2026-12-14): kexhda played a second stream from the first one's freed buffer
   list (QEMU keeps LPIB over a stream reset; the "fresh stream" test used LPIB == 0):
   loud but garbled, waveOut never finished. Fixed (per-stream flag); tests/bench/
   audiotest.py now passes: tone after setup and after two restarts, checked by
   frequency and channels. Open: a "Windows protection error" at start-up was seen in 2
   of 4 audiotest runs before the fix (none after, one run): watch for it; with the
   HD Audio device every restart hits the QEMU first-start hang (power cycle), other
   rigs only the first. Install stick: Setup's network identification page stopped on
   an empty workgroup (MSBATCH [Network] Workgroup=WORKGROUP now), and the licence page
   test detection was fixed (installtest same_page).
   Build 51 checks: kexbase PASS; apptest NOFRESH 7zip/python/sdl2/mypal 36/37: Mypal
   showed "illegal operation" once in the VP8 + Vorbis video (no sound card); the
   rerun of the Mypal part passed 6/6. Intermittent: apptest now opens the fault box's
   Details so the next one is logged with module and address.
1. Mypal 68 loads http and https pages from the network in QEMU (build 50 as installed:
   apptest NOFRESH, 35/35); WebM video plays (VP8, VP8 + Vorbis). Next: sound output
   (a sound device in the test VM: ES1370/AC97 or our HDA), real sites on the E6510.
   Pipes: all NamedPipes.c gaps closed except remote (other-machine) clients.
2. Done 2026-12-13: Python tkinter (Tcl 8.6 in WINXP mode), appcheck --mode.
3. 86Box: works end to end now (settled image /home/claude/vm/settled-86box.img from
   mkbase.py --emu 86box; tests/vm/kexbase86.py installs KernelExEx and uses 7-Zip).
   86Box has no SSE CPU at all (Pentium II/Celeron/C3 are its newest), so SDL2 and Mypal
   stay QEMU-only; apptest --emu=86box runs 7-Zip and Python there. Next: drivers in
   86Box (its ES1371/PCnet/Cirrus), and make it part of every release.
5. Install stick: tests/media/installtest.py does the whole install in QEMU, stick to
   desktop with KernelExEx (2026-12-14, maker with build 50's setup; the final pass
   resumed the disk phase twice after test-tool fixes: start hang, start-up menu).
   Shipped in build 51: fixed kexmedia.exe (visible KEXPREP screen), MSBATCH workgroup.

# Handoff (after test build 25, 2026-11-23)

Waiting for: Dell Vostro 1440 results with build 25 (install stick from
KernelExEx-USB-Maker.exe, then C:\KEXTOUCH.TXT, HD Audio, VESA, RAM shown).
Open: in QEMU (2 GB, Westmere) the first start after Setup sometimes stops in the
display driver's init (cirrus; BOOTLOG ends at DISPLAY.drv) and the next start works;
not seen with 512 MB/pentium2 runs. Check on hardware; if it recurs, step through it.

Next, in order:
1. Fix whatever the Vostro report shows (touchpad ALPS model, audio codec paths).
2. Keys: kexkeys done (Fn + USB media keys, test build 24). Still: NKRO check on hardware,
   installer component + Run key for kexkeys and kextouch, on-screen volume indicator.
3. kexinfo hardware report (docs/KEDCL.md), reading KEDCL logs (kextouch first).
4. Touchpad: Synaptics absolute mode and Elantech (port from Linux, as tp_alps.c);
   ALPS v6-v9; horizontal scroll (Shift+wheel?); installer component for kextouch.
5. Installer components for the VESA display driver; brightness keys.
6. Done (build 25): KernelExEx-USB-Maker.exe (media/win, pack_media.py).
7. Our own large-memory patch (media/README.md, clean-room).
8. Earlier backlog: batches C, D (exFAT), F; T2U Plus / AC'97 / LAN results from build 17.

Known facts: CSMWrap needs >= 2 CPUs; Windows 98 warm reboot under QEMU TCG can hang
in VTD (not our bug); NTKERN lacks READ_REGISTER_* and KeSetTimerEx (use volatile, KeSetTimer).

## After build 27 (memory)

- Done: "Use up to 2 GB" and "Use all RAM, up to ~3.5 GB" (kexpatch /mem: our range
  merge + PATCHMEM's VMM/VCACHE set, page-map-aware vxdfile). QEMU: 2048/3072/3560 MB.
- Done (build 28): KEXRAM.VXD RAM disk Z: with the swap file, from RAM above KEXMEM's
  limit and above 4 GB (PSE-36 window). Still to do: heavy-paging test that works in
  the emulator, report the RAM disk in kexinfo (registry), let users pick the letter,
  optionally TEMP on Z:.
- Open: first start after the KernelExEx installer can hang in QEMU in ISAPNP's VTD delay
  loop (PIT channel 0 reads never change, interrupts off); happens at 1 GB too, so not
  the memory patch. Reset -> fine. Investigate (which component touches the PIT?).
- Ideas to go beyond PATCHMEM: test long runs under memory load; Safe Mode above 1 GB
  without CONFIG.SYS.
- **For modern GPUs later (user's note): PATCHMEM's /A option.** Windows 9x puts AGP
  apertures and "unfixed" allocations in the system arena (C0000000-FFFFFFFF, shared with
  VxDs, the page database, VCACHE); a card with a large aperture/VRAM window fills it and
  Windows fails. /A redirects AGP and unfixed system-arena requests of 128 MB or more to
  the shared arena (80000000-BFFFFFFF). PATCHMEM.C: agp98[] (agp981d/agp982d: replaces
  `mov ebp,0C0000h` in VMM's _PageReserve arena choice with a call that picks 080000h
  for large requests), agpm[] for ME. Port it [Loew] into mempatch.c when GPU work starts;
  also look at mapping large BARs (256 MB+) for display drivers.

## Test target from 2026-11-23: Dell Latitude E6410 (the Vostro 1440 stays in mind)

From Dell's setup guide and reviews (to confirm with kexinfo on the machine):
- Core i5/i7 Arrandale (i5-520M/540M, i7-620M...), Mobile Intel QM57 (5 series PCH).
- Up to 8 GB DDR3 (2 SODIMM): the RAM disk above 4 GB matters here.
- Graphics: Intel HD (UMA) or NVIDIA NVS 3100M (512 MB): note the AGP/arena item above.
- LAN: Intel 82577LM (PCH gigabit; OpenBSD em(4) covers it: check kexem's ID list).
- Wi-Fi: Intel Centrino 6200/6300 (no driver yet) or Dell/Broadcom options.
- Audio: Intel HD Audio with IDT 92HD81B1C5 codec (kexhda: check the codec path).
- ALPS touchpad + trackstick (kextouch ALPS support; trackstick middle-button scroll).
- SD/MMC reader, ExpressCard/PC Card, FireWire, eSATA, legacy BIOS (no UEFI needed);
  SATA AHCI/IDE switch in the BIOS.

### First hardware report (2026-11-23): it is a Latitude E6510 (subsystem 1028:040B)

- Core i5 M460 (Arrandale), 5 series PCH (3B07 LPC), Intel HD graphics 8086:0046,
  2 GB seen (2 GB option), SMBIOS 2.6, ACPI (Dell).
- Not set up (problem 28) although our INFs list them: 82577LM 8086:10EA (kexem),
  HD Audio 8086:3B56 (kexhda), AHCI 8086:3B2F (kexahci, class match). Windows met them
  before KernelExEx and offers drivers only for new devices. Fixed for build 29:
  - setup's INFs go to INF, not INF\OTHER: in QEMU Windows' driver search did not
    find our INF in INF\OTHER at all (also after rebuilding its index); in INF it did;
  - kexinfo /reinstall (setup runs it last) makes Windows forget such devices and
    removes the driver index, so the next start sets them up from our INFs. Disk
    controllers are left alone (the boot disk: AHCI needs /reinstall /all, by hand).
    Tested in QEMU end to end with kexhda (problem 28 -> wizard finds our INF -> starts).
  - display still on vga.drv: most likely the same INF\OTHER cause (KexVesaRedetect
    forgot the card, Windows found no INF). kexinfo now prints each device's driver
    files (drv=, DevLoader, NTMPDriver) to confirm.
- Wi-Fi is an Atheros AR9285 168C:002B (an HP card): OpenBSD athn(4), ISC, PCI part
  needs no firmware. This replaces the Intel 6200 plan.
- Ricoh R5U822 SD host 1180:E822 (SDHCI, class 0805): kexsdhc.mpd (build 32), tested
  in QEMU (tests/storage/sdtest.py: reads and writes compared); Ricoh quirks from
  Linux's facts (33 MHz, 3.3 V, SDMA). Needs the E6510 to confirm.
- Atheros AR9285: kexathn.sys (build 31), not yet tested anywhere.
- SMBus 3B30 and thermal 3B32: no driver needed (could get a null INF to clear the marks).
- Touchpad: ALPS v3 Pinnacle + stick detected, but 0 bytes received after set-up.
  kextouch now turns on the 8042 aux interrupt (command byte bit 1) after set-up and
  reports IRQ 12 count and the command byte; QEMU does not reproduce (the old driver
  receives there with the bit cleared too), so the next report decides.

## After build 34 (display: WINVBE; ages2001's projects)

- The display driver is now WINVBE (ages2001, GPLv3), shipped as a separate program:
  drivers/display/build_winvbe.sh (pinned commit, Mesa 7.8.2) + winvbe/kex-intel.patch
  (drv/intel.c: our Intel PCH native panel mode on a carrier VBE mode, display start
  through DSPLINOFF since the BIOS's 4F07 only knows the carrier's pitch). vesamini was
  dropped: built with our toolchain its .drv never got through DriverInit in QEMU
  (BOOTLOG LoadFail code 0); not worth chasing now that WINVBE covers more (DirectDraw
  HAL, software D3D7, OpenGL 2.1 ICD). drivers/display/vmdisp9x stays for SoftGPU work.
- Test: tests/display/vesatest.py --winvbe (std VGA, 800x600) and VGADEV=ilk
  RES=1366x768 (QEMU with tests/display/ilk-vga.patch: an Ironlake look-alike, LVDS
  1366x768, register file in BAR2). DUMPVRAM=1 checks what the driver drew. The image
  must not have a Cirrus root devnode (the test deletes Enum\Root\*PNP0905).
- Licences: KernelEx core is GPLv2-only (Xeno86), the touchpad code is Linux-derived
  GPLv2-only: no GPLv3 code there. GPLv3 work (ages2001) goes in as separate programs.
- Compared with ages2001: WINUSB (USB + PS/2 touchpads: Synaptics/ELAN absolute, ALPS
  only in mouse mode; ours does ALPS v3 absolute), MMCSDNT (SD, Linux quirk table),
  WINDISK/AHCINT/IDENT (storage). Taken as ideas, rewritten: kextouch polls the aux
  port when IRQ 12 never comes; kexsdhc skips a full reset on an empty Ricoh slot and
  waits for the internal clock. Still to look at: WINUSB's INT 15h C2 answers (DOS
  boxes resetting the pad), its xHCI/EHCI stack vs ours, WINDISK's AHCI quirks.
- tests/storage/sdtest.py could not be rerun on 2026-11-30: net-pci.img with its
  -nodefaults/Cirrus/no-NIC machine now stops at a black screen or fatal exception 06
  (001D:106A) at start, with the old kexsdhc too (so not the driver). With a PCnet NIC,
  the CD drive and no -nodefaults it starts, but then asks to restart for new hardware,
  which upsets the scripted wizard. The Ricoh change is Ricoh-only (QEMU's sdhci-pci is
  1B36:0007), so the test would not have exercised it anyway. Fix the base image next.
- kextouch + a DOS program calling INT 15h AX=C201h (as DOS mouse drivers do) ended in
  fatal exception 0E in SHELL (builds up to 34; tests/touch/int15test.py; MSMOUSE was
  fine). kextouch now answers INT 15h C2xx itself (WINUSB's idea), hooked 30 s after
  start so its handler runs before VMOUSE's/SHELL's: the test passes. Base image for
  such tests: /home/claude/vm/settled-cirrus-pcnet.img (net-pci.img settled on the
  Cirrus + PCnet + CD machine, no -nodefaults).
- Tests now use /home/claude/vm/settled-cirrus-pcnet.img (net-pci.img settled on the
  Cirrus + PCnet + CD machine; mouse back on MSMOUSE). sdtest.py installs as setup does
  (infother INF in INF, driver index deleted) and passes with QEMU 8.2 (2026-11-30);
  drvtest.py --inf does the same for any case (hda passes).
- kexhda: PCI quirks from WDMHDA (MIT): Intel PCH no-snoop off (the E6510's 3B56),
  ICH6/7 link mode, ATI/nVidia snoop, TCSEL 0. docs/research/oss.md lists the projects
  to check before writing anything new.
- Bench on the settled image: hda --inf and ac97 --inf pass (debugcon builds via --sys).
  em passes too: the base image had met the e1000 without a driver (problem 28), so the
  bench now deletes such Enum keys once at start, as setup's kexinfo /reinstall does.
  kexbsd on KEDCL (branch kedcl-kexbsd) passes em and is merged. The settled image no
  longer starts Welcome.
- Build 36: kexidle (CPU idle, ticked by default), kexbsd on KEDCL, WINVBE LP watermarks.
  Waiting for E6510 reports on builds 34-36 (display, sound, touchpad, Ethernet, Wi-Fi).
- Setup option "Boot disk through the AHCI driver too (advanced)": kexinfo /reinstall
  /ahci (only CC_0106 disk controllers). tests/storage/ahciboot.py: Windows started from
  an AHCI disk with the controller at problem 28 -> /reinstall /ahci -> kexahci installs
  and runs the boot disk (PASS, QEMU 2026-12-01).
- Direct3D 8/9: Wine9x component (setup option, off by default; KnownDLLs, so DirectX
  can come before or after; build 40).
- Open: tests/vm/usbnet.py (cdcnet, urndis on QEMU usb-net) gets the agent back after
  restarts and power cycles, but the network-class install of the USB adapter ends at
  problem 1 (blind Enter through the New Hardware wizard does not finish it; it also
  needs Windows' network components from the CD). Next: drive that wizard by its
  screens (or preinstall the Net class entries), then compare cdcnet with kexrndis.
- 2026-12-01 (later): kexguest VM agent + tests/vm/guestvm.py (use it for tests, see
  CLAUDE.md); Velocity9x (GPL-3.0, release zip) as an optional accelerated display for
  Intel GMA/HD incl. the E6510 (untestable here: QEMU has no Intel GPU engines); its
  open point on Ironlake laptops is the panel's native mode (BIOS mode list): a VBIOS
  mode-table patch for Ironlake (as 915resolution does for older chips) would serve
  Velocity9x, WINVBE and DOS alike. kexidle: Turbo Boost, CPU temperature.
- 2026-12-01: USB sound through kexehci passes in QEMU (bench uaudio-uac1: usb-wdm-free's
  uac1 on the high-speed usb-audio, TADA.WAV captured, peak 16307). Windows' own
  usbaudio still stops on that device (UAC1 at high speed). usbcom and absptr ship
  from our source builds (bench usbcom-src, absptr). kexpad speaks Xbox One/Series.
  SpeedStep governor in kexidle (E6510: needs the hardware to confirm).
- kexehci composite + isochronous (for the E6510 webcam, USB audio): composite devices
  split into function PDOs with xHCI98's rules; high-speed iso via iTDs (ehci_iso.c).
  QEMU (bench uaudio-hs, patched usb-audio at high speed): kexehci enumerates it, Windows
  installs usbaudio, the first iso URB completes with data at the device; then usbaudio
  stops (3-byte iso URB on a NULL pipe, see WIN98.md). Next: test with uvc98/uac2 (HS
  drivers) - needs a HS UVC/UAC2 device in QEMU or the E6510's camera; siTDs for
  full-speed iso behind the rate-matching hub (QEMU cannot run siTDs). Not in a test
  build yet.
- usb-wdm-free from source: toolchain/wdm/build_usbwdm.py builds rtl815x, ax179f,
  ax772f, sr9700f, usbprn, absptr, xpad98 with our toolchain, imports identical to the
  released MSVC builds; absptr from source passes in QEMU (bench absptr). Still shipped:
  their binaries (switch per driver once each has a bench case). Not yet from source:
  usbcom (+VxD), uvc98, uac1/uac2, usbmidi (C++/KS), libusb0, cdcnet, usbmtp, usbflop.
  xpad98 also speaks Xbox One (GIP) and original Xbox: candidates for kexpad. Next: shared WDM USB helpers while porting usb-wdm-free;
  Wine's DirectDraw only if WINVBE's DDraw/D3D7 falls short.
- The settled base image now runs kexidle (Run key): QEMU idles at the desktop, so
  tests running side by side slow each other less; hda bench still passes.
- usb-wdm-free (GPL-2.0-or-later USB class drivers: serial, printers, USB Ethernet,
  webcams, audio) builds only with MSVC 6 + Microsoft DDKs: port to our toolchain or ship
  its committed binaries as a separate component (ask the user). Its audio/webcam
  drivers need isochronous transfers, which kexehci does not do yet.

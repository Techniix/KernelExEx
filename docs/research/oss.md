# Open-source Windows 9x work we can build on (checked 2026-11-30)

Rule: look here (and search again) before writing a driver from scratch. Licences
decide how a project can be used:
- GPLv2-compatible (GPL-2.0-or-later, LGPL, MIT, BSD, ISC, zlib, MPL-2.0): code may go
  into our GPLv2 files, with credit (CREDITS.md and the file's header).
- GPLv3-only: never inside our GPLv2 files (the KernelEx core is GPLv2-only, the touchpad
  code is Linux-derived GPLv2-only). A GPLv3 program can ship beside ours as a separate
  program (mere aggregation), built from its source with our changes kept GPLv3, as WINVBE
  is; its ideas can be rewritten in our own code.

| Project | What | Licence | How we use it |
|---|---|---|---|
| ages2001/WINVBE | VESA display driver (DIB engine, DirectDraw HAL, software D3D7, OpenGL 2.1 ICD) | GPLv3 | shipped (build 34) as a separate program with our Intel native-panel patch |
| ages2001/WINUSB | USB stack for DOS/Win1-ME, PS/2 and I2C/SMBus touchpads | GPLv3 | ideas: aux polling fallback, INT 15h C2 answers (kextouch) |
| ages2001/MMCSDNT | SD/MMC SCSI miniport (9x/NT), quirk table | GPLv3 | ideas: Ricoh no-card reset quirk (kexsdhc) |
| ages2001/WINDISK, AHCINT, IDENT | IDE/AHCI/NVMe/SD for 9x/NT | GPLv3 | compared with kexahci (handoff, COMRESET, SUD/POD: ours has them); RAID-metadata hiding is an idea for later |
| andrew-hoffman/WDMHDA | HD Audio WDM driver for 98SE/ME | MIT | PCI quirks (Intel PCH no-snoop, ICH6/7 link mode, ATI/nVidia snoop, TCSEL) in kexhda; next: its codec quirks and multi-codec links (HDMI audio) |
| yeokm1/xhci98 | xHCI (USB 3.x, USB4) host controller driver for 98SE-10 | GPL-2.0-or-later (Stor98 NVMe: BSD-3) | candidate component for xHCI-only machines (the E6510 has none); its build needs MSVC 6 + the Windows 2000 DDK, which we do not use: port it to our mingw WDM toolchain first |
| yeokm1/usb-wdm-free | free USB class drivers (audio, MIDI, webcam, Ethernet, serial, printing, AX88179) | GPLv2 | shipped (build 38) as the project's own builds, separate component "More USB devices" (toolchain/fetch_usbwdm.py, SHA-256 checked); usbcom tested (QEMU FTDI on UHCI). Not taken: uac1, cdcnet (our kexcdce/kexrndis), xpad98 (our kexpad: compare). Porting to our toolchain: later |
| JHRobotics/vmdisp9x | VM/VESA display drivers | MIT | our earlier VESA driver; source of our Intel code |
| JHRobotics/softgpu, mesa9x, wine9x | Mesa (current, llvmpipe) and Wine's D3D for 9x | MIT / LGPL | wine9x: shipped (D3D8/9 over WINVBE's GL, toolchain/build_wine9x.sh); mesa9x: needs LLVM + current Mesa, too big to build here, later |
| michaeldale/velocity9x | S3 ViRGE/Trio accelerated driver | see repo | not for our hardware yet |
| OpenBSD/FreeBSD | network, Wi-Fi, USB device drivers | ISC/BSD | kexbsd (em, urtwn, rtwn, athn, ...) |
| Linux | touchpad protocols, quirk facts | GPLv2-only | kextouch (GPLv2-only files) |
| ages2001/WINUSB | whole USB stack for DOS/Win3.x/9x in a VxD: UHCI/OHCI/EHCI/xHCI, disks, sound, cameras, WDM bridge | GPL-3.0 | ideas only, or a separate program; it replaces Windows' stack, so it excludes kexehci. Compared 2026-12-01: its WDM bridge refuses isochronous URBs (its camera/audio use its own class drivers: VfW camera, SB16-emulating audio engine), so for Windows' and usb-wdm-free's WDM class drivers kexehci goes further. Taken as ideas, rewritten: siTDs for full speed behind a TT, a wrap-tracked frame counter, the isochronous scheduling threshold, handing the controller back to the BIOS at shutdown (keeping the ownership-change SMI) |
| yeokm1/xhci98 | xHCI host controller driver (98 SE to 7), replaces usbhub/usbccgp: composite splitting, iso | GPL-2.0-or-later | xhci_func.c (composite rules) in kexehci; its iso URB handling is xHCI-specific |
| michaeldale/velocity9x | accelerated display driver for Windows 98 SE; its README lists S3 and Intel GMA 900 to "HD Graphics" (GMA 4500/X4500 run games), others through VBE | GPL-3.0 | candidate separate display component for the E6510's Intel HD (as WINVBE): check its Ironlake status first (repo 1.5 GB, clone with --filter=blob:none) |
| ages2001/AHCINT | AHCI driver for NT 3.1-XP and 95/98/ME | GPL-3.0 | ideas only: compare with kexahci (2026-12-01) |

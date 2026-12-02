# Credits

KernelExEx stands on the work of many people. Thank you.

## Rudolph R. Loew (1952-2019)

Rudy Loew's patches kept Windows 95, 98 and ME useful on hardware their makers
never imagined: more than 512 MB and up to 4 GB of RAM (PATCHMEM), disks over
137 GB, partitions over 1 TB, SATA and AHCI controllers, and much more. For many
of us his work was the reason those systems still ran at all.

KernelExEx's "more than 1 GB of RAM" patch (`tools/kexpatch/mempatch.c`) builds on
his PATCHMEM (Windows 9x RAM Limitation Patch, version 7.2, 2007-2017). After his
passing, his family published PATCHMEM's source on the memorial site
(rloewelectronics.com) and said they hope people will build on it, giving
credit to him. The patches marked `[Loew]` in our sources make the same changes
as PATCHMEM's Windows 98 tables; we wrote our own pattern definitions and
tooling, and added our own fixes where we found further problems.

From PATCHMEM we use: the fix for the stale page-table record flag, the larger
start-up page allowance with the record pool moved and enlarged (the key to more
than 2 GB), and the 512 MB disk cache ceiling. We also ran PATCHMEM itself as the
reference our version was checked against, byte for byte. His manual's advice on
HIMEM handles above 2.75 GB is applied automatically by our installer.

If Rudy Loew's family asks, we will remove this part of KernelExEx (or the whole
project) without delay. Contact us through the project's GitHub issues.

## Others

- **Xeno86 and contributors**: KernelEx, which KernelExEx continues.
- **ages2001**: WINVBE (GPLv3) - the VESA display driver KernelExEx ships (a DIB
  engine driver with DirectDraw, software Direct3D 7 and an OpenGL 2.1 ICD), as a
  separate program with our Intel HD panel patch; WINUSB, MMCSDNT and WINDISK
  (GPLv3), whose design we compared ours against: the touchpad driver's polling
  fallback when IRQ 12 never comes follows WINUSB's idea of draining the aux port
  outside the interrupt, and MMCSDNT pointed us at the Ricoh SD controller quirk of
  not resetting without a card (as in Linux's sdhci-pci). We rewrote those ideas in
  our own code; no GPLv3 code is in KernelExEx's GPLv2 files.
- **Jaroslav Hensl (JHRobotics)**: patcher9x (MIT) - our VxD container code's W4
  decompression follows it; vmdisp9x (MIT) - the VESA driver of our earlier test
  builds (our Intel native-resolution code was first written for it).
- **Andrew Hoffman (onethirdxcubed)**: WDMHDA (MIT), the HD Audio driver for 98SE/ME:
  kexhda's PCI configuration fixes (Intel PCH no-snoop and the rest) follow its list.
- **yeokm1 and contributors**: usb-wdm-free (GPL-2.0-or-later) - the USB class drivers
  setup offers under "More USB devices" (serial, printers, USB Ethernet, webcams, USB
  audio 2.0/MIDI, absolute pointers, libusb-win32), shipped as the project built them.
- **Jaroslav Hensl (JHRobotics)**: Wine9x (LGPL-2.1-or-later), the port of WineD3D to
  Windows 9x that KernelExEx ships for Direct3D 8 and 9 (toolchain/build_wine9x.sh), with
  his nocrt (MIT-0) and pthread9x; and the Wine project authors, whose WineD3D it is.
- **Yeo Kheng Meng (yeokm1)**: xHCI98 (GPL-2.0-or-later): kexehci uses its composite
  device rules (xhci_func.c, drivers/usb/common/xhci98) unchanged; xpad98 (usb-wdm-free):
  kexpad's Xbox One/Series support (gip.c) and device table (devtab.c), from Linux xpad.
- **Michael Dale**: Velocity9x (GPL-3.0), the accelerated Intel GMA/HD display driver
  KernelExEx offers as a separate program (its release, toolchain/fetch_velocity9x.py).
- **giulioz (clip98) and Felix Rieseberg (Windows 95 Electron's W95TOOLS)**: the idea of
  a serial-port / host-channel guest agent for Windows 9x that kexguest also uses.
- **The Mesa project**: Mesa 7.8.2 (MIT), the renderer of WINVBE's OpenGL driver.
- **Steve Tomljenovic (915resolution) and Alain Poirier (855resolution)** (public domain):
  the Intel video BIOS mode-table formats and the PAM unlock method KEXRES.EXE uses
  (our code). The coreboot project's ironlake northbridge showed where Arrandale keeps
  its PAM registers (the uncore's device 0:1).
- **The Wine project** (LGPL-2.1-or-later): kexrt's SList functions (ntdll/sync.c) and
  normaliz.dll's Punycode encoder (ntdll/locale.c RtlIdnToAscii), ported to 98.
- **mintsuki**: CREGFIX (0BSD), the idea behind KEXMEM's control-register reset.
- **Damien Bergamini and Atheros Communications**: OpenBSD's athn driver (ISC), the
  Atheros Wi-Fi card driver (kexathn).
- The OpenBSD and FreeBSD projects (network and Wi-Fi drivers), Linux (touchpad
  protocols), ACPICA, Mbed TLS, Wine and ReactOS (references), Mozilla/certifi
  (root certificates), syslinux, SeaBIOS/ReBIOS and CSMWrap (install media).

See each component's README for the details and licences.

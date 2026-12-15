# What KernelExEx has, and how far each part is

The reference list of everything built so far. **Read it before proposing work; update it
whenever a component changes state** (CLAUDE.md). Last full check: 2026-12-01 (repository,
KernelEx.nsi sections, test build READMEs 1-43); updated 2026-12-13 (build 48), 2026-12-14 (build 51).

States: **B** builds from source here · **I** in setup (test build where it first
shipped) · **E** passes an emulator test (which) · **H** real-hardware result recorded ·
**–** not yet. Hardware results before 2026-12-01 were only in chat; where none is
recorded here it says "no result recorded" (tell the maintainer what you saw).

Test machines: Dell Latitude E6510 (current: i5 M460, Intel HD 8086:0046, 82577LM,
HDA 3B56 + IDT codec, AHCI 3B2F, Atheros AR9285 168C:002B, Ricoh R5U822 SD, ALPS
touchpad), earlier Dell Vostro 1440, Dell Latitude E6410 notes, MSI 848P Neo2-V.

## Core and system

| Component | Files | State |
|---|---|---|
| KernelEx core 4.5.2 + API extensions, compatibility modes | core/, apilibs/, vxd/ | B I(1) |
| Vista/7 API additions (+ MSVCRT _s, GetAdaptersAddresses, NetShareEnum, WSASendMsg for VLC 3; SList, processor/NUMA/heap queries, SETUPAPI CM_* for Notepad++/SDL2/Python; no msvcrt import since 2026-12-01) | kexrt.dll | B I (VLC/7-Zip functions: 44) E (apptest: 7-Zip 26.06, VLC 3.0.24, 2026-12-01) |
| Directory handles: CreateFile(FILE_FLAG_BACKUP_SEMANTICS) on a folder, GetFileInformationByHandle/GetFileType/GetFileTime/GetFileSize/CloseHandle for it (Python's os.stat) | kexbases (DirHandles.c) | B I(48) E (apptest python; tests/apps/statprobe.c) |
| GetVolumeNameForVolumeMountPointA/W (Tcl 8.6) | kexrt.dll | B I(48) |
| VirtualQuery/VirtualQueryEx: MEM_IMAGE and section protection for module pages (VS2015+ SEH) | kexbases (MemQuery.c) | B E (vqprobe.c; Mypal's SEH works) |
| API-set names (api-ms-win-*) mapped to our forwarders also when loaded by full path | core (resolver.cpp) | B E (Mypal loads xul.dll) |
| NTDLL RTL_RESOURCE (Wine's) | kexrt (rtlres.c) | B E (Mypal gets past it) |
| NTDLL NtQuerySection for 9x file mappings | kexrt (ntsection.c) | B E (mapprobe.c) |
| Local named pipes (\\.\pipe\name): CreateNamedPipe, Connect/Disconnect, overlapped ReadFile/WriteFile, Peek, Transact, CallNamedPipe, WaitNamedPipe, handle state, client/server pids, CancelIo(Ex), GetOverlappedResult, DuplicateHandle in and across processes, handles inherited by child processes, ReadFileEx/WriteFileEx completion routines | kexbases (NamedPipes.c) | B E (pipeprobe.c; Mypal content processes) |
| dnsapi.dll: DnsQuery_A/W/UTF8 (HOSTS, UDP + TCP retry; A, AAAA, NS, CNAME, PTR, MX, TXT, SRV, SOA, others raw), DnsFree, DnsRecordListFree, DnsQueryConfig (servers), DnsNameCompare, DnsValidateName | net/dnsapi | B E, in setup (build 50) (dnsprobe.c; Mypal's resolver) |
| GetAdaptersAddresses: GUID-style adapter names | kexrt (misc_api.c) | B E (netprobe.c) |
| I/O completion ports reporting pipe I/O (status per packet, GetQueuedCompletionStatusEx, SetFileCompletionNotificationModes) | kexbases (CompletionPorts.c) | B E (pipeprobe.c) |
| Empty names ("" / L"") make unnamed kernel objects, as on NT (mapping, event, mutex, semaphore, waitable timer; A, W, Ex) | kexbases (NamedObjects.c), kexbasen (NamedObjectsW.c), kexrt | B E (mapprobe.c; Mypal's shared memory) |
| Tcl/Tk 8.6 in WINXP mode (settings.reg) | apilibs/settings.reg | E (apptest python: tkinter window) |
| Get/SetHandleInformation (inherit bit in the 9x handle table) | kexbases (HandleInfo.c) | B I(48) E (apptest python: files, sockets, subprocess) |
| VerifyVersionInfoA/W + VerSetConditionMask in the 9x modes (truthful 98/ME/95 answers) | kexbases, CORE.INI | B I(48) E (apptest sdl2) |
| Unicode layer (MSLU replacement) | kexuni.dll | B I |
| dbghelp.dll on 98's imagehlp (StackWalk64, SymFromAddr...) and normaliz.dll (IdnToAscii, Punycode from Wine) | net/dbghelp, net/normaliz | B I(46) E (Notepad++ loads them) |
| More than 1 GB / up to 2 GB / up to ~3.5 GB RAM | KEXMEM, kexpatch /mem (PATCHMEM method, R. Loew) | B I(26-27) E (QEMU 2048/3072/3560 MB) |
| Swap file in RAM above the limit (RAM disk Z:) | KEXRAM.VXD | B I(28) E (tests/storage/ramtest.py, QEMU 3 GB: Z: 2 GB FAT32, swap file there, files read back; paging 1.4 GB through it crashed the machine once: open, 2026-12-15) |
| CPU idle (HLT) | KEXIDLE.VXD, kexidle.exe | B I(36) E (host CPU 48%->7-10%) |
| SpeedStep governor + Turbo Boost, CPU temperature | KEXIDLE.VXD, kexidle.exe, kexinfo | B I(42-43); needs hardware (QEMU has no EIST) |
| Hardware report | kexinfo.exe (/reinstall, /ahci, /all) | B I E (RAM disk line from build 52) |
| Clock sync | kexntp.exe | B I E (tests/net/ntptest.py: correction, 3-day refusal, two-server rule, dead-battery step; log fixed for 64-bit offsets, build 52) |
| Install USB maker | KernelExEx-USB-Maker.exe (media/) | B I(25; builds up to 47 carried an older installer inside, 48 has its own) E (tests/media/run.sh: stick structure, 2026-12-13); a full install from the stick not rerun |

## Internet and security

| Component | Files | State |
|---|---|---|
| TLS 1.2/1.3, root store, CSPRNG | kextls.dll | B I |
| WinHTTP, CNG | winhttp.dll, bcrypt.dll | B I |
| Protoweb proxy (optional) | installer | I |

## Storage and file systems

| Component | Files | State |
|---|---|---|
| IDE/ATA disks over 128 GB, ATAPI | kexata.mpd | B I(9) E |
| SATA AHCI (+ boot disk through it, advanced) | kexahci.mpd, kexinfo /reinstall /ahci | B I(20, 37) E (tests/storage/ahciboot.py) |
| NVMe | kexnvme.mpd | B I(20) E |
| USB mass storage | kexumass.sys | B I(11) E (bench ehci-storage) |
| ... USB floppy drives (UFI over CBI/CB) | kexumass.sys | B I(47) E (redirtest.py floppy: SIMULATED CBI drive gets a letter, a 200 KiB file reads back, CRC-32 right); in setup from build 47 |
| exFAT (experimental; writing on main, untested) | KEXFAT.VXD, fs/exfat | B I(18-19) E partly (tests/storage/exfattest.py: letter, long names, small files read; larger reads hang intermittently, 2026-12-15) |
| SD card readers (SDHCI, Ricoh quirks) | kexsdhc.mpd | B I(32) E (tests/storage/sdtest.py) |

## USB

| Component | Files | State |
|---|---|---|
| USB 2.0 host (EHCI): control/bulk/interrupt, hubs, TT splits | kexehci.sys | B I(8) E |
| Composite devices (per-function PDOs, xHCI98's rules) | kexehci + drivers/usb/common/xhci98 | B I(41) E |
| Isochronous: high speed (iTD) / full speed behind a TT (siTD) | kexehci ehci_iso.c | B I(41-42) E (iTD: bench uaudio-uac1 plays); siTD needs hardware |
| Controller back to the BIOS at shutdown (USB keyboard in DOS) | kexehci | B I(41) |
| usb-wdm-free set (serial, printers, USB Ethernet, webcams, UAC2/MIDI, absptr, libusb) | toolchain/fetch_usbwdm.py | I(38) |
| ... built from our source: usbcom, absptr shipped; rtl815x, ax179f, ax772f, sr9700f, usbprn, xpad98, cdcnet build | toolchain/wdm/build_usbwdm.py | B E (usbcom-src, absptr) |
| ... webcam: uvc98 (uvcm2.sys) built from our source, shipped from build 47 | build_usbwdm.py --only uvcm2 | B I(47) E (tests/usb/redirtest.py uvc: SIMULATED UVC camera on 98's UHCI stack, a 160x120 frame of bars through Video for Windows) |
| ... USB MIDI: usbmidi.sys built from our source (C++), shipped from build 47 | build_usbwdm.py --only usbmidi | B I(47) E (redirtest.py midi: SIMULATED MIDI interface on UHCI, note on/off + CC out through winmm and echoed back in) |
| ... USB audio 1.0: uac1wdm.sys built from our source (C++ PortCls miniport; not in setup, as upstream: opt-in) | build_usbwdm.py --only uac1wdm | B E (bench uaudio-uac1-src: QEMU usb-audio on kexehci plays TADA.WAV) |
| ... USB audio 2.0: uac2wdm.sys built from our source, shipped from build 48 | build_usbwdm.py --only uac2wdm | B I(48) E (redirtest.py uac2: SIMULATED UAC2 high-speed card on kexehci, Sound Recorder plays TADA.WAV, the device receives it; 2026-12-01 Korean image, again 2026-12-13 English image with the build-48 binary) |
| ... libusb-win32 driver (LIBUSB0.SYS, LGPL) built from our source, shipped from build 47; DLL/TESTLIBU are upstream's | build_usbwdm.py --only libusb0 | B I(47) E (redirtest.py libusb: a device as 16C0:05DC, TESTLIBU reads its strings) |
| ... USB MTP/PTP (usbmtp.sys; upstream unreleased, not in setup) | build_usbwdm.py --only usbmtp | B E (redirtest.py mtp: SIMULATED camera, a PTP session OpenSession..CloseSession through usbmtp) |

## Networking

| Component | Files | State |
|---|---|---|
| BSD driver layer | kexbsd.sys (KEDCL) | B I |
| Intel PRO/1000 incl. 82577LM | kexem.sys (OpenBSD em) | B I(2) E (DHCP+ping) |
| Realtek RTL8139/810x | kexrl.sys | B I(6) E (QEMU rtl8139: rl0 attaches, ping; the first install with the card present at setup fails with "Error code 137", a second reinstall works: open, also in 86Box, tests/vm/drv86.py rl) |
| USB RNDIS / tethering | kexrndis.sys (OpenBSD urndis) | B I(3) E |
| USB CDC Ethernet | kexcdce.sys | B I(4) E |
| virtio-net | kexvio.sys | B I E |
| Atheros PCI/PCIe Wi-Fi (AR9285 = E6510) | kexathn.sys (OpenBSD athn) | B I(31; retries ifup while the radio switch is off: 44); no emulator device; no result recorded |
| Realtek USB Wi-Fi (rtwn, 115 adapters) | kexrtwn.sys | B I(5) E (simulated RTL8821AU) |
| Realtek USB Wi-Fi, older (urtwn) | kexurtwn.sys | B I(4) |
| Wi-Fi stack (net80211, WPA2 in software) + program | kex80211, kexwifi.exe/.cpl | B I |

## Sound

| Component | Files | State |
|---|---|---|
| AC'97 | kexac97.sys | B I(7) E |
| HD Audio (PCH quirks, codec GPIOs) | kexhda.sys | B I(29, 35) E (playback: tests/bench/audiotest.py, a 440 Hz tone after setup and after 2 restarts, QEMU intel-hda, 2026-12-14; stream-restart fix for build 51) |
| waveOut formats KMixer cannot take (mono float, maskless mono) | kexbasen winmm/wavefix.c | B E (audiotest: mono float tone plays, before: KMIXER fault; build 52) |
| USB audio: Windows' usbaudio / usb-wdm-free uac1/uac2 on kexehci | | E (uac1 plays) |

## Display and 3D

| Component | Files | State |
|---|---|---|
| WINVBE (ages2001, GPL-3, separate) + our Intel native panel mode | drivers/display/build_winvbe.sh | B I(34) E (QEMU std VGA, Ironlake look-alike) |
| Native panel resolution in an Intel video BIOS (915resolution-style mode-table patch, Arrandale PAM) | KEXRES.EXE (media/dos), setup option, kexinfo report | B I(45) E (QEMU: Intel-style table + VBT in the Cirrus ROM, 440FX PAM; host test of types 1-3); E6510 untested |
| Velocity9x accelerated Intel GMA/HD (GPL-3, separate, release zip) | toolchain/fetch_velocity9x.py | I(43); untestable in QEMU |
| Direct3D 8/9 via Wine9x (KnownDLLs) | toolchain/build_wine9x.sh | B I(39-40) E |

## Input

| Component | Files | State |
|---|---|---|
| Touchpad/TrackPoint (ALPS v3, Synaptics, INT15 PS/2) | KEXTOUCH.VXD, kextouch.exe | B I(29) E (tests/touch/int15test.py) |
| Multimedia keys | kexkeys.exe, kexkeyh.dll | B I(24) |
| XInput | xinput1_*.dll | B I |
| Xbox 360 / One / Series pads | kexpad.sys (+ xpad98 gip.c) | B I(42) E (360: simulated pad; GIP: host tests) |

## Virtual machines

| Component | Files | State |
|---|---|---|
| Mouse integration (vmmouse) | kexvmm.exe, KEXVMM.VXD | B I |
| Guest agent: clipboard, files, programs, Send To, window text, end programs | kexguest.exe, tools/kexguest_host.py | B I(43; W/Q requests: 44; port re-checked while idle: 48) E (tests/vm/guesttest.py on the English image, 2026-12-13) |

## Laptop and power

| Component | Files | State |
|---|---|---|
| Battery, AC adapter, lid (ACPICA, legacy mode) | KEXACPI.VXD | B I(22) |
| Chipset INFs (ICH2-ICH10, 845-P45, 5 series) | kexchip.inf etc. | B I(6, 30) E |

## Applications checked

| Program | State |
|---|---|
| 7-Zip 26.06 (installer, 7z, 7zG, 7zFM) | E (apptest, 2026-12-01; WINXP mode via settings.reg) |
| Notepad++ 7.9.2 (portable) | E (apptest on core2duo, 2026-12-01; needs SSE) |
| VLC 3.0.24 (Qt UI, audio decode, H.264 + DirectDraw) | E (apptest on core2duo, 2026-12-01); no audio device in the VM; needs SSE2 |
| Python 3.4.4 (MSI files, unpacked) | E (apptest python on core2duo, 2026-12-13: os, hashlib, urandom, threading, json, zlib, sqlite3, ctypes, socket, subprocess, tkinter window) |
| SDL2 2.32.10 (official SDL2.dll + tests/apps/sdl2test.c) | E (apptest sdl2, 2026-12-13: video/renderer, timers, events, threads, audio subsystem, joysticks) |
| Mypal 68.14 | E, in setup (build 50): content processes, local page, http and https pages from the network, WebM video (QEMU, 2026-12-14); with sound (APPTEST_SOUND): a video with mono sound stalls at its first frame, no sound out: open (2026-12-15) |

## Planned, not started

Sound Blaster emulation for DOS games; NTFS/ext2 read; SMB2/3 client; Bluetooth; USB 3
(xHCI98 as a component); Intel Wi-Fi (iwn/iwm); root certificate updater; RetroZilla;
SDL runtimes; command-line tools (curl...); virtual CD; software MIDI; screen
capture; UEFI GOP framebuffer; developer SDK; update service.

## Test tools

tests/vm/mkbase.py (unattended English 98 SE base image), toolchain/setup_env.sh (the whole
build machine), tests/vm/box86.py (86Box with automation: Windows installed there by
mkbase.py --emu 86box, kexguest over the serial bridge, files copied in before start),
tests/vm/kexbase86.py (KernelExEx setup and 7-Zip in 86Box), apptest.py --emu=86box (7-Zip and Python 3.4 pass there, 2026-12-14), tests/media/installtest.py (the whole install from the USB stick in QEMU), tests/vm/proberun.py (probes
from tests/apps on the KernelExEx image), tests/net/dnsserver.py (fixed-record DNS server),

tests/bench/drvtest.py (driver cases), tests/vm/guestvm.py + guesttest.py (agent-driven
VM), tests/vm/kexbase.py + apptest.py (applications on installed KernelExEx), tools/appcheck.py
(missing imports of a program), tests/display/vesatest.py (D3DTEST), tests/storage/*, tests/touch/*, tests/power/
idletest.py, tests/usb/qemu-usb-audio-hs.patch, tests/display/ilk-vga.patch.

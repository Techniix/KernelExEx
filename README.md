<p align="center"><img src="docs/logo/kexex-banner.png" alt="KernelExEx" width="600"></p>

# KernelExEx

KernelExEx is a continuation of [KernelEx](https://sourceforge.net/projects/kernelex/),
the open-source compatibility layer that lets Windows 98 and Windows ME run
programs written for Windows 2000, XP and later. It starts from KernelEx 4.5.2
(Xeno86, 2011) and adds what a Windows 9x machine needs to be useful today:
modern encryption and TLS built into the operating system, newer Windows APIs,
and (planned) modern controllers, per-program audio, USB headsets, a retro-web
setup and Discord presence.

**Status: early test builds. Nothing here has run on Windows 9x yet, in an
emulator or on real hardware.** The code builds, passes static checks against
real Windows 98 SE system files and passes its test suite on Linux. Expect
bugs; back up before installing.

## What it does today

| Area | What you get |
|---|---|
| Base | Everything in KernelEx 4.5.2: API extensions for KERNEL32, USER32, GDI32, ADVAPI32, SHELL32 and others, per-program compatibility modes, in-memory kernel patching (no system files modified on disk) |
| TLS | `kextls.dll`: TLS 1.2 and 1.3 (Mbed TLS 3.6), ECDHE with AES-GCM and ChaCha20-Poly1305, Mozilla root store, full certificate and host name checking |
| Random numbers | A real CSPRNG (HMAC-DRBG) behind `RtlGenRandom` and `rand_s`. Stock KernelEx used a predictable generator |
| WinHTTP | `winhttp.dll`: synchronous WinHTTP with HTTPS, redirects, proxies (including the Internet Explorer proxy settings), chunked transfer |
| CNG | `bcrypt.dll`: `BCryptGenRandom`, MD5, SHA-1, SHA-2, HMAC |
| Vista/7 APIs | `kexrt.dll`: SRW locks, condition variables, `InitOnce*`, `Fls*`, `GetTickCount64`, `InitializeCriticalSectionEx`, `Create{Event,Mutex,Semaphore}Ex`, `inet_pton`, `inet_ntop`, `WSAPoll` and others |
| Installer | Optional (unticked) setting that sends plain HTTP and FTP through the [Protoweb](https://protoweb.org) proxy to browse restored 1990s websites. HTTPS is not proxied. Uninstall restores the previous proxy settings |
| Build | Everything builds on Linux with open-source tools: the KernelEx core and API libraries, the property sheet, `kexCOM`, the auxiliary DLLs, the `VKrnlEx.vxd` kernel driver, the new modules and the installer. No Microsoft compiler, DDK or Wine needed |
| Developer docs | Porting guide and a generated inventory of the 968 functions in 25 DLLs that KernelExEx adds or replaces |
| Checks | `util/patcheck` verifies KernelEx's kernel32 patch patterns against any `kernel32.dll` offline. `net/tools/pecheck.py` verifies each binary imports only functions Windows 98 SE has and uses only Pentium instructions. The build fails on two clang miscompiles of the old inline assembly (see `toolchain/build_core.py`) |

How the kernel driver is built: clang compiles it, lld links it as an
ordinary PE file, and `toolchain/vxd/le_link.py` converts that into the LE
format Windows 9x drivers use. Every build checks that the converted driver,
loaded the way Windows loads it, is byte-for-byte the same as the original.
The VxD definitions in `toolchain/vxd/include` are written from public
documentation, not copied from Microsoft's DDK.

### Security rules

The TLS stack will not be made "compatible" by weakening it. It never
disables certificate validation, accepts invalid certificates, ignores host
name mismatches, falls back below TLS 1.2 or enables obsolete ciphers.
Programs that ask WinHTTP to ignore certificate errors are refused.

Windows 9x itself has no memory protection between programs, no user
accounts and no security updates. Encrypted connections protect data in
transit; they do not make the machine safe to use for banking or anything
else you care about.

## Decisions

These settle how the planned work is done. They change only by editing this
list.

### Platform and build

1. **Targets.** Windows 98 SE and Windows ME. Windows 98 first edition and
   Windows 95 are not supported.
   Every release is tested in 86Box and on real hardware before it is tagged.
2. **One toolchain.** clang and lld on Linux (`toolchain/`, `net/tools/`) is
   the only maintained build. The Visual C++ 6 project files stay in the tree
   for reference and are not kept working.
3. **CPU.** Code is built for the Pentium (i586): no CMOV, MMX or SSE in
   shared code, so it runs on any Pentium-class CPU. Where speed matters
   (audio mixing, cryptography), a faster path is chosen at run time with
   CPUID.
4. **One API library per feature.** Each new feature is its own KernelEx API
   library or DLL, so it can be left out at install time and switched off per
   program on the KernelEx tab. Because KernelExEx ships its own core, the
   API library limit some people hit with Kex22 does not apply.
5. **Drop-in replacement.** KernelExEx installs over KernelEx 4.5.2 and reads
   the same `core.ini` and per-program settings. `kexGetKEXVersion` reports
   4.7.x, so programs that check for "4.5.2 or later" keep working and the
   number does not clash with the 4.6 betas of other forks.
6. **Licence.** GPL version 2 only, like KernelEx. Code can be taken from
   projects under GPLv2, LGPL 2.1 or later, MIT, BSD, zlib or ISC. That
   includes the Linux kernel (GPLv2), so Linux drivers can be studied and
   ported. Apache-2.0 and GPLv3-only code cannot be used. Separate programs we
   bundle (RetroZilla) stay under their own licences. Community drivers
   without a clear licence are not bundled; the installer links to them.

### Input

7. **Gamepads in three layers.**
   1. *Drivers* make a pad visible to Windows as a game controller. Pads that
      present as standard USB HID (most DirectInput-mode pads) need nothing.
      Xbox 360-protocol pads (most 8BitDo, many third-party pads) get a new
      WDM driver. Xbox One/Series protocol follows later. Support is grouped
      by protocol, not by brand. Reference: Linux `xpad`, `hid-sony`,
      `hid-playstation`, `hid-nintendo` (all GPLv2).
   2. *XInput*: `xinput1_1` to `xinput1_4` and `xinput9_1_0`, on top of the
      Windows 9x joystick and DirectInput interfaces, so games written for
      Xbox controllers work with any pad.
   3. *Gamepad Configurator*: button mapping, dead zones, a test screen and
      per-game profiles. Mappings are stored in SDL's `gamecontrollerdb.txt`
      format, so they work with SDL programs and can be shared with the
      community database.

   First test device: 8BitDo Ultimate 2C.

### Audio

8. **Per-program mixer.** A KernelEx API library replaces `waveOut*` and
   DirectSound for the programs it is enabled for and sends their sound to
   one mixer process that owns the sound card. That gives a volume and mute
   control per program and lets several programs play at once on cards that
   allow only one. Games that need direct hardware access (DirectSound3D in
   hardware, EAX) can be excluded per program. A tray icon opens the mixer.
9. **USB headsets and microphones.** Most USB headsets are USB Audio Class 1,
   which the Windows 98 SE `usbaudio.sys` driver can in principle run. Step
   one is a tested-device list from real hardware. Step two is our own USB
   audio driver (Class 1 and 2, playback and microphone, headset buttons),
   using Linux `snd-usb-audio` as the reference. Bluetooth is out of scope.

### Online

10. **Networking stays strict.** HTTPS is never routed through Protoweb or any
    other proxy that the user did not set up.
11. **Clock sync.** A small SNTP client keeps the clock right, because
    certificate checks fail when the date is wrong.
12. **Root certificate updates** are downloaded over TLS and accepted only
    with a valid KernelExEx signature.
13. **Browser.** RetroZilla is an optional component. It ships as stock
    RetroZilla with Protoweb settings, unless Protoweb confirms that the
    Flash Player in their edition may be redistributed.
14. **Discord presence.** A tray agent on the Windows 9x machine detects the
    running game and reports it over the LAN to a companion program on a
    modern PC (Windows, macOS or Linux, one binary each, written in Go), which
    sets Discord Rich Presence.
    - Games are recognised from the process list by executable name and file
      size, matched against a game list the user can edit, with the window
      title as a fallback.
    - The agent sends only the game title and start time.
    - The two sides pair with a code shown on screen and talk only on the
      local network.

### Graphics, SDL and research

15. **SDL.** SDL 1.2, SDL2 and SDL3 are built for Windows 9x with our
    toolchain. SDL3 is a maintained port, not a stack of API shims: DirectSound
    audio, Direct3D 9 or GDI video, DirectInput plus our XInput. KernelExEx
    never overrides an SDL DLL that a program ships itself. The builds go in
    the developer SDK and in an optional runtime component.
16. **GPU research** starts once the core runs on Windows 9x. Findings go in
    `docs/research/gpu.md`. Two directions are open: GPU emulation without a
    hypervisor, and using Linux GPU drivers on Windows 9x. Anything that
    needs a hypervisor becomes a separate project.
17. **Other modern hardware**, studied before anything is promised:
    - USB 3 (xHCI) host controllers, since many modern boards have no older
      USB controller;
    - USB mass storage (now planned: see decision 21);
    - AHCI/SATA, disks over 137 GB and more than 512 MB of RAM;
    - Intel HD Audio, the onboard sound on modern boards (Linux
      `snd-hda-intel` as reference);
    - modern network cards;
    - file sharing with modern PCs, which have SMB1 turned off.

    Existing community fixes are linked from the installer when their licence
    does not allow bundling.

### Documentation

18. **Porting guide.** `docs/PORTING.md` tells developers and AI agents how
    to build programs that run on Windows 9x with KernelExEx: compiler and
    linker settings, PE rules, what to avoid, and how to detect KernelExEx at
    run time. `docs/API.md` and `docs/api.json` list every API KernelExEx
    adds. They are generated from the API tables, so they cannot go stale,
    and the build fails if they are out of date.

### Installer

19. **Every optional feature is a checkbox** on the installer's components
    page; only the core is mandatory. Features that act per program can also
    be switched per program on the KernelEx tab of a program's Properties.
    "Recommended" (decided in test build 13) ticks the software (TLS and
    crypto, the newer APIs, clock sync, XInput), every driver for USB
    devices (Wi-Fi with the Wi-Fi program, USB storage, Xbox-style pads,
    tethering, USB Ethernet: each loads only when its device is plugged
    in, so a new adapter works the first time), and the drivers for PCI
    hardware Windows has recorded in this PC. Never ticked by default: the
    disk driver (it replaces Windows' own IDE driver, boot disk included)
    and the Protoweb proxy.
20. **No Microsoft redistributables required.** MSLU is no longer offered
    for download, so `kexuni.dll` implements the 208 functions KernelEx
    forwarded to it. A real `unicows.dll`, if installed, is still preferred.
21. **USB mass storage** with our own `usbstor.sys` (Linux `usb-storage` as
    reference), on 98 SE's own WDM-to-IOS bridge (`ntmap.sys`). No Windows ME
    files are copied.
22. **Virtual LAN (ZeroTier).** The ZeroTier client (MPL-2.0 since 1.16; the
    commercial network controller is not used) with a virtual network card
    driver, a Control Panel applet and a tray icon. IPX is a first-class
    citizen: setup binds Windows' IPX/SPX protocol to the virtual adapter,
    and the applet checks that the network's rules let IPX (EtherType
    0x8137) through and shows the exact rule to add when they do not.
23. **WiFi with WPA2, on our own drivers.** Windows 98 drivers for WiFi cards
    mostly cannot do WPA2, so KernelExEx brings its own: one NDIS miniport
    that hosts open WiFi drivers through a compatibility layer, the way
    Haiku runs FreeBSD's. WPA2 is done in software inside it, so the card's
    capabilities do not matter. See `docs/research/wifi.md`. A built-in
    client (scan, choose, password) sits on top.
24. **7-Zip** built against KernelExEx, with Explorer context menus.
25. **File sharing with modern PCs**: an SMB2/3 client, so Network
    Neighborhood and mapped drives reach Windows 10/11, Samba and NAS boxes
    that have SMB1 turned off. Signing and encryption on, as modern servers
    require.
26. **Disks over 137 GB and AHCI/SATA**: 48-bit LBA in our own IDE port
    driver and an AHCI driver, with FAT32 tools that handle large volumes.
27. **More than 512 MB of RAM**: our own fix for the VCACHE and memory
    manager limits, in VKrnlEx.vxd or a companion VxD.
28. **Intel HD Audio** driver for onboard sound, with Linux `snd-hda-intel`
    as the reference.
29. **FTP with TLS (FTPS) and SFTP** clients on the KernelExEx TLS stack.
30. **Bluetooth**, HID first: a USB Bluetooth adapter driver, the L2CAP and
    HID profiles and secure pairing, so pads (8BitDo), keyboards and mice
    connect without cables. Audio (A2DP) comes after.
31. **Update service**, last: root certificates, controller database and
    components.

32. **BSD drivers through one compatibility layer**, the same one the WiFi
    drivers use: USB 3 host controllers (FreeBSD `xhci`), network cards
    (Intel `em`/`igb`; Realtek 8111/8168 from Linux `r8169`, because every
    BSD Realtek driver carries the GPL-incompatible advertising clause), Intel HD
    Audio (FreeBSD `snd_hda`, OpenBSD `azalia`), SATA/AHCI and NVMe (FreeBSD
    `ahci`, `nvme`), Bluetooth (NetBSD's stack: HCI, L2CAP, HID) and ACPI
    power-off and sleep (ACPICA, dual BSD/GPL). FreeBSD `umass` is the
    reference for `usbstor.sys`. Each is its own installer checkbox.
33. **Device Manager tells the truth.** Every KernelExEx driver is installed
    from an INF with the right device class, provider "KernelExEx" and a
    name that says what drives the device (for example "Realtek RTL8168
    Gigabit Ethernet (KernelExEx re)"). Driver files carry version
    resources, so Driver File Details shows file, version and origin.
    Failures reach Windows as Plug and Play problem codes, so the device
    shows the usual yellow mark and status text. Each driver also writes a
    short log to `%WINDIR%\KernelEx\logs` with the hardware IDs, chip
    revision, firmware loaded and the reason for any failure.
34. **Extra file systems, optional**: NTFS and ext2/3 drives, read-only first
    (NetBSD `ntfs`, FreeBSD `ext2fs`), so 98 can open drives from modern PCs.
35. **Clock sync** on OpenNTPD (ISC), and signed root-certificate updates
    with OpenBSD `signify` (ISC).
36. **SMB2/3** on libsmb2 (LGPL-2.1), see decision 25.
37. **libarchive** (BSD-2) for zip, tar, ISO and 7z reading, including
    archives opened as folders in Explorer; **zstd** (BSD) alongside 7-Zip.

38. **Command-line tools** (optional component, all GPLv2-compatible):
    BusyBox for Windows (`busybox-w32`, GPLv2: ls, grep, sed, awk, tar,
    find, diff and more), curl on the KernelExEx TLS stack, the 7-Zip and
    zstd command-line tools, OpenSSH `ssh`/`scp`/`sftp`, Info-ZIP
    `zip`/`unzip`, Lua, and two editors (Vim, OpenBSD `mg`).
39. **For era games and enthusiasts** (each optional). Decided:
    - built-in virtual CD-ROM drive for ISO/CUE images, mounted from Explorer;
    - software MIDI synthesizer with SoundFonts (FluidSynth, LGPL), for
      sound cards with no hardware MIDI;
    - Sound Blaster emulation for DOS games in a DOS box on modern audio,
      with its own Control Panel applet (card type, port, IRQ, DMA, test);
    - CPU idle (HLT) driver to keep modern CPUs cool;
    - screen capture like the Snipping Tool, started by Print Screen
      (region, window or full screen; copy, save as PNG, annotate).
    Proposed, not yet decided: Glide wrapper (OpenGlide, LGPL),
    gamepad-to-keyboard mapping, a slowdown tool for speed-sensitive games.
40. **More hardware, from BSD drivers** (via decision 32's layer):
    chipset identification INFs generated from the PCI ID database, so
    Device Manager names every device; USB 2 (EHCI); SD card readers
    (`sdhci`); PCI serial and parallel cards (`puc`); SMBus and temperature
    sensors (`ichsmb`, `coretemp`, `amdtemp`) with a small hardware monitor.
    Laptop batteries (first version done, `drivers/acpi`): modern laptops
    report their battery through ACPI control-method batteries
    (`_BIF`/`_BIX`, `_BST`), which Windows 98's APM-era power meter cannot
    read; KEXACPI.VXD reads them and kexpower shows the charge, time left
    and charging state.
41. **Graphics** (decided): a universal framebuffer display driver (VESA
    VBE, and a UEFI GOP handover for machines without legacy BIOS) for any
    modern card at native resolution in 32-bit colour. Since test build 34 this
    is ages2001's WINVBE (GPLv3, shipped as a separate program) with our Intel
    HD laptop-panel patch (`drivers/display/build_winvbe.sh`). Then accelerated 2D
    and mode setting from the BSD graphics drivers (FreeBSD/OpenBSD `drm`,
    which are ports of Linux DRM under MIT/BSD terms) through the
    compatibility layer. 3D acceleration on modern GPUs is investigated last,
    at low priority (see `docs/research/gpu.md`).
42. **UEFI machines** (decided): Windows 98 needs a legacy BIOS. On UEFI-only
    boards the installer can set up CSMWrap (github.com/FlyGoat/CSMWrap),
    an EFI program that provides a legacy BIOS from SeaBIOS and has already
    booted Windows 98 on modern hardware. It ships as a separate program
    beside KernelExEx, not linked into it: SeaBIOS is LGPLv3, which GPLv2
    code cannot absorb. Fixes we need go upstream to CSMWrap. Our
    framebuffer driver (decision 41) then uses the mode it sets.
43. **Install media patcher** (at the end): UEFI support only helps if it
    works before Windows is installed, so KernelExEx can patch any Windows
    98 SE / ME ISO the user owns. The patched image:
    - adds a **KernelExEx** branch to Windows setup's "Select Components"
      tree, with every component of the installer as a checkbox (setup's
      own optional-component INF mechanism, so it looks native);
    - adds the KernelExEx storage drivers (AHCI, NVMe, USB) to setup, so it
      can see modern disks;
    - boots both ways: the usual BIOS El Torito entry and a UEFI entry that
      starts CSMWrap first, so the same ISO or USB stick works on old and
      UEFI-only machines;
    - offers a **boot loader** choice: standard BIOS boot, or UEFI (an EFI
      system partition with CSMWrap set up on the target disk). Setup
      partitions the disk *before* its components page, and the EFI
      partition has to exist by then, so the choice is made twice in a
      way that reads as one:
      1. the patched disc's start menu (the "Start Windows 98 Setup from
         CD-ROM" menu) gets "Install Windows 98 with KernelExEx (BIOS
         boot)" and "... (UEFI boot)". The UEFI entry runs a small
         partitioning step first (MBR: 100 MB FAT EFI partition + FAT32
         for Windows), then starts setup;
      2. the **KernelExEx > Boot loader** item in the components tree shows
         the choice already made and installs CSMWrap and the boot entry
         onto the EFI partition. If no EFI partition exists, the UEFI
         option is greyed out with a note, rather than failing later.
      Booted from UEFI firmware, the disc starts CSMWrap and then the same
      menu, so one image works on old BIOS machines and UEFI-only ones.
    The patcher works on the user's own image and ships no Microsoft files;
    it also writes USB sticks. It is a separate program (CSMWrap's SeaBIOS
    is LGPLv3, decision 42) with a command line and a simple window.

44. **Our own version numbers** (decided): KernelExEx starts at 1.0.0,
    semantic versions (1.1.0 adds features, 1.0.1 fixes), crediting
    KernelEx 4.5.2 as its base instead of carrying on its 4.x numbers.
    Until 1.0.0 ships, test builds are "1.0.0 test build N". Used the same
    way by the installer, the Properties tab, every driver's
    `DriverVer`/file version and the test builds.
45. **Logo** (done in test build 12): an original KernelExEx logo (a chip
    with a "K" and a plus, `docs/logo/`, GPLv2 like the rest), shown in the
    installer (welcome and finish pages, header, icon) and at the top of
    this README. `toolchain/art/make_ico.py` writes icons Windows 98 can
    read (8- and 4-bit, no PNG).
46. **Boot logo badge** (planned, optional, off by default): a small
    KernelExEx badge on the Windows 98 startup screen. The installer draws
    it onto the user's own boot logo at install time (`LOGO.SYS`, 320x400,
    256 colours; the built-in logo if there is none), keeps the original
    and puts it back on uninstall. No Microsoft artwork is shipped.
47. **What Windows 98 needs from drivers** (found in test build 12's
    testing; all our drivers follow it):
    - Windows 98's New Hardware wizard does not search DevicePath: setup
      puts each driver's INF into `INF\OTHER` (without the copy steps; the
      files go straight to their places), so Windows finds the driver by
      itself (`toolchain/infother.py`).
    - No file access by name until Windows is up (VMM_GetSystemInitState
      reports Kernel32 started): during device init IFSMgr walks a DOS
      device chain that is not set up yet, forever. A driver that opens a
      file while TCP/IP waits for DHCP at boot hangs the machine
      (`common/w98state.h`).
    - NDIS timers are not used by USB drivers: their callbacks run at
      interrupt time on Windows 98; with frequent timers every timer in
      the system stopped. USB drivers' timers run on their worker thread.
    - NTKERN spinlocks do not keep out Windows 98's interrupt-time
      callbacks: short queue locks turn interrupts off instead.
    - (test build 13) USBD selects a configuration only with all of its
      interfaces in the request: a driver for one interface of a
      multi-interface device (an Xbox 360 pad has four) lists them all and
      takes its own pipes. Otherwise the device stops with Code 10.
    - (test build 13) On 98 SE, `WDMAUDIO.Registration` does not copy
      Windows' WDM audio files (PortCls, KMixer and the rest); its RunOnce
      entry copies them only at the next logon. A WDM sound driver lists
      them in its own CopyFiles, so Windows asks for the CD while it sets
      the card up and the driver can start at once.
    - Setup replaces files a running program may hold (the Wi-Fi tray,
      an open Control Panel, clock sync, XInput in a game) through a
      temporary name, at the restart if needed (`KexUpd` in the script).

## Installer components

Setup groups the components (Hardware drivers: Disks and USB, Chipset and
sound, Network adapters, Wi-Fi; Virtual machines; Game controllers;
Internet) and offers three install types: Recommended, Full (everything but
the Protoweb proxy) and KernelEx only. Components for hardware it finds in
the PC are marked "found on this PC". Recommended ticks the software, the
drivers for USB devices and the drivers for hardware found (decision 19).

The full, current list with each part's state is docs/INVENTORY.md.

| Component | Contents | Status | Ticked by default |
|---|---|---|---|
| KernelEx core | Core, `kexbases`, `kexbasen`, VxD, Properties tab | builds | always installed |
| Modern TLS and crypto | `kextls`, `winhttp`, `bcrypt`, root certificates | builds | yes |
| Vista/7 APIs | `kexrt` | builds | yes |
| Clock sync | `kexntp.exe`: several servers, median, sanity checks | builds, in installer | yes |
| Root certificate updates | signed updater | planned | to be decided |
| Protoweb proxy | IE proxy for HTTP and FTP | in installer script | no (decided) |
| RetroZilla | browser with Protoweb settings | planned | to be decided |
| XInput | `xinput1_1`-`1_4`, `xinput9_1_0`, controller database | builds, in installer | yes |
| Xbox controller driver | `kexpad.sys`, 360 protocol (173 pads, 8BitDo Ultimate/2C included); later One/Series | QEMU, with a simulated wired 360 pad (`tests/usbredir/padsim.c`, four interfaces like the real one): installed by itself from `INF\OTHER`, Game Controllers test page shows buttons and stick; untested on hardware | yes |
| Intel PRO/1000 driver | `kexem.sys` + `kexbsd.sys`: OpenBSD em(4) through kexbsd, 192 adapters | DHCP + ping in QEMU (e1000); untested on hardware | if found |
| AC'97 audio | `kexac97.sys`: own GPLv2 WDM audio driver (PortCls WaveCyclic + Topology); Intel ICH to ICH7, nForce 1-4, AMD-8111/768, any AC'97 codec (ALC655 on the 848P Neo2-V) | QEMU AC97: installs, startup and Welcome sounds play (captured and compared with the source WAV), volume icon. MSI 848P Neo2-V: codec found on the ICH5's third input (fixed in test build 16), sound not yet confirmed | if found |
| USB 2.0 | `kexehci.sys`: own GPLv2 EHCI driver, a complete stack for high-speed devices (control, bulk, interrupt; USB 2.0 hubs with split transactions); full/low-speed devices go to the USB 1.1 controllers and Windows' own drivers. Gives each device a PDO with Windows 98's usual IDs, so Windows' class drivers and ours load unchanged; KernelExEx USB drivers learn they run at high speed. Every EHCI controller (113 named, plus any by PCI class). No isochronous transfers yet | QEMU ICH9 EHCI: Windows' own HID driver runs a high-speed tablet (pointer and buttons), unplug and replug; bulk test with a USB disk: INQUIRY, 4 MB read, 64 KB write/read-back; full-speed device handed to the UHCI companion. Hubs and split transactions untested (QEMU has no USB 2.0 hub) | if found |
| Disks over 128 GB | `kexata.mpd`: own GPLv2 IDE/ATA + ATAPI driver (NT SCSI miniport for Windows 98's SCSIPORT) with 48-bit LBA, bus-master DMA, PIO fallback; replaces ESDI_506.PDR per IDE channel, Windows disk included; disks up to 2 TB | QEMU: 200 GB disk, files read and written past 128 GB by DMA and PIO (76 MB copies compared, host check), boot disk on it without compatibility mode, 120 MB from the CD drive byte-identical. Untested on hardware | no (decided) |
| SATA in AHCI mode | `kexahci.mpd`: own GPLv2 AHCI driver (NT SCSI miniport for SCSIPORT), one SCSI target per SATA port: disks by 48-bit DMA, SATA CD/DVD drives by ATAPI DMA; registers mapped with `MmMapIoSpace` (Windows 98 leaves BAR 5 out of the resources). Interrupt-driven; NCQ disks take up to 8 commands at once | QEMU (ICH9 AHCI): installed by the hardware wizard from `INF\OTHER`; two disks and a DVD drive on it; 425 files written and read back byte-identical with interrupts and NCQ, `fsck.fat` clean. Windows starts from an AHCI disk and then runs it through kexahci (QEMU). Untested on hardware | when found |
| NVMe SSDs | `kexnvme.mpd`: own GPLv2 NVMe driver (NT SCSI miniport for SCSIPORT): namespace 1 as a SCSI disk, PRP lists, interrupt-driven with up to 8 commands at once; registers mapped with `MmMapIoSpace`. 512-byte blocks only | QEMU NVMe: installed by the hardware wizard, the SSD is D:; 406 files written and compared with interrupts and queuing and again polled, `fsck.fat` clean. An SSD the BIOS switched on (e.g. the startup disk) is left to the BIOS (compatibility mode; `TAKEOVER` for data-only SSDs). Untested on hardware; not yet: 4 KB-sector SSDs, starting Windows from NVMe at full speed | when found |
| USB storage | `kexumass.sys`: own GPLv2 USB mass storage driver (Bulk-Only Transport, SCSI), children with Windows 98's `USBSTOR\GenDisk`/`GenCdRom` IDs; Windows' own NTMAP (upper filter, as for 1394 disks) connects them to the disk layer. On Windows' USB 1.1 stack and on kexehci | QEMU: stick installed on the first plug-in, no restart; 76 MB written and compared on USB 1.1 and on USB 2.0 (host check too); unplug and replug while running. Not yet: CBI floppy drives | yes |
| exFAT drives | `KEXFAT.VXD`: file system driver on the portable exFAT core (`fs/exfat`), registered with IFSMgr and, as a layer driver, with IOS; gives type-07 exFAT partitions and partitionless exFAT disks a drive letter (Windows 98 gives them none) | QEMU, 98 SE: an exFAT partition on a second IDE disk and a USB stick plugged in at the desktop get letters; DIR, TYPE, COPY to C: byte for byte, long names, Explorer; pulling the stick releases its letter. **Read-only**: writing is written but not stable yet (branch `exfat-write-wip`). Windows 98 time-stamps sector 0 of hard disks, which on a partitionless exFAT disk breaks the boot checksum; the driver tolerates it (`fs/exfat/DESIGN.md`) | no |
| Laptop battery (ACPI) | `KEXACPI.VXD`: ACPICA (BSD-3/GPLv2) inside Windows 98 with our own ring-0 host layer and embedded-controller handler; reads `_BIX`/`_BIF`, `_BST`, `_PSR`, `_LID` with the machine left in legacy mode (stays out if Windows' own ACPI driver runs it). `kexpower.exe`/`.cpl`: taskbar icon filled to the charge, window with each battery's details and health, low-battery warning, shut down when nearly empty, lid action | QEMU with simulated batteries as extra ACPI tables (`tests/acpi`): `_BIX` and `_BIF` batteries read right, warning, critical notice and shutdown; a silent embedded controller is given up on. Untested on a real laptop; power and sleep buttons and standby are not possible in legacy mode (`drivers/acpi/README.md`) | no |
| Intel chipset INFs | `kexchip.inf`, `kexide.inf`, `kexuhci.inf` from pci.ids: ICH2 to ICH10, 845 to P45 | QEMU: ICH9 UHCI installs and runs; untested on hardware | if found (Intel ISA bridge) |
| Realtek RTL8139/810x Ethernet | `kexrl.sys`: own GPLv2 driver; RTL8139/C/C+/D, RTL8100/8100C (MSI 848P Neo2-V onboard), RTL8101L and 19 OEM cards | DHCP, ping 4/4 and 30/30 at 1450 bytes in QEMU (rtl8139); untested on hardware | if found |
| USB RNDIS / phone tethering | `kexrndis.sys`: OpenBSD urndis(4) through kexbsd's USB layer | DHCP + ping in QEMU (usb-net on UHCI); untested on hardware | yes |
| USB CDC Ethernet | `kexcdce.sys`: own GPLv2 CDC ECM driver (OpenBSD cdce is BSD-4) | DHCP + ping in QEMU (usb-net ECM); untested on hardware | yes |
| Wi-Fi program | `kexwifi.exe` (taskbar icon, window) and `kexwifi.cpl` (Control Panel): networks in range with signal and security, connect with a password (WPA2; the key is derived on the PC and only the key is stored), saved networks rejoined by themselves (best in range first), other/hidden networks, disconnect, forget; renews the DHCP address when a connection comes up or moves. Refuses WEP; WPA3-only and Enterprise shown as not supported yet | QEMU, with a simulated radio (`tests/wifi/kexwsim.c`: five access points, a real WPA2 4-way handshake and CCMP both ways, a DHCP router): scan, WPA2 and open connect, address and pings over CCMP, switch network, disconnect/on, forget, rejoin after restart | with either Wi-Fi driver |
| Virtual machines | `kexvio.sys`: virtio network adapter (own driver, legacy virtio-net, as in QEMU/KVM, Proxmox, VirtualBox). `kexvmm.exe` + `KEXVMM.VXD`: mouse integration (vmmouse, QEMU and VMware): the pointer follows the host's | QEMU: virtio found and installed by itself, 60/60 full-size pings, 20 MB in 4.9 s; pointer positioned exactly, clicks and double-clicks | if found |
| Realtek USB Wi-Fi (new chips) | `kexrtwn.sys`: FreeBSD rtwn (RTL8188CU/EU/FU, 8192CU/EU, 8723BU, 8812AU, 8821AU) on OpenBSD net80211; 115 adapters incl. TP-Link Archer T2U/T2U Plus/T2U Nano | QEMU, with a simulated RTL8821AU (T2U Plus, `tests/usbredir/rtwnsim.c`): attaches, loads RW21AU.FW, starts and scans, on USB 1.1 and on kexehci (USB 2.0); radio untested (needs hardware) | yes |
| Realtek USB Wi-Fi (older) | `kexurtwn.sys`: OpenBSD urtwn + net80211, WPA2-PSK (CCMP) by default; the 20 adapters FreeBSD's table lacks | builds, crypto self-test passes; needs hardware | yes |
| Gamepad Configurator | mapping, test, profiles | planned | to be decided |
| Per-program mixer | audio API library, mixer, tray icon | planned | to be decided |
| USB audio driver | headsets and microphones | through kexehci isochronous + Windows/usb-wdm-free drivers | see docs/INVENTORY.md |
| SDL runtimes | SDL 1.2, SDL2, SDL3 | planned | to be decided |
| Discord presence | tray agent (companion installed on the modern PC) | planned | to be decided |
| Unicode layer | `kexuni.dll` (MSLU replacement) | builds, in installer | always installed |
| USB mass storage | see USB storage above (`kexumass.sys`) | done | see docs/INVENTORY.md |
| Virtual LAN | ZeroTier client, Control Panel applet, virtual adapter | planned | to be decided |
| WiFi | Atheros PCI (`kexathn`), Realtek USB (`kexrtwn`, `kexurtwn`), WPA2 in software, `kexwifi` | done, see the rows above | see docs/INVENTORY.md |
| 7-Zip | archiver with Explorer menus | planned | to be decided |
| SMB2/3 client | file sharing with modern PCs | planned | to be decided |
| Large disks | 48-bit LBA, AHCI | done (`kexata`, `kexahci`) | see docs/INVENTORY.md |
| Memory fix | more than 512 MB of RAM | done (up to ~3.5 GB, RAM disk above) | see docs/INVENTORY.md |
| HD Audio | Intel HD Audio driver | done (`kexhda`) | see docs/INVENTORY.md |
| FTPS / SFTP | file transfer clients | planned | to be decided |
| Bluetooth | adapter driver, HID, later audio | planned | to be decided |
| Updates | update service | planned, last | to be decided |
| USB 3 (xHCI) | FreeBSD xhci | planned | to be decided |
| Network cards | FreeBSD re, em, igb | planned | to be decided |
| SATA/AHCI, NVMe | own drivers instead | done (`kexahci`, `kexnvme`) | see docs/INVENTORY.md |
| Bluetooth stack | NetBSD bluetooth | planned | to be decided |
| ACPI batteries, AC adapter, lid | ACPICA (BSD-3-Clause OR GPL-2.0-only, used as GPLv2) | first version in KEXACPI.VXD | optional, unticked |
| NTFS / ext2 read | NetBSD ntfs, FreeBSD ext2fs | planned | to be decided |
| libarchive, zstd | archive formats | planned | to be decided |
| Command-line tools | BusyBox, curl, 7z, zstd, ssh, zip, Lua, editors | planned | to be decided |
| Virtual CD drive | ISO/CUE mounting | planned | to be decided |
| Software MIDI | FluidSynth + SoundFont | planned | to be decided |
| Sound Blaster emulation | DOS games, Control Panel applet | planned | to be decided |
| CPU idle driver | HLT when idle (KEXIDLE.VXD + kexidle.exe) | test build 36 | QEMU: host CPU at the idle desktop 48% -> 10% |
| Screen capture | Print Screen snipping tool | planned | to be decided |
| UEFI boot (CSMWrap) | legacy BIOS on UEFI-only boards | research | to be decided |
| Install media patcher | patched 98 ISO/USB: KernelExEx in setup, BIOS + UEFI boot | planned, last | n/a (separate tool) |
| More hardware | chipset INFs, EHCI, SD, serial, sensors | planned | to be decided |
| VESA display driver | WINVBE (ages2001, GPLv3, separate program) + our Intel HD native panel mode; DirectDraw, software D3D7, OpenGL 2.1 | test build 34 | QEMU (std VGA, Ironlake look-alike) |
| Direct3D 8 and 9 | Wine9x (JHRobotics, LGPL) over the display driver's OpenGL; needs the DirectX 9 runtime | test build 39 | QEMU (WINVBE, D3D9 device + triangle) |
| UEFI GOP framebuffer | for machines without a legacy BIOS | planned | to be decided |
| Developer SDK | headers, import libraries, porting guide | planned | to be decided |

## Disk speed to expect

Estimates until measured on real hardware (the test VM emulates a Pentium II
in software). Windows 98 sets the ceiling: every file goes through VCACHE
and reaches the drivers in 32 to 64 KB pieces, so a faster CPU helps more
than a faster drive.

- IDE hard disks (kexata): unchanged, what the drive does (about 30 to 70 MB/s).
- SATA hard disks in AHCI mode (kexahci): what the drive does, about 80 to 180 MB/s.
- SATA SSDs in AHCI mode: very roughly 100 to 300 MB/s for large files.
- NVMe SSDs: very roughly 150 to 400 MB/s, held back by Windows 98, not the SSD.
- Any of these on a PCI add-in card: at most about 100 MB/s (the PCI bus).

The bigger felt change with an SSD is access time (about 0.1 ms instead of
10 ms): Windows and programs start much faster. Details in
`drivers/storage/ahci/README.md`.

## Hardware test builds

Builds for testing on real machines are on the
[`test-builds`](https://github.com/Techniix/KernelExEx/tree/test-builds) branch, one zip per build
with its own install and test steps, each linked to the commit it was built from. That branch holds
only the zips, so `main` stays small.

## Requirements

- Windows 98 SE or Windows ME.
- Pentium-class CPU or newer.
- A correct system clock (certificates cannot be checked against a wrong date).

## How to use it

### Test package (current)

Until a full installer is built, test builds are published as
`kexnet-x.y.zip`. Each has a `README.TXT` with exact steps. In short:

**Portable test, no KernelEx needed.** Copy the `portable` folder to the
Windows 98 machine and run, in an MS-DOS prompt:

```
kexnet_test selftest
kexnet_test get https://www.example.com/
```

**Installed into an existing KernelEx 4.5.2.**

1. Back up `C:\WINDOWS\KernelEx\core.ini`.
2. Copy the package's `KernelEx` folder contents into `C:\WINDOWS\KernelEx\`.
3. Run `kexnet-install.reg`.
4. In `core.ini`, section `[DCFG1]`, change the line to
   `contents=std,kexbases,kexbasen,kextls,kexrt`
5. Restart Windows and run `kexnet_test selftest`.

If Windows will not start, boot in Safe Mode (KernelEx does not load there)
and restore `core.ini`.

### Full installer

`KernelExEx-setup.exe` installs everything: it replaces KernelEx 4.5.2 if
present, and the uninstaller removes it again. Run it, follow the pages,
restart. Test it in 86Box (with a disk snapshot) before real hardware.

### Per-program settings

As in KernelEx: right-click a program or shortcut, choose Properties, and use
the KernelEx tab to pick a compatibility mode or turn KernelEx off for that
program.

### For developers

Programs can simply call `WinHttp*`, `BCrypt*` or the new KERNEL32 functions
as they would on Windows 7. `net/kextls/include/kextls.h` is a small direct
API for TLS client connections. [`docs/PORTING.md`](docs/PORTING.md) is the
porting guide (build settings, limits, run-time detection, a checklist for AI
agents); [`docs/API.md`](docs/API.md) and [`docs/api.json`](docs/api.json)
list every function KernelExEx adds or replaces, generated from the sources.

## Building (Linux)

Needs clang, lld and the LLVM tools (LLVM 18 tested), g++ (for one host
tool) and Python 3.

```sh
git clone --depth 1 https://github.com/mingw-w64/mingw-w64 ../mingw-w64
python3 net/tools/prepare_sdk.py ../mingw-w64 ../build/sdk

# KernelEx core, API libraries, Properties tab, auxiliary DLLs
python3 toolchain/build_core.py --sdk ../build/sdk --out ../build/core

# TLS, WinHTTP, CNG, kexrt
python3 net/tools/build_win9x.py --sdk ../build/sdk --out ../build/win9x

# static checks against Windows 98 SE
python3 net/tools/pecheck.py net/tools/exports/win98se --shared-arena \
    --also toolchain/optional_imports.txt ../build/core/*.dll ../build/core/auxiliary/*.dll
python3 net/tools/pecheck.py net/tools/exports/win98se ../build/win9x/*.dll

# tests (need openssl and python3-cryptography)
net/tests/host/build.sh ../build/host
python3 net/tests/host/run_tests.py ../build/host/test_net

# NSIS for Windows 9x installers (sources: github.com/kichik/nsis, github.com/SCons/scons)
python3 toolchain/nsis/build_nsis.py --nsis-src ../nsis --scons-src ../scons \
    --sdk ../build/sdk --core-lib ../build/core/lib --work ../build/xmingw --prefix ../build/nsis

# Xbox 360-protocol controller driver (WDM, imports checked against 98 SE)
python3 toolchain/wdm/build_kexpad.py --out ../build/kexpad --sdk ../build/sdk

# USB 2.0: kexehci.sys (EHCI); --tests also builds tests/usb/kexusbt.sys (QEMU USB disk test)
python3 toolchain/wdm/build_kexusb.py --out ../build/kexusb
python3 drivers/usb/ehci/gen_inf.py ../thirdparty/pciids/pci.ids drivers/usb/ehci/kexehci.inf

# disks over 128 GB: kexata.mpd (IDE/ATA, NT SCSI miniport for SCSIPORT.PDR)
python3 toolchain/wdm/build_kexstor.py --out ../build/kexstor

# audio: kexac97.sys (AC'97, WDM PortCls)
python3 toolchain/wdm/build_kexaudio.py --out ../build/kexaudio
# network drivers: kexbsd.sys + kexem.sys (OpenBSD em), kexrndis.sys (OpenBSD urndis),
# kexcdce.sys (our CDC ECM), kexurtwn.sys (OpenBSD urtwn + net80211)
python3 toolchain/wdm/build_kexnet.py --out ../build/kexnet --sdk ../build/sdk

# installer (absolute paths)
python3 toolchain/build_installer.py --core $PWD/../build/core --net $PWD/../build/win9x \
    --kexpad $PWD/../build/kexpad --kexnet $PWD/../build/kexnet --kexaudio $PWD/../build/kexaudio \
    --kexusb $PWD/../build/kexusb --kexstor $PWD/../build/kexstor --nsis $PWD/../build/nsis \
    --out $PWD/../build/installer
```

Design notes for the network modules are in `net/docs/ARCHITECTURE.md`.

## Layout

| Path | Contents |
|---|---|
| `core/`, `vxd/`, `apilibs/`, `kexcontrol/`, `sheet/` | KernelEx 4.5.2 core, kernel patcher, API libraries, settings UI |
| `toolchain/` | Linux build: `build_core.py` (core, API libraries, VxD), `build_installer.py`, minimal C++ library, runtime pieces |
| `toolchain/vxd/` | VxD headers, PE-to-LE converter, LE dumper and checker |
| `toolchain/nsis/` | Cross-build of NSIS for Windows 9x installers |
| `toolchain/wdm/` | WDM driver build: `build_kexpad.py`, import libraries with exact names |
| `input/xinput/` | XInput DLL and the SDL-format mapping engine (`kxpad.c`) |
| `drivers/kexbsd/` | kexbsd.sys: BSD kernel interfaces on 98 SE WDM; `include/obsd/` is the OpenBSD personality |
| `drivers/kexnet/` | OpenBSD network drivers as NDIS 5 miniports (`obsd_net.c`), `kexem.sys`, vendored em sources |
| `input/kexpad/` | HID minidriver for Xbox 360-protocol pads; `gen_inf.py` makes the INF from Linux `xpad` |
| `input/gamepad/` | Controller database shipped with XInput |
| `input/tests/` | Host tests for the mapping engine and the 360 report translation |
| `net/kextls/` | TLS, CSPRNG, trust store |
| `net/winhttp/`, `net/bcrypt/` | WinHTTP and CNG |
| `net/kexrt/` | Vista/7 KERNEL32 and WS2_32 additions |
| `net/rt/` | Small C runtime for Windows 9x targets |
| `net/third_party/mbedtls/` | Mbed TLS 3.6.7 (see `PROVENANCE.md`) |
| `net/certs/` | Mozilla root certificates |
| `net/tests/` | Host tests and the on-device test tool |
| `net/tools/exports/win98se/` | Export tables of the Windows 98 SE system DLLs |
| `util/patcheck/` | kernel32 pattern checker |

## Licence and credits

GPL version 2, as KernelEx (`License.txt`). KernelEx is by Xeno86 and
contributors. Mbed TLS is used under its GPL-2.0-or-later option. Wine and
ReactOS are used as behavioural references. Root certificates come from
Mozilla via certifi.

The memory patch builds on Rudolph R. Loew's PATCHMEM, with thanks and respect;
see [CREDITS.md](CREDITS.md) for everyone whose work KernelExEx uses.

Not affiliated with Microsoft, Protoweb, Discord or 8BitDo.

# What we know about Windows 98 (and how we work with it)

The project's memory: facts about Windows 98 SE / ME internals, driver models, setup, and
our own toolchain and test rig that cost time to find out. **Read the section for the area
before working on it; add every new finding the moment it is confirmed** (one or two lines,
with where it was shown: a test, a commit, a log). Wrong entries are corrected, not left.
Rules and procedures are in `CLAUDE.md`; this file is facts.

## Device installation and the INF folder

- Windows offers a driver only to a device it has not met. A device met without a driver
  (wizard finished with none, or "Finish" on "driver not found") is problem 28 / ConfigFlags
  0x40 and is never offered one again. Setting CONFIGFLAG_REINSTALL (0x20) does not help:
  Windows sets 0x40 again. What works: delete its `HKLM\Enum\<bus>\<id>` key (and the INF
  index below); it is new at the next start. `kexinfo /reinstall` does this for devices our
  INFs list (`/ahci`: AHCI controllers too, `/all`: every disk controller).
- Esc in the New Hardware wizard does not set problem 28; finishing it with no driver does.
- Windows looks for INFs by itself only in `%WINDIR%\INF`, not `INF\OTHER` (that is where it
  copies Have-Disk INFs). It keeps an index, `INF\DRVIDX.BIN` + `DRVDATA.BIN`: delete both
  after adding an INF, or the new INF is not seen.
- Setup's way (`toolchain/infother.py`): the INF without its CopyFiles, as
  `INF\KernelExEx<name>.inf`, the files copied by setup where the INF would have put them.
  Then Windows installs the device by itself (no source-disk prompt). A plain INF in the
  INF folder whose files are not in place asks for "KernelExEx drivers disk".
- Device Manager names: devices met without a driver show as "PCI Card" etc.
- The display: a root-enumerated legacy display devnode (e.g. `*PNP0905`, a Cirrus the
  image was installed on) stays and the VDD picks it first; its miniVDD then fails
  ("VDD: miniVDD failed to load", `LoadFail = DISPLAY.drv code 0002`) and Windows falls
  back to VGA. Remove `HKLM\Enum\Root\*PNP0905` when the card is gone.
- BOOTLOG.TXT on Korean Windows is not plain ASCII-searchable with `grep`; use `strings`.

## Registry

- `REGEDIT.EXE /L:C:\WINDOWS\SYSTEM.DAT /R:C:\WINDOWS\USER.DAT file.reg` in AUTOEXEC.BAT
  (real mode) imports before Windows starts; `/D key` deletes a key. REGEDIT4 `"Value"=-`
  deletes a value. Real-mode REGEDIT is the reliable way to script the registry in tests.
- Registry writes reach SYSTEM.DAT only at a clean shutdown; killing the VM loses them.
- `tests/tools/w9xreg.py` reads CREG/RGDB records offline (by key name, not full path).
- `HKLM\Software\Microsoft\Windows\CurrentVersion\Run` runs at every log-on; `RunOnce` once.
  A batch file run from there is the reliable way to run something in a test (typing into the
  Run dialog is flaky).

## VxDs (ring 0)

- Dynamic VxD control procs: return carry clear for success. Our convention
  (`KEXTOUCH_CTRL`, `KEXDIAG_CTRL`, `KEXIDLE_CTRL`): the C dispatch returns 0 for success,
  1 for failure; for W32_DEVICEIOCONTROL (0x23) it returns the Win32 error code and the
  thunk clears carry. Returning 1 from Sys_Dynamic_Device_Init = load fails (error 2).
- `CreateFile("\\\\.\\NAME.VXD")` loads a dynamic VxD from SYSTEM; `\\.\NAME` (no .VXD)
  opens one already loaded.
- `_MapPhysToLinear` mappings cannot be undone: keep them, refuse Sys_Dynamic_Device_Exit.
- Hook_V86_Int_Chain (VMM 0x0041) works for dynamic VxDs at any time. The newest hook runs
  first. VMOUSE and SHELL hook INT 15h while Windows starts: a hook installed at our init
  runs after theirs (kextouch hooks 30 s after start). Hook proc: EAX = int, EBX = VM,
  EBP = client registers; carry clear = served.
- Get_System_Time may not advance with interrupts off: never wait on it under cli.
- VMM services our VxDs may call are listed per VxD in `toolchain/build_core.py`'s
  check_vxd allow-lists; check_vxd also flags `CD 20` bytes that are not service calls
  (an x8 SIB byte once looked like one: pad the data).
- Windows 98 (APM, or no power management) spins in its idle loop; HLT from an
  idle-priority thread through a VxD (KEXIDLE) lets the CPU rest. With ACPI, Windows 98
  halts by itself.

## Mouse: VMOUSE minidrivers, PS/2, the BIOS

- A VMOUSE minidriver (kextouch) is named by the mouse devnode's `MouseDriver` value
  (`Class\Mouse\0000`), with `mouse=*vmouse` in SYSTEM.INI [386Enh] (MSMOUSE:
  `mouse=*vmouse, msmouse.vxd`).
- The 8042 command byte bit 1 enables the aux (IRQ 12) interrupt; some BIOSes (E6510) leave
  it off. Without IRQ 12 the pad can still be read by polling the aux port.
- DOS programs and DOS mouse drivers call INT 15h AX=C2xxh (PS/2 BIOS). Under a VMOUSE
  minidriver other than MSMOUSE that ended in fatal exception 0E in SHELL; answering the
  calls in our own INT 15h hook fixes it (tests/touch/int15test.py).

## Display

- vmdisp9x's vesamini built with our toolchain loads as miniVDD but its .drv fails
  DriverInit (LoadFail code 0); not pursued: we ship WINVBE.
- WINVBE (ages2001): DIB-engine driver; registry `Config\0001\Display\Settings`
  Resolution/BitsPerPixel; SYSTEM.INI [WINVBE] Debug=1 logs to port E9h (QEMU -debugcon).
  It keeps the screen behind the VGA planes' memory (display start offset), with a shadow
  buffer in RAM.
- Intel Ironlake/SNB/IVB: register offsets and the native-panel "carrier mode" method are
  in docs/research/intel-gfx.md. The BIOS's 4F07 (display start) knows only the carrier's
  pitch: set DSPLINOFF directly. Panel widths that are not a multiple of 8 (1366) are fine
  on hardware; QEMU's VGA renders them sheared.
- KEXRES.EXE (media/dos/kexres.c + vbiosmod.c): Intel VBIOS mode table (915resolution
  types 1-3: 5-byte entries mode/bpp/res offset/?, end 0xFF; type 2/3 = three modelines
  of 28/38 bytes after a 6-byte header) patched in the C0000 shadow, opened through PAM:
  440FX 5Ah, 9xx/G4x 91h, Arrandale uncore bus FFh (7Fh/3Fh) dev 0 fn 1 41h, SNB-HSW
  81h. Panel size: EDID (4F15h), else VBT block 40 panel type + block 42 DTD pointers
  (from the BDB start), else INT 15h 5F40h. In a Win98 DOS box CF8h/CFCh and writes to
  C0000 reach the hardware (QEMU, 2026-12-01: tests/display/kexrestest.py). Whether the
  E6510's VBIOS has such a table is unknown until its KEXRES /L report comes back.
- Open Watcom builds of our DOS C programs are reproducible (KEXPREP.EXE rebuilt
  byte-identical): build_core.py --only dostools.
- KnownDLLs (HKLM\System\CurrentControlSet\Control\SessionManager\KnownDLLs) on 98 SE
  maps a module name to a different file in SYSTEM: "D3D9"="kexd3d9.dll" makes every
  load of d3d9.dll by name (imports, LoadLibrary("d3d9.dll")) load kexd3d9.dll, while a
  full path (C:\WINDOWS\SYSTEM\D3D9.DLL) still loads that file. The module is then
  named KEXD3D9 (GetModuleHandle("d3d9.dll") is NULL). Read at boot. Use it to stand in
  for a Microsoft DLL without moving or overwriting it (a later redistributable
  install cannot undo it). QEMU 2026-12-01.
- Direct3D 8/9: Wine9x (toolchain/build_wine9x.sh). Its d3d8_98/d3d9_98.dll are switchers
  (installed as kexd3d8/kexd3d9.dll via KnownDLLs) that load wined8/wined9.dll (default)
  or Microsoft's DLL (msd3dN.dll, else the full path to d3dN.dll) per program
  (HKLM\Software\D8Switcher/D9Switcher, value = exe name or "global"). Without any
  DirectX runtime it still works (QEMU: Direct3DCreate9, CreateDevice HAL and Present
  S_OK through WINVBE's GL). wined3d imports OPENGL32 and msvcrt, both on 98 SE. Wine
  reports the adapter as "VMware SVGA 3D" (its default for an unknown GL renderer). Its
  ddraw replacement needs a hex-patched copy of the user's ddraw.dll: we leave
  DirectDraw/D3D7 to WINVBE.
- After WINVBE's first start, Windows finds a "Plug and Play monitor" (wizard) before the
  Run key runs, and WINVBE's RunOnce opens its Start-menu folder over the desktop: a test
  window must be topmost, or read back its own pixels (tests/display/d3dtest.c does).
- 16-bit display driver code: 32-bit MMIO needs a `#pragma aux` with `mov eax,es:[bx]`
  (a C DWORD access is two 16-bit accesses); reach offsets above 64 KB by moving a
  selector's base.

## USB (kexehci)

- Composite devices: one PDO per function, split by xHCI98's xhci_func.c (IADs, else the
  positional audio rule, else one interface each; only bDeviceClass 0 or EF/02/01 with 2+
  interfaces). IDs USB\VID_v&PID_p&MI_nn (+&REV_), compatible ids from the function's
  triple, without the bare USB\Class_01 for UAC 2.0/3.0 (it would get USB Audio 1.0's
  driver). A function's GET_DESCRIPTOR(CONFIGURATION) is answered with its own filtered
  descriptor; SELECT_CONFIGURATION from a function sets the configuration once and opens
  only its interfaces.
- SELECT_CONFIGURATION URBs built with GET_SELECT_CONFIGURATION_REQUEST_SIZE give an
  interface with no endpoints (audio/video control, alternate 0 of streaming
  interfaces) an entry shorter than sizeof(USBD_INTERFACE_INFORMATION) (that struct
  holds one pipe): check against FIELD_OFFSET(..., Pipes) + pipes, not the sizeof
  (usb-wdm-free's uac1 selects so; kexehci refused it until 2026-12-01).
- Isochronous, high speed: ehci_iso.c, one 128-byte iTD per frame (64-bit controllers
  read the extended page pointers), linked at the head of the frame list entry, unlinked
  only after its frame has passed. Full speed behind a TT (siTDs) is not done.
- Windows 98's usbaudio.sys on a function PDO: GET_DESCRIPTOR, SELECT_CONFIGURATION with
  the AudioControl interface only, SELECT_INTERFACE for the streaming one, class requests
  (0x1b), RESET_PIPE, then ASAP iso OUT URBs of 10 packets (QEMU, 2026-12-01). On QEMU's
  UAC1 device at high speed it then sends a 3-byte iso URB with a NULL pipe handle and
  stops (UAC1 at high speed is not what that driver was written for); the first URB's
  10 packets went through iTDs to the device (0 errors).
- usb-wdm-free's uac1 plays through kexehci's iTDs on that same device: ASAP URBs of 8
  packets, queued 4 deep, 0 errors (bench uaudio-uac1, 2026-12-01). The bench's
  first_start_hang check now runs at every restart (it also hits after driver installs).
- QEMU's usb-audio has no handle_attach: at high speed it answers with no descriptors and
  QEMU crashes (fixed in tests/usb/qemu-usb-audio-hs.patch).
- Full speed iso behind a TT: one siTD per packet (IN: S-mask uframe 0, C-mask 2-7;
  OUT: a start split per 188 bytes, TP all/begin, T-count). Not testable in QEMU (its
  hubs are USB 1.1, no TTs): first run will be on the E6510.
- Frame numbers: FRINDEX has 11 frame bits; kexehci extends it by tracking wraps
  (InterlockedCompareExchange, refreshed on every frame list rollover interrupt) so it
  never runs backwards. ASAP iso starts at now + 2 + the HCCPARAMS scheduling threshold.
- Shutdown: give the controller back to the BIOS (clear OS Owned in USBLEGSUP) and keep
  the BIOS's ownership-change SMI enable, or DOS after Windows has no USB keyboard.
- QEMU's EHCI runs iTDs but skips every siTD ("split transfers are not implemented"), and
  has no high-speed iso device: tests/usb/qemu-usb-audio-hs.patch adds usb-audio
  highspeed=on (bInterval 4: 1 ms) to our QEMU build.
- tests/usb/redirtest.py (uvc, midi, uac2) is the shared harness for usb-wdm-free's
  SIMULATED usbredir devices: GuestVM.plug_usbredir hot-plugs one after Windows is up.
  midiemu.py needs its C codec as a host library: umpkt.c builds as a Linux .so
  unchanged (`--codec`). Use the release folder's 98 INF (free/.../w98se/), not
  src/'s multi-OS INF: with src/'s usbmidi.inf the wizard left problem 1.
- Webcams (uvc98's uvcm2.sys, built here, redirtest.py uvc): 98 SE's own usbhub does
  not split a composite camera (compatible IDs end in USB\COMPOSITE, no Class_0E
  interface IDs), so only UVCM298.INF's whole-device line binds; the class lines need
  kexehci's per-function PDOs. Test with usb-wdm-free's uvcsim.py (isochronous, default
  046D:094C, `--speed full` on UHCI), not uvcemu.py (bulk FFFF:0002, no INF line: problem
  1). Plug the usbredir device in after Windows is up (chardev-add + device_add); the
  PIIX3 UHCI is new hardware to the base image, so restart once first. capgrab.exe goes
  AVICap -> "Microsoft WDM Image Capture" -> stream.sys -> uvcm2.
- C++ PortCls miniports (usb-wdm-free's uac1/uac2/usbmidi) build with clang
  (-fno-exceptions -fno-rtti): MSVC's and clang's vtables agree for COM interfaces
  without virtual destructors. Needed: DECLSPEC_NOVTABLE/DECLSPEC_NOTHROW and the 98
  DDK's misspelled IID_IAdapterPowerManagment (toolchain/wdm/include/portcls.h), and the
  KS GUIDs as data (toolchain/wdm/ksguids.c; mmreg.h and ksmedia.h both define three of
  them). Our source is newer than upstream's release: it adds IoInvalidateDeviceState and
  PcRequestNewPowerState imports (both in 98's export lists).
- libusb-win32's driver imports _strlwr and _vsnprintf from NTOSKRNL; neither is on our
  98 SE export list (upstream found the names in ntkern.vxd and the 98 DDK's WDM.LIB).
  Our build links them instead (toolchain/wdm/drvcrt.c, net/rt/vsnfmt.h, which
  net/rt/nocrt.c shares; host test net/tests/host/test_nocrt.c), so it loads either way.
  Its __GNUC__ branch wants the old MinGW <ddk/...> layout: toolchain/wdm/include/gnuddk.
- USB floppies (UFI over CBI) work on our kexumass with Windows' NTMAP on top, no NUSB
  files (redirtest.py floppy). usb-wdm-free's usbflop INF instead needs NUSB's
  USBSTOR.SYS on 98 SE, which we do not ship.
- uac2 (UAC 2.0, hs24 profile) on kexehci: kexehci splits the composite device, uac2wdm
  binds MI_00, and after a restart Windows plays through it (iTDs, 32 packets per URB,
  0 errors; redirtest.py uac2). A hot-plugged usbredir device does not survive a power
  cycle (a new QEMU), and restarts here often hit the first-start hang: restart cases
  put the device on QEMU's command line (chardev reconnect=2) with the emulator served
  in a loop. Sound Recorder (/play /close) exits 1 after playing: judge by the device.
  Debug output across power cycles: isa-debugcon on a file chardev with append=on.
- New Hardware wizards for a hot-plugged device can wait at their first page:
  GuestVM.answer_wizards() presses Enter while a wizard window is up (kexguest W; the
  Korean image's titles say 마법사, so the agent decodes cp949).
- Building uvcm2 with MinGW: strmini.h's StreamClass{Device,Stream}Notification must be
  variadic __cdecl (toolchain/wdm/include/strmini.h), ksmedia.h needs TCHAR; 98's
  stream.sys does export both notifications (net/tools/exports/win98se-wdm/stream.sys.txt
  regenerated from the real file: 21 names).

## Power

- SpeedStep: Windows 98 never changes P-states. KEXIDLE.VXD (IOCTLs 0x4B490002 info,
  0x4B490003 set ratio) uses IA32_PERF_CTL 0x199 / PERF_STATUS 0x198, ratios from
  MSR_PLATFORM_INFO 0xCE, EIST enable in IA32_MISC_ENABLE 0x1A0 bit 16 (unless locked,
  bit 20); only Intel family 6 Nehalem and later (bus 133 MHz up to Westmere, then 100),
  never with CPUID's hypervisor bit (TCG lacks these MSRs: a #GP in a VxD is fatal).
  Their TSC is invariant, so RDTSC timing in programs is unaffected. kexidle.exe's
  governor (250 ms, TSC-measured idle share): >60% busy -> max, <20% for 1 s -> one step
  down. kexinfo shows "SpeedStep: min-max MHz, now N".

## Storage

- Windows starts from an AHCI disk through the BIOS (MS-DOS compatibility mode) when no
  protected-mode driver owns the controller; kexahci takes over once installed (test:
  tests/storage/ahciboot.py). Recovery: delete `SYSTEM\IOSUBSYS\KEXAHCI.MPD` from DOS.
- SCSI miniports: a buffer's linear address may not be mapped in the driver's context (a
  DOS box's buffer): DMA to the physical pages from ScsiPortGetPhysicalAddress only.
- SDHCI: one command per physical piece; SDMA boundary 512 KB; Ricoh needs the internal
  clock on for a reset and no full reset with an empty slot. QEMU 8.2 cannot resume SDMA
  after a boundary stop (QEMU master can).
- exFAT in Windows (tests/storage/exfattest.py, QEMU, 2026-12-15): setup /S /EXFAT, a
  type-07 partition on a second IDE disk gets a letter after the restart; DIR with long
  names and small files (26 B, a non-ASCII name, 4 KB in a subfolder) read back right.
  Reading a 3 MB file hung the guest: KEXFAT sent it as one IOS request and IOS's
  scatter/gather list (8 bytes a page) ran past the packet; requests are now 64 KB at
  most. Still open: reads hang intermittently (the 4 KB file once, the 3 MB one again), as
  fs/exfat/DESIGN.md describes for open/read under load; writes not reached yet.
- KEXRAM in QEMU (tests/storage/ramtest.py, 2026-12-15): with 2 GB there is no Z:, as
  designed (KEXMEM's default limit is 1 GB; KEXRAM wants 1.125 GB above it: debug log
  "limit=40000000 chunks=000000ff not enough unused RAM"). With 3 GB Z: is a 2 GB FAT32
  drive with WIN386.SWP, files read back, and kexinfo names it. Z: gets its letter at
  appy time, after kexguest may already answer (the test waits up to a minute).
  memhog committing 1400 MB (Windows has 1 GB) crashed the machine after ~25 min: a text
  screen of garbage, the CPU at C00528C2 with interrupts off. Open: not yet known whether
  KEXRAM's paging or Windows 98 at 1 GB with a 1 GB swap file is to blame (same run with
  the swap file on C: next).
- Setup's "Recommended" (and /S) unticks every component in no install type
  (SetCurInstType 0 in .onInit): the hardware report tool (kexinfo, KEXRES, KEXVBE),
  CPU idle and VM integration had no SectionIn, so they were never installed by default
  although the wizard listed them as default. The hardware report is in Recommended from
  build 52; CPU idle and VM integration are marked optional (Full) as they behaved.
## Sound

- WDM audio on 98 SE: PortCls; INF needs KS.Registration and WDMAUDIO.Registration;
  sbemul.sys gives DOS boxes Sound Blaster emulation (our INFs include it).
- Intel PCH HD Audio (3B56 etc.): clear no-snoop (PCI 78h bit 11) or the controller reads
  stale buffer data. Other chipset fixes: kexhda.c pci_quirks (after WDMHDA / Linux).
- QEMU's intel-hda stream reset (SD_CTL SRST) leaves LPIB at the old position; it is
  cleared only when the stream runs again (intel_hda_parse_bdl) or the device resets. Real
  controllers clear it at the reset. kexhda decided "fresh stream, program the buffer list"
  by LPIB == 0, so a second stream ran on the first one's freed buffer list: loud but
  garbled (about 1 kHz instead of 440 Hz, channels unequal) and waveOut never finished.
  Now a per-stream flag decides, and GetPosition reports 0 until the stream runs
  (tests/bench/audiotest.py --debug, kexhda's port-0xE9 log, 2026-12-14). QEMU also
  restarts LPIB at 0 on every RUN edge, so pause/resume restarts the buffer there.
- A clean 98 with QEMU's HD Audio device asks for it at the first start ("PCI Card",
  New Hardware wizard; no driver found, finished as is); KernelExEx setup /S then binds it
  (kexhda.sys already in SYSTEM32\DRIVERS before the restart).
- Checking sound by peak alone was fooled by the garbled stream: audiotest measures the
  loudest 0.2 s for 440 Hz (zero crossings) and equal channels.
- Win98 SE's KMIXER faults (exception 0E in KMIXER(06)+A5A0, the machine stops) when a
  program plays **mono 32-bit float** (WAVE_FORMAT_IEEE_FLOAT or EXTENSIBLE float, any
  channel mask) through a WDM device: tests/apps/sndprobe.c /cubeb /mono, kexhda in QEMU.
  Mono 16-bit with mask 4 (front centre) plays right; **mono with mask 0 plays silence**;
  stereo float (tag 3 or EXTENSIBLE) plays right. Firefox's cubeb (winmm backend) opens
  float in EXTENSIBLE with the clip's channel count: Mypal's video with mono Vorbis sound
  stalls at its first frame. Every waveOut format is accepted by WAVE_FORMAT_QUERY.
  kexbasen's winmm now plays mono float as 16-bit and gives maskless mono a centre mask
  (apilibs/kexbasen/winmm/wavefix.c; audiotest mono PASS). Mypal's mono-sound video still
  stalls with no sound reaching the device (apptest APPTEST_SOUND, 2026-12-15): open; its
  cubeb log is lost when the test kills Mypal (MOZ_LOG "sync" did not help).
- sndprobe /silence: one second of zeros must stay silent (peak under 300 in the capture;
  Windows' start-up sound must have ended first: audiotest waits for the capture to stop
  growing).
## Networking (NDIS + kexbsd)

- A new network adapter makes Windows bind TCP/IP and ask for another restart; ping only
  after that restart.
- QEMU user networking: gateway 10.0.2.2 answers ping.
- Setup with an RTL8139 already in the machine (QEMU rtl8139 and 86Box RTL8139C+,
  2026-12-15): setup chooses KexRl and kexinfo /reinstall has Windows meet the card again;
  the wizard finds "Realtek RTL8139/810x Fast Ethernet" in INF\KernelExExkexrl.inf, copies
  the network components from the CD (DHCPCSVC.DLL ...) and ends with "Windows was unable to
  install ... Error code 137"; the card stays at problem 28. A second kexinfo /reinstall
  and restart then installs it (QEMU: no problem, rl0 attached, ping answers), so the first
  install fails in the network part (it was copying TCP/IP files from the CD when it
  failed), not in our INF. Open: why the first one fails (tests/vm/drv86.py rl).
- kexntp (tests/net/ntptest.py, QEMU, 2026-12-15): with tests/net/ntpserver.py at
  10.0.2.2 and kextest.lan, kexntp /once corrects 5 minutes, refuses a server 3 days ahead
  while the clock looks plausible, changes nothing with one server answering, and corrects
  a clock in 2001 by the big step. Its log printed 64-bit offsets as 32-bit (a 26-year step
  showed as -1353153435 ms): fixed (ms_text). Windows 98 under TCG on a busy host loses a
  second or two between runs (ticks), so "in step" allows 2 s.
## Applications (tests/vm/apptest.py)

- 7-Zip 26.06 (x86, the official installer): installs silently (`/S /D=`); 7z.exe, 7zG.exe
  and 7zFM.exe run once KernelEx reports NT to them (settings.reg: WINXP mode for
  7Z/7ZFM/7ZG.EXE): otherwise "Unsupported Windows version". Runs on a Pentium II (no
  SSE needed). Needed ADVAPI32 LsaAddAccountRights (large-pages option). 2026-12-01.
- VLC 3.0.24 (win32 zip) in default mode: vlc-cache-gen, the Qt interface, WAV and
  H.264/MP4 (avcodec software decoding, DirectDraw output) play to the end; it tries
  D3D11VA and DXVA2 first (no d3d11.dll / dxva2 on 98) and falls back, which costs a few
  seconds at the start. Needs SSE2. Needed (now in kexrt): KERNEL32 CheckRemoteDebugger-
  Present, GetUserGeoID/GetGeoInfoW, GetThreadGroupAffinity, GetCurrentConsoleFont;
  MSVCRT _s functions; IPHLPAPI GetAdaptersAddresses; NETAPI32 NetShareEnum; WS2_32
  WSASendMsg. Plugins that still do not load (error 127): libarchive (XmlLite + BCrypt
  AES), libaribcam (WinSCard, Japanese pay-TV cards), libglwin32 (cause not found yet;
  appcheck finds no missing import). The Korean image has USP10.DLL (libfreetype needs
  it); not checked on English 98 SE. In the 256-colour bench display the DirectDraw
  window was black in screenshots although frames were presented. 2026-12-01.

- Gap survey (appcheck, 2026-12-01; load-time imports, delay-loaded ones apart):
  Notepad++ 7.9.2: 7 functions (SList x5, GetLogicalProcessorInformation,
  GetNumaHighestNodeNumber) + dbghelp, normaliz. SDL2 2.32.10: 4 (AttachConsole,
  CM_Get_Device_IDA/CM_Get_Parent/CM_Locate_DevNodeA). Python 3.4.4: ~8 for the core
  (SList, HeapQueryInformation, NetGetDCName/NetUserGetInfo, GetVolumeNameForVolume-
  MountPointW in Tcl); its MSI installer needs Windows Installer. Mypal 68.14: 42 + dbghelp
  and d3d9 (Cred*, SList, NtWait/ReleaseKeyedEvent, NtQueryObject, CoGetContextToken,
  InitSecurityInterfaceW, GetModuleInformation...); only 2 more delay-loaded. Supermium
  132 (Chromium): 38 at load time, but most are NT native calls (LdrLoadDll,
  NtMapViewOfSection, NtQueryInformationProcess...) made by its own XP layer (progwrp,
  p_*.dll), which patches imports through NT internals 98's ntdll stub lacks; plus 54
  delay-loaded and Chromium's multi-process design. Export lists added: ntdll, hid,
  setupapi, wintrust, dhcpcsvc, sensapi, wldap32 (all present on 98 SE; dbghelp and
  normaliz are not).

- **An API library loaded while a process starts must not import msvcrt.dll.** When an
  EXE imports a kexrt function, KernelEx loads kexrt (non-shared apilib) during the EXE's
  import resolution and initialises its dependency tree; with msvcrt in that tree,
  msvcrt's DllMain ran before kexbasen's, its HeapCreate/HeapAlloc went to kexbasen's
  allocator before that was set up, and Windows stopped with fatal exception 0E in
  VWIN32 (the scheduler walking a corrupted waiter list). Any such EXE did this (the
  bug predates 2026-12; tests/apps/rtstart.c reproduces it). kexrt now links kernel32
  only, with its own small C functions (net/kexrt/src/kxcrt.c) and msvcrt's through
  GetProcAddress. Found with gdb on QEMU's stub: break where VWIN32 faulted, read the
  ring-0 stack top (TSS esp0) for the user CS:EIP/ESP. 2026-12-01.
- Notepad++ 7.9.2 (portable zip): runs (editor, syntax colours, opens a file) on
  core2duo; needs SSE (SciLexer uses xorps: "invalid instruction" on pentium2). Needed
  the SList functions, GetLogicalProcessorInformation, GetNumaHighestNodeNumber
  (kexrt) and dbghelp.dll (ImageNtHeader). 2026-12-01.

- **API libraries must not import msvcrt at all** (kexrt and kextls now link kernel32
  only, with net/rt/nocrt.c: string functions, malloc on the process heap, _vsnprintf
  with msvcrt's convention): an EXE importing ADVAPI32!SystemFunction036 (kextls) at
  load time crashed Windows exactly like the kexrt case (tests/apps/rtstart.c, rtrand).
  msvcrt's DllMain was in TlsAlloc, waiting on KERNEL32's lock, when VWIN32 faulted.
- KernelEx resolved a forwarded export only through plain GetProcAddress from inside
  KernelEx.dll (extensions off there), so a forward to a function KernelEx adds failed;
  forwards now go through ExportFromName with the original caller
  (core/resolver.cpp forward_resolve). The target DLL must already be loaded (the 9x
  rule): forwarders import one function of each target to make sure.
- Visual C++ 2015+ programs ship Microsoft's api-ms-win-*.dll forwarders: all at
  10000000h without relocations, so 9x loads only one ("cannot be relocated").
  net/apisets/gen_apisets.py builds ours (relocatable, own bases, names from the
  shipped files, core names sent to the 98 DLL that has them), installed in
  $INSTDIR\apisets and mapped by KernelEx's KnownDLLs, which wins over the program's
  copies. 2026-12-02.
- QEMU network for tests: the base image's PCnet (Microsoft's driver) passes no traffic;
  the e1000 with kexem (GuestVM drivers=...) gets a DHCP address. The Korean image's
  clock runs on local time (UTC+9), so test certificates must be valid from before now.
  tests/net/tlsvm.py: TLS 1.3/1.2 through winhttp+kextls to openssl s_server, name
  mismatch and self-signed refused: PASS 2026-12-02.

- Mypal 68.14 status (2026-12-02, core2duo, apptest mypal): mypal.exe, mozglue, nss3 and
  the UCRT load (XP mode via settings.reg; our API-set forwarders; uxtheme/wtsapi32 now
  load dynamically for NT-mode programs; OLEAUT32 ordinal 327 added). xul.dll then
  blocks for good inside its own start-up (CPU idle, no kexrt wait involved:
  KEXRT_TRACE=1 logged nothing), before Mypal can report "Couldn't load XPCOM".
  Next: log the Win32 calls xul makes during DllMain (an API-call logger), or gdb on the
  blocked thread's stack. Windows 98 loads DLLs with static TLS dynamically (tested with
  a synthetic one) and relocates 100 MB images (tested): neither is the problem.
- **Directories cannot be opened on 9x**: CreateFile on a folder fails, but NT programs
  open folders with FILE_FLAG_BACKUP_SEMANTICS and ask the handle (GetFileInformationByHandle
  etc.). Python 3's os.stat does this for every path: importlib could not stat Lib\ and
  Python stopped with "No module named 'encodings'". kexbases now gives directory handles
  (DirHandles.c). 2026-12-13, apptest python + tests/apps/statprobe.c.
- **Handle inheritance on 9x is bit 31 of the handle table entry's flags** (PDB+44h, entry
  = value/4: flags, object): bInheritHandle TRUE gives 801F0003 (event) / C0000023 (file),
  FALSE 001F0003 / 40000023 (tests/apps/hflags.c, 98 SE). 98 exports Get/SetHandleInformation
  as stubs failing with 120; kexbases implements them on that bit. Python 3.4 (PEP 446)
  needs it for every file it opens: without it, `python script.py` exits 2 ("can't open
  file") while `python -c` works. 2026-12-13.
- KernelEx's default mode hid VerSetConditionMask and VerifyVersionInfoA/W ("none" in
  CORE.INI), so SDL2.dll (and anything built on VersionHelpers.h) did not load: "linked to
  missing export KERNEL32.DLL:VerSetConditionMask". Now the 9x modes have 9x answers
  (kexbases .5/.6/.7 = 98/ME/95). tools/appcheck.py did not see this (it checks the API
  tables, not the modes): treat its "0 missing" as "0 missing in some mode". 2026-12-13.
- Python 3.4.4 (MSI unpacked) runs on 98 SE + KernelExEx (core2duo): sockets, threads,
  sqlite3, ctypes, subprocess, hashlib, os.urandom (apptest python, 2026-12-13); tkinter's
  pythonw stops with "illegal operation" (not looked at yet). SDL2 2.32.10: window and
  software renderer, timers, events, threads, audio subsystem (winmm), joysticks
  (apptest sdl2).
- Files put on a test disk with mtools whose names fit 8.3 get no long-name entry; mtools
  records lowercase in the NT case bits, which Windows 98 ignores: codecs.py lists as
  CODECS.PY. Case-sensitive programs (Python's importer) miss them. Copy such trees as one
  archive and unpack in the guest (apptest python uses 7-Zip). Files Windows writes keep
  their case. 2026-12-13.
- API logger (--apihook): with KernelEx disabled for kexApiHook.dll (settings.reg Flags 1),
  no heap use under Kernel32Lock, and returns matched by stub + stack slot (a __stdcall
  API returns through a slot above the call's; an api-ms-win forwarder's stub and the
  KERNEL32 stub it calls share a slot), Mypal 68 runs to "Couldn't load XPCOM" with a
  312 KB log instead of fatal exception 0E (2026-12-13).
- **VirtualQuery on 9x reports every page as MEM_PRIVATE**, image pages included, and an
  image's read-only data as PAGE_READWRITE (tests/apps/vqprobe.c, 98 SE). VCRUNTIME140's
  _except_handler3 trusts an SEH scope table only in MEM_IMAGE memory, so every
  __try/__except of a VS2015+ program was skipped (Mypal: exception 406D1388 from thread
  naming unhandled). kexbases now answers like NT for pages of loaded modules
  (MEM_IMAGE, AllocationProtect PAGE_EXECUTE_WRITECOPY, each section's protection, region
  clipped to the section). 2026-12-13.
- **API-set DLLs loaded by full path**: Firefox-family launchers preload dependentlibs.list
  with full paths (C:\MYPAL\api-ms-win-crt-runtime-l1-1-0.dll), which bypassed KernelEx's
  KnownDLLs and loaded Microsoft's forwarders (fixed base 10000000h, no relocations: the
  first one clashed with mozglue, "Couldn't load XPCOM"). KernelEx now maps api-ms-win-*
  and ext-ms-win-* names through KnownDLLs whatever the folder, as Windows 7+ does
  (core/resolver.cpp IsKnownKexDLL). 2026-12-13.
- NTDLL RTL_RESOURCE (RtlInitializeResource, Acquire...Shared/Exclusive, Release, Delete):
  not on 98; Mozilla asserts without it. kexrt has Wine's implementation (rtlres.c).
- **Tcl 8.6 refuses Windows 9x**: Tcl_Panic "Windows 9x is not a supported platform"
  (exception 03 in TCL86T.DLL) from its GetVersionEx check. settings.reg gives TCL86T.DLL /
  TCL86.DLL the WINXP mode; Python 3.4's tkinter then opens its window (apptest python,
  2026-12-13).
- **Empty object names are shared on 98**: CreateFileMapping/CreateEvent/CreateMutex/
  CreateSemaphore/CreateWaitableTimer with name "" (or L"" through the Unicode layer) make
  ONE object named "" on 98; a second create opens it (ERROR_ALREADY_EXISTS, whatever its
  size). NT, Wine and ReactOS make "" unnamed. Firefox 68's base::SharedMemory::Create
  passes its empty name buffer, so Mypal's SharedStringMap mapped 0x150 bytes of an
  earlier 4-byte mapping and stopped at MOZ_RELEASE_ASSERT(result.isOk()) (xul RVA
  0x1B28E69). Shown with QEMU's gdb stub (last error 0B7h at TIB+60h after the second
  CreateFileMappingW). kexbases NamedObjects.c (ANSI), kexbasen NamedObjectsW.c (Unicode)
  and kexrt's Create*Ex treat "" as NULL now (tests/apps/mapprobe.c, 2026-12-13).
- ntdll!NtQuerySection is not on 98; Firefox's SharedMemory::Map calls it (dynamically)
  for sections it opened from elsewhere. kexrt ntsection.c answers SectionBasicInformation
  for 9x mapping objects (SEC_COMMIT, view size) (mapprobe.c, 2026-12-13).
- **No local named-pipe server on 98**: CreateNamedPipe gives a handle no client can open
  and ConnectNamedPipe fails; 98 is only a client of NT servers. Chromium IPC (Firefox 68 /
  Mypal content processes: \\.\pipe\chrome.<id>, overlapped, through a completion port;
  later channels made by handing the server pipe handle to another process with
  DuplicateHandle) therefore failed: every content process ended at once with a channel
  error and tabs stayed blank. kexbases NamedPipes.c implements local pipes in user mode
  (shared instance table, ring buffers in a mapping, a service thread per process, peers
  woken through a named event, DuplicateHandle in and across processes) and
  CompletionPorts.c reports pipe I/O with real status (tests/apps/pipeprobe.c: all checks
  pass in NT2K mode, QEMU, 2026-12-14).
- The default mode (DCFG1) keeps 98's own CreateIoCompletionPort (fails), as KernelEx 4.5
  did; the NT modes get kexbases' ports. Mypal's xul.dll runs as WINXP, so it has them.
- kexbases (a shared API library) gets no DLL attach/detach call per process, and 98
  reuses a dead process's id for a new process often (the PDB address): per-process data
  keyed by process id must be checked before use (NamedPipes.c NP_MAGIC; a stale entry
  crashed the next process in EnterCriticalSection, 2026-12-14).
- **CORE.INI and settings.reg need CRLF**: with LF line ends 98's profile functions read no
  API configuration, and every program built for a newer Windows "expects a newer version
  of Windows" (2026-12-14). build_installer.py refuses LF now. Comment lines inside a
  [X.names] section are returned by GetPrivateProfileSection on 98 and parsed as overrides.
- The KernelEx core keeps every API configuration in a shared heap that was capped at
  1 MB: with ~1100 functions, CORE.INI's 11 configurations nearly filled it and a 12th
  failed ("malloc failed", debug core). core/sharedmem.cpp reserves 4 MB now.
- build_core.py --only kexbases/kexbasen compiles the generated copy of apilibs made by
  the last full build (util/prep regenerates the API lists from MAKE_EXPORT comments
  there): after editing apilibs, run a full build.
- Mypal 68 (2026-12-14, QEMU core2duo, apptest mypal): with content processes (the default)
  it opens, renders a local page with script, and loads an http page and an https page
  (a local CA through distribution\policies.json, Certificates.Install) from the host.
- **Firefox 68 needs dnsapi.dll**: its resolver loads Dnsapi.dll (DnsQuery_A, DnsFree) at
  start and does not start without it; its DNS service then answers NS_ERROR_OFFLINE
  (804B0010) for every host, even an IP address, and every page shows "Offline mode".
  98 has no dnsapi.dll: net/dnsapi is ours (tests/apps/dnsprobe.c). The sandbox's DNS
  server answers A queries only; tests/net/dnsserver.py on the host serves the other types.
- 98's GetAdaptersInfo gives adapters no name; NT's names are GUIDs programs use as keys.
  kexrt makes {4B455845-<index>-0000-0000-<MAC>}.
- 9x kernel object headers: the type WORD can carry a flag in its top bit (an event read
  8002h), then the reference count WORD (it counts handles: an inherited handle raises
  it). Mask the type with 7FFFh.
- Pipe handles inherited by a child (CreateProcess bInheritHandles) work: NamedPipes.c
  matches the event object behind an unknown handle against its table; a parent closing
  its copy before the child uses it leaves the end held (orphan) while the object still
  has handles, and keeps its view of the buffers mapped (pipeprobe.c, 2026-12-14).
- MOZ_LOG: "append" keeps the logs of every start of the program in one file.
- Debugging a program in QEMU: APPTEST_GDB=PORT gives apptest's QEMU a gdb stub. Attach
  only after the test's own restart (a QEMU power cycle or a gdb "kill" ends it; stop gdb
  with SIGKILL). User code is flat (CS base 0): hbreak *linear works; 98's last error is
  at TIB+60h ($fs_base works in gdb). tests/vm/proberun.py builds tests/apps probes and runs
  them on the KernelExEx image with the fresh libraries.
- apptest's fresh API-set forwarders go where setup puts them (KernelEx\apisets, KnownDLLs
  value "apisets\name"): its KnownDLLs .reg is imported in NOFRESH runs too, and with
  other values it broke the installed build (Mypal: API-MS-WIN-CRT-RUNTIME not found).
- 86Box (box86.py): a fresh NVRAM stops the P3B-F's POST at "CMOS checksum error, Press
  F1" on a screen 86Box cannot return as text (tests/vm/86box/p3bf.nvr is given to each
  machine); with no floppy drive configured POST stops at "Floppy disk(s) fail"; the GDB
  stub can miss its release (start_machine repeats it until a frame is drawn); SerialBridge
  serves one connection at a time, so a failed agent must be closed. Windows starts in
  under a minute with --fast-forward, then runs slowly.
- 86Box test rig, continued (2026-12-14): kexguest quits when the CPU reports no
  hypervisor (it leaves real serial ports alone), and 86Box's Pentium II reports none:
  Box86 starts it with /any. 86Box's automation takes request lines up to 4096 characters
  (REQ_MAX), so serial writes go in 1 KB pieces, and it queues 64 KB for the guest
  ("input queue full": wait and retry). The serial line carries about 3 KB/s there; big
  files go into the image with mtools before it starts (Box86 files=). The GDB stub is
  released reliably with gdb's detach packet ($D#44), not by a bare connect.
- First KernelExEx run in 86Box (tests/vm/kexbase86.py, ASUS P3B-F, Pentium II 300,
  English 98 SE): setup /S installs, Windows restarts with KernelEx, 7-Zip installs and
  makes and tests an archive. Setup's welcome (verify.exe) shows after the restart there.
- kexrt KEXRT_TRACE=1 (environment): waits over 5 s in kexrt's locks, condition
  variables and keyed events go to C:\KEXRT.LOG with the stack's code addresses.

- API logging (build_core.py --apihook: core with _ENABLE_APIHOOK and KernelEx's own
  ApiLog as kexApiHook.dll; apptest KEXAPIHOOK=1). Turned on per program with
  AppSettings\Flags = 8 (LDR_HOOK_APIS); an exact-path Flags entry hides a wildcard
  Configs entry for the same program, so give both. With it, Mypal ends in fatal
  exception 0E in VWIN32 (2026-12-02), as the msvcrt-in-an-API-library case did: the
  logger itself (TLS, heap, file writes inside hooked calls) is the first suspect.
  Not yet a usable Mypal tool; once in two boots with this core the guest stopped at
  boot with exception 0D in a VxD. (Fixed 2026-12-13: see "API logger" above.)

## Toolchain facts

- mingw-w64 headers: master works (prepare_sdk.py); v12.0.0's crt/swprintf.inl fails with
  "undeclared identifier vsnwprintf" in the core build (2026-12-13). The WDM builds want the
  checkout at /home/claude/thirdparty/mingw-w64 (toolchain/wdm/wdm.py).
- WINVBE's build needs Python's pefile (tools/pe2flat.py).

- Our VxDs: mingw + toolchain/vxd/le_link.py (LE) + check_vxd.py. WDM drivers:
  toolchain/wdm (our own SDK in /home/claude/build/sdk). 16-bit drivers: Open Watcom 2
  (/home/claude/ow; some projects hard-code /opt/watcom: symlink).
- Python on CRLF files: open in binary or keep newline='' or patches balloon.
- `wmake -a` can hang; delete objects instead.
- Projects built with MSVC 6 + Microsoft DDKs (xhci98, usb-wdm-free): we do not use those
  tools; port or ship the project's own builds as a separate component.

- Drivers written for MSVC 6 and the 98/2000 DDKs (usb-wdm-free) build unchanged with
  `wdm.MSVC_COMPAT` (-mrtd: cl /Gz makes __stdcall the default; -fms-extensions
  -fasm-blocks for `__asm { }`; -w; BINARY_COMPATIBLE=1) plus `wdm.msvc_runtime()`
  (memset/memcpy, 64-bit division). toolchain/wdm/build_usbwdm.py compares each build's
  imports with the released binary: rtl815x, ax179f, ax772f, sr9700f, usbprn, absptr,
  xpad98 import exactly what MSVC's builds import (2026-12-01).
- MSVC code calls imports without dllimport (the import library's thunk): wdm.link
  resolves undefined plain `_Name@N` against the 98 SE tables too.
- NDIS on Windows 98: an NDIS_BUFFER is NDIS's own structure, not an MDL, and NDIS spin
  locks are NDIS's. mingw-w64's ndis.h maps NdisQueryBuffer, NdisFreeBuffer,
  NdisAllocateSpinLock, NdisGetCurrentSystemTime and others to NT macros (IoFreeMdl,
  KeQuerySystemTime...): wrong on 98. Our ndis.h imports the functions when
  BINARY_COMPATIBLE=1 (the DDK's switch). NdisMSetTimer is the DDK's macro for
  NdisSetTimer (98's NDIS has no NdisMSetTimer export).
- mingw-w64's hidclass.h needs hidusage.h first (toolchain/wdm/include/hidclass.h does it).

## Test rig (QEMU)

- A fresh session has none of the machine: `sh toolchain/setup_env.sh` rebuilds the
  toolchain and every component (about 25 minutes); the base image comes from
  tests/vm/mkbase.py (about 45 minutes under TCG), the KernelExEx image from kexbase.py.
- Base image (since 2026-12-13): /home/claude/vm/settled-cirrus-pcnet.img is **English**
  98 SE OEM (4.10.2222 A), made by tests/vm/mkbase.py: the CD's WIN98 folder copied to
  C:\WIN98 (SourcePath, so driver installs never ask for the CD), Setup run from DOS
  with MSBATCH.INF and /p i, then settled (MSDOS.SYS BootMenu/BootWarn/Logo/AutoScan 0,
  Welcome off, Windows Logon primary). Code page cp1252; CD /home/claude/w98/win98se.iso.
  Until 2026-12-12 it was a Korean image (cp949): older notes here mean that one.
- Unattended Setup facts (mkbase.py, 2026-12-13): the CD's El Torito floppy starts with its
  own "1. Boot from Hard Disk / 2. Boot from CD-ROM" menu in its boot code (answer 2);
  the OEM CD's first-start wizard ignores MSBATCH's Display=0 for user information,
  licence, product key (filled from ProductKey) and Finish; Setup installs Client for
  Microsoft Networks despite `Clients=` and makes it the primary logon, whose password box
  then comes up at every start before the Run key: `HKLM\Network\Logon`
  PrimaryProvider="Windows Logon" plus one blank password ends it. The first start after
  Setup's last phase can hit the first-start hang (power cycle).
- kexguest started from the Run key could open COM1 while Windows was still probing the
  port (serial enumerator at logon) and stay deaf: running, never answering, fine once
  restarted. It now re-applies its port settings every 5 s of silence and reopens the
  port after repeated read errors (guesttest.py PASS, 2026-12-13).
- tests/vm/ismenu.py (now in the repository) recognises the start-up menu by its
  highlighted bar; counting text lines alone took AUTOEXEC.BAT's echo for the menu and
  kept GuestVM from power-cycling out of a first-start hang.
- The old net-pci.img under `-nodefaults`/no NIC stops at a black screen or fatal exception 06.
- Machine: `-M pc -cpu pentium2 -m 256 -vga cirrus -nic user,model=pcnet -cdrom <98 CD>`.
  A different VGA or NIC model is new hardware (wizards first). The minimal QEMU master
  build (/tmp/qemu-new) has no slirp: `-nic none -device pcnet,addr=03.0`.
- Start-up menu after a killed VM: pick 1 (vm/ismenu.py). First-start hang: power-cycle
  when EIP sits in C0053Bxx (drvtest first_start_hang()).
- Disk images: offset 32256 for mtools (`-i disk.img@@32256`); run vm/fatclean.py after
  killing a VM. `cp --sparse=always`.
- tests/bench/drvtest.py: `--inf` installs as setup does; problem-28 devices of the base
  image are forgotten once via AUTOEXEC; `ping`/`bat` cases run a batch file from the Run
  key; KEEPDISK=1 keeps the disk. Debug output: drivers built with --debugcon write to
  port E9h.
- kexguest (guest agent, kexguest/kexguest.c; host tools/kexguest_host.py; test harness
  tests/vm/guestvm.py): COM1 as a QEMU socket chardev (-serial chardev:kxg). Put/get
  files (uploads in 32 KB frames: ~50 KB/s under TCG, downloads faster), list, delete,
  run programs (exit codes of Win32 programs; through COMMAND.COM 98 reports 0), the
  clipboard both ways, Send To > Host, restart. tests/vm/guesttest.py: PASS 2026-12-01.
  QEMU's TCG CPUs set CPUID's hypervisor bit (kexguest's "in a VM" test holds).
  GuestVM handles the start-up menu (vm/ismenu.py takes the screenshot path) and power
  cycles out of the first-start hang. Through the agent, "C:\KEXINFO.EXE /q" then get
  C:\KEXINFO.TXT gives every device's problem code in seconds: the quickest look inside.
  Also `Agent.windows()` (request W): every visible window with its controls' text, so
  error boxes and Windows' "illegal operation" box are read from the host;
  `Agent.kill(exe)` (request Q) ends programs by file name; `GuestVM.screenshot(png)`.
  Text from the guest is in its ANSI code page (`agent.codepage = "cp949"` here).
- tests/vm/kexbase.py makes /home/claude/vm/kexex-installed.img (KernelExEx installed
  silently by the agent; setup puts it in C:\WINDOWS\KernelEx). tests/vm/apptest.py
  runs applications on it with fresh API libraries copied over (7zip, vlc; --cpu=...).
- KernelEx reads the per-program modes (HKLM\Software\KernelEx\AppSettings, from
  apilibs/settings.reg) once, when Windows starts: after importing new ones, restart.
- `-cpu pentium2` has no SSE2: programs built for SSE2 (VLC 3, most current software)
  crash with "illegal operation" there. `-cpu core2duo` boots the same image (first
  start hang power-cycled as usual); the E6510's i5 has SSE4.2.
- The bench VM has no sound card: audio outputs fail to open (VLC: "cannot create a
  direct sound device"); the display is Cirrus 640x480 in 256 colours.
- tools/appcheck.py DIR: the system functions an application imports that neither 98 SE
  (net/tools/exports/win98se, export names from the Korean image, now with imm32,
  opengl32, dsound, usp10) nor KernelExEx (docs/api.json) provide: the first step for
  getting a program running.
- tests/display/ilk-vga.patch: QEMU device imitating Ironlake + LVDS panel.
- tests/display/vesatest.py --winvbe with D3DTEST=1: WINVBE + Wine9x + d3dtest.exe from the
  Run key; the result is C:\D3D9.TXT (read back render-target pixels).
- tests/bench/drvtest.py "guestfile"/"guestexpect"/"guestforbid": check a file the
  Run-key batch wrote in the guest; "bat": "@C:\\KEXINFO.EXE /q" with kexinfo.exe in
  "batfiles" gives the hardware report (every device, its problem code, its driver files).
- vesatest.py uses net-pci.img, which sometimes stops at boot with fatal exception 0E at
  0028:C00315B0: rerun before suspecting the change.
- QEMU's usb-serial is an FTDI FT232R (0403:6001); with usbcom it is COM3 (bench usbcom case,
  2026-12-01). `-usb` (PIIX3 UHCI) is new hardware on the base image: Windows' own USB
  driver installs first (needs the CD), then the device's wizard.
- **The start hang, explained (2026-12-15).** Windows 98's VMM turns the local APIC off
  (IA32_APIC_BASE bit 11) at every start; QEMU 8.2 then clears the CPUID APIC bit and
  keeps it clear across a reset, while the reset turns the APIC back on. SeaBIOS, seeing
  no APIC in CPUID, skips its APIC setup (LINT0 as ExtINT), and the enabled APIC with LINT0
  masked drops every PIC interrupt: VTD's timer loop at C0053Bxx waits for ticks for ever
  (hang report: IF=1 between calls, PIC IRR=03 never acknowledged; `info lapic` LVT0
  masked; QEMU trace: SeaBIOS writes LVT0=8700 only at the cold start). Not ours: it hit
  before KernelExEx too (Windows Setup's restarts). Fix for the rig: QEMU 8.2.2 built
  with tests/vm/qemu-apic-reset.patch (setup_env.sh step qemu, /home/claude/build/qemu),
  used by GuestVM, drvtest, mkbase and installtest through tests/vm/rig.py: 6 restarts
  with HD Audio, none hung (each had before); restarts take ~30 s.
- The "Windows protection error" at a start came after such a hang's power cycle (twice
  in audiotest): the unclean stop, not a driver.
- GuestVM writes WORK/hangN.txt at every power cycle (registers, PIC, local APIC, code
  bytes at EIP and before each return address on the stack, and WORK/hangN-trace.log
  if the run has a QEMU -D trace).
## 86Box (tests/vm/box86.py)

- Built from source (master, 2026-12-13: -DAUTOMATION=ON -DGDBSTUB=ON -DVNC=ON, Qt 6,
  without FluidSynth/MUNT/Discord; needs SDL3, built from source on Ubuntu 24.04), ROMs from
  github.com/86Box/roms. Runs headless with QT_QPA_PLATFORM=offscreen and
  `--automation unix:PATH`: screenshots, text screen, keys, resets, and COM1 through the
  automation socket (`serial1_device = automation`), which box86.py bridges to a UNIX
  socket so kexguest_host.Agent works unchanged.
- With the GDB stub built in, 86Box starts with the CPU stopped (emulated ms stays 0)
  until a debugger has connected and gone: box86.py connects to the stub once and leaves.
- A fresh NVRAM stops the ASUS P3B-F BIOS at "CMOS checksum error ... Press F1" (box86.py
  answers it from the text screen).
- The QEMU-made base image on the P3B-F (i440BX/PIIX4, Cirrus 5446, PCnet-PCI, ES1371):
  "Windows protection error. You need to restart your computer." before any BOOTLOG.TXT
  is written (2026-12-13). Not investigated further yet; next: install Windows in 86Box
  itself (mkbase.py on 86Box) rather than moving a QEMU image to a different chipset.
- **The install stick hid its own text**: the setup RAM disk's MSDOS.SYS came from the
  CD's boot floppy (empty), so IO.SYS showed its start-up logo, and while the logo is up it
  keeps text output off the screen. AUTOEXEC's lines, KEXPREP's disk list and its ERASE
  warning never appeared (only the last lines, over MEMDISK's log); the prompt still
  waited for input. mkimage.c writes its own MSDOS.SYS (Logo=0); tests/media/run.sh checks
  it; tests/media/installtest.py runs the whole install from the stick in QEMU
  (2026-12-14). KEXPREP puts the partition at sector 2048.
- Stick install, full run (2026-12-14): Setup's first-start wizard (user information,
  licence, product key) ignores MSBATCH Display=0, as on the CD; in batch mode the
  network identification page has an empty workgroup and will not close (MSBATCH
  [Network] Workgroup). After a QEMU start hang the start-up menu defaults to Safe mode;
  ismenu.py misses it (short highlighted bar), installtest reads "Startup Menu" from text
  memory. SYSTEM.DAT is hidden: mdir needs -a to see it.
- 86Box has no CPU with SSE: its newest families are Pentium II, Celeron (Mendocino) and
  VIA C3 (Samuel). SDL2 2.32 (SSE), Mypal (SSE2) and other SSE programs are tested in QEMU
  only; apptest --emu=86box runs the others there (image from tests/vm/kexbase86.py).
- Mypal 68 plays WebM video (VP8, and VP8 + Vorbis without a sound card) in QEMU
  (apptest mypal, 2026-12-14). Sound output not checked yet (the test VMs have no sound
  device). Killing Firefox between runs counts as start-up crashes: after a few it opens
  its Safe Mode prompt; MOZ_DISABLE_AUTO_SAFE_MODE=1 stops that in tests.

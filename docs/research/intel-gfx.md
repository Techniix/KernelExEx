# Intel graphics (Ironlake and later): plan and findings

Target: the Latitude E6510's Intel HD graphics (Ironlake, gen 5, 8086:0046) under
Windows 98. Today it runs on the VESA driver (vmdisp9x's vesamini, see
drivers/display/README.md) at the modes its video BIOS offers.

## Stages

1. **Read-only diagnostics** (test build 33). `kexinfo` with `KEXDIAG.VXD`
   (drivers/diag: physical reads in dwords, PCI configuration, nothing written)
   reports what the BIOS set up: pipe timings (the panel's native mode: the BIOS
   drives the LVDS panel at its native timing and scales lower modes with the
   panel fitter), source size, panel fitter, planes, ports, panel power,
   backlight PWM, stolen memory, and the OpRegion's VBT (panel type and its
   timing). `KEXVBE.COM` lists the VESA modes. The VBT and the video BIOS are
   saved as `C:\KEXVBT.BIN` and `C:\KEXVBIOS.BIN` for study here.
2. **Native resolution.** If the VESA list lacks the panel's mode: set a VESA
   mode of the same depth, then set the pipe's source size to the native size,
   turn the panel fitter off and set the plane's stride. The pipe timing, the
   FDI link and the LVDS port the BIOS trained stay as they are (no link
   training, no PLL changes). Needs: framebuffer large enough in stolen memory
   (or GTT entries), the plane's surface address. In vmdisp9x's VxD (MIT).
3. **Hardware cursor and backlight.** Cursor plane A (CURCNTR/CURBASE/CURPOS)
   instead of the DIB engine's software cursor; backlight through the CPU PWM
   duty (BLC_PWM_CPU_CTL) within the PCH PWM period, for the brightness keys.
4. **2D acceleration.** The render ring's blitter commands (XY_SRC_COPY_BLT,
   XY_COLOR_BLT) for screen-to-screen copies and fills from the display
   driver's BitBlt; a ring buffer and GTT pages of its own.

3D: GPU 3D would mean a port of Mesa's crocus driver (gen 4-7, MIT) with a
kernel layer of its own for Windows 98 (memory management, command submission):
a project far larger than all the above. Software 3D (Mesa on the CPU with a
Direct3D layer, as JHRobotics' SoftGPU does) is a possible later step.

## Registers (Ironlake / Sandy Bridge, from Intel's public PRMs)

CPU display: PIPECONF 0x70008 (+0x1000 pipe B), timings HTOTAL..VSYNC
0x60000-0x60014, PIPESRC 0x6001C; plane DSPCNTR 0x70180, LINOFF 0x70184, STRIDE
0x70188, SURF 0x7019C; panel fitter PF_CTL 0x68080, WIN_POS 0x68070, WIN_SZ
0x68074 (+0x800 pipe B); cursor CURCNTR 0x70080, CURBASE 0x70084; FDI TX
0x60100; CPU VGA control 0x41000; backlight BLC_PWM_CPU_CTL2 0x48250, CTL 0x48254.

PCH: LVDS 0xE1180, transcoder timings 0xE0000-, TRANSCONF 0xF0008, FDI RX
0xF000C; panel power PP_STATUS 0xC7200, PP_CONTROL 0xC7204; PWM BLC_PWM_PCH_CTL1
0xC8250, CTL2 0xC8254; DPLLs 0xC6014/0xC6018, DPLL select 0xC7000.

Configuration: GGC (stolen memory size) in the host bridge at 0x52 (gen 5) /
0x50 (gen 6+); stolen memory base (BSM) at IGD 0x5C; OpRegion (ASLS) at IGD 0xFC.

## Tested

`tests/kexinfo/gfxtest.py`: QEMU, the Cirrus VGA at 00:02.0 decoded as Ironlake
(`kexinfo /intelforce`): the VxD loads, reads PCI configuration and memory; the
report and the video BIOS file come out. KEXVBE.COM in DOS on QEMU's standard
VGA: 93 modes listed. Real Intel registers: on the E6510.

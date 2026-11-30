WINVBE display driver, as shipped with KernelExEx
=================================================

WINVBE is by ages2001: https://github.com/ages2001/WINVBE
It is free software under the GNU General Public License version 3
(LICENSE.TXT). It is a separate program, not part of KernelExEx's own
GPLv2 code; KernelExEx's installer only ships it beside its own files.

What it is: a display driver for any graphics card with a VESA BIOS
(VBE 2.0 or 3.0). On Windows 98 / ME it is a DIB engine mini driver
with:
  - resolution and colour depth changes without a restart,
  - a DirectDraw HAL (WVBDD32.DLL): blits, YUV surfaces, an emulated
    overlay, page flipping,
  - a software Direct3D 7 HAL device (in WVBDD32.DLL),
  - an OpenGL 2.1 ICD (WVBGL32.DLL with WVBGLX.DLL / WVBGLS.DLL), built
    on Mesa 7.8.2 (MIT licence, MESA.TXT),
  - an x86 emulator for video BIOSes that need one (libx86emu, X86EMU.TXT),
  - 915PATCH.VXD for the mode tables of older Intel GMA BIOSes.

KernelExEx's change (built from WINVBE's source with kex-intel.patch):
  drv/intel.c - Intel HD graphics with a PCH (Ironlake / 1st generation
  Core, Sandy Bridge, Ivy Bridge) driving a laptop panel: the panel's
  native resolution as a mode of its own, even when the video BIOS does
  not list it (the Dell Latitude E6510's, for one). The BIOS sets a
  "carrier" mode of the same colour depth; the driver then makes the
  pipe's source size the panel size, turns the panel fitter off and
  gives the display plane the native line pitch (as Linux's i915 takes
  over a BIOS mode). SYSTEM.INI [WINVBE] IntelNative=0 turns it off.
  intel.c: Copyright (C) 2026 KernelExEx contributors, MIT licence
  (below); as part of WINVBE it is distributed under GPLv3.

Source: WINVBE commit aca0a2c602f393c73e80c328ceea1a1f67ceda41, with
drivers/display/winvbe/kex-intel.patch and drivers/display/build_winvbe.sh
from https://github.com/Techniix/KernelExEx. Mesa: tag mesa-7.8.2.

Settings, troubleshooting and everything else: WINVBE's own README at
https://github.com/ages2001/WINVBE

----------------------------------------------------------------------
intel.c licence (MIT):

Copyright (c) 2026 KernelExEx contributors

Permission is hereby granted, free of charge, to any person obtaining a
copy of this software and associated documentation files (the
"Software"), to deal in the Software without restriction, including
without limitation the rights to use, copy, modify, merge, publish,
distribute, sublicense, and/or sell copies of the Software, and to
permit persons to whom the Software is furnished to do so, subject to
the following conditions:

The above copyright notice and this permission notice shall be included
in all copies or substantial portions of the Software.

THE SOFTWARE IS PROVIDED "AS IS", WITHOUT WARRANTY OF ANY KIND, EXPRESS
OR IMPLIED, INCLUDING BUT NOT LIMITED TO THE WARRANTIES OF
MERCHANTABILITY, FITNESS FOR A PARTICULAR PURPOSE AND NONINFRINGEMENT.
IN NO EVENT SHALL THE AUTHORS OR COPYRIGHT HOLDERS BE LIABLE FOR ANY
CLAIM, DAMAGES OR OTHER LIABILITY, WHETHER IN AN ACTION OF CONTRACT,
TORT OR OTHERWISE, ARISING FROM, OUT OF OR IN CONNECTION WITH THE
SOFTWARE OR THE USE OR OTHER DEALINGS IN THE SOFTWARE.

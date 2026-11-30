/**************************************************************************

Copyright (c) 2026 KernelExEx contributors

Permission is hereby granted, free of charge, to any person obtaining a copy
of this software and associated documentation files (the "Software"), to deal
in the Software without restriction, including without limitation the rights
to use, copy, modify, merge, publish, distribute, sublicense, and/or sell
copies of the Software, and to permit persons to whom the Software is
furnished to do so, subject to the following conditions:

The above copyright notice and this permission notice shall be included in
all copies or substantial portions of the Software.

THE SOFTWARE IS PROVIDED "AS IS", WITHOUT WARRANTY OF ANY KIND, EXPRESS OR
IMPLIED, INCLUDING BUT NOT LIMITED TO THE WARRANTIES OF MERCHANTABILITY,
FITNESS FOR A PARTICULAR PURPOSE AND NONINFRINGEMENT. IN NO EVENT SHALL THE
AUTHORS OR COPYRIGHT HOLDERS BE LIABLE FOR ANY CLAIM, DAMAGES OR OTHER
LIABILITY, WHETHER IN AN ACTION OF CONTRACT, TORT OR OTHERWISE, ARISING FROM,
OUT OF OR IN CONNECTION WITH THE SOFTWARE OR THE USE OR OTHER DEALINGS IN
THE SOFTWARE.

*****************************************************************************/
/*
 * Intel HD graphics with a PCH (Ironlake, Sandy Bridge, Ivy Bridge): the
 * laptop panel's native resolution through the VESA BIOS, for vesamini.
 *
 * The video BIOS drives an LVDS panel at its native timing whatever mode it
 * sets, and scales smaller modes up with the panel fitter; many of these
 * BIOSes do not list the native resolution as a VESA mode. So: set a VESA
 * mode of the same colour depth (the "carrier": the BIOS has set up the
 * plane's pixel format, the pipe, the link and the panel), then make the
 * pipe's source size the native size, switch the panel fitter off and give
 * the plane the native line pitch. The pipe timing, the FDI link, the LVDS
 * port and the PLLs stay as the BIOS set them. This is what Linux's i915
 * does to take over a BIOS mode without a full mode set ("fastset").
 *
 * Register offsets: Intel's public programmer's reference manuals (Ironlake
 * and Sandy Bridge display registers).
 */
#include "winhack.h"
#include "vmm.h"
#include "vxd.h"
#include "vxd_lib.h"
#include "pci.h"

#include "code32.h"

#define PIPECONF(p)   (0x70008 + (p) * 0x1000)
#define HTOTAL(p)     (0x60000 + (p) * 0x1000)
#define VTOTAL(p)     (0x6000C + (p) * 0x1000)
#define PIPESRC(p)    (0x6001C + (p) * 0x1000)
#define DSPCNTR(p)    (0x70180 + (p) * 0x1000)
#define DSPLINOFF(p)  (0x70184 + (p) * 0x1000)
#define DSPSTRIDE(p)  (0x70188 + (p) * 0x1000)
#define DSPSURF(p)    (0x7019C + (p) * 0x1000)
#define DSPTILEOFF(p) (0x701A4 + (p) * 0x1000)
#define PF_WIN_POS(p) (0x68070 + (p) * 0x800)
#define PF_WIN_SZ(p)  (0x68074 + (p) * 0x800)
#define PF_CTL(p)     (0x68080 + (p) * 0x800)
#define PCH_LVDS      0xE1180

#define ENABLE 0x80000000UL

static volatile DWORD *intel_mmio = NULL;
static int intel_pipe = 0;
static DWORD intel_w = 0, intel_h = 0;

static DWORD rd(DWORD off)
{
	return intel_mmio[off / 4];
}

static void wr(DWORD off, DWORD v)
{
	intel_mmio[off / 4] = v;
}

static BOOL is_pch_gen(WORD dev)
{
	switch(dev)
	{
		/* Ironlake */
		case 0x0042: case 0x0046:
		/* Sandy Bridge */
		case 0x0102: case 0x0106: case 0x010A: case 0x0112: case 0x0116: case 0x0122: case 0x0126:
		/* Ivy Bridge */
		case 0x0152: case 0x0156: case 0x015A: case 0x0162: case 0x0166: case 0x016A:
			return TRUE;
	}
	return FALSE;
}

/* the panel's native size, if this is Intel graphics driving an LVDS panel;
   FALSE: nothing to do (the driver goes on as plain VESA) */
BOOL intel_native_init(DWORD *w, DWORD *h)
{
	PCIAddress a;
	DWORD id, bar0, bar0hi, lvds, conf;

	a.bus = 0;
	a.device = 2;
	a.function = 0;
	a.padding = 0;
	id = PCI_ConfigRead32(&a, 0);
	if((id & 0xFFFF) != 0x8086 || !is_pch_gen((WORD)(id >> 16)))
	{
		return FALSE;
	}
	bar0 = PCI_ConfigRead32(&a, 0x10);
	bar0hi = PCI_ConfigRead32(&a, 0x14);
	if((bar0 & 1) || ((bar0 & 4) && bar0hi != 0))
	{
		dbg_printf("intel: registers not reachable (BAR0 %lX:%lX)\n", bar0hi, bar0);
		return FALSE;
	}
	intel_mmio = (volatile DWORD *)_MapPhysToLinear(bar0 & ~0xFUL, 0x100000, 0);
	if(intel_mmio == NULL || intel_mmio == (volatile DWORD *)0xFFFFFFFFUL)
	{
		intel_mmio = NULL;
		return FALSE;
	}

	/* the panel: LVDS, on pipe A or B */
	lvds = rd(PCH_LVDS);
	if(!(lvds & ENABLE))
	{
		dbg_printf("intel: no LVDS panel (PCH_LVDS %lX)\n", lvds);
		return FALSE;
	}
	intel_pipe = (lvds & 0x40000000UL) ? 1 : 0;
	conf = rd(PIPECONF(intel_pipe));
	if(!(conf & ENABLE))
	{
		dbg_printf("intel: panel pipe off\n");
		return FALSE;
	}
	intel_w = (rd(HTOTAL(intel_pipe)) & 0xFFF) + 1;
	intel_h = (rd(VTOTAL(intel_pipe)) & 0xFFF) + 1;
	if(intel_w < 640 || intel_h < 480 || intel_w > 4096 || intel_h > 4096)
	{
		dbg_printf("intel: implausible panel size %ld x %ld\n", intel_w, intel_h);
		return FALSE;
	}
	dbg_printf("intel: %X panel %ld x %ld on pipe %c\n", (WORD)(id >> 16), intel_w, intel_h, 'A' + intel_pipe);
	*w = intel_w;
	*h = intel_h;
	return TRUE;
}

/* after the BIOS set the carrier mode: the pipe shows the frame buffer at
   native size, line pitch 'pitch' (a multiple of 64 bytes), unscaled */
BOOL intel_native_apply(DWORD w, DWORD h, DWORD pitch)
{
	DWORD surf;
	if(intel_mmio == NULL || w != intel_w || h != intel_h || (pitch & 63))
	{
		return FALSE;
	}
	if(!(rd(DSPCNTR(intel_pipe)) & ENABLE))
	{
		dbg_printf("intel: plane off after the mode set\n");
		return FALSE;
	}
	surf = rd(DSPSURF(intel_pipe));

	/* source = active size: then no scaling is needed */
	wr(PIPESRC(intel_pipe), ((w - 1) << 16) | (h - 1));

	/* panel fitter off (the window size write arms it) */
	wr(PF_CTL(intel_pipe), 0);
	wr(PF_WIN_POS(intel_pipe), 0);
	wr(PF_WIN_SZ(intel_pipe), 0);

	/* the plane: native pitch from the start of the buffer; the surface
	   address write makes the plane registers take effect */
	wr(DSPSTRIDE(intel_pipe), pitch);
	wr(DSPLINOFF(intel_pipe), 0);
	wr(DSPTILEOFF(intel_pipe), 0);
	wr(DSPSURF(intel_pipe), surf);
	(void)rd(DSPSURF(intel_pipe));

	dbg_printf("intel: native %ld x %ld, pitch %ld, surface %lX\n", w, h, pitch, surf);
	return TRUE;
}

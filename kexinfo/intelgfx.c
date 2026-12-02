/*
 *  KernelExEx - kexinfo: Intel integrated graphics (included by kexinfo.c).
 *  Copyright (C) 2026, KernelExEx contributors. GPLv2.
 *
 *  For the Intel graphics driver work: what the BIOS set up on the display
 *  side of Intel HD graphics with a PCH (Ironlake, gen 5: the Latitude
 *  E6510's Core i5; Sandy Bridge, Ivy Bridge, Haswell): pipe timings (the
 *  panel's native mode), source size, panel fitter, planes, ports, panel
 *  power and backlight, stolen memory, and the OpRegion's VBT (the panel's
 *  native timing as the BIOS knows it). Registers through KEXDIAG.VXD, read
 *  only, and only display registers with no read side effects. The VBT and
 *  the video BIOS are saved as C:\KEXVBT.BIN and C:\KEXVBIOS.BIN.
 *
 *  Register offsets: Intel's public programmer's reference manuals for these
 *  generations (Ironlake / Sandy Bridge "Display Registers").
 */
#include "../drivers/diag/kexdiag.h"

static HANDLE kd = INVALID_HANDLE_VALUE;
static int intel_force;   /* /intelforce: decode 00:02.0 as Ironlake whatever it is (tests in QEMU) */

static DWORD kd_error;

static int kd_open(void)
{
	char path[MAX_PATH + 8];
	if (kd != INVALID_HANDLE_VALUE)
		return 1;
	/* by name (Windows looks in SYSTEM and on the path), then by full path */
	kd = CreateFileA("\\\\.\\KEXDIAG.VXD", 0, 0, NULL, 0, FILE_FLAG_DELETE_ON_CLOSE, NULL);
	if (kd != INVALID_HANDLE_VALUE)
		return 1;
	kd_error = GetLastError();
	lstrcpyA(path, "\\\\.\\");
	GetSystemDirectoryA(path + 4, MAX_PATH);
	lstrcatA(path, "\\KEXDIAG.VXD");
	kd = CreateFileA(path, 0, 0, NULL, 0, FILE_FLAG_DELETE_ON_CLOSE, NULL);
	return kd != INVALID_HANDLE_VALUE;
}

static unsigned long kd_pci(unsigned bus, unsigned dev, unsigned fn, unsigned reg)
{
	struct kexdiag_pci q;
	unsigned long v = 0xFFFFFFFFul;
	DWORD n = 0;
	q.bus = bus;
	q.dev = dev;
	q.fn = fn;
	q.reg = reg;
	if (!DeviceIoControl(kd, KEXDIAG_IOCTL_PCICFG, &q, sizeof(q), &v, 4, &n, NULL))
		return 0xFFFFFFFFul;
	return v;
}

static int kd_read(unsigned long phys, unsigned long count, unsigned long *out)
{
	struct kexdiag_read q;
	DWORD n = 0;
	q.phys = phys;
	q.count = count;
	return DeviceIoControl(kd, KEXDIAG_IOCTL_READ, &q, sizeof(q), out, count * 4, &n, NULL) && n == count * 4;
}

static unsigned long mmio;   /* registers (GTTMMADR) */

static unsigned long rd(unsigned long off)
{
	unsigned long v = 0xFFFFFFFFul;
	kd_read(mmio + off, 1, &v);
	return v;
}

static void save_file(const char *name, const void *data, DWORD len)
{
	HANDLE f = CreateFileA(name, GENERIC_WRITE, 0, NULL, CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, NULL);
	DWORD w;
	if (f == INVALID_HANDLE_VALUE)
		return;
	WriteFile(f, data, len, &w, NULL);
	CloseHandle(f);
}

/* timing registers: active, total (both minus one) */
static void timing(const char *what, unsigned long base)
{
	unsigned long h = rd(base), v = rd(base + 0x0C), hs = rd(base + 0x08), vs = rd(base + 0x14);
	pf("  %s: %lux%lu active, %lux%lu total, hsync %lu-%lu, vsync %lu-%lu\r\n", what, (h & 0xFFF) + 1,
	   (v & 0xFFF) + 1, ((h >> 16) & 0x1FFF) + 1, ((v >> 16) & 0x1FFF) + 1, (hs & 0x1FFF) + 1, ((hs >> 16) & 0x1FFF) + 1,
	   (vs & 0x1FFF) + 1, ((vs >> 16) & 0x1FFF) + 1);
}

static const char *plane_fmt(unsigned long c)
{
	switch ((c >> 26) & 0xF)
	{
	case 0x2: return "8-bit indexed";
	case 0x5: return "16-bit 5:6:5";
	case 0x6: return "32-bit x8:8:8:8";
	case 0x8: return "32-bit x2:10:10:10";
	default: return "other";
	}
}

static void pipe(int p)
{
	unsigned long o = (unsigned long) p * 0x1000, conf = rd(0x70008 + o), src = rd(0x6001C + o);
	unsigned long pf_ctl = rd(0x68080 + p * 0x800), pos = rd(0x68070 + p * 0x800), sz = rd(0x68074 + p * 0x800);
	unsigned long dc = rd(0x70180 + o);
	pf("Pipe %c: %s (PIPECONF %08lx)\r\n", 'A' + p, (conf & 0x80000000ul) ? "on" : "off", conf);
	if (!(conf & 0x80000000ul))
		return;
	timing("timings", 0x60000 + o);
	pf("  source %lux%lu; panel fitter %s", ((src >> 16) & 0xFFF) + 1, (src & 0xFFF) + 1,
	   (pf_ctl & 0x80000000ul) ? "on" : "off");
	if (pf_ctl & 0x80000000ul)
		pf(", window %lux%lu at %lu,%lu (PF_CTL %08lx)", sz >> 16, sz & 0xFFFF, pos >> 16, pos & 0xFFFF, pf_ctl);
	pf("\r\n");
	pf("  plane %c: %s, %s, stride %lu, surface %08lx, offset %08lx (DSPCNTR %08lx)\r\n", 'A' + p,
	   (dc & 0x80000000ul) ? "on" : "off", plane_fmt(dc), rd(0x70188 + o), rd(0x7019C + o), rd(0x70184 + o), dc);
	pf("  cursor: CURCNTR %08lx, base %08lx; FDI TX %08lx, PCH transcoder %08lx, FDI RX %08lx\r\n",
	   rd(0x70080 + o), rd(0x70084 + o), rd(0x60100 + o), rd(0xF0008 + o), rd(0xF000C + o));
	timing("PCH transcoder", 0xE0000 + o);
}

/* the OpRegion's VBT: version, blocks, the LFP panel type and its timing */
static void vbt(unsigned long asls)
{
	static unsigned long op[0x2000 / 4];
	const unsigned char *b = (const unsigned char *) op, *v, *bdb, *blk, *lvds = 0, *ptrs = 0, *lfp = 0;
	unsigned vsize, bdb_off, hdr, bsize, i;
	unsigned short lfp_size = 0, ptrs_size = 0;
	if (!asls || !kd_read(asls, sizeof(op) / 4, op) || memcmp(b, "IntelGraphicsMem", 16))
	{
		pf("OpRegion: %s (ASLS %08lx)\r\n", asls ? "not readable or no signature" : "none", asls);
		return;
	}
	pf("OpRegion at %08lx: version %lx, %lu KB, mailboxes %08lx\r\n", asls, *(const unsigned long *) (b + 0x14),
	   *(const unsigned long *) (b + 0x10), *(const unsigned long *) (b + 0x58));
	v = b + 0x400;
	if (memcmp(v, "$VBT", 4))
	{
		put("  no VBT at mailbox 4\r\n");
		return;
	}
	vsize = *(const unsigned short *) (v + 0x18);
	bdb_off = *(const unsigned long *) (v + 0x1C);
	if (vsize > 0x1C00 || bdb_off >= vsize)
	{
		pf("  VBT size %u, BDB at %u: out of range\r\n", vsize, bdb_off);
		return;
	}
	save_file("C:\\KEXVBT.BIN", v, vsize);
	bdb = v + bdb_off;
	hdr = *(const unsigned short *) (bdb + 18);
	bsize = *(const unsigned short *) (bdb + 20);
	pf("  VBT %.20s, %u bytes (saved as C:\\KEXVBT.BIN); BDB version %u, %u bytes\r\n  blocks:", v,
	   vsize, *(const unsigned short *) (bdb + 16), bsize);
	for (blk = bdb + hdr; blk + 3 <= bdb + bsize && blk + 3 <= v + vsize;)
	{
		unsigned short sz = *(const unsigned short *) (blk + 1);
		pf(" %u(%u)", blk[0], sz);
		if (blk[0] == 40)
			lvds = blk + 3;
		if (blk[0] == 41)
			ptrs = blk + 3, ptrs_size = sz;
		if (blk[0] == 42)
			lfp = blk + 3, lfp_size = sz;
		blk += 3 + sz;
	}
	put("\r\n");
	if (lvds)
	{
		unsigned type = lvds[0] & 0xF;
		pf("  LVDS options: panel type %u\r\n", type);
		if (ptrs && lfp && ptrs_size >= 1 + 16 * 9)
		{
			/* LFP data pointers: per panel type fp_timing, dvo_timing (an EDID detailed
			   timing descriptor) and PnP ID, as (offset from the BDB, size) */
			unsigned esz = (ptrs_size - 1) / 16;
			const unsigned char *e = ptrs + 1 + type * esz;
			unsigned dvo = *(const unsigned short *) (e + 3);
			const unsigned char *d = bdb + dvo;
			if (d >= lfp && d + 18 <= lfp + lfp_size)
			{
				unsigned clk = *(const unsigned short *) d, ha = d[2] | ((d[4] & 0xF0) << 4),
				         va = d[5] | ((d[7] & 0xF0) << 4);
				pf("  panel %u timing: %ux%u, pixel clock %u.%02u MHz\r\n", type, ha, va, clk / 100, clk % 100);
			}
			else
				pf("  panel %u timing at BDB+%u: outside the LFP data block\r\n", type, dvo);
		}
	}
	(void) i;
}

static void intel_gfx(void)
{
	unsigned long id, cls, bar0, bar0h, bar2, ggc, bsm, asls, ctl2;
	unsigned dev;
	int gen = 0;
	const char *name = "";
	if (!kd_open())
	{
		pf("== Intel graphics: KEXDIAG.VXD not loaded (error %lu, %lu)\r\n\r\n", kd_error, GetLastError());
		return;
	}
	id = kd_pci(0, 2, 0, 0);
	cls = kd_pci(0, 2, 0, 8) >> 16;
	if (((id & 0xFFFF) != 0x8086 && !intel_force) || (cls & 0xFF00) != 0x0300)
		return;   /* no Intel graphics at 00:02.0 */
	dev = (unsigned) (id >> 16);
	if (intel_force && (id & 0xFFFF) != 0x8086)
		dev = 0x0046;
	switch (dev)
	{
	case 0x0042: case 0x0046:
		gen = 5, name = "Ironlake (HD Graphics, 1st generation Core)";
		break;
	case 0x0102: case 0x0106: case 0x010A: case 0x0112: case 0x0116: case 0x0122: case 0x0126:
		gen = 6, name = "Sandy Bridge (HD Graphics 2000/3000)";
		break;
	case 0x0152: case 0x0156: case 0x015A: case 0x0162: case 0x0166: case 0x016A:
		gen = 7, name = "Ivy Bridge (HD Graphics 2500/4000)";
		break;
	default:
		if ((dev & 0xFF00) == 0x0400 || (dev & 0xFF00) == 0x0A00 || (dev & 0xFF00) == 0x0D00)
			gen = 75, name = "Haswell (partly decoded)";
		break;
	}
	put("== Intel graphics (KEXDIAG.VXD, read only)\r\n");
	bar0 = kd_pci(0, 2, 0, 0x10);
	bar0h = kd_pci(0, 2, 0, 0x14);
	bar2 = kd_pci(0, 2, 0, 0x18);
	pf("8086:%04x rev %02lx at 00:02.0: %s; registers %08lx%s, aperture %08lx\r\n", dev, kd_pci(0, 2, 0, 8) & 0xFF,
	   gen ? name : "not one of the generations decoded here", bar0 & ~0xFul, (bar0h && (bar0 & 4)) ? " (above 4 GB!)" : "",
	   bar2 & ~0xFul);
	/* stolen memory: GGC in the host bridge; base in the graphics device */
	ggc = kd_pci(0, 0, 0, 0x50);
	bsm = kd_pci(0, 2, 0, 0x5C);
	asls = kd_pci(0, 2, 0, 0xFC);
	if (gen == 5)
	{
		static const unsigned mb[16] = { 0, 1, 4, 8, 16, 32, 48, 64, 128, 256, 96, 160, 224, 352, 0, 0 };
		unsigned g = (unsigned) (ggc >> 16) & 0xFFFF;
		pf("stolen memory: %u MB (GGC %04x), at %08lx\r\n", mb[(g >> 4) & 0xF], g, bsm & ~0xFFFFFul);
	}
	else if (gen)
	{
		unsigned g = (unsigned) ggc & 0xFFFF;
		pf("stolen memory: %u MB (GGC %04x), at %08lx\r\n", ((g >> 3) & 0x1F) * 32, g, bsm & ~0xFFFFFul);
	}
	if (!gen || (bar0h && (bar0 & 4)))
	{
		put("\r\n");
		return;
	}
	mmio = bar0 & ~0xFul;
	pf("VGA plane %s (VGACNTRL %08lx)\r\n", (rd(0x41000) & 0x80000000ul) ? "off" : "on", rd(0x41000));
	pipe(0);
	pipe(1);
	pf("LVDS port %s, on pipe %c (PCH_LVDS %08lx)\r\n", (rd(0xE1180) & 0x80000000ul) ? "on" : "off",
	   (rd(0xE1180) & 0x40000000ul) ? 'B' : 'A', rd(0xE1180));
	pf("other ports: VGA %08lx, HDMI B/C/D %08lx %08lx %08lx, DP B/C/D %08lx %08lx %08lx, eDP %08lx\r\n",
	   rd(0xE1100), rd(0xE1140), rd(0xE1150), rd(0xE1160), rd(0xE4100), rd(0xE4200), rd(0xE4300), rd(0x64000));
	pf("panel power %s (PP_STATUS %08lx, PP_CONTROL %08lx, on %08lx, off %08lx, divisor %08lx)\r\n",
	   (rd(0xC7200) & 0x80000000ul) ? "on" : "off", rd(0xC7200), rd(0xC7204), rd(0xC7208), rd(0xC720C), rd(0xC7210));
	ctl2 = rd(0xC8254);
	pf("backlight: CPU PWM %s, duty %lu of %lu (CPU_CTL2 %08lx, CPU_CTL %08lx, PCH_CTL1 %08lx, PCH_CTL2 %08lx)\r\n",
	   (rd(0x48250) & 0x80000000ul) ? "on" : "off", rd(0x48254) & 0xFFFF, ctl2 >> 16, rd(0x48250), rd(0x48254),
	   rd(0xC8250), ctl2);
	pf("PCH DPLL A %08lx, B %08lx, select %08lx\r\n", rd(0xC6014), rd(0xC6018), rd(0xC7000));
	vbt(asls);
	put("\r\n");
}

/* the video BIOS (first megabyte, readable directly), saved for study */
static void video_bios(void)
{
	const unsigned char *rom = (const unsigned char *) 0xc0000;
	DWORD len;
	if (IsBadReadPtr(rom, 512) || rom[0] != 0x55 || rom[1] != 0xAA)
		return;
	len = (DWORD) rom[2] * 512;
	if (!len || len > 0x20000 || IsBadReadPtr(rom, len))
		return;
	save_file("C:\\KEXVBIOS.BIN", rom, len);
	pf("Video BIOS: %lu KB at C000:0, saved as C:\\KEXVBIOS.BIN\r\n\r\n", len / 1024);
}

/* a DOS tool in a minimised DOS box; its text file goes into the report */
static void dos_tool(const char *path, const char *args, const char *out, const char *title)
{
	char cmd[MAX_PATH + 32];
	STARTUPINFOA si;
	PROCESS_INFORMATION pi;
	HANDLE f;
	static char text[16384];
	DWORD n = 0;
	if (GetFileAttributesA(path) == 0xFFFFFFFFul)
		return;
	wsprintfA(cmd, "\"%s\" %s", path, args);
	DeleteFileA(out);
	memset(&si, 0, sizeof(si));
	si.cb = sizeof(si);
	si.dwFlags = STARTF_USESHOWWINDOW;
	si.wShowWindow = SW_SHOWMINNOACTIVE;
	put(title);
	if (!CreateProcessA(path, args[0] ? cmd : NULL, NULL, NULL, FALSE, 0, NULL, NULL, &si, &pi))
	{
		put("could not run it\r\n\r\n");
		return;
	}
	WaitForSingleObject(pi.hProcess, 20000);
	CloseHandle(pi.hThread);
	CloseHandle(pi.hProcess);
	f = CreateFileA(out, GENERIC_READ, FILE_SHARE_READ, NULL, OPEN_EXISTING, 0, NULL);
	if (f != INVALID_HANDLE_VALUE)
	{
		ReadFile(f, text, sizeof(text) - 1, &n, NULL);
		CloseHandle(f);
	}
	text[n] = 0;
	put(n ? text : "no output\r\n");
	put("\r\n");
}

/* the VESA BIOS's modes: KEXVBE.COM (next to kexinfo.exe) asks the BIOS in a
 * DOS box and writes C:\KEXVBE.TXT; KEXRES.EXE /L (in WINDOWS, when its component is
 * installed, else next to kexinfo) reports the video BIOS's mode table and the panel */
static void vbe_modes(void)
{
	char exe[MAX_PATH], *slash = 0, *p;
	GetModuleFileNameA(NULL, exe, sizeof(exe));
	for (p = exe; *p; p++)
		if (*p == '\\')
			slash = p;
	if (!slash)
		return;
	lstrcpyA(slash + 1, "KEXVBE.COM");
	dos_tool(exe, "", "C:\\KEXVBE.TXT", "== VESA BIOS modes (KEXVBE.COM)\r\n");
	GetWindowsDirectoryA(exe, MAX_PATH - 16);
	lstrcatA(exe, "\\KEXRES.EXE");
	if (GetFileAttributesA(exe) == 0xFFFFFFFFul)
		lstrcpyA(slash + 1, "KEXRES.EXE");
	dos_tool(exe, "/L", "C:\\KEXRES.TXT", "== Native panel resolution (KEXRES.EXE /L)\r\n");
}

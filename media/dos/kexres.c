/*
 *  KernelExEx - KEXRES.EXE: the panel's native resolution in an Intel video BIOS
 *  (DOS, real mode, 386 or later). Run from AUTOEXEC.BAT before Windows; the change
 *  lasts until the computer restarts, and nothing is written to any chip.
 *  Copyright (C) 2026, KernelExEx contributors. GPLv2.
 *
 *  KEXRES          if the video BIOS (Intel, at C000:0000) lacks the panel's own
 *                  resolution, rewrite its largest too-big mode of each colour depth to
 *                  it, so the VESA mode list (WINVBE, Velocity9x, DOS programs) offers
 *                  it. The panel size comes from the panel's EDID (VBE/DDC), else the
 *                  VBT in the video BIOS (panel type from the VBT or INT 15h 5F40h).
 *  KEXRES /L       only report (also what KEXRES does) into C:\KEXRES.TXT.
 *  KEXRES /A ...   also on graphics that are not Intel's (tests in emulators).
 *  KEXRES W H      use W x H as the panel size (its timing from EDID/VBT if they
 *                  agree, else the BIOS's own blanking).
 *
 *  The video BIOS copy in RAM is normally write-protected by the chipset's PAM
 *  registers: they are opened for the change and put back afterwards, for Intel
 *  440FX/BX (5Ah), 9xx/G4x (host bridge 90h), Arrandale/Clarkdale (uncore QPI device 0:1, 40h, as
 *  coreboot's ironlake northbridge sets them) and Sandy Bridge to Haswell (80h).
 *  Method from 915resolution (public domain); our own code. Built with Open
 *  Watcom, without its C library (crt0.asm).
 */
#include "vbiosmod.h"

extern u16 _psp;

static int logfh = -1;
static int quiet;

/* ---- output: screen (unless quiet) and C:\KEXRES.TXT ---------------------------------------- */
static void wr(const char *s, u16 n)
{
	int fh = logfh;
	if (!quiet)
	{
		u16 i;
		for (i = 0; i < n; i++)
		{
			char c = s[i];
			_asm {
				mov dl, c
				mov ah, 2
				int 21h
			}
		}
	}
	if (fh >= 0)
	{
		const char *p = s;
		_asm {
			mov bx, fh
			mov cx, n
			mov dx, p
			mov ah, 40h
			int 21h
		}
	}
}

static void say(const char *s)
{
	u16 n = 0;
	while (s[n])
	{
		if (s[n] == '\n')
		{
			wr(s, n);
			wr("\r\n", 2);
			s += n + 1;
			n = 0;
		}
		else
			n++;
	}
	if (n)
		wr(s, n);
}

static void sayu(u32 v)
{
	char b[12];
	int i = 11;
	b[11] = 0;
	do
	{
		b[--i] = (char) ('0' + (u8) (v % 10));
		v /= 10;
	} while (v);
	say(b + i);
}

static void sayx(u32 v, int digits)
{
	char b[9];
	int i;
	for (i = digits - 1; i >= 0; i--)
	{
		b[i] = "0123456789ABCDEF"[v & 15];
		v >>= 4;
	}
	b[digits] = 0;
	say(b);
}

static void open_log(void)
{
	static const char name[] = "C:\\KEXRES.TXT";
	const char *p = name;
	int fh = -1;
	_asm {
		mov dx, p
		xor cx, cx
		mov ah, 3Ch
		int 21h
		jc nolog
		mov fh, ax
	nolog:
	}
	logfh = fh;
}

static void close_log(void)
{
	int fh = logfh;
	if (fh < 0)
		return;
	_asm {
		mov bx, fh
		mov ah, 3Eh
		int 21h
	}
	logfh = -1;
}

/* ---- PCI configuration (mechanism 1) ------------------------------------------------------ */
static u32 cfg_addr(u8 bus, u8 dev, u8 fn, u8 reg)
{
	return 0x80000000ul | ((u32) bus << 16) | ((u32) dev << 11) | ((u32) fn << 8) | (reg & 0xFC);
}

static u32 pci_rd32(u8 bus, u8 dev, u8 fn, u8 reg)
{
	u32 a = cfg_addr(bus, dev, fn, reg), v;
	u16 lo = 0, hi = 0;
	u16 alo = (u16) a, ahi = (u16) (a >> 16);
	_asm {
		.386
		mov ax, ahi
		shl eax, 16
		mov ax, alo
		mov dx, 0CF8h
		out dx, eax
		mov dx, 0CFCh
		in eax, dx
		mov lo, ax
		shr eax, 16
		mov hi, ax
	}
	v = ((u32) hi << 16) | lo;
	return v;
}

static u8 pci_rd8(u8 bus, u8 dev, u8 fn, u8 reg)
{
	return (u8) (pci_rd32(bus, dev, fn, reg) >> ((reg & 3) * 8));
}

static void pci_wr8(u8 bus, u8 dev, u8 fn, u8 reg, u8 val)
{
	u32 a = cfg_addr(bus, dev, fn, reg);
	u16 alo = (u16) a, ahi = (u16) (a >> 16);
	u16 port = (u16) (0xCFC + (reg & 3));
	_asm {
		.386
		mov ax, ahi
		shl eax, 16
		mov ax, alo
		mov dx, 0CF8h
		out dx, eax
		mov dx, port
		mov al, val
		out dx, al
	}
}

/* ---- the shadow RAM's write protection ----------------------------------------------------- */
typedef struct
{
	const char *what;
	u8 bus, dev, fn, reg;   /* reg: PAM1 (C0000-C7FFF); PAM2 follows */
	u8 old1, old2;
	int found;
} pam_t;

static pam_t pam;

static int is_snb_to_hsw(u16 id)
{
	u16 hi = (u16) (id & 0xFFF0);
	return hi == 0x0100 || hi == 0x0150 || hi == 0x0C00 || hi == 0x0A00 || hi == 0x0D00;
}

static int is_9xx_g4x(u16 id)
{
	switch (id)
	{
	case 0x2570: case 0x2580: case 0x2590: case 0x2770: case 0x27A0: case 0x27AC:
	case 0x2970: case 0x2980: case 0x2990: case 0x29A0: case 0x29B0: case 0x29C0:
	case 0x29D0: case 0x2A00: case 0x2A10: case 0x2A40: case 0x2E00: case 0x2E10:
	case 0x2E20: case 0x2E30: case 0x2E40: case 0x2E90:
		return 1;
	}
	return 0;
}

static void find_pam(void)
{
	u32 host = pci_rd32(0, 0, 0, 0);
	u16 hid = (u16) (host >> 16);
	pam.found = 0;
	if ((u16) host != 0x8086)
		return;
	if (is_snb_to_hsw(hid))
	{
		pam.what = "host bridge 81h";
		pam.bus = 0;
		pam.dev = 0;
		pam.fn = 0;
		pam.reg = 0x81;
		pam.found = 1;
	}
	else if (is_9xx_g4x(hid))
	{
		pam.what = "host bridge 91h";
		pam.bus = 0;
		pam.dev = 0;
		pam.fn = 0;
		pam.reg = 0x91;
		pam.found = 1;
	}
	else if (hid == 0x1237 || hid == 0x7190 || hid == 0x7192)
	{
		/* 440FX / 440BX (QEMU's pc machine, old boards): PAM1 at 5Ah */
		pam.what = "host bridge 5Ah";
		pam.bus = 0;
		pam.dev = 0;
		pam.fn = 0;
		pam.reg = 0x5A;
		pam.found = 1;
	}
	else if (hid == 0x0040 || hid == 0x0044 || hid == 0x0048 || hid == 0x0069 || hid == 0x006A)
	{
		/* Arrandale / Clarkdale: PAM lives in the uncore, device 0 function 1 of the
		 * highest bus (FFh on most boards; 7Fh / 3Fh when fewer buses are decoded) */
		static const u8 buses[3] = { 0xFF, 0x7F, 0x3F };
		int i;
		for (i = 0; i < 3; i++)
		{
			u32 id = pci_rd32(buses[i], 0, 1, 0);
			u32 cls = pci_rd32(buses[i], 0, 1, 8);
			if ((u16) id == 0x8086 && (cls >> 16) == 0x0600)
			{
				pam.what = "uncore 0:1 41h";
				pam.bus = buses[i];
				pam.dev = 0;
				pam.fn = 1;
				pam.reg = 0x41;
				pam.found = 1;
				break;
			}
		}
	}
	if (pam.found)
	{
		pam.old1 = pci_rd8(pam.bus, pam.dev, pam.fn, pam.reg);
		pam.old2 = pci_rd8(pam.bus, pam.dev, pam.fn, (u8) (pam.reg + 1));
	}
}

static u8 __far *rom = (u8 __far *) 0xC0000000ul;

static int writable(u16 at)
{
	u8 v = rom[at], back;
	rom[at] = (u8) ~v;
	back = rom[at];
	rom[at] = v;
	return back == (u8) ~v && rom[at] == v;
}

static int unlock(u16 at)
{
	if (writable(at))
		return 1;
	if (!pam.found)
		return 0;
	/* 3: read and write go to DRAM (the shadow copy), for both 16 KB halves */
	pci_wr8(pam.bus, pam.dev, pam.fn, pam.reg, 0x33);
	pci_wr8(pam.bus, pam.dev, pam.fn, (u8) (pam.reg + 1), 0x33);
	return writable(at);
}

static void relock(void)
{
	if (!pam.found)
		return;
	pci_wr8(pam.bus, pam.dev, pam.fn, pam.reg, pam.old1);
	pci_wr8(pam.bus, pam.dev, pam.fn, (u8) (pam.reg + 1), pam.old2);
}

/* ---- panel size ---------------------------------------------------------------------------- */
static u8 edid[128];

static int read_edid(void)
{
	u8 *e = edid;
	u16 ax_out = 0;
	_asm {
		push es
		push di
		push ds
		pop es
		mov di, e
		mov ax, 4F15h
		mov bl, 1
		xor cx, cx
		xor dx, dx
		int 10h
		mov ax_out, ax
		pop di
		pop es
	}
	return ax_out == 0x004F;
}

static int int15_panel(void)
{
	u16 ax_out = 0, cx_out = 0;
	_asm {
		mov ax, 5F40h
		xor cx, cx
		int 15h
		mov ax_out, ax
		mov cx_out, cx
	}
	if (ax_out != 0x005F)
		return -1;
	if ((cx_out & 0xFF) >= 1 && (cx_out & 0xFF) <= 16)
		return (cx_out & 0xFF) - 1;
	return -1;
}

static void say_timing(const vb_timing *t)
{
	sayu(t->ha);
	say("x");
	sayu(t->va);
	say(" (");
	sayu(t->clock_khz);
	say(" kHz, h ");
	sayu(t->ha + t->hbl);
	say(" v ");
	sayu(t->va + t->vbl);
	say(")");
}

static void list(const vb_map *m)
{
	int i;
	say("mode table: C000:");
	sayx(m->table, 4);
	say(", type ");
	sayu((u32) m->type);
	say(", ");
	sayu(m->count);
	say(" entries\n");
	for (i = 0; i < m->count; i++)
	{
		vb_mode e;
		vb_get(m, i, &e);
		if (!e.x)
			continue;
		say("  ");
		sayx(e.mode, 2);
		say(": ");
		sayu(e.x);
		say("x");
		sayu(e.y);
		say("x");
		sayu(e.bpp);
		say("\n");
	}
}

/* ---- command line ------------------------------------------------------------------------- */
static char args[128];

static void get_args(void)
{
	u8 __far *cmd = (u8 __far *) (((u32) _psp << 16) | 0x80);
	int n = cmd[0], i;
	if (n > 126)
		n = 126;
	for (i = 0; i < n; i++)
		args[i] = (char) cmd[1 + i];
	args[n] = 0;
}

static const char *num(const char *p, u16 *v)
{
	*v = 0;
	while (*p == ' ' || *p == '\t')
		p++;
	while (*p >= '0' && *p <= '9')
		*v = (u16) (*v * 10 + (*p++ - '0'));
	return p;
}

static int same_size(const vb_timing *t, u16 x, u16 y)
{
	return t->ha == x && t->va == y;
}

int main(void)
{
	vb_map m;
	vb_timing native, tv, te;
	int have = 0, list_only = 0, any = 0, i, n, plan[5], vt = -1, i15 = -1;
	u16 ux = 0, uy = 0;
	u32 len, gfx;
	const char *p;

	get_args();
	for (p = args; *p; p++)
		if (*p == '/' && (p[1] == 'L' || p[1] == 'l'))
			list_only = 1;
		else if (*p == '/' && (p[1] == 'A' || p[1] == 'a'))
			any = 1;
	for (p = args; *p == ' ' || *p == '/' || (*p >= 'A' && *p <= 'z'); p++)
		;
	p = num(p, &ux);
	num(p, &uy);
	quiet = !list_only;
	open_log();
	say("KEXRES (KernelExEx): native panel resolution in the video BIOS\n");

	gfx = pci_rd32(0, 2, 0, 0);
	if ((u16) gfx != 0x8086 && !any)
	{
		say("no Intel graphics at 00:02.0: nothing to do\n");
		close_log();
		return 0;
	}
	say("graphics ");
	sayx(gfx & 0xFFFF, 4);
	say(":");
	sayx(gfx >> 16, 4);
	say("\n");
	find_pam();
	if (rom[0] != 0x55 || rom[1] != 0xAA)
	{
		say("no video BIOS at C000:0000\n");
		close_log();
		return 0;
	}
	len = (u32) rom[2] * 512ul;
	if (!vb_open(&m, rom, len))
	{
		say("no mode table found that this program knows: nothing changed\n");
		close_log();
		return 0;
	}
	list(&m);
	say("video BIOS copy: ");
	say(writable(m.table) ? "writable" : "write-protected");
	if (pam.found)
	{
		say(", PAM: ");
		say(pam.what);
	}
	say("\n");

	if (read_edid() && vb_edid(edid, &te))
	{
		say("panel EDID: ");
		say_timing(&te);
		say("\n");
		have |= 1;
	}
	if (vb_vbt_panel(rom, len, -1, &tv, &vt))
	{
		say("VBT panel type ");
		sayu((u32) vt);
		say(": ");
		say_timing(&tv);
		say("\n");
		have |= 2;
	}
	else if ((i15 = int15_panel()) >= 0 && vb_vbt_panel(rom, len, i15, &tv, &vt))
	{
		say("VBT panel type ");
		sayu((u32) vt);
		say(" (INT 15h 5F40h): ");
		say_timing(&tv);
		say("\n");
		have |= 2;
	}
	if (ux && uy)
	{
		if ((have & 1) && same_size(&te, ux, uy))
			native = te;
		else if ((have & 2) && same_size(&tv, ux, uy))
			native = tv;
		else
		{
			native.clock_khz = 0;
			native.ha = ux;
			native.va = uy;
			native.hfp = native.hsw = native.hbl = 0;
			native.vfp = native.vsw = native.vbl = 0;
		}
	}
	else if (have & 1)
		native = te;
	else if (have & 2)
		native = tv;
	else
	{
		say("panel size unknown (no EDID, no VBT panel): give it as KEXRES W H\n");
		close_log();
		return 0;
	}
	if (!native.hbl && m.type != 1)
	{
		say("no timing for that size: types 2 and 3 need one (EDID or VBT)\n");
		close_log();
		return 0;
	}
	n = vb_plan(&m, native.ha, native.va, plan, 5);
	if (!n)
	{
		say("the video BIOS already offers ");
		sayu(native.ha);
		say("x");
		sayu(native.va);
		say(" (or has no bigger mode to reuse): nothing changed\n");
		close_log();
		return 0;
	}
	if (list_only)
	{
		say("would change:");
		for (i = 0; i < n; i++)
		{
			vb_mode e;
			vb_get(&m, plan[i], &e);
			say(" ");
			sayx(e.mode, 2);
			say("(");
			sayu(e.x);
			say("x");
			sayu(e.y);
			say("x");
			sayu(e.bpp);
			say(")");
		}
		say("\n");
		close_log();
		return 0;
	}
	if (!unlock(m.table))
	{
		say("the video BIOS copy is write-protected");
		if (pam.found)
		{
			say(" (");
			say(pam.what);
			say(" did not open it)");
		}
		say(": nothing changed\n");
		close_log();
		return 1;
	}
	for (i = 0; i < n; i++)
	{
		vb_mode e;
		vb_get(&m, plan[i], &e);
		quiet = 0;
		say("KEXRES: mode ");
		sayx(e.mode, 2);
		say(" ");
		sayu(e.x);
		say("x");
		sayu(e.y);
		say("x");
		sayu(e.bpp);
		say(" -> ");
		sayu(native.ha);
		say("x");
		sayu(native.va);
		say(vb_set(&m, plan[i], &native) ? "\n" : " (failed)\n");
	}
	relock();
	close_log();
	return 0;
}

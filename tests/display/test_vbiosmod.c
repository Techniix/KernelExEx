/* Host test of media/dos/vbiosmod.c: synthetic Intel video BIOS images with mode tables
 * of types 1, 2 and 3, a VBT with an LFP DTD, and an EDID. GPLv2.
 * build: cc -O1 -Wall -I media/dos media/dos/vbiosmod.c tests/display/test_vbiosmod.c */
#include <stdio.h>
#include <string.h>
#include <stdlib.h>
#include "vbiosmod.h"

static int fails;
#define CHECK(c) do { if (!(c)) { printf("FAIL %s:%d: %s\n", __FILE__, __LINE__, #c); fails++; } } while (0)

static u8 img[65536];

static void w16(u32 o, u16 v) { img[o] = (u8) v; img[o + 1] = (u8) (v >> 8); }

/* 1366x768 panel, 72.3 MHz: htotal 1526 (hfp 48, hsw 32), vtotal 790 (vfp 3, vsw 5) */
static void dtd(u8 *d, u16 ha, u16 va)
{
	u16 hbl = 160, vbl = 22, hfp = 48, hsw = 32, vfp = 3, vsw = 5;
	u16 clk = 7230;
	d[0] = (u8) clk; d[1] = (u8) (clk >> 8);
	d[2] = (u8) ha; d[3] = (u8) hbl; d[4] = (u8) (((ha >> 8) << 4) | (hbl >> 8));
	d[5] = (u8) va; d[6] = (u8) vbl; d[7] = (u8) (((va >> 8) << 4) | (vbl >> 8));
	d[8] = (u8) hfp; d[9] = (u8) hsw; d[10] = (u8) (((vfp & 15) << 4) | (vsw & 15));
	d[11] = (u8) (((hfp >> 8) << 6) | ((hsw >> 8) << 4) | ((vfp >> 4) << 2) | (vsw >> 4));
	memset(d + 12, 0, 6);
}

static const struct { u8 mode, bpp; u16 x, y; } modes[] = {
	{ 0x30, 8, 640, 480 }, { 0x32, 8, 800, 600 }, { 0x34, 8, 1024, 768 }, { 0x38, 8, 1280, 1024 },
	{ 0x3A, 8, 1600, 1200 }, { 0x3C, 8, 1920, 1440 },
	{ 0x41, 16, 640, 480 }, { 0x43, 16, 800, 600 }, { 0x45, 16, 1024, 768 }, { 0x49, 16, 1280, 1024 },
	{ 0x4B, 16, 1600, 1200 },
	{ 0x50, 32, 640, 480 }, { 0x52, 32, 800, 600 }, { 0x54, 32, 1024, 768 }, { 0x58, 32, 1280, 1024 },
	{ 0x5A, 32, 1600, 1200 }, { 0x5C, 32, 1920, 1440 },
};
#define NMODES (sizeof(modes) / sizeof(modes[0]))

/* a ROM with a mode table of the given type at 0x269 (as 915resolution saw on 9xx) */
static void build(int type, int with_vbt)
{
	u32 tab = 0x269, res = 0x1000, i, n = NMODES;
	u32 blk = type == 1 ? 8 : 6 + 3 * (type == 2 ? 28 : 38);
	memset(img, 0, sizeof(img));
	srand(7);
	for (i = 0; i < sizeof(img); i++)
		img[i] = (u8) (rand() & 0x0F);   /* code-like filler without 3xh runs */
	img[0] = 0x55; img[1] = 0xAA; img[2] = 128;
	for (i = 0; i < n; i++)
	{
		u32 r = res + i * blk, j;
		img[tab + i * 5] = modes[i].mode;
		img[tab + i * 5 + 1] = modes[i].bpp;
		w16(tab + i * 5 + 2, (u16) r);
		img[tab + i * 5 + 4] = 0;
		memset(img + r, 0, blk);
		if (type == 1)
		{
			u16 x = modes[i].x, y = modes[i].y, hb = 160, vb = 40;
			img[r + 2] = (u8) x; img[r + 3] = (u8) hb; img[r + 4] = (u8) (((x >> 4) & 0xF0) | (hb >> 8));
			img[r + 5] = (u8) y; img[r + 6] = (u8) vb; img[r + 7] = (u8) (((y >> 4) & 0xF0) | (vb >> 8));
		}
		else
			for (j = 0; j < 3; j++)
			{
				u32 l = r + 6 + j * (type == 2 ? 28 : 38);
				w16(l + 4, (u16) (modes[i].x - 1));
				w16(l + 8, (u16) (modes[i].x - 1));
				w16(l + 16, (u16) (modes[i].y - 1));
				w16(l + 20, (u16) (modes[i].y - 1));
			}
	}
	img[tab + n * 5] = 0xFF;
	if (with_vbt)
	{
		u32 v = 0x8000, bdb = v + 0x30, o;
		memcpy(img + v, "$VBT IRONLAKE-MOBILE", 20);
		w16(v + 28, 0x30);
		w16(v + 30, 0);
		memcpy(img + bdb, "BIOS_DATA_BLOCK ", 16);
		w16(bdb + 16, 160);
		w16(bdb + 18, 22);
		o = bdb + 22;
		img[o] = 40; w16(o + 1, 1); img[o + 3] = 2; o += 4;               /* panel type 2 */
		img[o] = 42; w16(o + 1, 1 + 16 * 9);                               /* LFP pointers */
		img[o + 3] = 16;
		for (i = 0; i < 16; i++)
			w16(o + 4 + i * 9 + 3, (u16) (0x200 + i * 18));                 /* dvo_timing, from BDB */
		o += 3 + 1 + 16 * 9;
		for (i = 0; i < 16; i++)
			dtd(img + bdb + 0x200 + i * 18, (u16) (i == 2 ? 1366 : 1024), (u16) (i == 2 ? 768 : 768));
		w16(bdb + 20, (u16) (0x200 + 16 * 18));
	}
}

static void edid_block(u8 *e, u16 ha, u16 va)
{
	static const u8 hdr[8] = { 0, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0 };
	u8 sum = 0;
	int i;
	memset(e, 0, 128);
	memcpy(e, hdr, 8);
	dtd(e + 0x36, ha, va);
	for (i = 0; i < 127; i++)
		sum = (u8) (sum + e[i]);
	e[127] = (u8) (0x100 - sum);
}

int main(void)
{
	int type;
	for (type = 1; type <= 3; type++)
	{
		vb_map m;
		vb_timing t, te;
		vb_mode e;
		int plan[5], n, i, pt;
		u8 ed[128];
		build(type, 1);
		CHECK(vb_open(&m, img, 65536));
		CHECK(m.table == 0x269);
		CHECK(m.type == type);
		CHECK(m.count == NMODES);
		vb_get(&m, 4, &e);
		CHECK(e.mode == 0x3A && e.bpp == 8 && e.x == 1600 && e.y == 1200);
		CHECK(vb_vbt_panel(img, 65536, -1, &t, &pt) && pt == 2 && t.ha == 1366 && t.va == 768);
		CHECK(t.clock_khz == 72300 && t.hbl == 160 && t.hfp == 48 && t.hsw == 32 && t.vfp == 3 && t.vsw == 5);
		CHECK(vb_vbt_panel(img, 65536, 5, &t, &pt) && t.ha == 1024);
		edid_block(ed, 1366, 768);
		CHECK(vb_edid(ed, &te) && te.ha == 1366 && te.va == 768);
		ed[20] ^= 1;
		CHECK(!vb_edid(ed, &te));   /* checksum */
		vb_vbt_panel(img, 65536, -1, &t, &pt);
		n = vb_plan(&m, 1366, 768, plan, 5);
		CHECK(n == 3);   /* one per depth: the biggest mode of 8, 16, 32 bpp */
		for (i = 0; i < n; i++)
		{
			vb_get(&m, plan[i], &e);
			CHECK((e.bpp == 8 && e.mode == 0x3C) || (e.bpp == 16 && e.mode == 0x4B) || (e.bpp == 32 && e.mode == 0x5C));
			CHECK(vb_set(&m, plan[i], &t));
			vb_get(&m, plan[i], &e);
			CHECK(e.x == 1366 && e.y == 768);
		}
		/* the rest is untouched; the table still parses; nothing more to do */
		{
			vb_map m2;
			CHECK(vb_open(&m2, img, 65536) && m2.type == type);
			vb_get(&m2, 3, &e);
			CHECK(e.x == 1280 && e.y == 1024);
			CHECK(vb_plan(&m2, 1366, 768, plan, 5) == 0);
		}
		if (type > 1)
		{
			u32 r = img[0x269 + 16 * 5 + 2] | (img[0x269 + 16 * 5 + 3] << 8);
			u32 st = type == 2 ? 28 : 38;
			for (i = 0; i < 3; i++)
			{
				u32 q = r + 6 + i * st;
				u16 htot = (u16) (img[q + 6] | (img[q + 7] << 8));
				u16 hss = (u16) (img[q + 12] | (img[q + 13] << 8));
				u16 vse = (u16) (img[q + 26] | (img[q + 27] << 8));
				u32 clk = img[q] | (img[q + 1] << 8) | ((u32) img[q + 2] << 16);
				CHECK(htot == 1366 + 160 - 1 && hss == 1366 + 48 - 1 && vse == 768 + 3 + 5 - 1 && clk == 72300);
			}
		}
		/* a panel bigger than everything: no mode to reuse */
		build(type, 0);
		vb_open(&m, img, 65536);
		CHECK(vb_plan(&m, 2560, 1600, plan, 5) == 0);
		CHECK(!vb_vbt_panel(img, 65536, -1, &t, &pt));
		printf("type %d: done\n", type);
	}
	/* images that are not Intel mode tables */
	{
		vb_map m;
		u32 i;
		srand(3);
		for (i = 0; i < sizeof(img); i++)
			img[i] = (u8) rand();
		img[0] = 0x55; img[1] = 0xAA;
		CHECK(!vb_open(&m, img, 65536));
		build(3, 0);
		img[0x269 + 7 * 5 + 1] = 13;   /* a bad depth in the middle */
		CHECK(!vb_open(&m, img, 65536) || m.table != 0x269);
	}
	{
		FILE *f = fopen("/usr/share/seabios/vgabios-stdvga.bin", "rb");
		if (f)
		{
			vb_map m;
			size_t n = fread(img, 1, sizeof(img), f);
			fclose(f);
			CHECK(!vb_open(&m, img, (u32) n));
			printf("SeaVGABIOS: no table (as it should be)\n");
		}
	}
	printf(fails ? "FAIL (%d)\n" : "PASS\n", fails);
	return fails != 0;
}

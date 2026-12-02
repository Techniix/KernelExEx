/*
 *  KernelExEx - vbiosmod.c: Intel video BIOS mode table and VBT (see vbiosmod.h).
 *  Copyright (C) 2026, KernelExEx contributors. GPLv2.
 *
 *  Mode table entry (5 bytes): mode number, bits per pixel, u16 offset of its
 *  resolution block, one more byte; the table ends with mode 0xFF.
 *  Resolution block, type 1: ?, ?, x low, x blank low, x high|blank high, same for y.
 *  Types 2 and 3: 6 header bytes, then three modelines (60, 75, 85 Hz) of 28 (type 2)
 *  or 38 bytes (type 3): u32 clock (kHz); u16 hactive-1, htotal-1, hactive-1,
 *  hblank end, hsync start, hsync end; the same six for lines; type 3 adds two
 *  words and six bytes.
 */
#include "vbiosmod.h"

#define G8(o) (m->b[(u16) (o)])
#define G16(o) ((u16) (G8(o) | ((u16) G8((o) + 1) << 8)))

static u16 rd16(const u8 VBFAR *p, u32 o)
{
	return (u16) (p[(u16) o] | ((u16) p[(u16) (o + 1)] << 8));
}

static void wr16(u8 VBFAR *p, u32 o, u16 v)
{
	p[(u16) o] = (u8) v;
	p[(u16) (o + 1)] = (u8) (v >> 8);
}

static int plausible(u16 x, u16 y)
{
	if (x == 0 && y == 0)
		return 1;   /* unused slot */
	return x >= 320 && x <= 4096 && y >= 200 && y <= 4096;
}

static int bpp_ok(u8 b)
{
	return b == 8 || b == 15 || b == 16 || b == 24 || b == 32;
}

#define MODELINE2 28
#define MODELINE3 38

static void res_of(const vb_map *m, int type, u16 r, u16 *x, u16 *y)
{
	if (type == 1)
	{
		*x = (u16) (((G8(r + 4) & 0xF0) << 4) | G8(r + 2));
		*y = (u16) (((G8(r + 7) & 0xF0) << 4) | G8(r + 5));
	}
	else
	{
		*x = (u16) (G16(r + 6 + 4) + 1);
		*y = (u16) (G16(r + 6 + 16) + 1);
	}
}

/* the resolution blocks of a table are laid out back to back: the gaps between them
 * tell the block size, hence the type (915resolution's test, made exact) */
static int fits_type(const vb_map *m, int type)
{
	u16 lo = 0xFFFF, lo2 = 0xFFFF, block, i;
	u16 x, y;
	for (i = 0; i < m->count; i++)
	{
		u16 r = G16(m->table + i * 5 + 2);
		if ((u32) r + (type == 1 ? 8 : 6 + 3 * (type == 2 ? MODELINE2 : MODELINE3)) > m->len)
			return 0;
		res_of(m, type, r, &x, &y);
		if (!plausible(x, y))
			return 0;
		if (r < lo)
		{
			lo2 = lo;
			lo = r;
		}
		else if (r > lo && r < lo2)
			lo2 = r;
	}
	if (lo2 == 0xFFFF)
		return type == 1;   /* one block shared by all: cannot tell; only type 1 is safe */
	block = (u16) (lo2 - lo);
	if (type == 1)
		return block == 8;
	return block == 6 + 3 * (type == 2 ? MODELINE2 : MODELINE3);
}

static int table_at(vb_map *m, u16 off)
{
	u16 n = 0;
	int t;
	while ((u32) off + n * 5 + 5 <= m->len)
	{
		u8 mode = G8(off + n * 5);
		if (mode == 0xFF)
			break;
		if (mode < 0x30 || mode > 0x7F || !bpp_ok(G8(off + n * 5 + 1)))
			return 0;
		if (++n > 80)
			return 0;
	}
	if (n < 6 || (u32) off + n * 5 >= m->len)
		return 0;
	/* 915resolution's anchor: the table starts with four modes 3xh */
	for (t = 0; t < 4; t++)
		if ((G8(off + t * 5) & 0xF0) != 0x30)
			return 0;
	m->table = off;
	m->count = n;
	for (t = 3; t >= 1; t--)
		if (fits_type(m, t))
		{
			m->type = t;
			return 1;
		}
	m->table = 0;
	m->count = 0;
	return 0;
}

int vb_open(vb_map *m, u8 VBFAR *b, u32 len)
{
	u32 off;
	m->b = b;
	m->len = len > 0xFFFFul ? 0xFFFFul : len;
	m->table = 0;
	m->count = 0;
	m->type = 0;
	if (m->len < 0x200 || b[0] != 0x55 || b[1] != 0xAA)
		return 0;
	for (off = 16; off + 30 < m->len; off++)
		if (table_at(m, (u16) off))
			return 1;
	return 0;
}

void vb_get(const vb_map *m, int i, vb_mode *out)
{
	u16 e = (u16) (m->table + i * 5);
	out->mode = G8(e);
	out->bpp = G8(e + 1);
	res_of(m, m->type, G16(e + 2), &out->x, &out->y);
}

int vb_set(vb_map *m, int i, const vb_timing *t)
{
	u16 r = G16(m->table + i * 5 + 2);
	u16 x = t->ha, y = t->va;
	if (m->type == 1)
	{
		u16 hbl = t->hbl ? t->hbl : (u16) (((G8(r + 4) & 0x0F) << 8) | G8(r + 3));
		u16 vbl = t->vbl ? t->vbl : (u16) (((G8(r + 7) & 0x0F) << 8) | G8(r + 6));
		m->b[(u16) (r + 2)] = (u8) x;
		m->b[(u16) (r + 3)] = (u8) hbl;
		m->b[(u16) (r + 4)] = (u8) (((x >> 4) & 0xF0) | ((hbl >> 8) & 0x0F));
		m->b[(u16) (r + 5)] = (u8) y;
		m->b[(u16) (r + 6)] = (u8) vbl;
		m->b[(u16) (r + 7)] = (u8) (((y >> 4) & 0xF0) | ((vbl >> 8) & 0x0F));
	}
	else
	{
		u16 stride = m->type == 2 ? MODELINE2 : MODELINE3, j;
		u16 x0 = G16(r + 6 + 4), y0 = G16(r + 6 + 16);
		if (m->type == 2)
		{
			m->b[(u16) r] = (u8) (x / 8);
			m->b[(u16) (r + 1)] = (u8) (y / 16 - 1);
		}
		for (j = 0; j < 3; j++)
		{
			u32 l = (u32) r + 6 + j * stride;
			if (rd16(m->b, l + 4) != x0 || rd16(m->b, l + 16) != y0)
				continue;   /* a modeline of another resolution: leave it */
			/* a panel runs at its own timing whatever the refresh asked for */
			wr16(m->b, l, (u16) t->clock_khz);
			wr16(m->b, l + 2, (u16) (t->clock_khz >> 16));
			wr16(m->b, l + 4, (u16) (x - 1));
			wr16(m->b, l + 6, (u16) (x + t->hbl - 1));
			wr16(m->b, l + 8, (u16) (x - 1));
			wr16(m->b, l + 10, (u16) (x + t->hbl - 1));
			wr16(m->b, l + 12, (u16) (x + t->hfp - 1));
			wr16(m->b, l + 14, (u16) (x + t->hfp + t->hsw - 1));
			wr16(m->b, l + 16, (u16) (y - 1));
			wr16(m->b, l + 18, (u16) (y + t->vbl - 1));
			wr16(m->b, l + 20, (u16) (y - 1));
			wr16(m->b, l + 22, (u16) (y + t->vbl - 1));
			wr16(m->b, l + 24, (u16) (y + t->vfp - 1));
			wr16(m->b, l + 26, (u16) (y + t->vfp + t->vsw - 1));
			if (m->type == 3)
			{
				wr16(m->b, l + 28, (u16) (y - 1));   /* as 915resolution writes them */
				wr16(m->b, l + 30, (u16) (x - 1));
			}
		}
	}
	{
		vb_mode chk;
		vb_get(m, i, &chk);
		return chk.x == x && chk.y == y;
	}
}

int vb_dtd(const u8 VBFAR *d, vb_timing *t)
{
	t->clock_khz = (u32) ((u16) d[0] | ((u16) d[1] << 8)) * 10ul;
	t->ha = (u16) (d[2] | ((d[4] & 0xF0) << 4));
	t->hbl = (u16) (d[3] | ((d[4] & 0x0F) << 8));
	t->va = (u16) (d[5] | ((d[7] & 0xF0) << 4));
	t->vbl = (u16) (d[6] | ((d[7] & 0x0F) << 8));
	t->hfp = (u16) (d[8] | ((d[11] & 0xC0) << 2));
	t->hsw = (u16) (d[9] | ((d[11] & 0x30) << 4));
	t->vfp = (u16) ((d[10] >> 4) | ((d[11] & 0x0C) << 2));
	t->vsw = (u16) ((d[10] & 0x0F) | ((d[11] & 0x03) << 4));
	return t->clock_khz >= 10000ul && t->clock_khz <= 400000ul && t->ha >= 640 && t->ha <= 4096 &&
	       t->va >= 400 && t->va <= 4096 && t->hbl > t->hfp + t->hsw - 1 && t->vbl > t->vfp + t->vsw - 1 &&
	       t->hsw && t->vsw;
}

int vb_edid(const u8 VBFAR *e, vb_timing *t)
{
	static const u8 hdr[8] = { 0, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0 };
	int i;
	u8 sum = 0;
	for (i = 0; i < 8; i++)
		if (e[i] != hdr[i])
			return 0;
	for (i = 0; i < 128; i++)
		sum = (u8) (sum + e[i]);
	if (sum)
		return 0;
	return vb_dtd(e + 0x36, t);
}

static int match(const u8 VBFAR *b, u32 o, const char *s)
{
	while (*s)
		if (b[(u16) o++] != (u8) *s++)
			return 0;
	return 1;
}

int vb_vbt_panel(const u8 VBFAR *b, u32 len, int panel_type, vb_timing *t, int *found_type)
{
	u32 v, bdb, end, o, ptrs = 0, ptrs_len = 0, lfp = 0;
	u16 bdb_size, hdr;
	int pt = -1;
	*found_type = -1;
	if (len > 0xFFFFul)
		len = 0xFFFFul;
	for (v = 0; v + 48 < len; v++)
		if (match(b, v, "$VBT"))
			break;
	if (v + 48 >= len)
		return 0;
	bdb = v + (u32) rd16(b, v + 28) + ((u32) rd16(b, v + 30) << 16);
	if (bdb + 22 >= len || !match(b, bdb, "BIOS_DATA_BLOCK"))
		return 0;
	hdr = rd16(b, bdb + 18);
	bdb_size = rd16(b, bdb + 20);
	end = bdb + bdb_size;
	if (end > len)
		end = len;
	for (o = bdb + hdr; o + 3 <= end;)
	{
		u8 id = b[(u16) o];
		u16 sz = rd16(b, o + 1);
		if (id == 40 && sz >= 1)
			pt = b[(u16) (o + 3)];
		else if (id == 41)
			lfp = o + 3;
		else if (id == 42)
		{
			ptrs = o + 3;
			ptrs_len = sz;
		}
		o += 3 + (u32) sz;
	}
	if (panel_type < 0)
		panel_type = pt;
	if (panel_type < 0 || panel_type > 15 || !ptrs || ptrs_len < 1 + (u32) (panel_type + 1) * 9)
		return 0;
	{
		u32 e = ptrs + 1 + (u32) panel_type * 9;
		u16 dvo = rd16(b, e + 3);
		/* the offsets count from the BDB's start; some VBTs count from block 41's data */
		if (bdb + dvo + 18 <= len && vb_dtd(b + (u16) (bdb + dvo), t))
		{
			*found_type = panel_type;
			return 1;
		}
		if (lfp && lfp + dvo + 18 <= len && vb_dtd(b + (u16) (lfp + dvo), t))
		{
			*found_type = panel_type;
			return 1;
		}
	}
	return 0;
}

int vb_plan(const vb_map *m, u16 x, u16 y, int *out, int max)
{
	static const u8 depths[5] = { 8, 15, 16, 24, 32 };
	int d, i, n = 0;
	for (d = 0; d < 5 && n < max; d++)
	{
		int best = -1, have = 0, any = 0;
		u32 best_area = 0;
		for (i = 0; i < m->count; i++)
		{
			vb_mode e;
			vb_get(m, i, &e);
			if (e.bpp != depths[d])
				continue;
			any = 1;
			if (e.x == x && e.y == y)
				have = 1;
			else if (e.x > x || e.y > y)
			{
				u32 a = (u32) e.x * e.y;
				if (a > best_area)
				{
					best_area = a;
					best = i;
				}
			}
		}
		if (any && !have && best >= 0)
			out[n++] = best;
	}
	return n;
}

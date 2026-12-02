/*
 *  KernelExEx - vbiosmod: find and patch the mode table of an Intel video BIOS so that
 *  it offers the panel's native resolution (DOS: KEXRES.EXE; host: tests).
 *  Copyright (C) 2026, KernelExEx contributors. GPLv2.
 *
 *  The mode-table formats (BIOS types 1-3) are those 915resolution by Steve Tomljenovic
 *  found (public domain, 855resolution by Alain Poirier before it); the table search,
 *  type detection and timing handling are rewritten here, with stricter checks.
 *  VBT layout (BDB blocks 40/42, DTDs): Intel's public VBT documentation as used by
 *  Linux i915; EDID detailed timings: VESA E-EDID.
 */
#ifndef VBIOSMOD_H
#define VBIOSMOD_H

#ifdef __WATCOMC__
#define VBFAR __far
#else
#define VBFAR
#endif

typedef unsigned char u8;
typedef unsigned short u16;
typedef unsigned long u32;

/* a display timing: active, front porch, sync width, blanking (pixels / lines) */
typedef struct
{
	u32 clock_khz;
	u16 ha, hfp, hsw, hbl;
	u16 va, vfp, vsw, vbl;
} vb_timing;

typedef struct
{
	u8 VBFAR *b;     /* the video BIOS image (at most 64 KB) */
	u32 len;
	u16 table;       /* mode table offset; 0: none found */
	u16 count;       /* entries before the 0xFF end mark */
	int type;        /* 1, 2, 3 (915resolution's BIOS types) */
} vb_map;

typedef struct
{
	u8 mode, bpp;
	u16 x, y;        /* 0 x 0: unused entry */
} vb_mode;

/* find the mode table and its type; 0 if there is none we trust */
int vb_open(vb_map *m, u8 VBFAR *b, u32 len);
void vb_get(const vb_map *m, int i, vb_mode *out);
/* rewrite entry i to the timing's resolution (and that timing); 1 if done */
int vb_set(vb_map *m, int i, const vb_timing *t);

/* an 18-byte detailed timing descriptor (EDID / VBT); 1 if plausible */
int vb_dtd(const u8 VBFAR *d, vb_timing *t);
/* the LFP timing in the VBT inside the image, for panel_type (0-15), or the VBT's own
 * panel type when panel_type < 0; *found_type gets the type used (-1: none) */
int vb_vbt_panel(const u8 VBFAR *b, u32 len, int panel_type, vb_timing *t, int *found_type);
/* the first detailed timing of a 128-byte EDID block */
int vb_edid(const u8 VBFAR *e, vb_timing *t);

/* the entries to rewrite so that every colour depth in the table gets the native
 * resolution: for each depth without it, the largest mode bigger than the panel.
 * out[] gets entry indices (max entries); returns how many */
int vb_plan(const vb_map *m, u16 x, u16 y, int *out, int max);

#endif

/*
 *  KernelEx kexrt: interlocked singly linked lists (SList), processor and heap queries,
 *  AttachConsole, for programs built with Visual C++ 2010 and later (their runtime and
 *  concrt use these: Notepad++, Python 3.4, Mypal 68).
 *
 *  The SList functions are ported from Wine's ntdll (dlls/ntdll/sync.c, the 32-bit
 *  case): Copyright Alexandre Julliard and the Wine project, LGPL-2.1-or-later.
 *  Adapted: a page-fault guard by IsBadReadPtr instead of Wine's __TRY.
 *  The rest: Copyright (C) 2026, KernelEx contributors.
 *  This file: GNU General Public License version 2 (LGPL code may be used under it).
 */
#include <windows.h>
#include <string.h>
#include "kexrt.h"

/* the 32-bit SLIST_HEADER: Next (4), Depth (2), Sequence (2), changed as one 8-byte
 * value with cmpxchg8b */
typedef union
{
	unsigned long long all;
	struct
	{
		void *next;
		unsigned short depth;
		unsigned short seq;
	} s;
} kx_slist_header;

static unsigned long long cas64(volatile unsigned long long *p, unsigned long long xchg,
                                unsigned long long cmp)
{
	return __sync_val_compare_and_swap(p, cmp, xchg);   /* cmpxchg8b (Pentium) */
}

void WINAPI k_InitializeSListHead(kx_slist_header *list)
{
	list->all = 0;
}

USHORT WINAPI k_QueryDepthSList(kx_slist_header *list)
{
	return list->s.depth;
}

void *WINAPI k_InterlockedFlushSList(kx_slist_header *list)
{
	kx_slist_header old, nw;
	if (!list->s.next)
		return NULL;
	nw.all = 0;
	do
	{
		old.all = list->all;
		nw.s.seq = (unsigned short) (old.s.seq + 1);
	} while (cas64((volatile unsigned long long *) &list->all, nw.all, old.all) != old.all);
	return old.s.next;
}

void *WINAPI k_InterlockedPushEntrySList(kx_slist_header *list, void **entry)
{
	kx_slist_header old, nw;
	nw.s.next = entry;
	do
	{
		old.all = list->all;
		*entry = old.s.next;
		nw.s.depth = (unsigned short) (old.s.depth + 1);
		nw.s.seq = (unsigned short) (old.s.seq + 1);
	} while (cas64((volatile unsigned long long *) &list->all, nw.all, old.all) != old.all);
	return old.s.next;
}

void *WINAPI k_InterlockedPopEntrySList(kx_slist_header *list)
{
	kx_slist_header old, nw;
	void **entry;
	do
	{
		old.all = list->all;
		entry = (void **) old.s.next;
		if (!entry)
			return NULL;
		/* another thread may have popped and freed the entry: then the header has
		 * changed too, and the exchange below fails and we try again */
		if (IsBadReadPtr(entry, sizeof(void *)))
			continue;
		nw.s.next = *entry;
		nw.s.depth = (unsigned short) (old.s.depth - 1);
		nw.s.seq = (unsigned short) (old.s.seq + 1);
		if (cas64((volatile unsigned long long *) &list->all, nw.all, old.all) == old.all)
			return entry;
	} while (1);
}

/* ---- processor topology: Windows 9x runs on one processor ---- */

typedef struct
{
	ULONG_PTR mask;
	DWORD relationship;   /* 0 core, 1 NUMA node, 2 cache, 3 package */
	union
	{
		struct
		{
			BYTE flags;
		} core;
		struct
		{
			DWORD node;
		} numa;
		struct
		{
			BYTE level, associativity;
			WORD line;
			DWORD size;
			DWORD type;   /* 0 unified, 1 instruction, 2 data, 3 trace */
		} cache;
		ULONGLONG reserved[2];
	} u;
} kx_lpi;   /* SYSTEM_LOGICAL_PROCESSOR_INFORMATION, 24 bytes */

static void cpuid(unsigned leaf, unsigned sub, unsigned r[4])
{
	__asm__ volatile("cpuid" : "=a"(r[0]), "=b"(r[1]), "=c"(r[2]), "=d"(r[3]) : "a"(leaf), "c"(sub));
}

static int fill_lpi(kx_lpi *out, int max)
{
	int n = 0;
	unsigned r[4];
	if (n < max)
	{
		memset(&out[n], 0, sizeof(*out));
		out[n].mask = 1;
		out[n].relationship = 0;   /* one core */
	}
	n++;
	if (n < max)
	{
		memset(&out[n], 0, sizeof(*out));
		out[n].mask = 1;
		out[n].relationship = 3;   /* in one package */
	}
	n++;
	if (n < max)
	{
		memset(&out[n], 0, sizeof(*out));
		out[n].mask = 1;
		out[n].relationship = 1;   /* NUMA node 0 */
	}
	n++;
	/* caches from CPUID leaf 4 (Intel deterministic cache parameters), when present */
	cpuid(0, 0, r);
	if (r[0] >= 4 && r[1] == 0x756E6547 /* "Genu" */)
	{
		unsigned i;
		for (i = 0; i < 8; i++)
		{
			unsigned type, level, ways, parts, line, sets;
			cpuid(4, i, r);
			type = r[0] & 31;
			if (!type)
				break;
			level = (r[0] >> 5) & 7;
			ways = (r[1] >> 22) + 1;
			parts = ((r[1] >> 12) & 0x3FF) + 1;
			line = (r[1] & 0xFFF) + 1;
			sets = r[2] + 1;
			if (n < max)
			{
				memset(&out[n], 0, sizeof(*out));
				out[n].mask = 1;
				out[n].relationship = 2;
				out[n].u.cache.level = (BYTE) level;
				out[n].u.cache.associativity = (BYTE) (ways > 255 ? 255 : ways);
				out[n].u.cache.line = (WORD) line;
				out[n].u.cache.size = ways * parts * line * sets;
				out[n].u.cache.type = type == 1 ? 2 : type == 2 ? 1 : 0;
			}
			n++;
		}
	}
	return n;
}

BOOL WINAPI k_GetLogicalProcessorInformation(kx_lpi *buf, PDWORD len)
{
	int max, n;
	if (!len)
	{
		SetLastError(ERROR_INVALID_PARAMETER);
		return FALSE;
	}
	max = buf ? (int) (*len / sizeof(kx_lpi)) : 0;
	n = fill_lpi(buf, max);
	if (n > max)
	{
		*len = n * sizeof(kx_lpi);
		SetLastError(ERROR_INSUFFICIENT_BUFFER);
		return FALSE;
	}
	*len = n * sizeof(kx_lpi);
	return TRUE;
}

BOOL WINAPI k_GetNumaHighestNodeNumber(PULONG node)
{
	if (!node)
	{
		SetLastError(ERROR_INVALID_PARAMETER);
		return FALSE;
	}
	*node = 0;
	return TRUE;
}

/* HeapCompatibilityInformation: 0, the standard heap (no low-fragmentation heap) */
BOOL WINAPI k_HeapQueryInformation(HANDLE heap, DWORD cls, PVOID info, SIZE_T len, PSIZE_T ret)
{
	(void) heap;
	if (cls != 0)
	{
		SetLastError(ERROR_INVALID_PARAMETER);
		return FALSE;
	}
	if (ret)
		*ret = sizeof(ULONG);
	if (!info || len < sizeof(ULONG))
	{
		SetLastError(ERROR_INSUFFICIENT_BUFFER);
		return FALSE;
	}
	*(ULONG *) info = 0;
	return TRUE;
}

/* a program cannot join another process's console on 9x: answer as Windows does when
 * the parent has none */
BOOL WINAPI k_AttachConsole(DWORD pid)
{
	(void) pid;
	SetLastError(ERROR_INVALID_HANDLE);
	return FALSE;
}

/*
 *  KernelEx
 *  Copyright (C) 2026, KernelEx contributors
 *
 *  This file is part of KernelEx source code.
 *
 *  KernelEx is free software; you can redistribute it and/or modify
 *  it under the terms of the GNU General Public License as published
 *  by the Free Software Foundation; version 2 of the License.
 *
 *  KernelEx is distributed in the hope that it will be useful,
 *  but WITHOUT ANY WARRANTY; without even the implied warranty of
 *  MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
 *  GNU General Public License for more details.
 *
 *  You should have received a copy of the GNU General Public License
 *  along with GNU Make; see the file COPYING.  If not, write to
 *  the Free Software Foundation, 675 Mass Ave, Cambridge, MA 02139, USA.
 *
 */

/*
 * GetHandleInformation / SetHandleInformation. Windows 98 exports both but they only
 * fail with ERROR_CALL_NOT_IMPLEMENTED. Programs use them to make a handle inheritable
 * or not after it was created: Python 3.4 (PEP 446) makes every file, pipe and socket it
 * opens non-inheritable that way and gives up when it fails ("can't open file", exit 2,
 * for the script on its command line: tests/vm/apptest.py python, 2026-12-13).
 *
 * A Windows 9x process's handle table (PDB+44h) holds, per handle (value / 4), the
 * object and a DWORD of access flags whose bit 31 is "inherit": bInheritHandle TRUE
 * gives 801F0003 for an event and C0000023 for a file, FALSE 001F0003 / 40000023
 * (tests/apps/hflags.c on Windows 98 SE, 2026-12-13). CreateProcess with
 * bInheritHandles copies the entries with that bit, so setting or clearing it is what
 * NT's HANDLE_FLAG_INHERIT means. HANDLE_FLAG_PROTECT_FROM_CLOSE has no counterpart on
 * 9x: it is accepted and reported as not set.
 */

#include <windows.h>
#include "common.h"
#include "kstructs.h"

#define INHERIT_BIT 0x80000000

static PHANDLE_TABLE_ENTRY entry(HANDLE h)
{
	PDB98* pdb = get_pdb();
	PHANDLE_TABLE t = pdb ? pdb->pHandleTable : NULL;
	DWORD v = (DWORD) h, i;
	if (!t || !v || (v & 3) || v == (DWORD) INVALID_HANDLE_VALUE)
		return NULL;
	i = v / 4;
	if (i >= t->cEntries || !t->array[i].pObject)
		return NULL;
	return &t->array[i];
}

/* MAKE_EXPORT GetHandleInformation_new=GetHandleInformation */
BOOL WINAPI GetHandleInformation_new(HANDLE h, LPDWORD flags)
{
	PHANDLE_TABLE_ENTRY e = entry(h);
	if (!e)
	{
		SetLastError(ERROR_INVALID_HANDLE);
		return FALSE;
	}
	if (!flags)
	{
		SetLastError(ERROR_INVALID_PARAMETER);
		return FALSE;
	}
	*flags = (e->flags & INHERIT_BIT) ? HANDLE_FLAG_INHERIT : 0;
	return TRUE;
}

/* MAKE_EXPORT SetHandleInformation_new=SetHandleInformation */
BOOL WINAPI SetHandleInformation_new(HANDLE h, DWORD mask, DWORD flags)
{
	PHANDLE_TABLE_ENTRY e = entry(h);
	if (!e)
	{
		SetLastError(ERROR_INVALID_HANDLE);
		return FALSE;
	}
	if (mask & HANDLE_FLAG_INHERIT)
	{
		/* one interlocked update: other threads may be changing the table */
		LONG old, nw;
		do
		{
			old = (LONG) e->flags;
			nw = (flags & HANDLE_FLAG_INHERIT) ? (LONG) (old | INHERIT_BIT) : (LONG) (old & ~INHERIT_BIT);
		} while (InterlockedCompareExchange((LONG*) &e->flags, nw, old) != old);
	}
	return TRUE;
}

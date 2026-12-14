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
 * VirtualQuery / VirtualQueryEx for pages of loaded modules, as NT reports them.
 *
 * Windows 98 reports every page as MEM_PRIVATE, image pages included, and an image's
 * read-only data as PAGE_READWRITE (tests/apps/vqprobe.c on 98 SE, 2026-12-13: the EXE's
 * code, its .rdata, KERNEL32 and USER32 all "type 20000"). NT reports MEM_IMAGE, an
 * AllocationProtect of PAGE_EXECUTE_WRITECOPY and each section's own protection.
 * Current Visual C++ runtimes depend on that: _except_handler3 (VCRUNTIME140) trusts an
 * SEH scope table only if VirtualQuery says it lies in an image, so on 98 every
 * __try/__except in such a program was skipped and its exceptions went unhandled (Mypal
 * 68's thread naming, exception 406D1388 in XUL.DLL, 2026-12-13).
 *
 * For an address inside a module (its allocation base is a module handle that
 * GetModuleFileName knows, with a PE header that covers the address) the answer gets
 * Type MEM_IMAGE, AllocationProtect PAGE_EXECUTE_WRITECOPY, and the Protect and region
 * bounds of the section the address is in (the headers count as one read-only region).
 * Everything else is Windows' own answer.
 */

#include <windows.h>
#include "common.h"

DWORD WINAPI GetProcessId_new(HANDLE process);	/* GetProcessId.c */

static DWORD section_protect(DWORD ch)
{
	BOOL x = (ch & IMAGE_SCN_MEM_EXECUTE) != 0;
	BOOL w = (ch & IMAGE_SCN_MEM_WRITE) != 0;
	if (x)
		return w ? PAGE_EXECUTE_READWRITE : PAGE_EXECUTE_READ;
	return w ? PAGE_READWRITE : PAGE_READONLY;
}

/* adjust *m (Windows' answer for p) if p is in a loaded module of this process */
static void as_image(const void* p, PMEMORY_BASIC_INFORMATION m)
{
	char name[4];
	BYTE* base = (BYTE*) m->AllocationBase;
	IMAGE_DOS_HEADER* dos = (IMAGE_DOS_HEADER*) base;
	IMAGE_NT_HEADERS* nt;
	IMAGE_SECTION_HEADER* s;
	DWORD rva, i, start, end, page = 0x1000;
	if (!base || m->State != MEM_COMMIT)
		return;
	if (!GetModuleFileNameA((HMODULE) base, name, sizeof(name)))
		return;		/* not a module: memory that merely holds a PE file */
	if (IsBadReadPtr(dos, sizeof(*dos)) || dos->e_magic != IMAGE_DOS_SIGNATURE)
		return;
	nt = (IMAGE_NT_HEADERS*) (base + dos->e_lfanew);
	if (IsBadReadPtr(nt, sizeof(*nt)) || nt->Signature != IMAGE_NT_SIGNATURE)
		return;
	rva = (DWORD) ((BYTE*) p - base);
	if (rva >= nt->OptionalHeader.SizeOfImage)
		return;
	/* the section holding rva; before the first one: the headers */
	start = 0;
	end = nt->OptionalHeader.SizeOfHeaders;
	m->Protect = PAGE_READONLY;
	s = IMAGE_FIRST_SECTION(nt);
	for (i = 0; i < nt->FileHeader.NumberOfSections; i++, s++)
	{
		DWORD va = s->VirtualAddress;
		DWORD size = s->Misc.VirtualSize ? s->Misc.VirtualSize : s->SizeOfRawData;
		DWORD vend = (va + size + page - 1) & ~(page - 1);
		if (rva >= va && rva < vend)
		{
			start = va;
			end = vend;
			m->Protect = section_protect(s->Characteristics);
			break;
		}
	}
	end = (end + page - 1) & ~(page - 1);
	if (rva >= end)		/* between the headers and the first section */
		return;
	/* the region: Windows' region clipped to the section (pages keep their own
	 * state; a section is one region with one protection on NT) */
	{
		BYTE* rb = (BYTE*) m->BaseAddress;
		BYTE* re = rb + m->RegionSize;
		BYTE* sb = base + start;
		BYTE* se = base + end;
		if (rb < sb)
			rb = sb;
		if (re > se || re < rb)
			re = se;
		m->BaseAddress = rb;
		m->RegionSize = re - rb;
	}
	m->Type = MEM_IMAGE;
	m->AllocationProtect = PAGE_EXECUTE_WRITECOPY;
}

/* MAKE_EXPORT VirtualQuery_new=VirtualQuery */
SIZE_T WINAPI VirtualQuery_new(LPCVOID p, PMEMORY_BASIC_INFORMATION m, SIZE_T len)
{
	SIZE_T r = VirtualQuery(p, m, len);
	if (r >= sizeof(*m))
		as_image(p, m);
	return r;
}

/* MAKE_EXPORT VirtualQueryEx_new=VirtualQueryEx */
SIZE_T WINAPI VirtualQueryEx_new(HANDLE process, LPCVOID p, PMEMORY_BASIC_INFORMATION m, SIZE_T len)
{
	SIZE_T r = VirtualQueryEx(process, p, m, len);
	/* only this process's modules are known here */
	if (r >= sizeof(*m) && (process == GetCurrentProcess() ||
			GetProcessId_new(process) == GetCurrentProcessId()))
		as_image(p, m);
	return r;
}

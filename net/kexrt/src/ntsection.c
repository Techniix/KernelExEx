/*
 *  KernelEx kexrt: NTDLL NtQuerySection for Windows 9x file-mapping objects.
 *
 *  Firefox-family browsers check a shared-memory section before mapping it read-only
 *  (ipc MemMapSnapshot / AutoMemMap): NtQuerySection(SectionBasicInformation) must
 *  succeed and the section must not be an image (SEC_IMAGE). Windows 98's ntdll cannot
 *  answer, so Mypal 68 stopped with MOZ_RELEASE_ASSERT(result.isOk()) in SharedStringMap
 *  (2026-12-13).
 *
 *  Semantics and status codes after Wine's ntdll (NtQuerySection, LGPL). On 9x the
 *  handle must name a file-mapping object in this process's handle table (PDB+44h,
 *  entry = handle / 4: flags, object; the object's first WORD is its type, 0Dh for a
 *  mapping, and +0Ch holds the address of its current view: common/kstructs.h
 *  FILEMAPPING). The size is the view's region (VirtualQuery); without a current view a
 *  read-only view is mapped for the question and unmapped again. Windows 9x maps no
 *  images through sections, so SEC_IMAGE is never set and SectionImageInformation answers
 *  STATUS_SECTION_NOT_IMAGE.
 *
 *  Copyright (C) 2026, KernelEx contributors. Licensed under the GNU General Public
 *  License version 2.
 */
#include <windows.h>
#include "kexrt.h"

#define STATUS_SUCCESS              0x00000000L
#define STATUS_INFO_LENGTH_MISMATCH 0xC0000004L
#define STATUS_INVALID_HANDLE       0xC0000008L
#define STATUS_INVALID_PARAMETER    0xC000000DL
#define STATUS_SECTION_NOT_IMAGE    0xC0000049L
#define STATUS_INVALID_INFO_CLASS   0xC0000003L

#define K32OBJ_MEM_MAPPED_FILE 0x0D
#ifndef SEC_COMMIT
#define SEC_COMMIT 0x08000000
#endif

typedef struct
{
	PVOID BaseAddress;
	ULONG Attributes;
	LARGE_INTEGER Size;
} SECTION_BASIC_INFORMATION_9X;

/* the mapping object behind h in this process, or NULL */
static BYTE *mapping_object(HANDLE h)
{
	BYTE *pdb;
	DWORD *table, i = (DWORD) h / 4;
	BYTE *obj;
	if (!h || ((DWORD) h & 3) || h == INVALID_HANDLE_VALUE)
		return NULL;
	__asm__ volatile ("movl %%fs:0x30, %0" : "=r" (pdb));
	table = *(DWORD **) (pdb + 0x44);
	if (!table || i >= table[0])
		return NULL;
	obj = (BYTE *) table[2 + i * 2];
	if (!obj || IsBadReadPtr(obj, 0x10) || *(WORD *) obj != K32OBJ_MEM_MAPPED_FILE)
		return NULL;
	return obj;
}

LONG WINAPI k_NtQuerySection(HANDLE h, ULONG cls, PVOID info, SIZE_T len, PSIZE_T ret)
{
	BYTE *obj = mapping_object(h);
	if (!obj)
		return STATUS_INVALID_HANDLE;
	if (cls == 1)	/* SectionImageInformation */
		return STATUS_SECTION_NOT_IMAGE;
	if (cls != 0)
		return STATUS_INVALID_INFO_CLASS;
	if (len < sizeof(SECTION_BASIC_INFORMATION_9X))
		return STATUS_INFO_LENGTH_MISMATCH;
	if (!info)
		return STATUS_INVALID_PARAMETER;
	{
		SECTION_BASIC_INFORMATION_9X *b = info;
		MEMORY_BASIC_INFORMATION m;
		void *view = *(void **) (obj + 0x0C);
		void *tmp = NULL;
		if (!view)
			view = tmp = MapViewOfFile(h, FILE_MAP_READ, 0, 0, 0);
		b->BaseAddress = NULL;
		b->Attributes = SEC_COMMIT;
		b->Size.QuadPart = (view && VirtualQuery(view, &m, sizeof(m))) ? (LONGLONG) m.RegionSize : 0;
		if (tmp)
			UnmapViewOfFile(tmp);
	}
	if (ret)
		*ret = sizeof(SECTION_BASIC_INFORMATION_9X);
	return STATUS_SUCCESS;
}

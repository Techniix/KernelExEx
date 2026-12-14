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
 */

/*
 * Empty object names (ANSI). On NT an empty name ("" or L"") creates an unnamed object:
 * the name becomes a zero-length UNICODE_STRING (Wine's ntdll and ReactOS do the same).
 * Windows 98 treats "" as a real name, so every "anonymous" object created that way is
 * one shared object: the second CreateFileMapping(-1, ..., "") opens the first mapping,
 * whatever size it has, with ERROR_ALREADY_EXISTS. Firefox 68 / Mypal does this
 * (base::SharedMemory::Create passes its empty name buffer) and stopped in
 * SharedStringMap when its 336-byte view of the first 4-byte mapping failed (shown with
 * QEMU's gdb stub, 2026-12-13, docs/WIN98.md). The Unicode versions are in kexbasen
 * (NamedObjectsW.c), the Ex versions in kexrt.
 */

#include <windows.h>
#include "common.h"

#define NONEMPTY(n) ((n) && *(n) ? (n) : NULL)

/* MAKE_EXPORT CreateFileMappingA_new=CreateFileMappingA */
HANDLE WINAPI CreateFileMappingA_new(HANDLE file, LPSECURITY_ATTRIBUTES sa, DWORD protect, DWORD high, DWORD low,
	LPCSTR name)
{
	return CreateFileMappingA(file, sa, protect, high, low, NONEMPTY(name));
}

/* MAKE_EXPORT CreateEventA_new=CreateEventA */
HANDLE WINAPI CreateEventA_new(LPSECURITY_ATTRIBUTES sa, BOOL manual, BOOL initial, LPCSTR name)
{
	return CreateEventA(sa, manual, initial, NONEMPTY(name));
}

/* MAKE_EXPORT CreateMutexA_new=CreateMutexA */
HANDLE WINAPI CreateMutexA_new(LPSECURITY_ATTRIBUTES sa, BOOL owner, LPCSTR name)
{
	return CreateMutexA(sa, owner, NONEMPTY(name));
}

/* MAKE_EXPORT CreateSemaphoreA_new=CreateSemaphoreA */
HANDLE WINAPI CreateSemaphoreA_new(LPSECURITY_ATTRIBUTES sa, LONG initial, LONG max, LPCSTR name)
{
	return CreateSemaphoreA(sa, initial, max, NONEMPTY(name));
}

/* MAKE_EXPORT CreateWaitableTimerA_new=CreateWaitableTimerA */
HANDLE WINAPI CreateWaitableTimerA_new(LPSECURITY_ATTRIBUTES sa, BOOL manual, LPCSTR name)
{
	return CreateWaitableTimerA(sa, manual, NONEMPTY(name));
}

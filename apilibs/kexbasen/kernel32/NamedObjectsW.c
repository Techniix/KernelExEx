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
 * Unicode Create* for named kernel objects. These used to go to the Unicode layer,
 * which hands an empty L"" name to Windows 98 as the real name "" (one shared object
 * for every caller). NT, Wine and ReactOS make an empty name an unnamed object; so do
 * these. See kexbases/Kernel32/NamedObjects.c for the ANSI side and the Firefox case.
 */

#include <windows.h>
#include "common.h"

/* the ANSI name for a Unicode one: NULL for NULL or "" */
#define NAME_WtoA(str) \
	char* str##A = NULL; \
	if (str##W && *str##W) \
	{ \
		_ALLOC_WtoA(str); \
	}

/* MAKE_EXPORT CreateFileMappingW_new=CreateFileMappingW */
HANDLE WINAPI CreateFileMappingW_new(HANDLE file, LPSECURITY_ATTRIBUTES sa, DWORD protect, DWORD high, DWORD low,
	LPCWSTR nameW)
{
	NAME_WtoA(name);
	return CreateFileMappingA(file, sa, protect, high, low, nameA);
}

/* MAKE_EXPORT CreateEventW_new=CreateEventW */
HANDLE WINAPI CreateEventW_new(LPSECURITY_ATTRIBUTES sa, BOOL manual, BOOL initial, LPCWSTR nameW)
{
	NAME_WtoA(name);
	return CreateEventA(sa, manual, initial, nameA);
}

/* MAKE_EXPORT CreateMutexW_new=CreateMutexW */
HANDLE WINAPI CreateMutexW_new(LPSECURITY_ATTRIBUTES sa, BOOL owner, LPCWSTR nameW)
{
	NAME_WtoA(name);
	return CreateMutexA(sa, owner, nameA);
}

/* MAKE_EXPORT CreateSemaphoreW_new=CreateSemaphoreW */
HANDLE WINAPI CreateSemaphoreW_new(LPSECURITY_ATTRIBUTES sa, LONG initial, LONG max, LPCWSTR nameW)
{
	NAME_WtoA(name);
	return CreateSemaphoreA(sa, initial, max, nameA);
}

/* MAKE_EXPORT CreateWaitableTimerW_new=CreateWaitableTimerW */
HANDLE WINAPI CreateWaitableTimerW_new(LPSECURITY_ATTRIBUTES sa, BOOL manual, LPCWSTR nameW)
{
	NAME_WtoA(name);
	return CreateWaitableTimerA(sa, manual, nameA);
}

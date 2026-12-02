/*
 *  KernelEx kexrt: the few C library functions kexrt uses, in kexrt itself.
 *
 *  kexrt must not import msvcrt.dll: when a program's EXE imports a kexrt function,
 *  KernelEx loads kexrt while the process starts, and an msvcrt dependency would run
 *  msvcrt's start-up before kexbasen's (msvcrt's heap calls go to kexbasen, whose
 *  allocator is not set up yet): Windows stopped with a fatal exception 0E in VWIN32
 *  (QEMU, 2026-12-01, Notepad++ 7.9.2 and tests/apps/rtstart.c). The MSVCRT functions
 *  kexrt adds (misc_api.c) call msvcrt through msvcrt_fn(), which only runs when a
 *  program that has msvcrt loaded calls them.
 *  Copyright (C) 2026, KernelEx contributors. GNU General Public License version 2.
 */
#include <windows.h>
#include <stddef.h>
#include "kexrt.h"

/* memcpy, strlen... come from net/rt/nocrt.c (linked into kexrt) */

FARPROC msvcrt_fn(const char *name)
{
	HMODULE m = GetModuleHandleA("MSVCRT.DLL");
	if (!m)
		m = LoadLibraryA("MSVCRT.DLL");   /* a later, explicit call: safe to load it */
	return m ? GetProcAddress(m, name) : NULL;
}

/*
 *  KernelEx kexrt: an optional trace of long waits, to find what a hung program waits for.
 *  With the environment variable KEXRT_TRACE set (any value), a wait in kexrt's locks,
 *  condition variables, InitOnce or keyed events that lasts over 5 s is written to
 *  C:\KEXRT.LOG with the thread, what it waits in, and the code addresses on its stack
 *  (module+offset, found by scanning the stack: a heuristic, frame pointers or not).
 *  Copyright (C) 2026, KernelEx contributors. GNU General Public License version 2.
 */
#include <windows.h>
#include <stdarg.h>
#include "kexrt.h"

int __cdecl _vsnprintf(char *buf, size_t n, const char *fmt, va_list ap);   /* net/rt/nocrt.c */

static void fmt(char *buf, int n, const char *f, ...)
{
	va_list ap;
	va_start(ap, f);
	if (_vsnprintf(buf, n - 1, f, ap) < 0)
		buf[n - 1] = 0;
	va_end(ap);
}

static int trace_state;   /* 0 unknown, 1 on, 2 off */

static int trace_on(void)
{
	if (!trace_state)
	{
		char v[8];
		trace_state = GetEnvironmentVariableA("KEXRT_TRACE", v, sizeof(v)) ? 1 : 2;
	}
	return trace_state == 1;
}

static void log_line(const char *s)
{
	HANDLE f = CreateFileA("C:\\KEXRT.LOG", GENERIC_WRITE, FILE_SHARE_READ | FILE_SHARE_WRITE, NULL,
	                       OPEN_ALWAYS, 0, NULL);
	DWORD n;
	if (f == INVALID_HANDLE_VALUE)
		return;
	SetFilePointer(f, 0, NULL, FILE_END);
	WriteFile(f, s, lstrlenA(s), &n, NULL);
	CloseHandle(f);
}

static void log_stack(void)
{
	DWORD *sp, *top;
	MEMORY_BASIC_INFORMATION mbi;
	char line[400], name[MAX_PATH], *base;
	int found = 0;
	__asm__ volatile("movl %%esp, %0" : "=r"(sp));
	if (!VirtualQuery(sp, &mbi, sizeof(mbi)))
		return;
	top = (DWORD *) ((char *) mbi.BaseAddress + mbi.RegionSize);
	for (; sp < top && found < 16; sp++)
	{
		DWORD v = *sp;
		if (v < 0x10000 || !VirtualQuery((void *) v, &mbi, sizeof(mbi)) || mbi.State != MEM_COMMIT ||
		    !(mbi.Protect & (PAGE_EXECUTE | PAGE_EXECUTE_READ | PAGE_EXECUTE_READWRITE | PAGE_EXECUTE_WRITECOPY |
		                     PAGE_READONLY | PAGE_READWRITE | PAGE_WRITECOPY)))
			continue;
		base = (char *) mbi.AllocationBase;
		if (!base || ((IMAGE_DOS_HEADER *) base)->e_magic != IMAGE_DOS_SIGNATURE)
			continue;
		if (!GetModuleFileNameA((HMODULE) base, name, sizeof(name)))
			continue;
		{
			char *p = name, *s = name;
			for (; *p; p++)
				if (*p == '\\')
					s = p + 1;
			fmt(line, sizeof(line), "    %s+%lx\r\n", s, (unsigned long) (v - (DWORD) base));
		}
		log_line(line);
		found++;
	}
}

/* WaitForSingleObject with the trace */
DWORD kx_traced_wait(HANDLE h, DWORD ms, const char *what)
{
	DWORD r, waited = 0;
	if (!trace_on() || ms <= 5000)
		return WaitForSingleObject(h, ms);
	r = WaitForSingleObject(h, 5000);
	if (r != WAIT_TIMEOUT)
		return r;
	{
		char line[160];
		fmt(line, sizeof(line), "thread %lx: waits over 5 s in %s; its stack:\r\n", GetCurrentThreadId(), what);
		log_line(line);
		log_stack();
	}
	waited = 5000;
	if (ms == INFINITE)
		return WaitForSingleObject(h, INFINITE);
	return WaitForSingleObject(h, ms - waited);
}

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

void *memcpy(void *d, const void *s, size_t n)
{
	unsigned char *dp = d;
	const unsigned char *sp = s;
	while (n--)
		*dp++ = *sp++;
	return d;
}

void *memmove(void *d, const void *s, size_t n)
{
	unsigned char *dp = d;
	const unsigned char *sp = s;
	if (dp < sp)
		while (n--)
			*dp++ = *sp++;
	else
		while (n--)
			dp[n] = sp[n];
	return d;
}

void *memset(void *d, int c, size_t n)
{
	unsigned char *dp = d;
	while (n--)
		*dp++ = (unsigned char) c;
	return d;
}

void *memchr(const void *s, int c, size_t n)
{
	const unsigned char *p = s;
	for (; n; n--, p++)
		if (*p == (unsigned char) c)
			return (void *) p;
	return NULL;
}

int memcmp(const void *a, const void *b, size_t n)
{
	const unsigned char *x = a, *y = b;
	for (; n; n--, x++, y++)
		if (*x != *y)
			return *x - *y;
	return 0;
}

size_t strlen(const char *s)
{
	const char *p = s;
	while (*p)
		p++;
	return (size_t) (p - s);
}

char *strcpy(char *d, const char *s)
{
	char *r = d;
	while ((*d++ = *s++))
		;
	return r;
}

static int in_set(char c, const char *set)
{
	for (; *set; set++)
		if (*set == c)
			return 1;
	return 0;
}

size_t strspn(const char *s, const char *set)
{
	size_t n = 0;
	while (s[n] && in_set(s[n], set))
		n++;
	return n;
}

size_t strcspn(const char *s, const char *set)
{
	size_t n = 0;
	while (s[n] && !in_set(s[n], set))
		n++;
	return n;
}

char *strchr(const char *s, int c)
{
	for (;; s++)
	{
		if (*s == (char) c)
			return (char *) s;
		if (!*s)
			return NULL;
	}
}

size_t wcslen(const wchar_t *s)
{
	const wchar_t *p = s;
	while (*p)
		p++;
	return (size_t) (p - s);
}

FARPROC msvcrt_fn(const char *name)
{
	HMODULE m = GetModuleHandleA("MSVCRT.DLL");
	if (!m)
		m = LoadLibraryA("MSVCRT.DLL");   /* a later, explicit call: safe to load it */
	return m ? GetProcAddress(m, name) : NULL;
}

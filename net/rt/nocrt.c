/*
 *  KernelEx net runtime: the C library functions our API libraries use, without msvcrt.
 *
 *  KernelEx loads an API library (kexrt, kextls) while a process starts when the
 *  program's EXE imports one of its functions; an msvcrt dependency then ran msvcrt's
 *  start-up in the middle of that and stopped Windows (fatal exception 0E in VWIN32,
 *  QEMU 2026-12-01: tests/apps/rtstart.c). So API libraries link this instead of
 *  msvcrt: string functions, malloc on the process heap (KERNEL32, never extended for
 *  API libraries), and _vsnprintf with msvcrt's return convention.
 *  Copyright (C) 2026, KernelEx contributors. GNU General Public License version 2.
 */
#include <windows.h>
#include <stddef.h>
#include <stdarg.h>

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

size_t wcslen(const wchar_t *s)
{
	const wchar_t *p = s;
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

char *strncpy(char *d, const char *s, size_t n)
{
	size_t i = 0;
	for (; i < n && s[i]; i++)
		d[i] = s[i];
	for (; i < n; i++)
		d[i] = 0;
	return d;
}

char *strcat(char *d, const char *s)
{
	strcpy(d + strlen(d), s);
	return d;
}

int strcmp(const char *a, const char *b)
{
	while (*a && *a == *b)
		a++, b++;
	return (unsigned char) *a - (unsigned char) *b;
}

int strncmp(const char *a, const char *b, size_t n)
{
	for (; n; n--, a++, b++)
	{
		if (*a != *b)
			return (unsigned char) *a - (unsigned char) *b;
		if (!*a)
			return 0;
	}
	return 0;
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

char *strrchr(const char *s, int c)
{
	const char *r = NULL;
	for (;; s++)
	{
		if (*s == (char) c)
			r = s;
		if (!*s)
			return (char *) r;
	}
}

char *strstr(const char *h, const char *n)
{
	size_t l = strlen(n);
	if (!l)
		return (char *) h;
	for (; *h; h++)
		if (*h == *n && !memcmp(h, n, l))
			return (char *) h;
	return NULL;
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

/* ---- memory: the process heap ---- */
void *malloc(size_t n)
{
	return HeapAlloc(GetProcessHeap(), 0, n ? n : 1);
}

void *calloc(size_t a, size_t b)
{
	if (b && a > (size_t) -1 / b)
		return NULL;
	return HeapAlloc(GetProcessHeap(), HEAP_ZERO_MEMORY, a * b ? a * b : 1);
}

void free(void *p)
{
	if (p)
		HeapFree(GetProcessHeap(), 0, p);
}

void *realloc(void *p, size_t n)
{
	if (!p)
		return malloc(n);
	if (!n)
	{
		free(p);
		return NULL;
	}
	return HeapReAlloc(GetProcessHeap(), 0, p, n);
}

#include "vsnfmt.h"

/* _vsnprintf_s(buf, size, count, ...): count _TRUNCATE (-1) or the most to write */
int __cdecl _vsnprintf_s(char *buf, size_t size, size_t count, const char *fmt, va_list ap)
{
	size_t limit;
	int r;
	if (!buf || !size)
		return -1;
	limit = (count == (size_t) -1 || count >= size) ? size - 1 : count;
	r = _vsnprintf(buf, limit, fmt, ap);
	if (r < 0 || (size_t) r > limit)
	{
		buf[limit] = 0;
		return count == (size_t) -1 ? -1 : (buf[0] = 0, -1);
	}
	buf[r] = 0;
	return r;
}

/* the same under the name mbedTLS's platform.c calls on Windows */
int __cdecl vsnprintf_s(char *buf, size_t size, size_t count, const char *fmt, va_list ap)
{
	return _vsnprintf_s(buf, size, count, fmt, ap);
}

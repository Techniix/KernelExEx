/*
 *  KernelExEx - what MSVC's compiler gives a driver for free: the memory
 *  functions it emits calls to (with /Oi or for structure copies). For drivers
 *  written for the Windows 98 DDK with MSVC (usb-wdm-free and others) built
 *  with wdm.MSVC_COMPAT; 64-bit division comes from net/rt/w9xrt_div.c.
 *  Copyright (C) 2026, KernelExEx contributors. GPLv2.
 */
typedef unsigned int size_t;

void *__cdecl memset(void *d, int c, size_t n)
{
	unsigned char *p = d;
	while (n--)
		*p++ = (unsigned char) c;
	return d;
}

void *__cdecl memcpy(void *d, const void *s, size_t n)
{
	unsigned char *p = d;
	const unsigned char *q = s;
	while (n--)
		*p++ = *q++;
	return d;
}

void *__cdecl memmove(void *d, const void *s, size_t n)
{
	unsigned char *p = d;
	const unsigned char *q = s;
	if (p < q)
		while (n--)
			*p++ = *q++;
	else
		while (n--)
			p[n] = q[n];
	return d;
}

int __cdecl memcmp(const void *a, const void *b, size_t n)
{
	const unsigned char *p = a, *q = b;
	for (; n; n--, p++, q++)
		if (*p != *q)
			return *p - *q;
	return 0;
}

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

/* ---- _vsnprintf: %[-0+ #][width|*][.prec|.*][hh|h|l|ll|z|I64]{d i u x X o c s p %} ----
 * msvcrt's convention: the length when it fits (terminated if there is room), -1 when
 * the output is longer than n. */
typedef struct
{
	char *b;
	size_t n, len;
} outbuf;

static void put(outbuf *o, char c)
{
	if (o->len < o->n)
		o->b[o->len] = c;
	o->len++;
}

static void pad(outbuf *o, char c, int k)
{
	while (k-- > 0)
		put(o, c);
}

int __cdecl _vsnprintf(char *buf, size_t n, const char *fmt, va_list ap)
{
	outbuf o;
	o.b = buf;
	o.n = n;
	o.len = 0;
	for (; *fmt; fmt++)
	{
		int left = 0, zero = 0, plus = 0, space = 0, alt = 0, width = 0, prec = -1, lng = 0;
		char tmp[72], *p;
		int len, neg = 0;
		unsigned long long v;
		if (*fmt != '%')
		{
			put(&o, *fmt);
			continue;
		}
		for (fmt++;; fmt++)
		{
			if (*fmt == '-')
				left = 1;
			else if (*fmt == '0')
				zero = 1;
			else if (*fmt == '+')
				plus = 1;
			else if (*fmt == ' ')
				space = 1;
			else if (*fmt == '#')
				alt = 1;
			else
				break;
		}
		if (*fmt == '*')
		{
			width = va_arg(ap, int);
			if (width < 0)
				left = 1, width = -width;
			fmt++;
		}
		else
			while (*fmt >= '0' && *fmt <= '9')
				width = width * 10 + (*fmt++ - '0');
		if (*fmt == '.')
		{
			fmt++;
			prec = 0;
			if (*fmt == '*')
			{
				prec = va_arg(ap, int);
				fmt++;
			}
			else
				while (*fmt >= '0' && *fmt <= '9')
					prec = prec * 10 + (*fmt++ - '0');
		}
		for (;; fmt++)
		{
			if (*fmt == 'l')
				lng++;
			else if (*fmt == 'h' || *fmt == 'z' || *fmt == 't' || *fmt == 'j')
				lng += (*fmt == 'j') ? 2 : 0;
			else if (fmt[0] == 'I' && fmt[1] == '6' && fmt[2] == '4')
				lng = 2, fmt += 2;
			else
				break;
		}
		switch (*fmt)
		{
		case '%':
			put(&o, '%');
			continue;
		case 'c':
			tmp[0] = (char) va_arg(ap, int);
			p = tmp;
			len = 1;
			break;
		case 's':
			p = va_arg(ap, char *);
			if (!p)
				p = "(null)";
			for (len = 0; p[len] && (prec < 0 || len < prec); len++)
				;
			break;
		case 'd':
		case 'i':
		case 'u':
		case 'x':
		case 'X':
		case 'o':
		case 'p':
		{
			unsigned base = (*fmt == 'x' || *fmt == 'X' || *fmt == 'p') ? 16 : *fmt == 'o' ? 8 : 10;
			const char *dig = *fmt == 'X' ? "0123456789ABCDEF" : "0123456789abcdef";
			if (*fmt == 'p')
				v = (unsigned long long) (size_t) va_arg(ap, void *), prec = 8;
			else if (*fmt == 'd' || *fmt == 'i')
			{
				long long sv = lng >= 2 ? va_arg(ap, long long) : lng == 1 ? (long long) va_arg(ap, long) : (long long) va_arg(ap, int);
				neg = sv < 0;
				v = neg ? (unsigned long long) -sv : (unsigned long long) sv;
			}
			else
				v = lng >= 2 ? va_arg(ap, unsigned long long) : lng == 1 ? (unsigned long long) va_arg(ap, unsigned long) : (unsigned long long) va_arg(ap, unsigned int);
			p = tmp + sizeof(tmp);
			len = 0;
			while (v)
			{
				*--p = dig[v % base];
				v /= base;
				len++;
			}
			while (len < prec || (len == 0 && prec != 0))
			{
				*--p = '0';
				len++;
			}
			if (alt && base == 16 && *fmt != 'p')
			{
				*--p = *fmt == 'X' ? 'X' : 'x';
				*--p = '0';
				len += 2;
			}
			if (neg || plus || space)
			{
				char sign = neg ? '-' : plus ? '+' : ' ';
				if (zero && !left && prec < 0)
				{
					put(&o, sign);
					width--;
				}
				else
				{
					*--p = sign;
					len++;
				}
			}
			if (zero && !left && prec < 0)
			{
				pad(&o, '0', width - len);
				width = 0;
			}
			break;
		}
		default:   /* unknown: print it as it was */
			put(&o, '%');
			if (*fmt)
				put(&o, *fmt);
			else
				fmt--;
			continue;
		}
		{
			int shown = len;
			if (!left)
				pad(&o, ' ', width - shown);
			while (len-- > 0)
				put(&o, *p++);
			if (left)
				pad(&o, ' ', width - shown);
		}
	}
	if (o.len < n)
		buf[o.len] = 0;
	return o.len > n ? -1 : (int) o.len;
}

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

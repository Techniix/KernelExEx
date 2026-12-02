/* net/rt/vsnfmt.h: a freestanding _vsnprintf (msvcrt's convention), shared by
 * net/rt/nocrt.c (user mode) and toolchain/wdm/drvcrt.c (WDM drivers). Needs <stddef.h>
 * and <stdarg.h> first. GPLv2. */
#ifndef __cdecl
#define __cdecl
#endif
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


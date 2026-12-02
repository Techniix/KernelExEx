/*
 *  KernelEx normaliz.dll: internationalised domain names (IdnToAscii) for programs
 *  built for Vista and later (libcurl in Notepad++'s plugin manager, others).
 *
 *  The Punycode encoder (RFC 3492) is ported from Wine's ntdll (dlls/ntdll/locale.c,
 *  RtlIdnToAscii): Copyright the Wine project, LGPL-2.1-or-later.
 *  Adapted: Wine first applies nameprep (Unicode normalisation tables); here labels
 *  are only lower-cased (ASCII, and CharLowerBuffW for the rest), which covers the
 *  names people type; characters nameprep would reject are passed on.
 *  Copyright (C) 2026, KernelEx contributors. GNU General Public License version 2.
 */
#include <windows.h>

enum { BASE = 36, TMIN = 1, TMAX = 26, SKEW = 38, DAMP = 700 };

static int get_utf16(const WCHAR *s, int len, unsigned int *ch)
{
	if (!len)
		return 0;
	if (s[0] >= 0xD800 && s[0] <= 0xDBFF && len > 1 && s[1] >= 0xDC00 && s[1] <= 0xDFFF)
	{
		*ch = 0x10000 + ((s[0] - 0xD800) << 10) + (s[1] - 0xDC00);
		return 2;
	}
	*ch = s[0];
	return 1;
}

int WINAPI IdnToAscii(DWORD flags, const WCHAR *src, int srclen, WCHAR *dst, int dstlen)
{
	static const WCHAR prefix[] = { 'x', 'n', '-', '-' };
	WCHAR norm[256], res[256];
	unsigned int ch, buffer[64];
	int i, len, start, end, out_label, out = 0, normlen;

	(void) flags;
	if (!src || srclen < -1 || dstlen < 0)
	{
		SetLastError(ERROR_INVALID_PARAMETER);
		return 0;
	}
	if (srclen == -1)
		srclen = lstrlenW(src) + 1;
	if (srclen > (int) (sizeof(norm) / sizeof(norm[0])))
	{
		SetLastError(ERROR_INVALID_NAME);
		return 0;
	}
	normlen = srclen;
	for (i = 0; i < srclen; i++)
		norm[i] = (src[i] >= 'A' && src[i] <= 'Z') ? (WCHAR) (src[i] + 32) : src[i];
	CharLowerBuffW(norm, normlen);

	for (start = 0; start < normlen; start = end + 1)
	{
		int n = 0x80, bias = 72, delta = 0, b = 0, h, buflen = 0;
		out_label = out;
		for (i = start; i < normlen; i += len)
		{
			if (!(len = get_utf16(norm + i, normlen - i, &ch)))
				break;
			if (!ch || ch == '.')
				break;
			if (ch < 0x80)
				b++;
			if (buflen >= 64)
				goto bad;
			buffer[buflen++] = ch;
		}
		end = i;
		if (b == end - start)
		{
			if (end < normlen)
				b++;
			if (out + b > 256)
				goto bad;
			memcpy(res + out, norm + start, b * sizeof(WCHAR));
			out += b;
			continue;
		}
		if (buflen >= 4 && buffer[2] == '-' && buffer[3] == '-')
			goto bad;
		if (out + 5 + b > 256)
			goto bad;
		memcpy(res + out, prefix, sizeof(prefix));
		out += 4;
		if (b)
		{
			for (i = start; i < end; i++)
				if (norm[i] < 0x80)
					res[out++] = norm[i];
			res[out++] = '-';
		}
		for (h = b; h < buflen; delta++, n++)
		{
			int m = 0x10ffff, q, k;
			for (i = 0; i < buflen; i++)
				if ((int) buffer[i] >= n && m > (int) buffer[i])
					m = buffer[i];
			delta += (m - n) * (h + 1);
			n = m;
			for (i = 0; i < buflen; i++)
			{
				if ((int) buffer[i] == n)
				{
					for (q = delta, k = BASE;; k += BASE)
					{
						int t = k <= bias ? TMIN : k >= bias + TMAX ? TMAX : k - bias;
						int disp = q < t ? q : t + (q - t) % (BASE - t);
						if (out + 1 > 256)
							goto bad;
						res[out++] = (WCHAR) (disp <= 25 ? 'a' + disp : '0' + disp - 26);
						if (q < t)
							break;
						q = (q - t) / (BASE - t);
					}
					delta /= (h == b ? DAMP : 2);
					delta += delta / (h + 1);
					for (k = 0; delta > ((BASE - TMIN) * TMAX) / 2; k += BASE)
						delta /= BASE - TMIN;
					bias = k + ((BASE - TMIN + 1) * delta) / (delta + SKEW);
					delta = 0;
					h++;
				}
				else if ((int) buffer[i] < n)
					delta++;
			}
		}
		if (out - out_label > 63)
			goto bad;
		if (end < normlen)
		{
			if (out + 1 > 256)
				goto bad;
			res[out++] = norm[end];
		}
	}
	if (dstlen)
	{
		if (out > dstlen)
		{
			SetLastError(ERROR_INSUFFICIENT_BUFFER);
			return 0;
		}
		memcpy(dst, res, out * sizeof(WCHAR));
	}
	return out;
bad:
	SetLastError(ERROR_INVALID_NAME);
	return 0;
}

BOOL WINAPI DllMain(HINSTANCE inst, DWORD reason, LPVOID reserved)
{
	(void) inst;
	(void) reason;
	(void) reserved;
	return TRUE;
}

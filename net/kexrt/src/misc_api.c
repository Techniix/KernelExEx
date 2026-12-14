/*
 *  KernelEx kexrt: smaller functions newer programs import (found by tools/appcheck.py
 *  on 7-Zip 26 and VLC 3.0.24, 2026-12): KERNEL32 debugger/geo/console/processor-group
 *  queries, the MSVCRT "secure" (_s) functions of Visual C++ 2005, IPHLPAPI
 *  GetAdaptersAddresses (IPv4, built on GetAdaptersInfo), NETAPI32 share enumeration
 *  (Windows 9x has no server API in netapi32) and WS2_32 WSASendMsg.
 *  Copyright (C) 2026, KernelEx contributors
 *  Licensed under the GNU General Public License version 2.
 */
#undef _WIN32_WINNT
#define _WIN32_WINNT 0x0600
#include <winsock2.h>
#include <ws2tcpip.h>
#include <windows.h>
#include <iphlpapi.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <stdarg.h>
#include <errno.h>
#include <io.h>
#include "kexrt.h"
#include "inet.h"

/* msvcrt through GetProcAddress: kexrt has no msvcrt import (kxcrt.c says why) */
FARPROC msvcrt_fn(const char *name);
#define MSVCRT(type, name) static type p_##name; if (!p_##name) p_##name = (type) (void *) msvcrt_fn(#name)
typedef int *(__cdecl *errno_t_fn)(void);
typedef int (__cdecl *vsnp_fn)(char *, size_t, const char *, va_list);
typedef FILE *(__cdecl *fopen_fn)(const char *, const char *);
typedef int (__cdecl *sopen_fn)(const char *, int, int, ...);
typedef size_t (__cdecl *wcstombs_fn)(char *, const wchar_t *, size_t);
typedef int (__cdecl *sscanf_fn)(const char *, const char *, ...);

static int errno_dummy;
static int *kx_errno(void)
{
	MSVCRT(errno_t_fn, _errno);
	return p__errno ? p__errno() : &errno_dummy;
}
#undef errno
#define errno (*kx_errno())

static int kx_vsnprintf(char *b, size_t n, const char *f, va_list ap)
{
	MSVCRT(vsnp_fn, _vsnprintf);
	return p__vsnprintf ? p__vsnprintf(b, n, f, ap) : -1;
}

static FILE *kx_fopen(const char *n, const char *m)
{
	MSVCRT(fopen_fn, fopen);
	return p_fopen ? p_fopen(n, m) : NULL;
}

static int kx_sopen(const char *n, int o, int sh, int pm)
{
	MSVCRT(sopen_fn, _sopen);
	return p__sopen ? p__sopen(n, o, sh, pm) : -1;
}

static size_t kx_wcstombs(char *d, const wchar_t *s, size_t n)
{
	MSVCRT(wcstombs_fn, wcstombs);
	return p_wcstombs ? p_wcstombs(d, s, n) : (size_t) -1;
}

static sscanf_fn kx_sscanf(void)
{
	MSVCRT(sscanf_fn, sscanf);
	return p_sscanf;
}

/* dotted IPv4 text to an address in network order; 0 if not an address */
static ULONG inet_addr_kx(const char *s)
{
	ULONG a = 0;
	return kx_pton4(s, (unsigned char *)&a) == 1 ? a : 0;
}

#ifndef _TRUNCATE
#define _TRUNCATE ((size_t)-1)
#endif

/* ---------------- KERNEL32 ---------------- */

BOOL WINAPI k_CheckRemoteDebuggerPresent(HANDLE process, PBOOL present)
{
	if (!present)
	{
		SetLastError(ERROR_INVALID_PARAMETER);
		return FALSE;
	}
	/* only the own process can be asked on 9x; another process: no debugger known */
	*present = (process == GetCurrentProcess() || process == (HANDLE)(LONG_PTR)-1)
	           ? IsDebuggerPresent() : FALSE;
	return TRUE;
}

typedef struct
{
	DWORD nFont;
	COORD dwFontSize;
} kx_console_font_info;

static BOOL get_console_font(HANDLE out, BOOL maximum, kx_console_font_info *info);


BOOL WINAPI k_GetCurrentConsoleFont(HANDLE out, BOOL maximum, void *pinfo)
{
	kx_console_font_info *info = pinfo;
	return get_console_font(out, maximum, info);
}

static BOOL get_console_font(HANDLE out, BOOL maximum, kx_console_font_info *info)
{
	CONSOLE_SCREEN_BUFFER_INFO sb;
	(void)maximum;
	if (!info || !GetConsoleScreenBufferInfo(out, &sb))
	{
		if (info)
			SetLastError(ERROR_INVALID_HANDLE);
		return FALSE;
	}
	info->nFont = 0;
	info->dwFontSize.X = 8;    /* the console's raster font in a window */
	info->dwFontSize.Y = 12;
	return TRUE;
}

/* Windows 9x has no geographical location setting: "not available", as Windows
 * reports for a user who never chose one */
LONG WINAPI k_GetUserGeoID(DWORD geoclass)
{
	(void)geoclass;
	return -1;  /* GEOID_NOT_AVAILABLE */
}

int WINAPI k_GetGeoInfoW(LONG id, DWORD type, LPWSTR data, int len, WORD lang)
{
	(void)id; (void)type; (void)data; (void)len; (void)lang;
	SetLastError(ERROR_INVALID_PARAMETER);
	return 0;
}

typedef struct
{
	ULONG_PTR Mask;
	WORD Group;
	WORD Reserved[3];
} kx_group_affinity;

BOOL WINAPI k_GetThreadGroupAffinity(HANDLE thread, void *pga)
{
	kx_group_affinity *ga = pga;
	(void)thread;
	if (!ga)
	{
		SetLastError(ERROR_INVALID_PARAMETER);
		return FALSE;
	}
	memset(ga, 0, sizeof(*ga));
	ga->Mask = 1;   /* one processor, group 0 */
	return TRUE;
}

/* GetVolumeNameForVolumeMountPoint (Windows 2000): the "\\?\Volume{GUID}\" name of the
 * volume mounted at a path. Argument rules after Wine's kernel32/volume.c (LGPL): the path
 * must end in a backslash (else ERROR_INVALID_NAME), a buffer under 50 characters is
 * ERROR_FILENAME_EXCED_RANGE, a path that is not a mount point is
 * ERROR_NOT_A_REPARSE_POINT. Windows 9x has no mount manager and no volume GUIDs, and its
 * only mount points are drive roots, so the GUID is made from the drive letter and the
 * volume's serial number: the same volume in the same drive always gets the same name, as
 * on NT. Tcl 8.6 (Python 3.4's tkinter) imports it. */
static BOOL vol_name(const char *root, char *out)
{
	static const char hex[] = "0123456789abcdef";
	DWORD serial = 0;
	char letter;
	UINT type;
	int i;
	if (!root[0] || root[1] != ':' || root[2] != '\\' || root[3])
	{
		SetLastError(ERROR_NOT_A_REPARSE_POINT);
		return FALSE;
	}
	letter = root[0] & ~0x20;
	type = GetDriveTypeA(root);
	if (letter < 'A' || letter > 'Z' || type == DRIVE_NO_ROOT_DIR || type == DRIVE_UNKNOWN
			|| type == DRIVE_REMOTE)
	{
		SetLastError(type == DRIVE_REMOTE ? ERROR_NOT_A_REPARSE_POINT : ERROR_FILE_NOT_FOUND);
		return FALSE;
	}
	if (!GetVolumeInformationA(root, NULL, 0, &serial, NULL, NULL, NULL, 0))
		serial = 0;	/* removable drive without a medium: NT still names the volume */
	/* {SSSSSSSS-4b45-5845-8000-0000000000LL}: serial, "KEXE", drive letter */
	memcpy(out, "\\\\?\\Volume{00000000-4b45-5845-8000-0000000000", 46);
	for (i = 0; i < 8; i++)
		out[11 + i] = hex[(serial >> (28 - 4 * i)) & 15];
	out[46] = hex[(letter >> 4) & 15];
	out[47] = hex[letter & 15];
	memcpy(out + 48, "}\\", 3);
	return TRUE;
}

BOOL WINAPI k_GetVolumeNameForVolumeMountPointA(LPCSTR path, LPSTR buf, DWORD len)
{
	char name[51];
	size_t n;
	if (!path || !buf)
	{
		SetLastError(ERROR_INVALID_PARAMETER);
		return FALSE;
	}
	n = strlen(path);
	if (!n || path[n - 1] != '\\')
	{
		SetLastError(ERROR_INVALID_NAME);
		return FALSE;
	}
	if (len < 50)
	{
		SetLastError(ERROR_FILENAME_EXCED_RANGE);
		return FALSE;
	}
	if (!vol_name(path, name))
		return FALSE;
	memcpy(buf, name, 51);
	return TRUE;
}

BOOL WINAPI k_GetVolumeNameForVolumeMountPointW(LPCWSTR path, LPWSTR buf, DWORD len)
{
	char a[MAX_PATH], name[51];
	if (!path || !buf)
	{
		SetLastError(ERROR_INVALID_PARAMETER);
		return FALSE;
	}
	if (!WideCharToMultiByte(CP_ACP, 0, path, -1, a, sizeof(a), NULL, NULL))
	{
		SetLastError(ERROR_FILENAME_EXCED_RANGE);
		return FALSE;
	}
	if (!k_GetVolumeNameForVolumeMountPointA(a, name, sizeof(name)))
		return FALSE;
	if (len < 50)
	{
		SetLastError(ERROR_FILENAME_EXCED_RANGE);
		return FALSE;
	}
	MultiByteToWideChar(CP_ACP, 0, name, -1, buf, (int) len);
	return TRUE;
}

/* ---------------- MSVCRT secure functions ---------------- */

static int __cdecl k__vsnprintf_s(char *buf, size_t size, size_t count, const char *fmt, va_list ap)
{
	size_t limit;
	int r;
	if (!buf || !size || !fmt)
	{
		errno = EINVAL;
		return -1;
	}
	limit = (count == _TRUNCATE || count >= size) ? size - 1 : count;
	r = kx_vsnprintf(buf, limit, fmt, ap);
	if (r >= 0 && (size_t)r <= limit)
	{
		buf[r] = 0;
		return r;
	}
	buf[limit] = 0;
	if (count == _TRUNCATE || count < size)
		return -1;   /* truncated as asked */
	buf[0] = 0;
	errno = ERANGE;
	return -1;
}

static int __cdecl k_fopen_s(FILE **pf, const char *name, const char *mode)
{
	if (!pf || !name || !mode)
		return EINVAL;
	*pf = kx_fopen(name, mode);
	return *pf ? 0 : errno;
}

static int __cdecl k__wsopen_s(int *pfh, const wchar_t *name, int oflag, int shflag, int pmode)
{
	char a[MAX_PATH];
	if (!pfh || !name)
		return EINVAL;
	*pfh = -1;
	/* the 9x msvcrt has no working wide-character file functions: go through the ANSI
	 * code page */
	if (!WideCharToMultiByte(CP_ACP, 0, name, -1, a, sizeof(a), NULL, NULL))
		return ENOENT;
	*pfh = kx_sopen(a, oflag, shflag, pmode);
	return *pfh == -1 ? errno : 0;
}

static char *__cdecl k_strtok_s(char *str, const char *delim, char **ctx)
{
	char *s, *e;
	if (!delim || !ctx || (!str && !*ctx))
	{
		errno = EINVAL;
		return NULL;
	}
	s = str ? str : *ctx;
	s += strspn(s, delim);
	if (!*s)
	{
		*ctx = s;
		return NULL;
	}
	e = s + strcspn(s, delim);
	if (*e)
		*e++ = 0;
	*ctx = e;
	return s;
}

static int __cdecl k_wcscpy_s(wchar_t *dst, size_t size, const wchar_t *src)
{
	size_t n;
	if (!dst || !size)
		return EINVAL;
	if (!src)
	{
		dst[0] = 0;
		return EINVAL;
	}
	n = wcslen(src);
	if (n >= size)
	{
		dst[0] = 0;
		return ERANGE;
	}
	memcpy(dst, src, (n + 1) * sizeof(wchar_t));
	return 0;
}

static int __cdecl k_wcscat_s(wchar_t *dst, size_t size, const wchar_t *src)
{
	size_t d, n;
	if (!dst || !size)
		return EINVAL;
	if (!src)
	{
		dst[0] = 0;
		return EINVAL;
	}
	for (d = 0; d < size && dst[d]; d++)
		;
	if (d == size)
	{
		dst[0] = 0;
		return EINVAL;   /* dst was not terminated */
	}
	n = wcslen(src);
	if (d + n >= size)
	{
		dst[0] = 0;
		return ERANGE;
	}
	memcpy(dst + d, src, (n + 1) * sizeof(wchar_t));
	return 0;
}

static int __cdecl k_wcstombs_s(size_t *ret, char *dst, size_t size, const wchar_t *src, size_t count)
{
	size_t full, limit, n;
	if (!src || (dst && !size) || (!dst && size))
		return EINVAL;
	full = kx_wcstombs(NULL, src, 0);
	if (full == (size_t)-1)
	{
		if (dst)
			dst[0] = 0;
		return EILSEQ;
	}
	if (!dst)
	{
		if (ret)
			*ret = full + 1;
		return 0;
	}
	limit = (count == _TRUNCATE || count > size - 1) ? size - 1 : count;
	if (count != _TRUNCATE && full > limit && count > size - 1)
	{
		dst[0] = 0;
		if (ret)
			*ret = 0;
		return ERANGE;
	}
	n = kx_wcstombs(dst, src, limit);
	if (n == (size_t)-1)
		n = 0;
	dst[n] = 0;
	if (ret)
		*ret = n + 1;
	return (count == _TRUNCATE && full > limit) ? 80 /* STRUNCATE */ : 0;
}

/* sscanf_s: like sscanf, but %s %c %[ (and %S %C) take a buffer size after the buffer.
 * The format is passed on unchanged; the sizes are dropped from the argument list
 * (up to 32 conversions). Field widths in the format still bound the copies. */
static int __cdecl k_sscanf_s(const char *buf, const char *fmt, ...)
{
	void *a[32];
	int n = 0;
	const char *p;
	va_list ap;
	va_start(ap, fmt);
	for (p = fmt; *p && n < 32; p++)
	{
		int sized;
		if (*p != '%')
			continue;
		p++;
		if (*p == '%')
			continue;
		if (*p == '*')
		{
			/* assignment suppressed: no argument */
			while (*p && !strchr("diouxXaeEfgGcCsSpn[", *p))
				p++;
			if (*p == '[')
				while (*p && *p != ']')
					p++;
			if (!*p)
				break;
			continue;
		}
		while (*p >= '0' && *p <= '9')
			p++;
		while (*p && strchr("hlLwI3264", *p))
			p++;
		if (!*p)
			break;
		sized = strchr("cCsS[", *p) != NULL;
		if (*p == '[')
		{
			p++;
			if (*p == '^')
				p++;
			if (*p == ']')
				p++;
			while (*p && *p != ']')
				p++;
			if (!*p)
				break;
		}
		a[n++] = va_arg(ap, void *);
		if (sized)
			(void)va_arg(ap, unsigned int);
	}
	va_end(ap);
	while (n < 32)
		a[n++] = NULL;
	if (!kx_sscanf())
		return -1;
	return kx_sscanf()(buf, fmt, a[0], a[1], a[2], a[3], a[4], a[5], a[6], a[7], a[8], a[9], a[10], a[11], a[12],
	              a[13], a[14], a[15], a[16], a[17], a[18], a[19], a[20], a[21], a[22], a[23], a[24], a[25],
	              a[26], a[27], a[28], a[29], a[30], a[31]);
}

/* ---------------- IPHLPAPI GetAdaptersAddresses (IPv4) ---------------- */

typedef DWORD (WINAPI *gai_fn)(PIP_ADAPTER_INFO, PULONG);
typedef DWORD (WINAPI *gnp_fn)(PFIXED_INFO, PULONG);

typedef struct
{
	BYTE *base;
	ULONG size, used;
} arena;

static void *take(arena *ar, ULONG n)
{
	void *p = NULL;
	ar->used = (ar->used + 7) & ~7u;
	if (ar->base && ar->used + n <= ar->size)
	{
		p = ar->base + ar->used;
		memset(p, 0, n);
	}
	ar->used += n;
	return p;
}

static ULONG mask_bits(const char *mask)
{
	ULONG m = inet_addr_kx(mask), bits = 0;
	m = ((m & 0xFF) << 24) | ((m & 0xFF00) << 8) | ((m >> 8) & 0xFF00) | (m >> 24);
	while (m & 0x80000000u)
	{
		bits++;
		m <<= 1;
	}
	return bits;
}

static SOCKADDR *sockaddr4(arena *ar, ULONG addr)
{
	struct sockaddr_in *s = take(ar, sizeof(*s));
	if (s)
	{
		s->sin_family = AF_INET;
		s->sin_addr.s_addr = addr;
	}
	return (SOCKADDR *)s;
}

static WCHAR *wstr(arena *ar, const char *a)
{
	int n = MultiByteToWideChar(CP_ACP, 0, a, -1, NULL, 0);
	WCHAR *w = take(ar, (n ? n : 1) * sizeof(WCHAR));
	if (w && n)
		MultiByteToWideChar(CP_ACP, 0, a, -1, w, n);
	return w;
}

static char *astr(arena *ar, const char *a)
{
	char *s = take(ar, strlen(a) + 1);
	if (s)
		strcpy(s, a);
	return s;
}

static void layout(arena *ar, IP_ADAPTER_INFO *ai, FIXED_INFO *fi, ULONG flags)
{
	IP_ADAPTER_ADDRESSES *prev = NULL, *aa;
	IP_ADAPTER_INFO *i;
	int loop;
	for (loop = 0; loop < 2; loop++)
		for (i = loop ? NULL : ai; loop ? !prev || prev->IfType != IF_TYPE_SOFTWARE_LOOPBACK : i != NULL;
		     i = loop ? NULL : i->Next)
		{
			IP_ADDR_STRING *ip;
			IP_ADAPTER_UNICAST_ADDRESS *lastu = NULL;
			aa = take(ar, sizeof(*aa));
			if (aa)
			{
				aa->Length = sizeof(*aa);
				aa->IfIndex = loop ? 1 : i->Index;
				aa->IfType = loop ? IF_TYPE_SOFTWARE_LOOPBACK : (i->Type ? i->Type : IF_TYPE_ETHERNET_CSMACD);
				aa->OperStatus = IfOperStatusUp;
				aa->Mtu = loop ? 0xFFFFFFFF : 1500;
				aa->Flags = 0x80 /* IPv4 enabled */ | (!loop && i->DhcpEnabled ? 4 : 0);
				aa->TransmitLinkSpeed = aa->ReceiveLinkSpeed = 100000000;
				aa->Luid.Info.IfType = aa->IfType;
				aa->Luid.Info.NetLuidIndex = aa->IfIndex;
				if (!loop)
				{
					aa->PhysicalAddressLength = i->AddressLength > 8 ? 8 : i->AddressLength;
					memcpy(aa->PhysicalAddress, i->Address, aa->PhysicalAddressLength);
				}
				if (prev)
					prev->Next = aa;
			}
			{
				/* NT names adapters by a GUID, which programs use as the adapter's key;
				 * 98 gives none: a stable one from the hardware address */
				char gname[48];
				const char *an = loop ? "{loopback}" : i->AdapterName;
				if (!loop && !an[0])
				{
					BYTE mac[6] = { 0 };
					memcpy(mac, i->Address, i->AddressLength < 6 ? i->AddressLength : 6);
					static const char hx[] = "0123456789ABCDEF";
					char *g = gname + 10;
					int k;
					memcpy(gname, "{4B455845-", 10);
					for (k = 12; k >= 0; k -= 4)
						*g++ = hx[(i->Index >> k) & 15];
					memcpy(g, "-0000-0000-", 11);
					g += 11;
					for (k = 0; k < 6; k++)
					{
						*g++ = hx[mac[k] >> 4];
						*g++ = hx[mac[k] & 15];
					}
					*g++ = '}';
					*g = 0;
					an = gname;
				}
				char *n = astr(ar, an);
				WCHAR *d = wstr(ar, loop ? "Software Loopback Interface 1" : i->Description);
				WCHAR *f = (flags & GAA_FLAG_SKIP_FRIENDLY_NAME) ? wstr(ar, "") :
				           wstr(ar, loop ? "Loopback Pseudo-Interface 1" : i->Description);
				WCHAR *s = wstr(ar, "");
				if (aa)
				{
					aa->AdapterName = n;
					aa->Description = d;
					aa->FriendlyName = f;
					aa->DnsSuffix = s;
				}
			}
			if (!(flags & GAA_FLAG_SKIP_UNICAST))
			{
				IP_ADDR_STRING lo = { NULL, { "127.0.0.1" }, { "255.0.0.0" }, 0 };
				for (ip = loop ? &lo : &i->IpAddressList; ip; ip = ip->Next)
				{
					ULONG addr = inet_addr_kx(ip->IpAddress.String);
					IP_ADAPTER_UNICAST_ADDRESS *u;
					SOCKADDR *sa;
					if (!addr || addr == INADDR_NONE)
						continue;
					u = take(ar, sizeof(*u));
					sa = sockaddr4(ar, addr);
					if (u)
					{
						u->Length = sizeof(*u);
						u->Address.lpSockaddr = sa;
						u->Address.iSockaddrLength = sizeof(struct sockaddr_in);
						u->PrefixOrigin = loop ? IpPrefixOriginWellKnown :
						                  (i->DhcpEnabled ? IpPrefixOriginDhcp : IpPrefixOriginManual);
						u->SuffixOrigin = loop ? IpSuffixOriginWellKnown :
						                  (i->DhcpEnabled ? IpSuffixOriginDhcp : IpSuffixOriginManual);
						u->DadState = IpDadStatePreferred;
						u->ValidLifetime = u->PreferredLifetime = u->LeaseLifetime = 0xFFFFFFFF;
						u->OnLinkPrefixLength = (UINT8)mask_bits(ip->IpMask.String);
						if (lastu)
							lastu->Next = u;
						else if (aa)
							aa->FirstUnicastAddress = u;
						lastu = u;
					}
				}
			}
			if (!loop && (flags & GAA_FLAG_INCLUDE_GATEWAYS))
			{
				IP_ADAPTER_GATEWAY_ADDRESS *lastg = NULL;
				for (ip = &i->GatewayList; ip; ip = ip->Next)
				{
					ULONG addr = inet_addr_kx(ip->IpAddress.String);
					IP_ADAPTER_GATEWAY_ADDRESS *g;
					SOCKADDR *sa;
					if (!addr || addr == INADDR_NONE)
						continue;
					g = take(ar, sizeof(*g));
					sa = sockaddr4(ar, addr);
					if (g)
					{
						g->Length = sizeof(*g);
						g->Address.lpSockaddr = sa;
						g->Address.iSockaddrLength = sizeof(struct sockaddr_in);
						if (lastg)
							lastg->Next = g;
						else if (aa)
							aa->FirstGatewayAddress = g;
						lastg = g;
					}
				}
			}
			if (!loop && fi && !(flags & GAA_FLAG_SKIP_DNS_SERVER))
			{
				IP_ADAPTER_DNS_SERVER_ADDRESS *lastd = NULL;
				for (ip = &fi->DnsServerList; ip; ip = ip->Next)
				{
					ULONG addr = inet_addr_kx(ip->IpAddress.String);
					IP_ADAPTER_DNS_SERVER_ADDRESS *d;
					SOCKADDR *sa;
					if (!addr || addr == INADDR_NONE)
						continue;
					d = take(ar, sizeof(*d));
					sa = sockaddr4(ar, addr);
					if (d)
					{
						d->Length = sizeof(*d);
						d->Address.lpSockaddr = sa;
						d->Address.iSockaddrLength = sizeof(struct sockaddr_in);
						if (lastd)
							lastd->Next = d;
						else if (aa)
							aa->FirstDnsServerAddress = d;
						lastd = d;
					}
				}
			}
			if (aa || !ar->base)
				prev = aa ? aa : (IP_ADAPTER_ADDRESSES *)1;  /* sizing pass: any non-NULL marks "one done" */
			if (loop)
				break;
		}
}

static ULONG WINAPI k_GetAdaptersAddresses(ULONG family, ULONG flags, PVOID reserved, IP_ADAPTER_ADDRESSES *out,
                                           PULONG size)
{
	static gai_fn gai;
	static gnp_fn gnp;
	IP_ADAPTER_INFO *ai = NULL;
	FIXED_INFO *fi = NULL;
	ULONG n = 0, r;
	arena ar;
	(void)reserved;
	if (!size)
		return ERROR_INVALID_PARAMETER;
	if (family != AF_UNSPEC && family != AF_INET)
		return family == AF_INET6 ? ERROR_NO_DATA : ERROR_INVALID_PARAMETER;
	if (!gai)
	{
		HMODULE m = LoadLibraryA("IPHLPAPI.DLL");
		if (m)
		{
			gnp = (gnp_fn)(void *)GetProcAddress(m, "GetNetworkParams");
			gai = (gai_fn)(void *)GetProcAddress(m, "GetAdaptersInfo");
		}
	}
	if (gai && gai(NULL, &n) == ERROR_BUFFER_OVERFLOW && n)
	{
		ai = HeapAlloc(GetProcessHeap(), 0, n);
		if (ai && gai(ai, &n) != NO_ERROR)
		{
			HeapFree(GetProcessHeap(), 0, ai);
			ai = NULL;
		}
	}
	n = 0;
	if (gnp && gnp(NULL, &n) == ERROR_BUFFER_OVERFLOW && n)
	{
		fi = HeapAlloc(GetProcessHeap(), 0, n);
		if (fi && gnp(fi, &n) != NO_ERROR)
		{
			HeapFree(GetProcessHeap(), 0, fi);
			fi = NULL;
		}
	}
	ar.base = NULL;
	ar.size = 0;
	ar.used = 0;
	layout(&ar, ai, fi, flags);
	if (!out || *size < ar.used)
	{
		*size = ar.used;
		r = ERROR_BUFFER_OVERFLOW;
	}
	else
	{
		ar.base = (BYTE *)out;
		ar.size = *size;
		ar.used = 0;
		layout(&ar, ai, fi, flags);
		r = NO_ERROR;
	}
	if (ai)
		HeapFree(GetProcessHeap(), 0, ai);
	if (fi)
		HeapFree(GetProcessHeap(), 0, fi);
	return r;
}

/* ---------------- NETAPI32 ---------------- */

/* Windows 9x's netapi32 is NetBIOS only; its file sharing has no enumeration API that
 * NT programs know. No shares can be listed: ERROR_NOT_SUPPORTED, as NT answers for a
 * server without the server service. */
static DWORD WINAPI k_NetShareEnum(LPWSTR server, DWORD level, LPBYTE *buf, DWORD prefmax, LPDWORD read,
                                   LPDWORD total, LPDWORD resume)
{
	(void)server; (void)level; (void)prefmax; (void)resume;
	if (buf)
		*buf = NULL;
	if (read)
		*read = 0;
	if (total)
		*total = 0;
	return ERROR_NOT_SUPPORTED;
}

static DWORD WINAPI k_NetApiBufferFree(LPVOID buf)
{
	if (buf)
		HeapFree(GetProcessHeap(), 0, buf);
	return 0;
}

/* ---------------- WS2_32 WSASendMsg ---------------- */

typedef int (WINAPI *wsasendto_fn)(SOCKET, LPWSABUF, DWORD, LPDWORD, DWORD, const struct sockaddr *, int,
                                   LPWSAOVERLAPPED, LPWSAOVERLAPPED_COMPLETION_ROUTINE);

/* WSASendTo with the message's buffers and address. Control data (such as IP_PKTINFO,
 * the source address to send from) has no Winsock 2 equivalent on 9x and is not
 * applied: the system picks the source address as for any send. */
int WINAPI k_WSASendMsg(SOCKET s, LPWSAMSG msg, DWORD flags, LPDWORD sent, LPWSAOVERLAPPED ov,
                               LPWSAOVERLAPPED_COMPLETION_ROUTINE done)
{
	static wsasendto_fn p;
	if (!p)
	{
		HMODULE m = LoadLibraryA("WS2_32.DLL");
		p = m ? (wsasendto_fn)(void *)GetProcAddress(m, "WSASendTo") : NULL;
	}
	if (!p || !msg)
	{
		SetLastError(!p ? WSAEOPNOTSUPP : WSAEFAULT);  /* WSAGetLastError reads the thread's last error */
		return SOCKET_ERROR;
	}
	return p(s, msg->lpBuffers, msg->dwBufferCount, sent, flags, msg->name, msg->name ? msg->namelen : 0, ov, done);
}

/* nt6_api.c */
DWORD WINAPI k_NetUserGetInfo_ex(LPCWSTR s, LPCWSTR u, DWORD l, LPBYTE *b);
DWORD WINAPI k_NetGetDCName_ex(LPCWSTR s, LPCWSTR d, LPBYTE *b);

/* ---------------- tables (sorted by strcmp) ---------------- */

const kexrt_api kexrt_msvcrt_apis[] = {
	{ "_vsnprintf_s", (unsigned long)k__vsnprintf_s },
	{ "_wsopen_s", (unsigned long)k__wsopen_s },
	{ "fopen_s", (unsigned long)k_fopen_s },
	{ "sscanf_s", (unsigned long)k_sscanf_s },
	{ "strtok_s", (unsigned long)k_strtok_s },
	{ "wcscat_s", (unsigned long)k_wcscat_s },
	{ "wcscpy_s", (unsigned long)k_wcscpy_s },
	{ "wcstombs_s", (unsigned long)k_wcstombs_s },
};
const int kexrt_msvcrt_count = sizeof(kexrt_msvcrt_apis) / sizeof(kexrt_msvcrt_apis[0]);

const kexrt_api kexrt_iphlpapi_apis[] = {
	{ "GetAdaptersAddresses", (unsigned long)k_GetAdaptersAddresses },
};
const int kexrt_iphlpapi_count = sizeof(kexrt_iphlpapi_apis) / sizeof(kexrt_iphlpapi_apis[0]);

const kexrt_api kexrt_netapi32_apis[] = {
	{ "NetApiBufferFree", (unsigned long)k_NetApiBufferFree },
	{ "NetGetDCName", (unsigned long)k_NetGetDCName_ex },
	{ "NetShareEnum", (unsigned long)k_NetShareEnum },
	{ "NetUserGetInfo", (unsigned long)k_NetUserGetInfo_ex },
};
const int kexrt_netapi32_count = sizeof(kexrt_netapi32_apis) / sizeof(kexrt_netapi32_apis[0]);


/* ---------------- SETUPAPI device-tree functions ---------------- */

/* Windows 2000 and later export CM_* from setupapi as well; on 98 they are only in
 * cfgmgr32.dll (which has them since 95): forward */
typedef DWORD (WINAPI *cm_locate_fn)(PDWORD, LPSTR, ULONG);
typedef DWORD (WINAPI *cm_parent_fn)(PDWORD, DWORD, ULONG);
typedef DWORD (WINAPI *cm_id_fn)(DWORD, LPSTR, ULONG, ULONG);

static FARPROC cfgmgr(const char *name)
{
	static HMODULE m;
	if (!m)
		m = LoadLibraryA("CFGMGR32.DLL");
	return m ? GetProcAddress(m, name) : NULL;
}

#define CR_FAILURE 0x13
#define CR_BUFFER_SMALL 0x1A

static DWORD WINAPI k_CM_Locate_DevNodeA(PDWORD dev, LPSTR id, ULONG flags)
{
	cm_locate_fn f = (cm_locate_fn) (void *) cfgmgr("CM_Locate_DevNodeA");
	return f ? f(dev, id, flags) : CR_FAILURE;
}

static DWORD WINAPI k_CM_Locate_DevNodeW(PDWORD dev, LPWSTR id, ULONG flags)
{
	char a[MAX_PATH];
	if (id && !WideCharToMultiByte(CP_ACP, 0, id, -1, a, sizeof(a), NULL, NULL))
		return CR_FAILURE;
	return k_CM_Locate_DevNodeA(dev, id ? a : NULL, flags);
}

static DWORD WINAPI k_CM_Get_Parent(PDWORD parent, DWORD dev, ULONG flags)
{
	cm_parent_fn f = (cm_parent_fn) (void *) cfgmgr("CM_Get_Parent");
	return f ? f(parent, dev, flags) : CR_FAILURE;
}

static DWORD WINAPI k_CM_Get_Device_IDA(DWORD dev, LPSTR buf, ULONG len, ULONG flags)
{
	cm_id_fn f = (cm_id_fn) (void *) cfgmgr("CM_Get_Device_IDA");
	return f ? f(dev, buf, len, flags) : CR_FAILURE;
}

static DWORD WINAPI k_CM_Get_Device_IDW(DWORD dev, LPWSTR buf, ULONG len, ULONG flags)
{
	char a[MAX_PATH];
	DWORD r = k_CM_Get_Device_IDA(dev, a, sizeof(a), flags);
	if (r)
		return r;
	if (!MultiByteToWideChar(CP_ACP, 0, a, -1, buf, (int) len))
		return CR_BUFFER_SMALL;
	return 0;
}

const kexrt_api kexrt_setupapi_apis[] = {
	{ "CM_Get_Device_IDA", (unsigned long)k_CM_Get_Device_IDA },
	{ "CM_Get_Device_IDW", (unsigned long)k_CM_Get_Device_IDW },
	{ "CM_Get_Parent", (unsigned long)k_CM_Get_Parent },
	{ "CM_Locate_DevNodeA", (unsigned long)k_CM_Locate_DevNodeA },
	{ "CM_Locate_DevNodeW", (unsigned long)k_CM_Locate_DevNodeW },
};
const int kexrt_setupapi_count = sizeof(kexrt_setupapi_apis) / sizeof(kexrt_setupapi_apis[0]);

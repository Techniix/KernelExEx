/*
 * dnsapi.dll for Windows 98/ME (KernelExEx): DnsQuery and friends.
 *
 * Windows 9x has no dnsapi.dll. Programs for Windows 2000 and later load it to look up
 * DNS records other than plain addresses (MX, SRV, TXT...) or a record's lifetime.
 * Firefox 68 / Mypal loads it when its resolver starts and stops resolving altogether
 * when it is missing: every page then failed as "Offline mode" (2026-12-14, docs/WIN98.md).
 *
 * This is a small stub resolver, as NT's DnsQuery behaves without its resolver cache:
 *  - the HOSTS file first (%windir%\HOSTS) for A records, unless DNS_QUERY_NO_HOSTS_FILE;
 *  - then the DNS servers 98 is configured with (iphlpapi GetNetworkParams, or the
 *    caller's server list in pExtra), over UDP, two tries per server, and over TCP when
 *    the answer comes back truncated;
 *  - every record of the answer section (a CNAME chain and its addresses, as Windows
 *    gives them), parsed for A, AAAA, NS, CNAME, PTR, MX, TXT, SRV and SOA; other types
 *    as DNS_NULL_DATA with their bytes;
 *  - names and strings in the caller's character set (_A: ANSI, _W: UTF-16, _UTF8).
 * Each record is one block from the process heap; DnsFree / DnsRecordListFree free them.
 *
 * Not done: the resolver cache (DnsFlushResolverCache has nothing to flush), DNSSEC,
 * secure dynamic update. Copyright (C) 2026, KernelEx contributors. GPLv2.
 */
#include <winsock.h>
#include <windows.h>
/* windns.h declares these as imports, with its own parameter types: out of the way */
#define DnsQuery_UTF8 hdr_DnsQuery_UTF8
#define DnsQuery_A hdr_DnsQuery_A
#define DnsQuery_W hdr_DnsQuery_W
#define DnsFree hdr_DnsFree
#define DnsRecordListFree hdr_DnsRecordListFree
#define DnsFlushResolverCache hdr_DnsFlushResolverCache
#define DnsNameCompare_A hdr_DnsNameCompare_A
#define DnsNameCompare_W hdr_DnsNameCompare_W
#define DnsValidateName_A hdr_DnsValidateName_A
#define DnsValidateName_UTF8 hdr_DnsValidateName_UTF8
#define DnsValidateName_W hdr_DnsValidateName_W
#define DnsQueryConfig hdr_DnsQueryConfig
#include <windns.h>
#undef DnsQuery_UTF8
#undef DnsQuery_A
#undef DnsQuery_W
#undef DnsFree
#undef DnsRecordListFree
#undef DnsFlushResolverCache
#undef DnsNameCompare_A
#undef DnsNameCompare_W
#undef DnsValidateName_A
#undef DnsValidateName_UTF8
#undef DnsValidateName_W
#undef DnsQueryConfig
#include <iphlpapi.h>

#define MAXSERVERS 4
#define WIRE_MAX 65535

typedef DWORD (WINAPI *gnp_fn)(PFIXED_INFO, PULONG);

static LONG wsa_up;
static LONG qid;

/* ---------------- small helpers ---------------- */

static void *xalloc(DWORD n)
{
	return HeapAlloc(GetProcessHeap(), HEAP_ZERO_MEMORY, n);
}

static int lower(int c)
{
	return c >= 'A' && c <= 'Z' ? c + 32 : c;
}

static BOOL same_name(const char *a, const char *b)
{
	int la = lstrlenA(a), lb = lstrlenA(b);
	if (la && a[la - 1] == '.')
		la--;
	if (lb && b[lb - 1] == '.')
		lb--;
	if (la != lb)
		return FALSE;
	while (la--)
		if (lower((BYTE) *a++) != lower((BYTE) *b++))
			return FALSE;
	return TRUE;
}

static int wsa_start(void)
{
	WSADATA d;
	if (wsa_up)
		return 1;
	if (WSAStartup(MAKEWORD(1, 1), &d))
		return 0;
	InterlockedExchange(&wsa_up, 1);
	return 1;
}

/* the configured DNS servers (network byte order); how many */
static int servers(DWORD *out)
{
	static gnp_fn gnp;
	BYTE buf[2048];
	ULONG n = sizeof(buf);
	IP_ADDR_STRING *s;
	int c = 0;
	if (!gnp)
	{
		HMODULE m = LoadLibraryA("IPHLPAPI.DLL");
		gnp = m ? (gnp_fn) GetProcAddress(m, "GetNetworkParams") : NULL;
	}
	if (gnp && gnp((PFIXED_INFO) buf, &n) == NO_ERROR)
		for (s = &((PFIXED_INFO) buf)->DnsServerList; s && c < MAXSERVERS; s = s->Next)
		{
			DWORD a = inet_addr(s->IpAddress.String);
			if (a != INADDR_NONE && a)
				out[c++] = a;
		}
	if (!c)   /* the TCP/IP settings in the registry */
	{
		HKEY k;
		char v[256];
		DWORD l = sizeof(v);
		if (!RegOpenKeyExA(HKEY_LOCAL_MACHINE, "System\\CurrentControlSet\\Services\\VxD\\MSTCP", 0, KEY_READ, &k))
		{
			if (!RegQueryValueExA(k, "NameServer", NULL, NULL, (BYTE *) v, &l))
			{
				char *p = v;
				v[sizeof(v) - 1] = 0;
				while (*p && c < MAXSERVERS)
				{
					char one[20];
					int i = 0;
					while (*p == ' ' || *p == ',')
						p++;
					while (*p && *p != ' ' && *p != ',' && i < 19)
						one[i++] = *p++;
					one[i] = 0;
					if (i && inet_addr(one) != INADDR_NONE)
						out[c++] = inet_addr(one);
				}
			}
			RegCloseKey(k);
		}
	}
	return c;
}

/* ---------------- the wire ---------------- */

static int build_query(BYTE *q, const char *name, WORD type, WORD id)
{
	int n = 12;
	const char *p = name;
	ZeroMemory(q, 12);
	q[0] = id >> 8;
	q[1] = (BYTE) id;
	q[2] = 0x01;   /* recursion desired */
	q[5] = 1;      /* one question */
	while (*p)
	{
		const char *dot = p;
		int l;
		while (*dot && *dot != '.')
			dot++;
		l = dot - p;
		if (l < 1 || l > 63 || n + l + 6 > 512)
			return 0;
		q[n++] = (BYTE) l;
		CopyMemory(q + n, p, l);
		n += l;
		p = *dot ? dot + 1 : dot;
	}
	q[n++] = 0;
	q[n++] = type >> 8;
	q[n++] = (BYTE) type;
	q[n++] = 0;
	q[n++] = 1;   /* IN */
	return n;
}

static int recv_full(SOCKET s, BYTE *b, int n)
{
	int got = 0;
	while (got < n)
	{
		int r = recv(s, (char *) b + got, n - got, 0);
		if (r <= 0)
			return 0;
		got += r;
	}
	return 1;
}

/* the answer to q from server; its length, 0 on no answer */
static int exchange(DWORD server, BYTE *q, int ql, BYTE *a, int amax)
{
	struct sockaddr_in to;
	SOCKET s;
	int tries, n = 0;
	ZeroMemory(&to, sizeof(to));
	to.sin_family = AF_INET;
	to.sin_port = htons(53);
	to.sin_addr.s_addr = server;
	s = socket(AF_INET, SOCK_DGRAM, 0);
	if (s == INVALID_SOCKET)
		return 0;
	for (tries = 0; tries < 2 && !n; tries++)
	{
		fd_set rd;
		struct timeval tv;
		DWORD t0 = GetTickCount();
		if (sendto(s, (char *) q, ql, 0, (struct sockaddr *) &to, sizeof(to)) != ql)
			break;
		for (;;)
		{
			DWORD left = 2000 - (GetTickCount() - t0);
			int r;
			if ((int) left <= 0)
				break;
			FD_ZERO(&rd);
			FD_SET(s, &rd);
			tv.tv_sec = left / 1000;
			tv.tv_usec = (left % 1000) * 1000;
			if (select(0, &rd, NULL, NULL, &tv) <= 0)
				break;
			r = recv(s, (char *) a, amax, 0);
			if (r >= 12 && a[0] == q[0] && a[1] == q[1] && (a[2] & 0x80))
			{
				n = r;
				break;
			}
		}
	}
	closesocket(s);
	if (n && (a[2] & 0x02))   /* truncated: again over TCP */
	{
		BYTE len[2];
		s = socket(AF_INET, SOCK_STREAM, 0);
		if (s != INVALID_SOCKET)
		{
			len[0] = ql >> 8;
			len[1] = (BYTE) ql;
			if (!connect(s, (struct sockaddr *) &to, sizeof(to)) && send(s, (char *) len, 2, 0) == 2 &&
					send(s, (char *) q, ql, 0) == ql && recv_full(s, len, 2))
			{
				int l = len[0] << 8 | len[1];
				if (l >= 12 && l <= amax && recv_full(s, a, l))
					n = l;
			}
			closesocket(s);
		}
	}
	return n;
}

/* a (compressed) name at *pos of the message, as dotted text; FALSE if malformed */
static BOOL read_name(const BYTE *m, int ml, int *pos, char *out, int outmax)
{
	int p = *pos, o = 0, jumps = 0;
	BOOL jumped = FALSE;
	for (;;)
	{
		int l;
		if (p >= ml)
			return FALSE;
		l = m[p];
		if ((l & 0xC0) == 0xC0)
		{
			if (p + 1 >= ml || ++jumps > 32)
				return FALSE;
			if (!jumped)
				*pos = p + 2;
			jumped = TRUE;
			p = (l & 0x3F) << 8 | m[p + 1];
			continue;
		}
		if (l & 0xC0)
			return FALSE;
		p++;
		if (!l)
			break;
		if (p + l > ml || o + l + 2 > outmax)
			return FALSE;
		if (o)
			out[o++] = '.';
		CopyMemory(out + o, m + p, l);
		o += l;
		p += l;
	}
	out[o] = 0;
	if (!jumped)
		*pos = p;
	return TRUE;
}

/* ---------------- records in the caller's character set ---------------- */

typedef struct
{
	DNS_CHARSET cs;
	BYTE *at, *end;   /* string space after the record's fixed part */
} BUILD;

static DWORD str_size(DNS_CHARSET cs, const char *s)
{
	if (cs == DnsCharSetUnicode)
		return MultiByteToWideChar(CP_UTF8, 0, s, -1, NULL, 0) * 2 + 2;
	return lstrlenA(s) + 1;
}

static void *put_str(BUILD *b, const char *s)
{
	void *r = b->at;
	if (b->cs == DnsCharSetUnicode)
	{
		int n = MultiByteToWideChar(CP_UTF8, 0, s, -1, (WCHAR *) b->at, (b->end - b->at) / 2);
		if (!n)   /* 98 may lack CP_UTF8 for MultiByteToWideChar: names are ASCII anyway */
			n = MultiByteToWideChar(CP_ACP, 0, s, -1, (WCHAR *) b->at, (b->end - b->at) / 2);
		b->at += n * 2;
	}
	else
	{
		lstrcpyA((char *) b->at, s);
		b->at += lstrlenA(s) + 1;
	}
	return r;
}

/* one record from an answer RR; NULL if it cannot be read */
static PDNS_RECORDA make_record(DNS_CHARSET cs, const char *owner, WORD type, DWORD ttl, const BYTE *m, int ml,
	int rd, int rdl)
{
	char n1[256], n2[256];
	const char *txt[64];
	int ntxt = 0, p, i;
	DWORD fixed, strings = str_size(cs, owner), datalen;
	PDNS_RECORDA r;
	BUILD b;

	n1[0] = n2[0] = 0;
	switch (type)
	{
	case DNS_TYPE_A:
		if (rdl != 4)
			return NULL;
		datalen = sizeof(DNS_A_DATA);
		break;
	case DNS_TYPE_AAAA:
		if (rdl != 16)
			return NULL;
		datalen = sizeof(DNS_AAAA_DATA);
		break;
	case DNS_TYPE_NS:
	case DNS_TYPE_CNAME:
	case DNS_TYPE_PTR:
		p = rd;
		if (!read_name(m, ml, &p, n1, sizeof(n1)))
			return NULL;
		strings += str_size(cs, n1);
		datalen = sizeof(DNS_PTR_DATAA);
		break;
	case DNS_TYPE_MX:
		p = rd + 2;
		if (rdl < 3 || !read_name(m, ml, &p, n1, sizeof(n1)))
			return NULL;
		strings += str_size(cs, n1);
		datalen = sizeof(DNS_MX_DATAA);
		break;
	case DNS_TYPE_SRV:
		p = rd + 6;
		if (rdl < 7 || !read_name(m, ml, &p, n1, sizeof(n1)))
			return NULL;
		strings += str_size(cs, n1);
		datalen = sizeof(DNS_SRV_DATAA);
		break;
	case DNS_TYPE_SOA:
		p = rd;
		if (!read_name(m, ml, &p, n1, sizeof(n1)) || !read_name(m, ml, &p, n2, sizeof(n2)) || p + 20 > rd + rdl)
			return NULL;
		strings += str_size(cs, n1) + str_size(cs, n2);
		datalen = sizeof(DNS_SOA_DATAA);
		break;
	case DNS_TYPE_TEXT:
		/* character-strings, each a length byte: copied out as text */
		for (p = rd; p < rd + rdl && ntxt < 64; p += 1 + m[p])
		{
			if (p + 1 + m[p] > rd + rdl)
				return NULL;
			strings += (cs == DnsCharSetUnicode ? 2 : 1) * (m[p] + 1) + 2;
			txt[ntxt++] = (const char *) m + p;
		}
		datalen = FIELD_OFFSET(DNS_TXT_DATAA, pStringArray) + (ntxt ? ntxt : 1) * sizeof(char *);
		break;
	default:
		datalen = DNS_NULL_RECORD_LENGTH(rdl);
		break;
	}
	fixed = FIELD_OFFSET(DNS_RECORDA, Data) + (datalen > sizeof(r->Data) ? datalen : sizeof(r->Data));
	fixed = (fixed + 7) & ~7;
	r = (PDNS_RECORDA) xalloc(fixed + strings + 16);
	if (!r)
		return NULL;
	b.cs = cs;
	b.at = (BYTE *) r + fixed;
	b.end = b.at + strings + 16;
	r->pName = (char *) put_str(&b, owner);
	r->wType = type;
	r->wDataLength = (WORD) datalen;
	r->Flags.S.Section = DnsSectionAnswer;
	r->Flags.S.CharSet = cs;
	r->dwTtl = ttl;
	switch (type)
	{
	case DNS_TYPE_A:
		CopyMemory(&r->Data.A.IpAddress, m + rd, 4);
		break;
	case DNS_TYPE_AAAA:
		CopyMemory(&r->Data.AAAA.Ip6Address, m + rd, 16);
		break;
	case DNS_TYPE_NS:
	case DNS_TYPE_CNAME:
	case DNS_TYPE_PTR:
		r->Data.PTR.pNameHost = (char *) put_str(&b, n1);
		break;
	case DNS_TYPE_MX:
		r->Data.MX.wPreference = m[rd] << 8 | m[rd + 1];
		r->Data.MX.pNameExchange = (char *) put_str(&b, n1);
		break;
	case DNS_TYPE_SRV:
		r->Data.SRV.wPriority = m[rd] << 8 | m[rd + 1];
		r->Data.SRV.wWeight = m[rd + 2] << 8 | m[rd + 3];
		r->Data.SRV.wPort = m[rd + 4] << 8 | m[rd + 5];
		r->Data.SRV.pNameTarget = (char *) put_str(&b, n1);
		break;
	case DNS_TYPE_SOA:
	{
		const BYTE *s = m + p;
		r->Data.SOA.pNamePrimaryServer = (char *) put_str(&b, n1);
		r->Data.SOA.pNameAdministrator = (char *) put_str(&b, n2);
		r->Data.SOA.dwSerialNo = (DWORD) s[0] << 24 | s[1] << 16 | s[2] << 8 | s[3];
		r->Data.SOA.dwRefresh = (DWORD) s[4] << 24 | s[5] << 16 | s[6] << 8 | s[7];
		r->Data.SOA.dwRetry = (DWORD) s[8] << 24 | s[9] << 16 | s[10] << 8 | s[11];
		r->Data.SOA.dwExpire = (DWORD) s[12] << 24 | s[13] << 16 | s[14] << 8 | s[15];
		r->Data.SOA.dwDefaultTtl = (DWORD) s[16] << 24 | s[17] << 16 | s[18] << 8 | s[19];
		break;
	}
	case DNS_TYPE_TEXT:
		r->Data.TXT.dwStringCount = ntxt;
		for (i = 0; i < ntxt; i++)
		{
			char one[256];
			CopyMemory(one, txt[i] + 1, (BYTE) txt[i][0]);
			one[(BYTE) txt[i][0]] = 0;
			r->Data.TXT.pStringArray[i] = (char *) put_str(&b, one);
		}
		break;
	default:
		r->Data.Null.dwByteCount = rdl;
		CopyMemory(r->Data.Null.Data, m + rd, rdl);
		break;
	}
	return r;
}

static void free_list(PDNS_RECORDA r)
{
	while (r)
	{
		PDNS_RECORDA n = r->pNext;
		HeapFree(GetProcessHeap(), 0, r);
		r = n;
	}
}

/* HOSTS (%windir%\HOSTS): the address for name, 0 if none */
static DWORD hosts_lookup(const char *name)
{
	char path[MAX_PATH], *buf, *p;
	HANDLE f;
	DWORD n, size, found = 0;
	GetWindowsDirectoryA(path, MAX_PATH - 8);
	lstrcatA(path, "\\HOSTS");
	f = CreateFileA(path, GENERIC_READ, FILE_SHARE_READ, NULL, OPEN_EXISTING, 0, NULL);
	if (f == INVALID_HANDLE_VALUE)
		return 0;
	size = GetFileSize(f, NULL);
	buf = size < 1 << 20 ? (char *) xalloc(size + 1) : NULL;
	if (!buf || !ReadFile(f, buf, size, &n, NULL))
		n = 0;
	CloseHandle(f);
	if (!buf)
		return 0;
	buf[n] = 0;
	for (p = buf; *p && !found;)
	{
		char *line = p, addr[64], one[256];
		int i;
		DWORD a;
		while (*p && *p != '\n')
			p++;
		if (*p)
			*p++ = 0;
		while (*line == ' ' || *line == '\t')
			line++;
		if (*line == '#' || !*line)
			continue;
		for (i = 0; *line && *line != ' ' && *line != '\t' && i < 63; i++)
			addr[i] = *line++;
		addr[i] = 0;
		a = inet_addr(addr);
		if (a == INADDR_NONE)
			continue;
		for (;;)
		{
			while (*line == ' ' || *line == '\t')
				line++;
			if (!*line || *line == '#' || *line == '\r')
				break;
			for (i = 0; *line && *line != ' ' && *line != '\t' && *line != '\r' && *line != '#' && i < 255; i++)
				one[i] = *line++;
			one[i] = 0;
			if (same_name(one, name))
			{
				found = a;
				break;
			}
		}
	}
	HeapFree(GetProcessHeap(), 0, buf);
	return found;
}

/* the query, names in UTF-8/ASCII; records built in charset cs */
static DNS_STATUS query(const char *name, WORD type, DWORD options, PIP4_ARRAY extra, PDNS_RECORDA *results,
	DNS_CHARSET cs)
{
	BYTE q[512], *a;
	DWORD srv[MAXSERVERS];
	int ns, i, ql, al = 0, pos, an, qd;
	DNS_STATUS st = ERROR_TIMEOUT;
	PDNS_RECORDA first = NULL, *tail = &first;
	char owner[256];
	WORD id;

	if (!results)
		return ERROR_INVALID_PARAMETER;
	*results = NULL;
	if (!name || !*name || lstrlenA(name) > 253)
		return DNS_ERROR_INVALID_NAME;

	if ((type == DNS_TYPE_A) && !(options & DNS_QUERY_NO_HOSTS_FILE))
	{
		DWORD h = hosts_lookup(name);
		if (h)
		{
			BYTE ip[4];
			CopyMemory(ip, &h, 4);
			*results = make_record(cs, name, DNS_TYPE_A, 86400, ip, 4, 0, 4);
			return *results ? ERROR_SUCCESS : ERROR_NOT_ENOUGH_MEMORY;
		}
	}
	if (options & (DNS_QUERY_NO_WIRE_QUERY | DNS_QUERY_CACHE_ONLY))
		return DNS_INFO_NO_RECORDS;
	if (!wsa_start())
		return WSANOTINITIALISED;
	if (extra && extra->AddrCount)
	{
		for (ns = 0; ns < (int) extra->AddrCount && ns < MAXSERVERS; ns++)
			srv[ns] = extra->AddrArray[ns];
	}
	else
		ns = servers(srv);
	if (!ns)
		return DNS_ERROR_NO_DNS_SERVERS;
	id = (WORD) (InterlockedIncrement(&qid) + GetTickCount());
	ql = build_query(q, name[lstrlenA(name) - 1] == '.' ? name : name, type, id);
	if (!ql)
		return DNS_ERROR_INVALID_NAME;
	a = (BYTE *) xalloc(WIRE_MAX);
	if (!a)
		return ERROR_NOT_ENOUGH_MEMORY;
	for (i = 0; i < ns && !al; i++)
		al = exchange(srv[i], q, ql, a, WIRE_MAX);
	if (!al)
	{
		HeapFree(GetProcessHeap(), 0, a);
		return ERROR_TIMEOUT;
	}
	switch (a[3] & 0x0F)
	{
	case 0: st = ERROR_SUCCESS; break;
	case 1: st = DNS_ERROR_RCODE_FORMAT_ERROR; break;
	case 2: st = DNS_ERROR_RCODE_SERVER_FAILURE; break;
	case 3: st = DNS_ERROR_RCODE_NAME_ERROR; break;
	case 4: st = DNS_ERROR_RCODE_NOT_IMPLEMENTED; break;
	case 5: st = DNS_ERROR_RCODE_REFUSED; break;
	default: st = DNS_ERROR_RCODE; break;
	}
	if (st == ERROR_SUCCESS)
	{
		qd = a[4] << 8 | a[5];
		an = a[6] << 8 | a[7];
		pos = 12;
		for (i = 0; i < qd; i++)   /* skip the question */
		{
			if (!read_name(a, al, &pos, owner, sizeof(owner)) || pos + 4 > al)
			{
				st = DNS_ERROR_BAD_PACKET;
				break;
			}
			pos += 4;
		}
		for (i = 0; i < an && st == ERROR_SUCCESS; i++)
		{
			WORD t, cls, rdl;
			DWORD ttl;
			PDNS_RECORDA r;
			if (!read_name(a, al, &pos, owner, sizeof(owner)) || pos + 10 > al)
			{
				st = DNS_ERROR_BAD_PACKET;
				break;
			}
			t = a[pos] << 8 | a[pos + 1];
			cls = a[pos + 2] << 8 | a[pos + 3];
			ttl = (DWORD) a[pos + 4] << 24 | a[pos + 5] << 16 | a[pos + 6] << 8 | a[pos + 7];
			rdl = a[pos + 8] << 8 | a[pos + 9];
			pos += 10;
			if (pos + rdl > al)
			{
				st = DNS_ERROR_BAD_PACKET;
				break;
			}
			if (cls == 1)
			{
				r = make_record(cs, owner, t, ttl, a, al, pos, rdl);
				if (r)
				{
					*tail = r;
					tail = &r->pNext;
				}
			}
			pos += rdl;
		}
		if (st == ERROR_SUCCESS)
		{
			/* NT: no record of the asked type (only a CNAME chain, or nothing) */
			PDNS_RECORDA r;
			BOOL has = FALSE;
			for (r = first; r; r = r->pNext)
				has |= r->wType == type || type == DNS_TYPE_ALL;
			if (!has)
				st = DNS_INFO_NO_RECORDS;
		}
	}
	HeapFree(GetProcessHeap(), 0, a);
	if (st != ERROR_SUCCESS)
	{
		free_list(first);
		return st;
	}
	*results = first;
	return ERROR_SUCCESS;
}

/* ---------------- exports ---------------- */

DNS_STATUS WINAPI DnsQuery_UTF8(PCSTR name, WORD type, DWORD options, PVOID extra, PDNS_RECORD *results,
	PVOID *reserved)
{
	(void) reserved;
	return query(name, type, options, (PIP4_ARRAY) extra, (PDNS_RECORDA *) results, DnsCharSetUtf8);
}

DNS_STATUS WINAPI DnsQuery_A(PCSTR name, WORD type, DWORD options, PVOID extra, PDNS_RECORD *results,
	PVOID *reserved)
{
	(void) reserved;
	return query(name, type, options, (PIP4_ARRAY) extra, (PDNS_RECORDA *) results, DnsCharSetAnsi);
}

DNS_STATUS WINAPI DnsQuery_W(PCWSTR name, WORD type, DWORD options, PVOID extra, PDNS_RECORD *results,
	PVOID *reserved)
{
	char a[256];
	(void) reserved;
	if (!name || !WideCharToMultiByte(CP_ACP, 0, name, -1, a, sizeof(a), NULL, NULL))
		return DNS_ERROR_INVALID_NAME;
	return query(a, type, options, (PIP4_ARRAY) extra, (PDNS_RECORDA *) results, DnsCharSetUnicode);
}

VOID WINAPI DnsFree(PVOID data, DNS_FREE_TYPE how)
{
	if (!data)
		return;
	if (how == DnsFreeRecordList)
		free_list((PDNS_RECORDA) data);
	else
		HeapFree(GetProcessHeap(), 0, data);
}

VOID WINAPI DnsRecordListFree(PDNS_RECORD list, DNS_FREE_TYPE how)
{
	(void) how;
	free_list((PDNS_RECORDA) list);
}

BOOL WINAPI DnsFlushResolverCache(void)
{
	return TRUE;   /* no cache kept */
}

BOOL WINAPI DnsNameCompare_A(PCSTR a, PCSTR b)
{
	return a && b && same_name(a, b);
}

BOOL WINAPI DnsNameCompare_W(PCWSTR a, PCWSTR b)
{
	char x[256], y[256];
	if (!a || !b || !WideCharToMultiByte(CP_ACP, 0, a, -1, x, sizeof(x), NULL, NULL) ||
			!WideCharToMultiByte(CP_ACP, 0, b, -1, y, sizeof(y), NULL, NULL))
		return FALSE;
	return same_name(x, y);
}

static DNS_STATUS validate(const char *n)
{
	int label = 0, total = 0;
	if (!n || !*n)
		return DNS_ERROR_INVALID_NAME;
	for (; *n; n++, total++)
	{
		if (*n == '.')
		{
			if (!label)
				return DNS_ERROR_INVALID_NAME;
			label = 0;
			continue;
		}
		if (++label > 63)
			return DNS_ERROR_INVALID_NAME;
		if (!((*n >= 'a' && *n <= 'z') || (*n >= 'A' && *n <= 'Z') || (*n >= '0' && *n <= '9') || *n == '-' ||
				*n == '_' || (BYTE) *n >= 0x80))
			return DNS_ERROR_INVALID_NAME_CHAR;
	}
	return total > 255 ? DNS_ERROR_INVALID_NAME : ERROR_SUCCESS;
}

DNS_STATUS WINAPI DnsValidateName_A(PCSTR name, DNS_NAME_FORMAT format)
{
	(void) format;
	return validate(name);
}

DNS_STATUS WINAPI DnsValidateName_UTF8(PCSTR name, DNS_NAME_FORMAT format)
{
	(void) format;
	return validate(name);
}

DNS_STATUS WINAPI DnsValidateName_W(PCWSTR name, DNS_NAME_FORMAT format)
{
	char a[512];
	(void) format;
	if (!name || !WideCharToMultiByte(CP_ACP, 0, name, -1, a, sizeof(a), NULL, NULL))
		return DNS_ERROR_INVALID_NAME;
	return validate(a);
}

/* DnsConfigDnsServerList: the servers as an IP4_ARRAY; others not kept on 9x */
DNS_STATUS WINAPI DnsQueryConfig(DNS_CONFIG_TYPE config, DWORD flag, PCWSTR adapter, PVOID reserved, PVOID buffer,
	PDWORD len)
{
	DWORD srv[MAXSERVERS], need;
	int n, i;
	(void) adapter;
	(void) reserved;
	if (!len)
		return ERROR_INVALID_PARAMETER;
	if (config != DnsConfigDnsServerList)
		return DNS_ERROR_NO_DNS_SERVERS;
	n = servers(srv);
	if (!n)
		return DNS_ERROR_NO_DNS_SERVERS;
	need = sizeof(IP4_ARRAY) + (n - 1) * sizeof(IP4_ADDRESS);
	if (flag & DNS_CONFIG_FLAG_ALLOC)
	{
		PIP4_ARRAY r = (PIP4_ARRAY) LocalAlloc(LPTR, need);
		if (!r)
			return ERROR_NOT_ENOUGH_MEMORY;
		*(PIP4_ARRAY *) buffer = r;
		buffer = r;
	}
	else if (!buffer || *len < need)
	{
		*len = need;
		return ERROR_MORE_DATA;
	}
	((PIP4_ARRAY) buffer)->AddrCount = n;
	for (i = 0; i < n; i++)
		((PIP4_ARRAY) buffer)->AddrArray[i] = srv[i];
	*len = need;
	return ERROR_SUCCESS;
}

BOOL WINAPI DllMain(HINSTANCE inst, DWORD reason, LPVOID reserved)
{
	(void) reserved;
	if (reason == DLL_PROCESS_ATTACH)
		DisableThreadLibraryCalls(inst);
	return TRUE;
}

/*
 * dnsprobe.exe: KernelExEx's dnsapi.dll (net/dnsapi) on Windows 9x, loaded by name as
 * programs load it (Firefox 68: LoadLibraryA("Dnsapi.dll"), DnsQuery_A, DnsFree).
 * Needs the guest's DNS server (QEMU's 10.0.2.3) and kextest.lan in its HOSTS file.
 * Output: C:\DNSPROBE.TXT, PASS/FAIL lines. GPLv2.
 */
#include <winsock.h>
#include <windows.h>
#include <windns.h>

typedef DNS_STATUS (WINAPI *qa_t)(PCSTR, WORD, DWORD, PVOID, PDNS_RECORDA *, PVOID *);
typedef DNS_STATUS (WINAPI *qw_t)(PCWSTR, WORD, DWORD, PVOID, PDNS_RECORDW *, PVOID *);
typedef VOID (WINAPI *free_t)(PVOID, DNS_FREE_TYPE);

static HANDLE out;
static int fails;

static void put(const char *fmt, ...)
{
	char b[512];
	DWORD w;
	va_list ap;
	va_start(ap, fmt);
	wvsprintfA(b, fmt, ap);
	va_end(ap);
	WriteFile(out, b, lstrlenA(b), &w, NULL);
}

static void check(BOOL ok, const char *what, DWORD a)
{
	put("%s %s (%lu)\r\n", ok ? "PASS" : "FAIL", what, a);
	if (!ok)
		fails++;
}

static qa_t qa;
static qw_t qw;
static free_t df;

/* how many records of type t the answer has; the first one in *first */
static int count(PDNS_RECORDA r, WORD t, PDNS_RECORDA *first)
{
	int n = 0;
	*first = NULL;
	for (; r; r = r->pNext)
	{
		put("    %s type %u ttl %lu\r\n", r->pName, r->wType, r->dwTtl);
		if (r->wType == t && !n++)
			*first = r;
	}
	return n;
}

void entrypoint(void)
{
	HMODULE m;
	PDNS_RECORDA r, f;
	DNS_STATUS st;
	out = CreateFileA("C:\\DNSPROBE.TXT", GENERIC_WRITE, FILE_SHARE_READ, NULL, CREATE_ALWAYS, 0, NULL);
	m = LoadLibraryA("Dnsapi.dll");
	qa = m ? (qa_t) GetProcAddress(m, "DnsQuery_A") : NULL;
	qw = m ? (qw_t) GetProcAddress(m, "DnsQuery_W") : NULL;
	df = m ? (free_t) GetProcAddress(m, "DnsFree") : NULL;
	check(qa && qw && df, "Dnsapi.dll loads with DnsQuery_A, DnsQuery_W, DnsFree", (DWORD) m);
	if (!qa || !qw || !df)
		ExitProcess(1);

	st = qa("kextest.lan", DNS_TYPE_A, DNS_QUERY_STANDARD, NULL, &r, NULL);
	check(!st && count(r, DNS_TYPE_A, &f) == 1 && f->Data.A.IpAddress == inet_addr("10.0.2.2"),
		"kextest.lan from the HOSTS file is 10.0.2.2", st);
	if (!st)
		df(r, DnsFreeRecordList);

	st = qa("example.com", DNS_TYPE_A, DNS_QUERY_STANDARD, NULL, &r, NULL);
	check(!st && count(r, DNS_TYPE_A, &f) >= 1 && f->dwTtl > 0, "example.com A over the network, with a TTL", st);
	if (!st)
		df(r, DnsFreeRecordList);

	st = qa("example.com", DNS_TYPE_AAAA, DNS_QUERY_STANDARD, NULL, &r, NULL);
	put("info: example.com AAAA from the network: status %lu, %d record(s)\r\n", st,
		st ? 0 : count(r, DNS_TYPE_AAAA, &f));
	if (!st)
		df(r, DnsFreeRecordList);

	st = qa("www.github.com", DNS_TYPE_A, DNS_QUERY_STANDARD, NULL, &r, NULL);
	check(!st && count(r, DNS_TYPE_CNAME, &f) >= 1 && f->Data.CNAME.pNameHost[0], "www.github.com: CNAME then A",
		st);
	if (!st)
		df(r, DnsFreeRecordList);

	st = qa("gmail.com", DNS_TYPE_MX, DNS_QUERY_STANDARD, NULL, &r, NULL);
	put("info: gmail.com MX from the network: status %lu, %d record(s)\r\n", st, st ? 0 : count(r, DNS_TYPE_MX, &f));
	if (!st)
		df(r, DnsFreeRecordList);

	st = qa("example.com", DNS_TYPE_TEXT, DNS_QUERY_STANDARD, NULL, &r, NULL);
	put("info: example.com TXT from the network: status %lu, %d record(s)\r\n", st,
		st ? 0 : count(r, DNS_TYPE_TEXT, &f));
	if (!st)
		df(r, DnsFreeRecordList);

	st = qa("no-such-name.kernelexex.invalid", DNS_TYPE_A, DNS_QUERY_STANDARD, NULL, &r, NULL);
	check(st == DNS_ERROR_RCODE_NAME_ERROR, "a name that does not exist: DNS_ERROR_RCODE_NAME_ERROR", st);

	{
		PDNS_RECORDW w;
		st = qw(L"example.com", DNS_TYPE_A, DNS_QUERY_STANDARD, NULL, &w, NULL);
		check(!st && w && w->pName && w->pName[0] == L'e' && w->wType == DNS_TYPE_A,
			"DnsQuery_W: wide names", st);
		if (!st)
			df(w, DnsFreeRecordList);
	}
	/* every record type, from tests/net/dnsserver.py on the host (10.0.2.2) */
	{
		IP4_ARRAY srv;
		srv.AddrCount = 1;
		srv.AddrArray[0] = inet_addr("10.0.2.2");
		st = qa("kextest.lan", DNS_TYPE_AAAA, DNS_QUERY_NO_HOSTS_FILE, &srv, &r, NULL);
		check(!st && count(r, DNS_TYPE_AAAA, &f) == 1 && f->Data.AAAA.Ip6Address.IP6Byte[0] == 0x20 &&
			f->Data.AAAA.Ip6Address.IP6Byte[15] == 0x42, "AAAA 2001:db8::42 (test server)", st);
		if (!st)
			df(r, DnsFreeRecordList);
		st = qa("kextest.lan", DNS_TYPE_MX, 0, &srv, &r, NULL);
		check(!st && count(r, DNS_TYPE_MX, &f) == 1 && f->Data.MX.wPreference == 10 &&
			!lstrcmpA(f->Data.MX.pNameExchange, "mail.kextest.lan"), "MX 10 mail.kextest.lan", st);
		if (!st)
			df(r, DnsFreeRecordList);
		st = qa("kextest.lan", DNS_TYPE_TEXT, 0, &srv, &r, NULL);
		check(!st && count(r, DNS_TYPE_TEXT, &f) == 1 && f->Data.TXT.dwStringCount == 2 &&
			!lstrcmpA(f->Data.TXT.pStringArray[0], "v=kex1") && !lstrcmpA(f->Data.TXT.pStringArray[1], "second string"),
			"TXT with two strings", st);
		if (!st)
			df(r, DnsFreeRecordList);
		st = qa("_sip._tcp.kextest.lan", DNS_TYPE_SRV, 0, &srv, &r, NULL);
		check(!st && count(r, DNS_TYPE_SRV, &f) == 1 && f->Data.SRV.wPort == 5060 && f->Data.SRV.wPriority == 1 &&
			f->Data.SRV.wWeight == 2 && !lstrcmpA(f->Data.SRV.pNameTarget, "sip.kextest.lan"), "SRV 1 2 5060", st);
		if (!st)
			df(r, DnsFreeRecordList);
		st = qa("kextest.lan", DNS_TYPE_SOA, 0, &srv, &r, NULL);
		check(!st && count(r, DNS_TYPE_SOA, &f) == 1 && f->Data.SOA.dwSerialNo == 2026121401 &&
			!lstrcmpA(f->Data.SOA.pNameAdministrator, "hostmaster.kextest.lan"), "SOA", st);
		if (!st)
			df(r, DnsFreeRecordList);
		st = qa("big.kextest.lan", DNS_TYPE_TEXT, 0, &srv, &r, NULL);
		check(!st && count(r, DNS_TYPE_TEXT, &f) == 1 && f->Data.TXT.dwStringCount == 20 &&
			lstrlenA(f->Data.TXT.pStringArray[19]) == 100, "a 2 KB TXT answer: truncated over UDP, whole over TCP",
			st);
		if (!st)
			df(r, DnsFreeRecordList);
	}
	put("%d failed\r\n", fails);
	CloseHandle(out);
	ExitProcess(fails);
}

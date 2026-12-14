/*
 * netprobe.exe: what GetAdaptersAddresses (kexrt) answers on Windows 9x, called as
 * Firefox 68's link monitor calls it (nsNotifyAddrListener: AF_UNSPEC, no DNS servers,
 * multicast or anycast; a link is up if an adapter is up, has a unicast address and is
 * not loopback). Output: C:\NETPROBE.TXT. GPLv2.
 */
#include <winsock2.h>
#include <ws2tcpip.h>
#include <iphlpapi.h>

static HANDLE out;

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

typedef ULONG (WINAPI *gaa_t)(ULONG, ULONG, PVOID, PIP_ADAPTER_ADDRESSES, PULONG);

static BYTE buf[65536];

void entrypoint(void)
{
	HMODULE m;
	gaa_t gaa;
	ULONG size = sizeof(buf), r;
	PIP_ADAPTER_ADDRESSES a;
	int up = 0;
	out = CreateFileA("C:\\NETPROBE.TXT", GENERIC_WRITE, FILE_SHARE_READ, NULL, CREATE_ALWAYS, 0, NULL);
	m = LoadLibraryA("IPHLPAPI.DLL");
	gaa = m ? (gaa_t) GetProcAddress(m, "GetAdaptersAddresses") : NULL;
	put("iphlpapi %lx GetAdaptersAddresses %lx\r\n", (DWORD) m, (DWORD) gaa);
	if (!gaa)
		ExitProcess(1);
	r = gaa(AF_UNSPEC, GAA_FLAG_SKIP_DNS_SERVER | GAA_FLAG_SKIP_MULTICAST | GAA_FLAG_SKIP_ANYCAST, NULL,
		(PIP_ADAPTER_ADDRESSES) buf, &size);
	put("result %lu, size %lu\r\n", r, size);
	for (a = r ? NULL : (PIP_ADAPTER_ADDRESSES) buf; a; a = a->Next)
	{
		char ip[64] = "-";
		if (a->FirstUnicastAddress && a->FirstUnicastAddress->Address.lpSockaddr)
		{
			BYTE *s = (BYTE *) a->FirstUnicastAddress->Address.lpSockaddr;
			wsprintfA(ip, "family %d %d.%d.%d.%d", *(WORD *) s, s[4], s[5], s[6], s[7]);
		}
		put("adapter '%s' if %lu type %lu oper %lu flags %lx unicast %lx (%s)\r\n", a->AdapterName ? a->AdapterName : "",
			a->IfIndex, a->IfType, (DWORD) a->OperStatus, a->Flags, (DWORD) a->FirstUnicastAddress, ip);
		if (a->OperStatus == IfOperStatusUp && a->FirstUnicastAddress && a->IfType != IF_TYPE_SOFTWARE_LOOPBACK)
			up = 1;
	}
	put("link up by Firefox's rule: %d\r\n", up);
	CloseHandle(out);
	ExitProcess(0);
}

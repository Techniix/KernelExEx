/*
 * mapprobe.exe: Firefox 68's MemMapSnapshot steps on Windows 9x + KernelExEx
 * (ipc/glue/MemMapSnapshot.cpp: an anonymous file mapping, written, then a read-only
 * duplicate of its handle mapped again). Output: C:\MAPPROBE.TXT. GPLv2.
 */
#include <windows.h>

#ifndef SECTION_QUERY
#define SECTION_QUERY 1
#endif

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

void entrypoint(void)
{
	HANDLE m, d = NULL;
	char *v, *r;
	BOOL ok;
	/* the last two as Firefox 68: MemMapSnapshot::Freeze (GENERIC_READ | FILE_MAP_READ,
	 * closing the source) and FileDescriptor::ClonePlatformHandle (same access) */
	DWORD acc[] = { FILE_MAP_READ | SECTION_QUERY, FILE_MAP_READ, GENERIC_READ | FILE_MAP_READ, 0 };
	DWORD opt[] = { 0, 0, 0, DUPLICATE_SAME_ACCESS };
	int i;
	out = CreateFileA("C:\\MAPPROBE.TXT", GENERIC_WRITE, FILE_SHARE_READ, NULL, CREATE_ALWAYS, 0, NULL);
	{
		/* Firefox's base::SharedMemory::Create passes its name buffer even when empty:
		 * L"" is an unnamed object on NT, so a second one must be a new 64 KB mapping, not
		 * the first (4 bytes) with ERROR_ALREADY_EXISTS (98 itself shares one object "") */
		HANDLE e1, e2;
		char *ev;
		SetLastError(0);
		e1 = CreateFileMappingW(INVALID_HANDLE_VALUE, NULL, PAGE_READWRITE, 0, 4, L"");
		put("CreateFileMappingW(4 bytes, name L\"\"): %lx error %lu\r\n", (DWORD) e1, GetLastError());
		SetLastError(0);
		e2 = CreateFileMappingW(INVALID_HANDLE_VALUE, NULL, PAGE_READWRITE, 0, 65536, L"");
		put("  second (64 KB, L\"\", first still open): %lx error %lu%s\r\n", (DWORD) e2, GetLastError(),
			GetLastError() == ERROR_ALREADY_EXISTS ? " SHARED (wrong)" : "");
		ev = e2 ? MapViewOfFile(e2, FILE_MAP_READ | FILE_MAP_WRITE, 0, 0, 0x150) : NULL;
		put("  MapViewOfFile(second, 0x150 bytes): %lx error %lu\r\n", (DWORD) ev, GetLastError());
		if (ev)
			UnmapViewOfFile(ev);
		CloseHandle(e2);
		SetLastError(0);
		e2 = CreateFileMappingA(INVALID_HANDLE_VALUE, NULL, PAGE_READWRITE, 0, 65536, "");
		put("  CreateFileMappingA(64 KB, \"\"): %lx error %lu%s\r\n", (DWORD) e2, GetLastError(),
			GetLastError() == ERROR_ALREADY_EXISTS ? " SHARED (wrong)" : "");
		CloseHandle(e2);
		SetLastError(0);
		e2 = CreateEventW(NULL, TRUE, FALSE, L"");
		{
			HANDLE e3 = CreateEventW(NULL, TRUE, FALSE, L"");
			put("  CreateEventW(L\"\") twice: error %lu%s\r\n", GetLastError(),
				GetLastError() == ERROR_ALREADY_EXISTS ? " SHARED (wrong)" : "");
			CloseHandle(e3);
		}
		CloseHandle(e2);
		CloseHandle(e1);
	}
	m = CreateFileMappingA(INVALID_HANDLE_VALUE, NULL, PAGE_READWRITE, 0, 65536, NULL);
	put("CreateFileMapping(anonymous, 64 KB): %lx error %lu\r\n", (DWORD) m, GetLastError());
	{
		/* MemMapSnapshot / AutoMemMap check the section first, as Firefox resolves it */
		typedef LONG (WINAPI *nqs_t)(HANDLE, ULONG, PVOID, ULONG, PULONG);
		HMODULE nt = GetModuleHandleW(L"ntdll.dll");
		put("GetModuleHandleW(ntdll) before loading: %lx\r\n", (DWORD) nt);
		if (!nt)
			nt = LoadLibraryA("ntdll.dll");
		nqs_t nqs = nt ? (nqs_t) GetProcAddress(nt, "NtQuerySection") : NULL;
		DWORD sbi[4] = { 0xAAAAAAAA, 0xAAAAAAAA, 0xAAAAAAAA, 0xAAAAAAAA };
		ULONG got = 0;
		LONG st = nqs ? nqs(m, 0, sbi, sizeof(sbi), &got) : -1;
		put("ntdll %lx NtQuerySection %lx: status %lx base %lx attributes %lx size %lx (len %lu)\r\n",
			(DWORD) nt, (DWORD) nqs, st, sbi[0], sbi[1], sbi[2], got);
	}
	v = MapViewOfFile(m, FILE_MAP_WRITE, 0, 0, 65536);
	put("MapViewOfFile(FILE_MAP_WRITE): %lx error %lu\r\n", (DWORD) v, GetLastError());
	if (v)
		lstrcpyA(v, "hello");
	ok = v ? UnmapViewOfFile(v) : FALSE;
	put("UnmapViewOfFile: %d\r\n", ok);
	for (i = 0; i < 4; i++)
	{
		SetLastError(0);
		ok = DuplicateHandle(GetCurrentProcess(), m, GetCurrentProcess(), &d, acc[i], FALSE, opt[i]);
		put("DuplicateHandle(access %lx, options %lx): %d handle %lx error %lu\r\n", acc[i], opt[i], ok,
			(DWORD) d, GetLastError());
		if (ok)
		{
			r = MapViewOfFile(d, FILE_MAP_READ, 0, 0, 0);
			put("  MapViewOfFile(dup, FILE_MAP_READ, size 0): %lx error %lu text '%s'\r\n", (DWORD) r,
				GetLastError(), r ? r : "");
			if (r)
			{
				MEMORY_BASIC_INFORMATION mb;
				VirtualQuery(r, &mb, sizeof(mb));
				put("  region size %lx state %lx protect %lx type %lx\r\n", (DWORD) mb.RegionSize, mb.State,
					mb.Protect, mb.Type);
				UnmapViewOfFile(r);
			}
			CloseHandle(d);
		}
	}
	/* Freeze for real: the source closed by DuplicateHandle */
	SetLastError(0);
	ok = DuplicateHandle(GetCurrentProcess(), m, GetCurrentProcess(), &d, GENERIC_READ | FILE_MAP_READ, FALSE,
		DUPLICATE_CLOSE_SOURCE);
	put("DuplicateHandle(GENERIC_READ|FILE_MAP_READ, DUPLICATE_CLOSE_SOURCE): %d handle %lx error %lu\r\n", ok,
		(DWORD) d, GetLastError());
	if (ok)
	{
		HANDLE c;
		ok = DuplicateHandle(GetCurrentProcess(), d, GetCurrentProcess(), &c, 0, FALSE, DUPLICATE_SAME_ACCESS);
		put("  clone (same access): %d error %lu\r\n", ok, GetLastError());
		r = MapViewOfFile(ok ? c : d, FILE_MAP_READ, 0, 0, 65536);
		put("  MapViewOfFile(FILE_MAP_READ, 64 KB): %lx error %lu text '%s'\r\n", (DWORD) r, GetLastError(),
			r ? r : "");
		r = MapViewOfFile(ok ? c : d, FILE_MAP_READ | FILE_MAP_WRITE, 0, 0, 65536);
		put("  MapViewOfFile(FILE_MAP_READ|WRITE, 64 KB): %lx error %lu\r\n", (DWORD) r, GetLastError());
	}
	CloseHandle(out);
	ExitProcess(0);
}

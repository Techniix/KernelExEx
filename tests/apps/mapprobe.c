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
	DWORD acc[] = { FILE_MAP_READ | SECTION_QUERY, FILE_MAP_READ, 0 };
	DWORD opt[] = { 0, 0, DUPLICATE_SAME_ACCESS };
	int i;
	out = CreateFileA("C:\\MAPPROBE.TXT", GENERIC_WRITE, FILE_SHARE_READ, NULL, CREATE_ALWAYS, 0, NULL);
	m = CreateFileMappingA(INVALID_HANDLE_VALUE, NULL, PAGE_READWRITE, 0, 65536, NULL);
	put("CreateFileMapping(anonymous, 64 KB): %lx error %lu\r\n", (DWORD) m, GetLastError());
	v = MapViewOfFile(m, FILE_MAP_WRITE, 0, 0, 65536);
	put("MapViewOfFile(FILE_MAP_WRITE): %lx error %lu\r\n", (DWORD) v, GetLastError());
	if (v)
		lstrcpyA(v, "hello");
	ok = v ? UnmapViewOfFile(v) : FALSE;
	put("UnmapViewOfFile: %d\r\n", ok);
	for (i = 0; i < 3; i++)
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
	CloseHandle(m);
	CloseHandle(out);
	ExitProcess(0);
}

/*
 * statprobe.exe PATH...: what Python 3's os.stat()/os.listdir() see on Windows 9x +
 * KernelExEx (tests/vm/apptest.py python). For each path: GetFileAttributesW,
 * CreateFileW as posixmodule.c's win32_xstat_impl_w opens it (FILE_READ_ATTRIBUTES,
 * no sharing, BACKUP_SEMANTICS | OPEN_REPARSE_POINT), GetFileInformationByHandle on
 * the handle, and for a folder a FindFirstFileW listing. Output: C:\STATPROBE.TXT.
 * Copyright (C) 2026, KernelEx contributors. GPLv2.
 */
#include <windows.h>

static HANDLE out;

static void put(const char *fmt, ...)
{
	char b[1024];
	DWORD w;
	va_list ap;
	va_start(ap, fmt);
	wvsprintfA(b, fmt, ap);
	va_end(ap);
	WriteFile(out, b, lstrlenA(b), &w, NULL);
}

static void probe(const WCHAR *p)
{
	char a[MAX_PATH];
	DWORD attr;
	HANDLE h;
	WideCharToMultiByte(CP_ACP, 0, p, -1, a, sizeof(a), NULL, NULL);
	attr = GetFileAttributesW(p);
	put("%s\r\n  GetFileAttributesW: %lx (error %lu)\r\n", a, attr, attr == 0xFFFFFFFF ? GetLastError() : 0);
	h = CreateFileW(p, FILE_READ_ATTRIBUTES, 0, NULL, OPEN_EXISTING,
			FILE_ATTRIBUTE_NORMAL | FILE_FLAG_BACKUP_SEMANTICS | 0x00200000 /* OPEN_REPARSE_POINT */, NULL);
	if (h == INVALID_HANDLE_VALUE)
		put("  CreateFileW: FAILED, error %lu\r\n", GetLastError());
	else
	{
		BY_HANDLE_FILE_INFORMATION i;
		put("  CreateFileW: handle %lx, GetFileType %lu\r\n", (DWORD) h, GetFileType(h));
		if (GetFileInformationByHandle(h, &i))
			put("  GetFileInformationByHandle: attr %lx size %lu serial %lx index %lx:%lx links %lu\r\n",
				i.dwFileAttributes, i.nFileSizeLow, i.dwVolumeSerialNumber, i.nFileIndexHigh,
				i.nFileIndexLow, i.nNumberOfLinks);
		else
			put("  GetFileInformationByHandle: FAILED, error %lu\r\n", GetLastError());
		CloseHandle(h);
	}
	if (attr != 0xFFFFFFFF && (attr & FILE_ATTRIBUTE_DIRECTORY))
	{
		WCHAR pat[MAX_PATH];
		WIN32_FIND_DATAW fd;
		HANDLE f;
		int n = 0;
		lstrcpyW(pat, p);
		lstrcatW(pat, L"\\*.*");
		f = FindFirstFileW(pat, &fd);
		if (f == INVALID_HANDLE_VALUE)
			put("  FindFirstFileW: FAILED, error %lu\r\n", GetLastError());
		else
		{
			do
			{
				if (n < 12)
				{
					WideCharToMultiByte(CP_ACP, 0, fd.cFileName, -1, a, sizeof(a), NULL, NULL);
					put("    %s\r\n", a);
				}
				n++;
			} while (FindNextFileW(f, &fd));
			FindClose(f);
			put("  FindFirstFileW: %d entries\r\n", n);
		}
	}
}

void entrypoint(void)
{
	int argc, i;
	LPWSTR *argv;
	static const WCHAR *def[] = { L"C:\\PY34\\Lib", L"C:\\PY34\\lib\\codecs.py", L"C:\\PY34\\Lib\\encodings",
		L"C:\\PY34\\Lib\\encodings\\__init__.py", L"C:\\PY34\\python.exe", L"C:\\" };
	out = CreateFileA("C:\\STATPROBE.TXT", GENERIC_WRITE, FILE_SHARE_READ, NULL, CREATE_ALWAYS, 0, NULL);
	argv = NULL;
	argc = 0;
	{
		typedef LPWSTR *(WINAPI *c2a_t)(LPCWSTR, int *);
		c2a_t c2a = (c2a_t) GetProcAddress(LoadLibraryA("shell32.dll"), "CommandLineToArgvW");
		if (c2a)
			argv = c2a(GetCommandLineW(), &argc);
	}
	if (argc > 1)
		for (i = 1; i < argc; i++)
			probe(argv[i]);
	else
		for (i = 0; i < (int) (sizeof(def) / sizeof(def[0])); i++)
			probe(def[i]);
	CloseHandle(out);
	ExitProcess(0);
}

/*
 * hflags.exe: which bit of a Windows 9x handle table entry's flags is "inherit"?
 * Creates events, files and pipes with bInheritHandle TRUE and FALSE and writes each
 * handle's value and its entry (PDB+44h -> table; entry = 8 bytes at 4 + (h/4)*8: flags,
 * object) to C:\HFLAGS.TXT. The PDB is at FS:[30h] on Windows 9x.
 * Copyright (C) 2026, KernelEx contributors. GPLv2.
 */
#include <windows.h>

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

static DWORD *table(void)
{
	BYTE *pdb;
	__asm__ volatile ("movl %%fs:0x30, %0" : "=r" (pdb));
	return *(DWORD **) (pdb + 0x44);
}

static void show(const char *what, HANDLE h)
{
	DWORD *t = table();
	DWORD i = (DWORD) h / 4;
	if (!h || h == INVALID_HANDLE_VALUE || i >= t[0])
	{
		put("%-28s handle %08lx (none)\r\n", what, (DWORD) h);
		return;
	}
	put("%-28s handle %08lx  flags %08lx  object %08lx\r\n", what, (DWORD) h, t[1 + i * 2], t[2 + i * 2]);
}

void entrypoint(void)
{
	SECURITY_ATTRIBUTES yes = { sizeof(yes), NULL, TRUE }, no = { sizeof(no), NULL, FALSE };
	HANDLE r, w, d;
	out = CreateFileA("C:\\HFLAGS.TXT", GENERIC_WRITE, FILE_SHARE_READ, NULL, CREATE_ALWAYS, 0, NULL);
	put("table at %08lx, %lu entries\r\n", (DWORD) table(), table()[0]);
	show("event inherit", CreateEventA(&yes, TRUE, FALSE, NULL));
	show("event no-inherit", CreateEventA(&no, TRUE, FALSE, NULL));
	show("event NULL sa", CreateEventA(NULL, TRUE, FALSE, NULL));
	show("file r inherit", CreateFileA("C:\\HFLAGS.TXT", GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_WRITE, &yes, OPEN_EXISTING, 0, NULL));
	show("file r no-inherit", CreateFileA("C:\\HFLAGS.TXT", GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_WRITE, &no, OPEN_EXISTING, 0, NULL));
	show("file rw inherit", CreateFileA("C:\\HF2.TXT", GENERIC_READ | GENERIC_WRITE, 0, &yes, CREATE_ALWAYS, 0, NULL));
	show("mutex inherit", CreateMutexA(&yes, FALSE, NULL));
	show("mutex no-inherit", CreateMutexA(&no, FALSE, NULL));
	CreatePipe(&r, &w, &yes, 0);
	show("pipe read inherit", r);
	show("pipe write inherit", w);
	CreatePipe(&r, &w, &no, 0);
	show("pipe read no-inherit", r);
	show("pipe write no-inherit", w);
	DuplicateHandle(GetCurrentProcess(), w, GetCurrentProcess(), &d, 0, TRUE, DUPLICATE_SAME_ACCESS);
	show("dup of it, inherit", d);
	DuplicateHandle(GetCurrentProcess(), w, GetCurrentProcess(), &d, 0, FALSE, DUPLICATE_SAME_ACCESS);
	show("dup of it, no-inherit", d);
	{
		typedef BOOL (WINAPI *ghi_t)(HANDLE, LPDWORD);
		typedef BOOL (WINAPI *shi_t)(HANDLE, DWORD, DWORD);
		HMODULE k = GetModuleHandleA("KERNEL32.DLL");
		ghi_t ghi = (ghi_t) GetProcAddress(k, "GetHandleInformation");
		shi_t shi = (shi_t) GetProcAddress(k, "SetHandleInformation");
		DWORD f = 0xdead;
		put("GetHandleInformation %s, SetHandleInformation %s\r\n", ghi ? "exported" : "missing", shi ? "exported" : "missing");
		if (ghi)
		{
			BOOL ok = ghi(d, &f);
			put("GetHandleInformation: %d flags %lx error %lu\r\n", ok, f, GetLastError());
		}
		if (shi)
		{
			BOOL ok = shi(d, HANDLE_FLAG_INHERIT, 0);
			put("SetHandleInformation: %d error %lu\r\n", ok, GetLastError());
		}
	}
	CloseHandle(out);
	ExitProcess(0);
}

/*
 * vqprobe.exe: what VirtualQuery reports on Windows 9x for code and data inside a
 * loaded image, the stack, and heap memory (MEMORY_BASIC_INFORMATION.Type: NT gives
 * MEM_IMAGE for image pages, which current Visual C++ runtimes check before they trust
 * an SEH scope table). Output: C:\VQPROBE.TXT. GPLv2.
 */
#include <windows.h>

static HANDLE out;
static const int rodata = 5;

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

static void q(const char *what, const void *p)
{
	MEMORY_BASIC_INFORMATION m;
	SIZE_T n = VirtualQuery(p, &m, sizeof(m));
	put("%-14s %08lx: ret %lu base %08lx alloc %08lx aprot %lx size %lx state %lx prot %lx type %lx\r\n",
		what, (DWORD) p, (DWORD) n, (DWORD) m.BaseAddress, (DWORD) m.AllocationBase, m.AllocationProtect,
		(DWORD) m.RegionSize, m.State, m.Protect, m.Type);
}

void entrypoint(void)
{
	int local = 0;
	out = CreateFileA("C:\\VQPROBE.TXT", GENERIC_WRITE, FILE_SHARE_READ, NULL, CREATE_ALWAYS, 0, NULL);
	q("exe code", (void *) entrypoint);
	q("exe rodata", &rodata);
	q("kernel32", (void *) GetProcAddress(GetModuleHandleA("KERNEL32.DLL"), "VirtualQuery"));
	q("user32", (void *) GetProcAddress(GetModuleHandleA("USER32.DLL"), "wvsprintfA"));
	q("stack", &local);
	q("heap", HeapAlloc(GetProcessHeap(), 0, 64));
	q("virtualalloc", VirtualAlloc(NULL, 4096, MEM_COMMIT, PAGE_READWRITE));
	CloseHandle(out);
	ExitProcess(0);
}

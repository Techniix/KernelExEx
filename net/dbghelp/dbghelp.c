/*
 *  KernelEx dbghelp.dll: the debug-help API of Windows XP and later for Windows 98,
 *  on top of 98's own imagehlp.dll (which has the 32-bit symbol engine and StackWalk).
 *
 *  Programs such as Mypal (mozglue: crash and hang stacks) and Notepad++ import
 *  dbghelp.dll, which 98 does not have. Their 64-bit-named functions (StackWalk64,
 *  SymFromAddr, SymGetModuleInfo64...) are converted here to imagehlp's 32-bit ones;
 *  on a 32-bit system the addresses fit. Wine's dbghelp is a whole symbol engine on NT
 *  process services; 98 already has an engine, so this is a thin layer of our own.
 *  Not available: source lines (SymGetLineFromAddr64: FALSE) and minidumps.
 *  Copyright (C) 2026, KernelEx contributors. GNU General Public License version 2.
 */
#include <windows.h>
#include <dbghelp.h>

static HMODULE ih;
static CRITICAL_SECTION cs;   /* imagehlp is not thread-safe, and the callbacks are global */

static FARPROC fn(const char *name)
{
	if (!ih)
		ih = LoadLibraryA("IMAGEHLP.DLL");
	return ih ? GetProcAddress(ih, name) : NULL;
}

#define IH(type, name) ((type) (void *) fn(name))

typedef BOOL (WINAPI *init_fn)(HANDLE, PCSTR, BOOL);
typedef BOOL (WINAPI *cleanup_fn)(HANDLE);
typedef DWORD (WINAPI *opts_fn)(DWORD);
typedef DWORD (WINAPI *getopts_fn)(void);
typedef PIMAGE_NT_HEADERS (WINAPI *ntheader_fn)(PVOID);
typedef DWORD (WINAPI *undname_fn)(PCSTR, PSTR, DWORD, DWORD);
typedef PVOID (WINAPI *fta_fn)(HANDLE, DWORD);
typedef DWORD (WINAPI *gmb_fn)(HANDLE, DWORD);
typedef BOOL (WINAPI *symaddr_fn)(HANDLE, DWORD, PDWORD, PIMAGEHLP_SYMBOL);
typedef DWORD (WINAPI *loadmod_fn)(HANDLE, HANDLE, PCSTR, PCSTR, DWORD, DWORD);
typedef BOOL (WINAPI *modinfo_fn)(HANDLE, DWORD, PIMAGEHLP_MODULE);
typedef BOOL (CALLBACK *enum32_cb)(PSTR, ULONG, ULONG, PVOID);
typedef BOOL (WINAPI *enummods_fn)(HANDLE, enum32_cb, PVOID);
typedef BOOL (CALLBACK *rd32_fn)(HANDLE, DWORD, PVOID, DWORD, PDWORD);
typedef PVOID (CALLBACK *fta32_fn)(HANDLE, DWORD);
typedef DWORD (CALLBACK *gmb32_fn)(HANDLE, DWORD);
typedef DWORD (CALLBACK *ta32_fn)(HANDLE, HANDLE, LPADDRESS);
typedef BOOL (WINAPI *stackwalk_fn)(DWORD, HANDLE, HANDLE, LPSTACKFRAME, PVOID, rd32_fn, fta32_fn, gmb32_fn, ta32_fn);

BOOL WINAPI kxd_SymInitialize(HANDLE p, PCSTR path, BOOL invade)
{
	init_fn f = IH(init_fn, "SymInitialize");
	return f && f(p, path, invade);
}

BOOL WINAPI kxd_SymCleanup(HANDLE p)
{
	cleanup_fn f = IH(cleanup_fn, "SymCleanup");
	return f && f(p);
}

DWORD WINAPI kxd_SymSetOptions(DWORD o)
{
	opts_fn f = IH(opts_fn, "SymSetOptions");
	return f ? f(o) : 0;
}

DWORD WINAPI kxd_SymGetOptions(void)
{
	getopts_fn f = IH(getopts_fn, "SymGetOptions");
	return f ? f() : 0;
}

PIMAGE_NT_HEADERS WINAPI kxd_ImageNtHeader(PVOID base)
{
	ntheader_fn f = IH(ntheader_fn, "ImageNtHeader");
	if (f)
		return f(base);
	if (base && ((PIMAGE_DOS_HEADER) base)->e_magic == IMAGE_DOS_SIGNATURE)
	{
		PIMAGE_NT_HEADERS nt = (PIMAGE_NT_HEADERS) ((BYTE *) base + ((PIMAGE_DOS_HEADER) base)->e_lfanew);
		if (nt->Signature == IMAGE_NT_SIGNATURE)
			return nt;
	}
	return NULL;
}

DWORD WINAPI kxd_UnDecorateSymbolName(PCSTR name, PSTR out, DWORD len, DWORD flags)
{
	undname_fn f = IH(undname_fn, "UnDecorateSymbolName");
	return f ? f(name, out, len, flags) : 0;
}

PVOID WINAPI kxd_SymFunctionTableAccess64(HANDLE p, DWORD64 addr)
{
	fta_fn f = IH(fta_fn, "SymFunctionTableAccess");
	return f ? f(p, (DWORD) addr) : NULL;
}

DWORD64 WINAPI kxd_SymGetModuleBase64(HANDLE p, DWORD64 addr)
{
	gmb_fn f = IH(gmb_fn, "SymGetModuleBase");
	return f ? f(p, (DWORD) addr) : 0;
}

DWORD64 WINAPI kxd_SymLoadModule64(HANDLE p, HANDLE file, PCSTR image, PCSTR module, DWORD64 base, DWORD size)
{
	loadmod_fn f = IH(loadmod_fn, "SymLoadModule");
	return f ? f(p, file, image, module, (DWORD) base, size) : 0;
}

DWORD64 WINAPI kxd_SymLoadModuleEx(HANDLE p, HANDLE file, PCSTR image, PCSTR module, DWORD64 base, DWORD size,
                                   PVOID data, DWORD flags)
{
	(void) data;
	(void) flags;
	return kxd_SymLoadModule64(p, file, image, module, base, size);
}

static BOOL sym32(HANDLE p, DWORD64 addr, DWORD *disp, char *name, DWORD namelen, DWORD *start, DWORD *size)
{
	symaddr_fn f = IH(symaddr_fn, "SymGetSymFromAddr");
	union
	{
		IMAGEHLP_SYMBOL s;
		char b[sizeof(IMAGEHLP_SYMBOL) + 512];
	} u;
	DWORD d = 0;
	if (!f)
		return FALSE;
	memset(&u, 0, sizeof(u));
	u.s.SizeOfStruct = sizeof(IMAGEHLP_SYMBOL);
	u.s.MaxNameLength = 500;
	if (!f(p, (DWORD) addr, &d, &u.s))
		return FALSE;
	if (disp)
		*disp = d;
	if (start)
		*start = u.s.Address;
	if (size)
		*size = u.s.Size;
	if (namelen)
		lstrcpynA(name, u.s.Name, (int) namelen);
	return TRUE;
}

BOOL WINAPI kxd_SymFromAddr(HANDLE p, DWORD64 addr, PDWORD64 disp, PSYMBOL_INFO info)
{
	DWORD d, start, size;
	char name[512];
	if (!info || !sym32(p, addr, &d, name, sizeof(name), &start, &size))
		return FALSE;
	if (disp)
		*disp = d;
	info->ModBase = kxd_SymGetModuleBase64(p, addr);
	info->Address = start;
	info->Size = size;
	info->Flags = 0;
	info->Tag = 5;   /* SymTagFunction */
	info->NameLen = (ULONG) lstrlenA(name);
	if (info->MaxNameLen)
	{
		lstrcpynA(info->Name, name, (int) info->MaxNameLen);
		if (info->NameLen >= info->MaxNameLen)
			info->NameLen = info->MaxNameLen - 1;
	}
	return TRUE;
}

BOOL WINAPI kxd_SymGetSymFromAddr64(HANDLE p, DWORD64 addr, PDWORD64 disp, PIMAGEHLP_SYMBOL64 s)
{
	DWORD d, start, size;
	char name[512];
	if (!s || !sym32(p, addr, &d, name, sizeof(name), &start, &size))
		return FALSE;
	if (disp)
		*disp = d;
	s->Address = start;
	s->Size = size;
	s->Flags = 0;
	if (s->MaxNameLength)
		lstrcpynA(s->Name, name, (int) s->MaxNameLength);
	return TRUE;
}

BOOL WINAPI kxd_SymGetLineFromAddr64(HANDLE p, DWORD64 addr, PDWORD disp, PIMAGEHLP_LINE64 line)
{
	(void) p;
	(void) addr;
	(void) disp;
	(void) line;
	SetLastError(ERROR_INVALID_ADDRESS);   /* 98's imagehlp has no line information */
	return FALSE;
}

BOOL WINAPI kxd_SymGetModuleInfo64(HANDLE p, DWORD64 addr, PIMAGEHLP_MODULE64 info)
{
	modinfo_fn f = IH(modinfo_fn, "SymGetModuleInfo");
	IMAGEHLP_MODULE m;
	if (!f || !info)
		return FALSE;
	memset(&m, 0, sizeof(m));
	m.SizeOfStruct = sizeof(m);
	if (!f(p, (DWORD) addr, &m))
		return FALSE;
	/* the fields every version of IMAGEHLP_MODULE64 starts with */
	info->BaseOfImage = m.BaseOfImage;
	info->ImageSize = m.ImageSize;
	info->TimeDateStamp = m.TimeDateStamp;
	info->CheckSum = m.CheckSum;
	info->NumSyms = m.NumSyms;
	info->SymType = m.SymType;
	lstrcpynA(info->ModuleName, m.ModuleName, sizeof(info->ModuleName));
	lstrcpynA(info->ImageName, m.ImageName, sizeof(info->ImageName));
	lstrcpynA(info->LoadedImageName, m.LoadedImageName, sizeof(info->LoadedImageName));
	return TRUE;
}

/* ---- callbacks: the 64-bit ones the caller gave, called from imagehlp's 32-bit ones ---- */
typedef BOOL (CALLBACK *enum64_cb)(PCSTR, DWORD64, ULONG, PVOID);

typedef struct
{
	enum64_cb cb;
	PVOID ctx;
} enum_ctx;

static BOOL CALLBACK enum_thunk(PSTR name, ULONG base, ULONG size, PVOID c)
{
	enum_ctx *e = (enum_ctx *) c;
	return e->cb(name, base, size, e->ctx);
}

BOOL WINAPI kxd_EnumerateLoadedModules64(HANDLE p, enum64_cb cb, PVOID ctx)
{
	enummods_fn f = IH(enummods_fn, "EnumerateLoadedModules");
	enum_ctx e;
	if (!f || !cb)
		return FALSE;
	e.cb = cb;
	e.ctx = ctx;
	return f(p, enum_thunk, &e);
}

static PREAD_PROCESS_MEMORY_ROUTINE64 rd64;
static PFUNCTION_TABLE_ACCESS_ROUTINE64 fta64;
static PGET_MODULE_BASE_ROUTINE64 gmb64;
static PTRANSLATE_ADDRESS_ROUTINE64 ta64;

static BOOL CALLBACK rd_thunk(HANDLE p, DWORD addr, PVOID buf, DWORD n, PDWORD got)
{
	return rd64(p, addr, buf, n, got);
}

static PVOID CALLBACK fta_thunk(HANDLE p, DWORD addr)
{
	return fta64(p, addr);
}

static DWORD CALLBACK gmb_thunk(HANDLE p, DWORD addr)
{
	return (DWORD) gmb64(p, addr);
}

static DWORD CALLBACK ta_thunk(HANDLE p, HANDLE t, LPADDRESS a)
{
	ADDRESS64 a64;
	a64.Offset = a->Offset;
	a64.Segment = a->Segment;
	a64.Mode = a->Mode;
	return (DWORD) ta64(p, t, &a64);
}

static void addr_in(ADDRESS *d, const ADDRESS64 *s)
{
	d->Offset = (DWORD) s->Offset;
	d->Segment = s->Segment;
	d->Mode = s->Mode;
}

static void addr_out(ADDRESS64 *d, const ADDRESS *s)
{
	d->Offset = s->Offset;
	d->Segment = s->Segment;
	d->Mode = s->Mode;
}

BOOL WINAPI kxd_StackWalk64(DWORD machine, HANDLE p, HANDLE t, LPSTACKFRAME64 sf, PVOID ctx,
                            PREAD_PROCESS_MEMORY_ROUTINE64 rd, PFUNCTION_TABLE_ACCESS_ROUTINE64 fta,
                            PGET_MODULE_BASE_ROUTINE64 gmb, PTRANSLATE_ADDRESS_ROUTINE64 ta)
{
	stackwalk_fn f = IH(stackwalk_fn, "StackWalk");
	STACKFRAME s;
	BOOL r;
	int i;
	if (!f || !sf)
		return FALSE;
	memset(&s, 0, sizeof(s));
	addr_in(&s.AddrPC, &sf->AddrPC);
	addr_in(&s.AddrReturn, &sf->AddrReturn);
	addr_in(&s.AddrFrame, &sf->AddrFrame);
	addr_in(&s.AddrStack, &sf->AddrStack);
	s.FuncTableEntry = sf->FuncTableEntry;
	for (i = 0; i < 4; i++)
		s.Params[i] = (DWORD) sf->Params[i];
	s.Far = sf->Far;
	s.Virtual = sf->Virtual;
	EnterCriticalSection(&cs);
	rd64 = rd;
	fta64 = fta;
	gmb64 = gmb;
	ta64 = ta;
	r = f(machine, p, t, &s, ctx, rd ? rd_thunk : NULL, fta ? fta_thunk : NULL, gmb ? gmb_thunk : NULL,
	      ta ? ta_thunk : NULL);
	LeaveCriticalSection(&cs);
	addr_out(&sf->AddrPC, &s.AddrPC);
	addr_out(&sf->AddrReturn, &s.AddrReturn);
	addr_out(&sf->AddrFrame, &s.AddrFrame);
	addr_out(&sf->AddrStack, &s.AddrStack);
	sf->FuncTableEntry = s.FuncTableEntry;
	for (i = 0; i < 4; i++)
		sf->Params[i] = s.Params[i];
	sf->Far = s.Far;
	sf->Virtual = s.Virtual;
	return r;
}

BOOL WINAPI kxd_MiniDumpWriteDump(HANDLE p, DWORD pid, HANDLE file, DWORD type, PVOID exc, PVOID user,
                                  PVOID cb)
{
	(void) p; (void) pid; (void) file; (void) type; (void) exc; (void) user; (void) cb;
	SetLastError(ERROR_CALL_NOT_IMPLEMENTED);   /* no minidumps on 9x */
	return FALSE;
}

BOOL WINAPI DllMain(HINSTANCE inst, DWORD reason, LPVOID reserved)
{
	(void) inst;
	(void) reserved;
	if (reason == DLL_PROCESS_ATTACH)
		InitializeCriticalSection(&cs);
	else if (reason == DLL_PROCESS_DETACH)
		DeleteCriticalSection(&cs);
	return TRUE;
}

/*
 *  KernelEx
 *  Copyright (C) 2011, Xeno86
 *
 *  This file is part of KernelEx source code.
 *
 *  KernelEx is free software; you can redistribute it and/or modify
 *  it under the terms of the GNU General Public License as published
 *  by the Free Software Foundation; version 2 of the License.
 *
 *  KernelEx is distributed in the hope that it will be useful,
 *  but WITHOUT ANY WARRANTY; without even the implied warranty of
 *  MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
 *  GNU General Public License for more details.
 *
 *  You should have received a copy of the GNU General Public License
 *  along with GNU Make; see the file COPYING.  If not, write to
 *  the Free Software Foundation, 675 Mass Ave, Cambridge, MA 02139, USA.
 *
 */

/*
 * API logging DLL for KernelEx Core API hook infrastructure
 *
 * Make sure to disable API extensions for this module or else the DLL
 * will try to hooks its own imports.
 */

#include "apilog.h"
#include "apilog_params.h"
#include "writer.h"

#if defined(__clang__) || defined(__GNUC__)
/* KernelExEx (clang): the stack slot holding this function's return address; needs
 * -fno-omit-frame-pointer */
#define _AddressOfReturnAddress() ((void*) ((char*) __builtin_frame_address(0) + 4))
#else
extern "C" void * _AddressOfReturnAddress(void);
#pragma intrinsic(_AddressOfReturnAddress)
#endif

#define countof(x) (sizeof(x)/sizeof(x[0]))

#ifdef _DEBUG
#define DBGASSERT(e)  ((e) ? 0 : DebugBreak())
#else
#define DBGASSERT(e)  ((void)0)
#endif

extern "C"
int snprintf(char *buffer, size_t n, const char* format, ...);

int tlsindex = -1;
const bool apilog_enabled = true;

HINSTANCE hInst;

ThreadAddrStack* ThreadAddrStack::get(bool create)
{
	ThreadAddrStack* tas = (ThreadAddrStack*) TlsGetValue(tlsindex);
	if (!tas && create)
	{
		/* zeroed pages, outside the process heap (see apilog.h); a thread's pages are
		 * not freed when it ends: a diagnostic build only */
		tas = (ThreadAddrStack*) VirtualAlloc(NULL, sizeof(ThreadAddrStack),
				MEM_RESERVE | MEM_COMMIT, PAGE_READWRITE);
		if (!tas)
			return NULL;
		TlsSetValue(tlsindex, tas);
	}
	return tas;
}

void __stdcall ThreadAddrStack::push_ret_addr(DWORD* slot, DWORD addr, const void* stub)
{
	ThreadAddrStack* tas = get(true);
	if (!tas)
		ExitProcess(0xE0A11000);	/* cannot keep the caller's return address */
	/* the stack grows down: an entry at a deeper slot belongs to a call that has
	 * already been left without coming back through its stub. An entry at the same
	 * slot stays: stubs chain there (an api-ms-win forwarder's stub calling the hooked
	 * KERNEL32 function takes over the slot the first stub's call used). */
	while (tas->pos > 0 && tas->stack[tas->pos - 1].slot < slot)
		tas->pos--;
	if (tas->pos >= (int) countof(tas->stack))
		ExitProcess(0xE0A11001);	/* 1023 nested hooked calls: give up cleanly */
	tas->stack[tas->pos].slot = slot;
	tas->stack[tas->pos].addr = addr;
	tas->stack[tas->pos].stub = stub;
	tas->pos++;
}

DWORD __stdcall ThreadAddrStack::pop_ret_addr(DWORD* slot, const void* stub)
{
	ThreadAddrStack* tas = get(false);
	if (tas)
	{
		int i;
		for (i = tas->pos - 1; i >= 0; i--)
		{
			DWORD* s = tas->stack[i].slot;
			if (tas->stack[i].stub == stub && s <= slot && (char*) slot - (char*) s <= 1024)
			{
				tas->pos = i;	/* entries above: calls left by an unwind */
				return tas->stack[i].addr;
			}
		}
	}
	ExitProcess(0xE0A11002);	/* the return address is lost: stop here, not at a random EIP */
	return 0;
}

DWORD __stdcall ThreadAddrStack::get_level()
{
	ThreadAddrStack* tas = get(false);
	return tas ? tas->pos : 0;
}

/* KernelExEx: stubs and API names come from this block. kexApiHook_register runs inside
 * Kernel32Lock for every import of every module, before KernelEx has set up its heap for
 * the process: allocating there (new, strdup on the process heap) is the same mistake as
 * msvcrt in an API library (docs/WIN98.md: fatal exception 0E in VWIN32). 16 MB holds
 * some 250,000 hooked imports; past that, imports are left unhooked. */
static char arena[16 << 20];
static LONG arena_used;

static void* arena_alloc(size_t n)
{
	n = (n + 7) & ~7u;
	LONG end = InterlockedExchangeAdd(&arena_used, (LONG) n) + (LONG) n;
	if (end > (LONG) sizeof(arena))
		return NULL;
	return arena + end - n;
}

static char* arena_strdup(const char* s)
{
	size_t n = strlen(s) + 1;
	char* p = (char*) arena_alloc(n);
	if (p)
		memcpy(p, s, n);
	return p;
}


static volatile LONG signatures_loaded;


log_stub::log_stub(const char* source, const char* target, const char* name, 
		unsigned long proc)
		: call_prelog(DWORD(pre_log)), call_postlog(DWORD(post_log)),
		call_orig(proc)
{
	c_pushad1 = c_pushad2 = 0x60;
	c_popad1 = c_popad2 = 0x61;
	c_ret = 0xc3;
	c_push1 = c_push2 = 0x68;
	v_lgd1 = &lgd;
	v_lgd2 = &lgd;
	c_push_eax = 0x50;
	c_add_esp = 0xc483;
	c_sub_esp = 0xec83;
	c_byte_4 = c_byte_4_1 = 4;
	lgd.source = source;
	lgd.target = target;
	lgd.api_name = name;
	lgd.sig = NULL;
}

void __stdcall log_stub::pre_log(log_data* lgd)
{
	DWORD last_err;
	DWORD caller_addr;
	
	/* the caller's return address: above pre_log's own, lgd and the stub's pushad */
	DWORD* slot = (DWORD*) _AddressOfReturnAddress() + 10;
	caller_addr = *slot;
	last_err = GetLastError();
	
	ThreadAddrStack::push_ret_addr(slot, caller_addr, lgd);
	
	if (apilog_enabled)
	{
		DWORD level;
		char msg[DEBUGMSG_MAXLEN];

		level = ThreadAddrStack::get_level();

		int z = snprintf(msg, sizeof(msg)-1, "%-2d|%x|%*s[%s]%08x:<%s>%s", 
				level,
				GetCurrentThreadId(),
				(level-1) * 2, "",
				lgd->source, caller_addr,
				lgd->target, lgd->api_name);

		va_list ap = va_list((DWORD*) &lgd + 10);
		int limit = sizeof(msg) - 1 - z;
		/* the signature is looked up once per API, then kept in its stub (the map
		 * lookup builds strings on the heap) */
		if (!lgd->sig && signatures_loaded)
			lgd->sig = &ApiLogParams::inst().get_signature(lgd->target, lgd->api_name);
		int zz = lgd->sig ? ApiLogParams::inst().decode_parameters(*(const sstring*) lgd->sig,
				ap, msg + z, limit) : 0;
		if (zz > limit)
			z += limit;
		else
			z += zz;
		strcpy(msg + z, "\n");

		writer_fn(msg);
	}

	SetLastError(last_err);
}

void __stdcall log_stub::post_log(log_data* lgd, DWORD retval)
{
	DWORD last_err;
	/* where the stub returns through: the call's slot, plus the arguments a __stdcall
	 * API popped */
	DWORD* slot = (DWORD*) _AddressOfReturnAddress() + 11;
	DWORD& caller_addr = *slot;
	
	last_err = GetLastError();
	
	caller_addr = ThreadAddrStack::pop_ret_addr(slot, lgd);

	if (apilog_enabled)
	{
		DWORD level;
		char msg[DEBUGMSG_MAXLEN];

		level = ThreadAddrStack::get_level() + 1;

		snprintf(msg, sizeof(msg), "%-2d|%x|%*s[%s]%08x:<%s>%s|%x\n", 
				level,
				GetCurrentThreadId(),
				(level-1) * 2, "",
				lgd->source, caller_addr,
				lgd->target, lgd->api_name,
				retval);

		writer_fn(msg);
	}

	SetLastError(last_err);
}

HMODULE GetCurrentModule()
{
	MEMORY_BASIC_INFORMATION mbi;
	static int dummy;
	VirtualQuery(&dummy, &mbi, sizeof(mbi));
	return (HMODULE)mbi.AllocationBase;
}

void load_signature()
{
	char signature_file[MAX_PATH];

	GetModuleFileName(hInst, signature_file, MAX_PATH);
	char* p = strrchr(signature_file, '\\');
	if (!p) p = signature_file;
	else p++;
	*p = '\0';
	strcat(signature_file, "signature.dat");
	OutputDebugString("Loading apilog signatures... ");
	bool res = ApiLogParams::inst().load_signatures(signature_file);
	OutputDebugString(res ? "done.\n" : "error.\n");
}

bool filter_out(const char* target, const char* api)
{
	static const char* filtered_apis[] = 
	{
		"HeapAlloc",
		"HeapFree",
		"HeapReAlloc",
		"HeapSize",
		"GetProcessHeap",
		"TlsGetValue",
		"TlsSetValue",
		"InitializeCriticalSection",
		"ReinitializeCriticalSection",
		"DeleteCriticalSection",
		"EnterCriticalSection",
		"LeaveCriticalSection",
		"InterlockedIncrement",
		"InterlockedDecrement",
		"InterlockedExchange",
		"InterlockedExchangeAdd",
		"InterlockedCompareExchange",
	};
	if (HIWORD(api) && !strcmp(target, "KERNEL32.DLL"))
	{
		for (int i = 0 ; i < countof(filtered_apis) ; i++)
		{
			if (!strcmp(api, filtered_apis[i]))
				return true;
		}
	}
	return false;
}

/*
 * This function is called before any call to _register and BEFORE DllMain
 * in order to let you prepare your API hooks.
 * 
 * Return:
 * 1 for success
 * 0 in case of error - this will trigger unloading of the DLL
 *
 * WARNING: This function is called inside Kernel32Lock
 * so you have to be VERY careful what you call here if you don't want
 * to crash the system.
 */
extern "C" int kexApiHook_initonce(void)
{
	hInst = GetCurrentModule();
	DBGASSERT(hInst != NULL);
	/* KernelExEx: no allocation here (Kernel32Lock, no heap yet): the signatures are
	 * loaded in DllMain */
	return 1;
}

/*
 * This function is called  by the resolver for each API imported by a module.
 * This function is called before DllMain.
 *
 * Parameters:
 * caller - the module which imports the API (full path)
 * target - the module from which API is imported (full path)
 * api - the name of the API or ordinal number of the API (if upper word is zero)
 * orig - address of the API being hooked, can be NULL if resolver found no API
 *
 * Return:
 * orig - if you don't want to hook the API
 * address of the hook - if you want to intercept the API
 * NULL - if you want to disable the API altogether
 *
 * WARNING: This function is called inside Kernel32Lock
 * so you have to be VERY careful what you call here if you don't want
 * to crash the system.
 */
extern "C" PROC kexApiHook_register(const char* caller, const char* target, const char* api, PROC orig)
{
	char* new_api;
	if (orig == NULL)
		return orig;

	//extract DLL file names
	const char* p;
	p = strrchr(caller, '\\');
	if (p) caller = p + 1;
	p = strrchr(target, '\\');
	if (p) target = p + 1;

	if (filter_out(target, api))
		return orig;

	if (HIWORD(api)) //named export
	{
		new_api = arena_strdup(api);
	}
	else //ordinal export
	{
		char ord_name[32];
		snprintf(ord_name, sizeof(ord_name), "Ordinal:%u", (unsigned) api);
		new_api = arena_strdup(ord_name);
	}
	void* mem = new_api ? arena_alloc(sizeof(log_stub)) : NULL;
	if (!mem)
		return orig;	/* arena full: leave the rest unhooked */
	return (PROC) new (mem) log_stub(caller, target, new_api, (unsigned long) orig);
}

void prologue()
{
	char path[MAX_PATH];
	GetModuleFileName(NULL, path, MAX_PATH);
	char msg[DEBUGMSG_MAXLEN];
	snprintf(msg, sizeof(msg) -1, "0 |KernelEx API Log start for %s\n", path);
	writer_fn(msg);
}

void epilogue()
{
	writer_fn("0 |End of API log\n");
}

/*
 * Called at DLL initialization/unload time, outside of Kernel32Lock.
 * All static variables are initialized at this point.
 * Also all DLLs on which this DLL depends are initialized here.
 * This DLL's module tree is initialized before DLLs belonging to the process
 * so be careful what you do.
 */
BOOL APIENTRY DllMain(HINSTANCE hModule, DWORD dwReason, LPVOID lpReserved)
{
	if (dwReason == DLL_PROCESS_ATTACH)
	{
		tlsindex = TlsAlloc();
		if (tlsindex == -1)
			return 0;

		DisableThreadLibraryCalls(hModule);
		if (!init_writer())
			return FALSE;
		load_signature();
		signatures_loaded = 1;

		prologue();
	}
	else if (dwReason == DLL_PROCESS_DETACH)
	{
		epilogue();
	}
	return TRUE;
}

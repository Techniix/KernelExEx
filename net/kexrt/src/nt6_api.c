/*
 *  KernelEx kexrt: functions Mypal 68 (UXP/Gecko) and other XP/Vista programs import that
 *  Windows 98 lacks: NT keyed events, the credential manager, vectored exception
 *  handlers, PathUnExpandEnvStrings, GetWindowRgnBox, and a few COM and network queries.
 *  Behaviour follows Microsoft's documentation and Wine's implementations (where Wine has
 *  them: keyed events in ntdll/sync.c, PathUnExpandEnvStrings in shlwapi/kernelbase);
 *  the code is our own, for the 9x kernel.
 *  Copyright (C) 2026, KernelEx contributors. GNU General Public License version 2.
 */
#include <windows.h>
#include "kexrt.h"

#define STATUS_SUCCESS 0
#undef STATUS_TIMEOUT
#define STATUS_TIMEOUT 0x00000102
#define STATUS_NOT_IMPLEMENTED 0xC0000002

FARPROC msvcrt_fn(const char *name);
DWORD kx_traced_wait(HANDLE h, DWORD ms, const char *what);   /* trace.c */

static FARPROC sysfn(const char *dll, const char *name)
{
	HMODULE m = GetModuleHandleA(dll);
	if (!m)
		m = LoadLibraryA(dll);
	return m ? GetProcAddress(m, name) : NULL;
}

/* ---------------- NT keyed events ----------------
 * A keyed event pairs a waiter and a releaser of the same key: NtWaitForKeyedEvent
 * blocks until someone releases its key, NtReleaseKeyedEvent blocks until someone waits
 * for it. All handles share one table here (one per process: kexrt is per process). */

typedef struct kx_kev
{
	struct kx_kev *next;
	void *key;
	int release;         /* 1: a releaser waiting for a waiter; 0: a waiter */
	HANDLE ev;
	volatile LONG taken;
} kx_kev;

static CRITICAL_SECTION kev_cs;
static volatile LONG kev_init;   /* 0 no, 1 in progress, 2 ready */
static kx_kev *kev_list;

static void kev_ready(void)
{
	if (kev_init == 2)
		return;
	if (InterlockedCompareExchange(&kev_init, 1, 0) == 0)
	{
		InitializeCriticalSection(&kev_cs);
		kev_init = 2;
	}
	else
		while (kev_init != 2)
			Sleep(0);
}

static DWORD nt_timeout_ms(const LARGE_INTEGER *t)
{
	LONGLONG v;
	if (!t)
		return INFINITE;
	v = t->QuadPart;
	if (v < 0)
		return (DWORD) ((-v + 9999) / 10000);
	{
		FILETIME now;
		LONGLONG n;
		GetSystemTimeAsFileTime(&now);
		n = ((LONGLONG) now.dwHighDateTime << 32) | now.dwLowDateTime;
		return v <= n ? 0 : (DWORD) ((v - n + 9999) / 10000);
	}
}

static LONG kev_meet(void *key, int release, const LARGE_INTEGER *timeout)
{
	kx_kev *p, **pp, me;
	DWORD r;
	kev_ready();
	EnterCriticalSection(&kev_cs);
	for (pp = &kev_list; (p = *pp); pp = &p->next)
		if (p->key == key && p->release != release)
		{
			*pp = p->next;           /* the partner was there first */
			p->taken = 1;
			SetEvent(p->ev);
			LeaveCriticalSection(&kev_cs);
			return STATUS_SUCCESS;
		}
	me.key = key;
	me.release = release;
	me.taken = 0;
	me.ev = CreateEventA(NULL, FALSE, FALSE, NULL);
	me.next = kev_list;
	kev_list = &me;
	LeaveCriticalSection(&kev_cs);
	r = kx_traced_wait(me.ev, nt_timeout_ms(timeout), release ? "NtReleaseKeyedEvent" : "NtWaitForKeyedEvent");
	if (r != WAIT_OBJECT_0)
	{
		EnterCriticalSection(&kev_cs);
		if (!me.taken)
		{
			for (pp = &kev_list; (p = *pp); pp = &p->next)
				if (p == &me)
				{
					*pp = p->next;
					break;
				}
			LeaveCriticalSection(&kev_cs);
			CloseHandle(me.ev);
			return STATUS_TIMEOUT;
		}
		LeaveCriticalSection(&kev_cs);
		WaitForSingleObject(me.ev, INFINITE);   /* taken just now: its SetEvent follows */
	}
	CloseHandle(me.ev);
	return STATUS_SUCCESS;
}

LONG WINAPI k_NtCreateKeyedEvent(PHANDLE h, DWORD access, PVOID attr, ULONG flags)
{
	(void) access; (void) attr; (void) flags;
	if (h)
		*h = (HANDLE) 0x4B455631;   /* "KEV1": all keyed events share one table */
	return STATUS_SUCCESS;
}

LONG WINAPI k_NtOpenKeyedEvent(PHANDLE h, DWORD access, PVOID attr)
{
	return k_NtCreateKeyedEvent(h, access, attr, 0);
}

LONG WINAPI k_NtWaitForKeyedEvent(HANDLE h, void *key, BOOLEAN alertable, const LARGE_INTEGER *timeout)
{
	(void) h; (void) alertable;
	return kev_meet(key, 0, timeout);
}

LONG WINAPI k_NtReleaseKeyedEvent(HANDLE h, void *key, BOOLEAN alertable, const LARGE_INTEGER *timeout)
{
	(void) h; (void) alertable;
	return kev_meet(key, 1, timeout);
}

LONG WINAPI k_NtQueryObject(HANDLE h, DWORD cls, PVOID info, ULONG len, PULONG ret)
{
	(void) h; (void) cls; (void) info; (void) len;
	if (ret)
		*ret = 0;
	return (LONG) STATUS_NOT_IMPLEMENTED;
}

/* ---------------- vectored exception handlers ----------------
 * The 9x kernel's exception dispatch has no hook for them: report "not available"
 * (NULL), which callers such as SpiderMonkey's wasm signal handlers check and then
 * use their fallback, rather than pretend a handler was installed. */
PVOID WINAPI k_AddVectoredExceptionHandler(ULONG first, PVOID handler)
{
	(void) first; (void) handler;
	SetLastError(ERROR_CALL_NOT_IMPLEMENTED);
	return NULL;
}

ULONG WINAPI k_RemoveVectoredExceptionHandler(PVOID h)
{
	(void) h;
	return 0;
}

/* ---------------- credential manager ----------------
 * Windows 98 has no protected per-user credential store: nothing is stored, and
 * nothing is kept in a weaker form; programs get the answers Windows gives when no
 * credential exists or no logon session can hold one. */
static BOOL WINAPI k_CredReadA(LPCSTR target, DWORD type, DWORD flags, PVOID *cred)
{
	(void) target; (void) type; (void) flags;
	if (cred)
		*cred = NULL;
	SetLastError(ERROR_NOT_FOUND);
	return FALSE;
}

static BOOL WINAPI k_CredReadW(LPCWSTR target, DWORD type, DWORD flags, PVOID *cred)
{
	return k_CredReadA((LPCSTR) target, type, flags, cred);
}

static BOOL WINAPI k_CredWriteA(PVOID cred, DWORD flags)
{
	(void) cred; (void) flags;
	SetLastError(ERROR_NO_SUCH_LOGON_SESSION);
	return FALSE;
}

static BOOL WINAPI k_CredDeleteA(LPCSTR target, DWORD type, DWORD flags)
{
	(void) target; (void) type; (void) flags;
	SetLastError(ERROR_NOT_FOUND);
	return FALSE;
}

static BOOL WINAPI k_CredEnumerateA(LPCSTR filter, DWORD flags, DWORD *count, PVOID **creds)
{
	(void) filter; (void) flags;
	if (count)
		*count = 0;
	if (creds)
		*creds = NULL;
	SetLastError(ERROR_NOT_FOUND);
	return FALSE;
}

static void WINAPI k_CredFree(PVOID p)
{
	(void) p;   /* nothing is ever handed out */
}

/* ---------------- SHLWAPI PathUnExpandEnvStrings ---------------- */
static BOOL WINAPI k_PathUnExpandEnvStringsA(LPCSTR path, LPSTR buf, UINT cch)
{
	static const char *const vars[] = { "ALLUSERSPROFILE", "APPDATA", "USERPROFILE", "ProgramFiles",
	                                    "SystemRoot", "windir", "SystemDrive" };
	char val[MAX_PATH];
	int best = -1;
	DWORD bestlen = 0;
	int i;
	if (!path || !buf || !cch)
		return FALSE;
	for (i = 0; i < (int) (sizeof(vars) / sizeof(vars[0])); i++)
	{
		DWORD n;
		if (i == 4 || i == 5)
			n = GetWindowsDirectoryA(val, sizeof(val));
		else
			n = GetEnvironmentVariableA(vars[i], val, sizeof(val));
		if (!n || n >= sizeof(val))
			continue;
		if (n > bestlen && (DWORD) lstrlenA(path) >= n &&
		    CompareStringA(LOCALE_SYSTEM_DEFAULT, NORM_IGNORECASE, path, (int) n, val, (int) n) == CSTR_EQUAL &&
		    (path[n] == 0 || path[n] == '\\'))
		{
			best = i;
			bestlen = n;
		}
	}
	if (best < 0)
		return FALSE;
	if ((UINT) (lstrlenA(vars[best]) + 2 + lstrlenA(path + bestlen) + 1) > cch)
		return FALSE;
	buf[0] = '%';
	lstrcpyA(buf + 1, vars[best == 5 ? 4 : best]);
	lstrcatA(buf, "%");
	lstrcatA(buf, path + bestlen);
	return TRUE;
}

static BOOL WINAPI k_PathUnExpandEnvStringsW(LPCWSTR path, LPWSTR buf, UINT cch)
{
	char a[MAX_PATH], out[MAX_PATH];
	if (!path || !buf || !cch || !WideCharToMultiByte(CP_ACP, 0, path, -1, a, sizeof(a), NULL, NULL))
		return FALSE;
	if (!k_PathUnExpandEnvStringsA(a, out, sizeof(out)))
		return FALSE;
	return MultiByteToWideChar(CP_ACP, 0, out, -1, buf, (int) cch) != 0;
}

/* ---------------- USER32 GetWindowRgnBox ---------------- */
typedef HRGN (WINAPI *crr_fn)(int, int, int, int);
typedef int (WINAPI *gwr_fn)(HWND, HRGN);
typedef int (WINAPI *grb_fn)(HRGN, LPRECT);
typedef BOOL (WINAPI *delobj_fn)(HGDIOBJ);

static int WINAPI k_GetWindowRgnBox(HWND hwnd, LPRECT rc)
{
	crr_fn crr = (crr_fn) (void *) sysfn("GDI32.DLL", "CreateRectRgn");
	gwr_fn gwr = (gwr_fn) (void *) sysfn("USER32.DLL", "GetWindowRgn");
	grb_fn grb = (grb_fn) (void *) sysfn("GDI32.DLL", "GetRgnBox");
	delobj_fn del = (delobj_fn) (void *) sysfn("GDI32.DLL", "DeleteObject");
	HRGN r;
	int t;
	if (!crr || !gwr || !grb || !del || !rc)
		return ERROR;
	r = crr(0, 0, 0, 0);
	if (!r)
		return ERROR;
	t = gwr(hwnd, r);
	if (t != ERROR)
		t = grb(r, rc);
	del(r);
	return t;
}

/* ---------------- OLE32 ---------------- */
static HRESULT WINAPI k_CoAllowSetForegroundWindow(void *unk, LPVOID reserved)
{
	(void) unk; (void) reserved;
	return S_OK;   /* 9x has no foreground lock to hand on */
}

static HRESULT WINAPI k_CoGetContextToken(ULONG_PTR *token)
{
	if (!token)
		return E_POINTER;
	*token = 0;
	return CO_E_NOTINITIALIZED;   /* no COM+ contexts on 9x */
}

/* ---------------- NETAPI32 ---------------- */
static DWORD WINAPI k_NetUserGetInfo(LPCWSTR server, LPCWSTR user, DWORD level, LPBYTE *buf)
{
	(void) server; (void) user; (void) level;
	if (buf)
		*buf = NULL;
	return 2221;   /* NERR_UserNotFound: 9x has no user accounts */
}

static DWORD WINAPI k_NetGetDCName(LPCWSTR server, LPCWSTR domain, LPBYTE *buf)
{
	(void) server; (void) domain;
	if (buf)
		*buf = NULL;
	return 2453;   /* NERR_DCNotFound */
}

/* ---------------- tables (sorted by strcmp) ---------------- */
/* ntsection.c */
LONG WINAPI k_NtQuerySection(HANDLE h, ULONG cls, PVOID info, SIZE_T len, PSIZE_T ret);

/* rtlres.c */
void WINAPI k_RtlInitializeResource(void *r);
void WINAPI k_RtlDeleteResource(void *r);
BYTE WINAPI k_RtlAcquireResourceExclusive(void *r, BYTE wait);
BYTE WINAPI k_RtlAcquireResourceShared(void *r, BYTE wait);
void WINAPI k_RtlReleaseResource(void *r);

const kexrt_api kexrt_ntdll_apis[] = {
	{ "NtCreateKeyedEvent", (unsigned long)k_NtCreateKeyedEvent },
	{ "NtOpenKeyedEvent", (unsigned long)k_NtOpenKeyedEvent },
	{ "NtQueryObject", (unsigned long)k_NtQueryObject },
	{ "NtQuerySection", (unsigned long)k_NtQuerySection },
	{ "NtReleaseKeyedEvent", (unsigned long)k_NtReleaseKeyedEvent },
	{ "NtWaitForKeyedEvent", (unsigned long)k_NtWaitForKeyedEvent },
	{ "RtlAcquireResourceExclusive", (unsigned long)k_RtlAcquireResourceExclusive },
	{ "RtlAcquireResourceShared", (unsigned long)k_RtlAcquireResourceShared },
	{ "RtlDeleteResource", (unsigned long)k_RtlDeleteResource },
	{ "RtlInitializeResource", (unsigned long)k_RtlInitializeResource },
	{ "RtlReleaseResource", (unsigned long)k_RtlReleaseResource },
};
const int kexrt_ntdll_count = sizeof(kexrt_ntdll_apis) / sizeof(kexrt_ntdll_apis[0]);

const kexrt_api kexrt_advapi32_apis[] = {
	{ "CredDeleteA", (unsigned long)k_CredDeleteA },
	{ "CredDeleteW", (unsigned long)k_CredDeleteA },
	{ "CredEnumerateA", (unsigned long)k_CredEnumerateA },
	{ "CredEnumerateW", (unsigned long)k_CredEnumerateA },
	{ "CredFree", (unsigned long)k_CredFree },
	{ "CredReadA", (unsigned long)k_CredReadA },
	{ "CredReadW", (unsigned long)k_CredReadW },
	{ "CredWriteA", (unsigned long)k_CredWriteA },
	{ "CredWriteW", (unsigned long)k_CredWriteA },
};
const int kexrt_advapi32_count = sizeof(kexrt_advapi32_apis) / sizeof(kexrt_advapi32_apis[0]);

const kexrt_api kexrt_shlwapi_apis[] = {
	{ "PathUnExpandEnvStringsA", (unsigned long)k_PathUnExpandEnvStringsA },
	{ "PathUnExpandEnvStringsW", (unsigned long)k_PathUnExpandEnvStringsW },
};
const int kexrt_shlwapi_count = sizeof(kexrt_shlwapi_apis) / sizeof(kexrt_shlwapi_apis[0]);

const kexrt_api kexrt_user32_apis[] = {
	{ "GetWindowRgnBox", (unsigned long)k_GetWindowRgnBox },
};
const int kexrt_user32_count = sizeof(kexrt_user32_apis) / sizeof(kexrt_user32_apis[0]);

const kexrt_api kexrt_ole32_apis[] = {
	{ "CoAllowSetForegroundWindow", (unsigned long)k_CoAllowSetForegroundWindow },
	{ "CoGetContextToken", (unsigned long)k_CoGetContextToken },
};
const int kexrt_ole32_count = sizeof(kexrt_ole32_apis) / sizeof(kexrt_ole32_apis[0]);

/* NETAPI32 additions, merged into misc_api.c's table by name below */
DWORD WINAPI k_NetUserGetInfo_ex(LPCWSTR s, LPCWSTR u, DWORD l, LPBYTE *b) { return k_NetUserGetInfo(s, u, l, b); }
DWORD WINAPI k_NetGetDCName_ex(LPCWSTR s, LPCWSTR d, LPBYTE *b) { return k_NetGetDCName(s, d, b); }

/* ---------------- OLEAUT32 ----------------
 * SetOaNoCache (ordinal 327 since NT 4; Mypal's xul.dll imports it by ordinal): turns
 * off the BSTR cache, which 98's oleaut32 can only have on; nothing to do. */
static void WINAPI k_SetOaNoCache(void)
{
}

const kexrt_api kexrt_oleaut32_apis[] = {
	{ "SetOaNoCache", (unsigned long)k_SetOaNoCache },
};
const int kexrt_oleaut32_count = sizeof(kexrt_oleaut32_apis) / sizeof(kexrt_oleaut32_apis[0]);

/* by ordinal (sorted) */
const kexrt_ord_api kexrt_oleaut32_ords[] = {
	{ 327, (unsigned long)k_SetOaNoCache },
};
const int kexrt_oleaut32_ord_count = sizeof(kexrt_oleaut32_ords) / sizeof(kexrt_oleaut32_ords[0]);

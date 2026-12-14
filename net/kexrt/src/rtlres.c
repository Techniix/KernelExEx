/*
 *  KernelEx kexrt: NTDLL's RTL_RESOURCE, a shared/exclusive lock (RtlInitializeResource,
 *  RtlAcquireResourceShared/Exclusive, RtlReleaseResource, RtlDeleteResource).
 *
 *  Ported from Wine's ntdll (dlls/ntdll/rtl.c, "RTL_RWLOCK"), LGPL-2.1-or-later:
 *  Copyright 1996-1998 Marcus Meissner, 1999 Alex Korobka, Wine contributors.
 *  Adapted for Windows 9x: the NT calls (NtCreateSemaphore, NtWaitForSingleObject,
 *  NtReleaseSemaphore, NtClose, RtlEnter/LeaveCriticalSection) become their KERNEL32
 *  counterparts; the logic is Wine's.
 *
 *  Windows 98's ntdll has none of these. Firefox-family browsers look them up by name at
 *  start and stop with MOZ_RELEASE_ASSERT "RtlInitializeResource failed" without them
 *  (Mypal 68, 2026-12-13).
 *
 *  The structure is NT's RTL_RESOURCE (callers allocate it themselves), 56 bytes on x86;
 *  Windows 9x's CRITICAL_SECTION is 24 bytes, as NT's.
 *
 *  Copyright (C) 2026, KernelEx contributors (the 9x adaptation).
 *  Licensed under the GNU General Public License version 2 (Wine's code: LGPL-2.1-or-later,
 *  compatible).
 */
#include <windows.h>
#include "kexrt.h"

typedef struct
{
	CRITICAL_SECTION cs;
	HANDLE shared_sem;		/* released for waiting readers */
	ULONG shared_waiters;
	HANDLE exclusive_sem;		/* released for one waiting writer */
	ULONG exclusive_waiters;
	LONG active;			/* > 0: readers, < 0: writer (recursion depth), 0: free */
	HANDLE owner;			/* writer's thread id */
	ULONG flags;
	PVOID debug_info;
} RTL_RESOURCE_9X;

void WINAPI k_RtlInitializeResource(RTL_RESOURCE_9X *r)
{
	if (!r)
		return;
	r->active = 0;
	r->exclusive_waiters = 0;
	r->shared_waiters = 0;
	r->owner = 0;
	r->flags = 0;
	r->debug_info = NULL;
	InitializeCriticalSection(&r->cs);
	r->exclusive_sem = CreateSemaphoreA(NULL, 0, 65535, NULL);
	r->shared_sem = CreateSemaphoreA(NULL, 0, 65535, NULL);
}

void WINAPI k_RtlDeleteResource(RTL_RESOURCE_9X *r)
{
	if (!r)
		return;
	EnterCriticalSection(&r->cs);
	r->owner = 0;
	r->exclusive_waiters = r->shared_waiters = 0;
	r->active = 0;
	CloseHandle(r->exclusive_sem);
	CloseHandle(r->shared_sem);
	LeaveCriticalSection(&r->cs);
	DeleteCriticalSection(&r->cs);
}

BYTE WINAPI k_RtlAcquireResourceExclusive(RTL_RESOURCE_9X *r, BYTE wait)
{
	BYTE ret = 0;
	if (!r)
		return 0;
start:
	EnterCriticalSection(&r->cs);
	if (r->active == 0)		/* free */
	{
		r->active = -1;
		ret = 1;
	}
	else if (r->active < 0)		/* a writer holds it */
	{
		if (r->owner == (HANDLE) (ULONG_PTR) GetCurrentThreadId())
		{
			ret = 1;
			r->active--;
			goto done;
		}
wait:
		if (wait)
		{
			r->exclusive_waiters++;
			LeaveCriticalSection(&r->cs);
			if (WaitForSingleObject(r->exclusive_sem, INFINITE) != WAIT_OBJECT_0)
				return 0;
			goto start;	/* acquire again: avoids deadlocks */
		}
	}
	else if (wait)			/* readers hold it */
		goto wait;

	if (ret == 1)
		r->owner = (HANDLE) (ULONG_PTR) GetCurrentThreadId();
done:
	LeaveCriticalSection(&r->cs);
	return ret;
}

BYTE WINAPI k_RtlAcquireResourceShared(RTL_RESOURCE_9X *r, BYTE wait)
{
	BOOL woken = FALSE;
	BYTE ret = 0;
	if (!r)
		return 0;
start:
	EnterCriticalSection(&r->cs);
	if (r->active < 0)
	{
		if (r->owner == (HANDLE) (ULONG_PTR) GetCurrentThreadId())
		{
			r->active--;	/* the writer may also read */
			ret = 1;
			goto done;
		}
		if (wait)
		{
			r->shared_waiters++;
			LeaveCriticalSection(&r->cs);
			if (WaitForSingleObject(r->shared_sem, INFINITE) != WAIT_OBJECT_0)
				return 0;
			woken = TRUE;
			goto start;
		}
	}
	else
	{
		/* a reader woken by RtlReleaseResource was already counted there */
		if (!woken)
			r->active++;
		ret = 1;
	}
done:
	LeaveCriticalSection(&r->cs);
	return ret;
}

void WINAPI k_RtlReleaseResource(RTL_RESOURCE_9X *r)
{
	if (!r)
		return;
	EnterCriticalSection(&r->cs);
	if (r->active > 0)		/* readers */
	{
		if (--r->active == 0 && r->exclusive_waiters)
		{
wake_exclusive:
			r->exclusive_waiters--;
			ReleaseSemaphore(r->exclusive_sem, 1, NULL);
		}
	}
	else if (r->active < 0)		/* a writer, possibly recursive */
	{
		if (++r->active == 0)
		{
			r->owner = 0;
			if (r->exclusive_waiters)
				goto wake_exclusive;
			else if (r->shared_waiters)
			{
				ULONG n = r->shared_waiters;
				/* no new writer until the queued readers have run */
				r->active = (LONG) n;
				r->shared_waiters = 0;
				ReleaseSemaphore(r->shared_sem, (LONG) n, NULL);
			}
		}
	}
	LeaveCriticalSection(&r->cs);
}

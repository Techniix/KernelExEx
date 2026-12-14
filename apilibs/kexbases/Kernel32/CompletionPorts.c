/*
 *  KernelEx
 *  Copyright (C) 2010, Tihiy
 *  Copyright (C) 2026, KernelEx contributors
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
 * I/O completion ports. Windows 9x has none. A port is a small file mapping (a real
 * handle, so CloseHandle works) holding a queue of packets, as Tihiy wrote it for
 * KernelEx 4.5. Since 2026-12-13 the packets carry the I/O status, the queue is a ring of
 * 4096, and local named pipes (NamedPipes.c) can be associated with a port: their
 * reads, writes and connects post real completion packets, as NT does, so Chromium's
 * message loops (Firefox/Mypal IPC) work. Other file handles still cannot be associated
 * (9x has no overlapped disk I/O).
 */

#include <windows.h>
#include "kexcoresdk.h"
#include "NamedPipes.h"

#define PORT_SIGNATURE 0xABADC0FE
#define MAX_QUEUES 4096

typedef struct
{
	DWORD dwBytes;
	ULONG_PTR dwKey;
	LPOVERLAPPED lpOverlapped;
	DWORD error;
} COMPLET_PACKET;

typedef struct
{
	DWORD signature;
	HANDLE hEvent;
	CRITICAL_SECTION cs;
	DWORD first;
	DWORD count;
	COMPLET_PACKET packets[MAX_QUEUES];
} COMPLET_PORT, *PCOMPLET_PORT;

static PCOMPLET_PORT port_map(HANDLE h)
{
	PCOMPLET_PORT port;
	if (!h || h == INVALID_HANDLE_VALUE)
		return NULL;
	port = (PCOMPLET_PORT) MapViewOfFile(h, FILE_MAP_ALL_ACCESS, 0, 0, 0);
	if (port && port->signature != PORT_SIGNATURE)
	{
		UnmapViewOfFile(port);
		return NULL;
	}
	return port;
}

BOOL iocp_is(HANDLE h)
{
	PCOMPLET_PORT port;
	DWORD err = GetLastError();
	port = port_map(h);
	SetLastError(err);
	if (!port)
		return FALSE;
	UnmapViewOfFile(port);
	return TRUE;
}

static HANDLE port_create(void)
{
	HANDLE hFileMap = CreateFileMapping(INVALID_HANDLE_VALUE, NULL, PAGE_READWRITE, 0, sizeof(COMPLET_PORT), NULL);
	if (hFileMap)
	{
		PCOMPLET_PORT port = (PCOMPLET_PORT) MapViewOfFile(hFileMap, FILE_MAP_ALL_ACCESS, 0, 0, 0);
		if (!port)
		{
			CloseHandle(hFileMap);
			return NULL;
		}
		port->signature = PORT_SIGNATURE;
		port->first = 0;
		port->count = 0;
		port->hEvent = CreateEvent(NULL, FALSE, FALSE, NULL);
		InitializeCriticalSection(&port->cs);
		UnmapViewOfFile(port);
	}
	return hFileMap;
}

/* MAKE_EXPORT CreateIoCompletionPort_new=CreateIoCompletionPort */
HANDLE WINAPI CreateIoCompletionPort_new(
	HANDLE FileHandle,              // handle to file
	HANDLE ExistingCompletionPort,  // handle to I/O completion port
	ULONG_PTR CompletionKey,        // completion key
	DWORD NumberOfConcurrentThreads // number of threads to execute concurrently
)
{
	HANDLE port;
	if (FileHandle == INVALID_HANDLE_VALUE)
	{
		if (ExistingCompletionPort)
		{
			SetLastError(ERROR_INVALID_PARAMETER);
			return NULL;
		}
		return port_create();
	}
	if (!np_is(FileHandle))
	{
		DBGPRINTF(("CreateIoCompletionPort is used for real (file handle %p), not supported.\n", FileHandle));
		SetLastError(ERROR_CALL_NOT_IMPLEMENTED);
		return NULL;
	}
	if (ExistingCompletionPort && !iocp_is(ExistingCompletionPort))
	{
		SetLastError(ERROR_INVALID_PARAMETER);
		return NULL;
	}
	port = ExistingCompletionPort ? ExistingCompletionPort : port_create();
	if (!port)
		return NULL;
	np_associate(FileHandle, port, CompletionKey);
	return port;
}

/* the next packet (port locked) */
static void take(PCOMPLET_PORT port, COMPLET_PACKET* p)
{
	*p = port->packets[port->first];
	port->first = (port->first + 1) % MAX_QUEUES;
	port->count--;
}

/* MAKE_EXPORT GetQueuedCompletionStatus_new=GetQueuedCompletionStatus */
BOOL WINAPI GetQueuedCompletionStatus_new(
	HANDLE CompletionPort,       // handle to completion port
	LPDWORD lpNumberOfBytes,     // bytes transferred
	PULONG_PTR lpCompletionKey,  // file completion key
	LPOVERLAPPED *lpOverlapped,  // buffer
	DWORD dwMilliseconds         // optional timeout value
)
{
	COMPLET_PACKET p;
	BOOL got = FALSE;
	DWORD t0 = GetTickCount();
	PCOMPLET_PORT port = port_map(CompletionPort);
	if (!port || !lpOverlapped || !lpNumberOfBytes || !lpCompletionKey)
	{
		if (port)
			UnmapViewOfFile(port);
		SetLastError(ERROR_INVALID_PARAMETER);
		return FALSE;
	}
	for (;;)
	{
		DWORD wait = dwMilliseconds, el = GetTickCount() - t0;
		if (dwMilliseconds != INFINITE)
			wait = el >= dwMilliseconds ? 0 : dwMilliseconds - el;
		if (WaitForSingleObject(port->hEvent, wait) != WAIT_OBJECT_0)
			break;
		EnterCriticalSection(&port->cs);
		if (port->count)   /* another thread may have taken it */
		{
			take(port, &p);
			got = TRUE;
		}
		if (port->count)
			SetEvent(port->hEvent);
		LeaveCriticalSection(&port->cs);
		if (got)
			break;
	}
	UnmapViewOfFile(port);
	if (!got)
	{
		*lpOverlapped = NULL;
		SetLastError(WAIT_TIMEOUT);
		return FALSE;
	}
	*lpNumberOfBytes = p.dwBytes;
	*lpCompletionKey = p.dwKey;
	*lpOverlapped = p.lpOverlapped;
	if (p.error)   /* a failed I/O: FALSE with its overlapped and error, as NT */
	{
		SetLastError(p.error);
		return FALSE;
	}
	return TRUE;
}

/* MAKE_EXPORT GetQueuedCompletionStatusEx_new=GetQueuedCompletionStatusEx */
BOOL WINAPI GetQueuedCompletionStatusEx_new(HANDLE CompletionPort, LPOVERLAPPED_ENTRY entries, ULONG count,
	PULONG removed, DWORD dwMilliseconds, BOOL alertable)
{
	DWORD bytes;
	ULONG_PTR key;
	LPOVERLAPPED ov;
	ULONG n = 0;
	BOOL ok;
	PCOMPLET_PORT port;
	(void) alertable;
	if (!entries || !count || !removed)
	{
		SetLastError(ERROR_INVALID_PARAMETER);
		return FALSE;
	}
	*removed = 0;
	ok = GetQueuedCompletionStatus_new(CompletionPort, &bytes, &key, &ov, dwMilliseconds);
	if (!ok && !ov)
		return FALSE;   /* timeout or bad port */
	entries[0].lpCompletionKey = key;
	entries[0].lpOverlapped = ov;
	entries[0].Internal = ov ? ov->Internal : 0;
	entries[0].dwNumberOfBytesTransferred = bytes;
	n = 1;
	port = port_map(CompletionPort);
	if (port)
	{
		EnterCriticalSection(&port->cs);
		while (n < count && port->count)
		{
			COMPLET_PACKET p;
			take(port, &p);
			entries[n].lpCompletionKey = p.dwKey;
			entries[n].lpOverlapped = p.lpOverlapped;
			entries[n].Internal = p.lpOverlapped ? p.lpOverlapped->Internal : 0;
			entries[n].dwNumberOfBytesTransferred = p.dwBytes;
			n++;
		}
		LeaveCriticalSection(&port->cs);
		UnmapViewOfFile(port);
	}
	*removed = n;
	return TRUE;
}

BOOL iocp_post(HANDLE CompletionPort, DWORD bytes, ULONG_PTR key, LPOVERLAPPED ov, DWORD error)
{
	BOOL ret = FALSE;
	PCOMPLET_PORT port = port_map(CompletionPort);
	if (!port)
	{
		SetLastError(ERROR_INVALID_PARAMETER);
		return FALSE;
	}
	EnterCriticalSection(&port->cs);
	if (port->count < MAX_QUEUES)
	{
		COMPLET_PACKET* p = &port->packets[(port->first + port->count) % MAX_QUEUES];
		p->dwBytes = bytes;
		p->dwKey = key;
		p->lpOverlapped = ov;
		p->error = error;
		port->count++;
		SetEvent(port->hEvent);
		ret = TRUE;
	}
	else
		SetLastError(ERROR_NOT_ENOUGH_QUOTA);
	LeaveCriticalSection(&port->cs);
	UnmapViewOfFile(port);
	return ret;
}

/* MAKE_EXPORT PostQueuedCompletionStatus_new=PostQueuedCompletionStatus */
BOOL WINAPI PostQueuedCompletionStatus_new(
	HANDLE CompletionPort,            // handle to an I/O completion port
	DWORD dwNumberOfBytesTransferred, // bytes transferred
	ULONG_PTR dwCompletionKey,        // completion key
	LPOVERLAPPED lpOverlapped         // overlapped buffer
)
{
	return iocp_post(CompletionPort, dwNumberOfBytesTransferred, dwCompletionKey, lpOverlapped, 0);
}

/* MAKE_EXPORT SetFileCompletionNotificationModes_new=SetFileCompletionNotificationModes */
BOOL WINAPI SetFileCompletionNotificationModes_new(HANDLE h, UCHAR flags)
{
	if (!h || h == INVALID_HANDLE_VALUE)
	{
		SetLastError(ERROR_INVALID_HANDLE);
		return FALSE;
	}
	np_set_notify(h, flags);   /* other handles never post or signal on their own here */
	return TRUE;
}

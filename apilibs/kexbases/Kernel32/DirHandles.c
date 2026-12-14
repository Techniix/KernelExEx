/*
 *  KernelEx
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
 * Directory handles. On Windows NT, CreateFile with FILE_FLAG_BACKUP_SEMANTICS opens a
 * directory, and programs then ask the handle what it is: GetFileInformationByHandle
 * (attributes, times, volume serial, file index: the "same file?" test), GetFileType,
 * GetFileTime, GetFileSize. Windows 9x cannot open a directory at all, so such programs
 * failed: Python 3.x's os.stat() opens every path that way, so importlib could not stat
 * its Lib folder and Python stopped at start with "No module named 'encodings'"
 * (tests/vm/apptest.py python, 2026-12-13).
 *
 * Here a directory opened with FILE_FLAG_BACKUP_SEMANTICS gets a real kernel handle (an
 * event, so CloseHandle, DuplicateHandle and waits behave) that this file remembers with
 * the directory's full path; the functions above answer for it from FindFirstFile and
 * GetVolumeInformation, as NTFS/FAT would on NT. Reading or writing it fails with
 * ERROR_INVALID_FUNCTION, as on NT.
 *
 * kexbases is a shared API library: its data is one copy for all processes, so entries
 * carry their process id and the table is guarded by an interlocked spin lock, not a
 * critical section.
 */

#include <windows.h>
#include "common.h"
#include "NamedPipes.h"

#define DIRH_MAX 256

typedef struct
{
	DWORD pid;		/* 0 = free */
	HANDLE h;
	char path[MAX_PATH];
} DIRH;

static DIRH dirh[DIRH_MAX];
static LONG dirh_lock;
static LONG dirh_used;		/* entries in use, for a quick "none" answer */

static void lock(void)
{
	while (InterlockedExchange(&dirh_lock, 1))
		Sleep(0);
}

static void unlock(void)
{
	InterlockedExchange(&dirh_lock, 0);
}

/* the entry for this process's handle h, copied to *out; FALSE if h is not ours */
static BOOL dirh_find(HANDLE h, DIRH* out)
{
	DWORD pid;
	int i;
	BOOL found = FALSE;
	if (!dirh_used || !h || h == INVALID_HANDLE_VALUE)
		return FALSE;
	pid = GetCurrentProcessId();
	lock();
	for (i = 0; i < DIRH_MAX; i++)
		if (dirh[i].pid == pid && dirh[i].h == h)
		{
			if (out)
				*out = dirh[i];
			found = TRUE;
			break;
		}
	unlock();
	return found;
}

/* forget this process's handle h; TRUE if it was a directory handle */
static BOOL dirh_forget(HANDLE h)
{
	DWORD pid;
	int i;
	BOOL found = FALSE;
	if (!dirh_used)
		return FALSE;
	pid = GetCurrentProcessId();
	lock();
	for (i = 0; i < DIRH_MAX; i++)
		if (dirh[i].pid == pid && dirh[i].h == h)
		{
			dirh[i].pid = 0;
			InterlockedDecrement(&dirh_used);
			found = TRUE;
			break;
		}
	unlock();
	return found;
}

/* entries of processes that have ended (the handle died with them) are reused */
static BOOL process_alive(DWORD pid)
{
	HANDLE p = OpenProcess(PROCESS_QUERY_INFORMATION, FALSE, pid);
	DWORD code = 0;
	BOOL alive;
	if (!p)
		return FALSE;
	alive = GetExitCodeProcess(p, &code) && code == STILL_ACTIVE;
	CloseHandle(p);
	return alive;
}

/* a directory handle for path (a directory that exists), or INVALID_HANDLE_VALUE */
HANDLE dirh_open(LPCSTR path)
{
	char full[MAX_PATH];
	char* part;
	HANDLE h;
	DWORD pid = GetCurrentProcessId(), n;
	int i, slot = -1;

	n = GetFullPathNameA(path, sizeof(full), full, &part);
	if (!n || n >= sizeof(full))
	{
		SetLastError(ERROR_FILENAME_EXCED_RANGE);
		return INVALID_HANDLE_VALUE;
	}
	h = CreateEventA(NULL, TRUE, TRUE, NULL);
	if (!h)
		return INVALID_HANDLE_VALUE;
	lock();
	for (i = 0; i < DIRH_MAX && slot < 0; i++)
		if (!dirh[i].pid)
			slot = i;
	if (slot < 0)
	{
		/* full: take an entry of a process that has gone */
		for (i = 0; i < DIRH_MAX && slot < 0; i++)
			if (dirh[i].pid != pid && !process_alive(dirh[i].pid))
			{
				dirh[i].pid = 0;
				InterlockedDecrement(&dirh_used);
				slot = i;
			}
	}
	if (slot >= 0)
	{
		dirh[slot].h = h;
		lstrcpynA(dirh[slot].path, full, MAX_PATH);
		dirh[slot].pid = pid;
		InterlockedIncrement(&dirh_used);
	}
	unlock();
	if (slot < 0)
	{
		CloseHandle(h);
		SetLastError(ERROR_TOO_MANY_OPEN_FILES);
		return INVALID_HANDLE_VALUE;
	}
	return h;
}

/* the directory's own attributes and times: FindFirstFile on it, except for a drive
 * root, which has no entry of its own (NT reports no times for it on FAT either) */
static BOOL dir_data(const char* path, WIN32_FIND_DATAA* fd)
{
	HANDLE f;
	size_t n = lstrlenA(path);
	memset(fd, 0, sizeof(*fd));
	fd->dwFileAttributes = FILE_ATTRIBUTE_DIRECTORY;
	if (n <= 3)
		return TRUE;
	f = FindFirstFileA(path, fd);
	if (f == INVALID_HANDLE_VALUE)
		return FALSE;
	FindClose(f);
	return TRUE;
}

/* a stable 64-bit "file index" for the directory: FAT has none, so a hash of the full
 * path in upper case (two handles to the same folder compare equal, as on NT) */
static void dir_index(const char* path, DWORD* hi, DWORD* lo)
{
	DWORD a = 2166136261u, b = 5381;
	const unsigned char* p;
	for (p = (const unsigned char*) path; *p; p++)
	{
		unsigned c = (*p >= 'a' && *p <= 'z') ? *p - 32 : *p;
		if (c == '/')
			c = '\\';
		a = (a ^ c) * 16777619u;
		b = b * 33 + c;
	}
	*hi = b | 0x80000000u;	/* never 0: 0 means "no index" to some programs */
	*lo = a;
}

/* MAKE_EXPORT GetFileInformationByHandle_new=GetFileInformationByHandle */
BOOL WINAPI GetFileInformationByHandle_new(HANDLE h, LPBY_HANDLE_FILE_INFORMATION info)
{
	DIRH e;
	WIN32_FIND_DATAA fd;
	char root[4];
	if (!dirh_find(h, &e))
		return GetFileInformationByHandle(h, info);
	if (!info)
	{
		SetLastError(ERROR_INVALID_PARAMETER);
		return FALSE;
	}
	if (!dir_data(e.path, &fd))
		return FALSE;	/* the folder has gone */
	memset(info, 0, sizeof(*info));
	info->dwFileAttributes = fd.dwFileAttributes;
	info->ftCreationTime = fd.ftCreationTime;
	info->ftLastAccessTime = fd.ftLastAccessTime;
	info->ftLastWriteTime = fd.ftLastWriteTime;
	lstrcpynA(root, e.path, 4);	/* "C:\" */
	if (!GetVolumeInformationA(root, NULL, 0, &info->dwVolumeSerialNumber, NULL, NULL, NULL, 0))
		info->dwVolumeSerialNumber = 0;
	info->nNumberOfLinks = 1;
	dir_index(e.path, &info->nFileIndexHigh, &info->nFileIndexLow);
	return TRUE;
}

/* MAKE_EXPORT GetFileType_new=GetFileType */
DWORD WINAPI GetFileType_new(HANDLE h)
{
	if (np_is(h))
		return FILE_TYPE_PIPE;
	if (dirh_find(h, NULL))
	{
		SetLastError(NO_ERROR);
		return FILE_TYPE_DISK;
	}
	return GetFileType(h);
}

/* MAKE_EXPORT GetFileTime_new=GetFileTime */
BOOL WINAPI GetFileTime_new(HANDLE h, LPFILETIME created, LPFILETIME accessed, LPFILETIME written)
{
	DIRH e;
	WIN32_FIND_DATAA fd;
	if (!dirh_find(h, &e))
		return GetFileTime(h, created, accessed, written);
	if (!dir_data(e.path, &fd))
		return FALSE;
	if (created)
		*created = fd.ftCreationTime;
	if (accessed)
		*accessed = fd.ftLastAccessTime;
	if (written)
		*written = fd.ftLastWriteTime;
	return TRUE;
}

/* MAKE_EXPORT GetFileSize_new=GetFileSize */
DWORD WINAPI GetFileSize_new(HANDLE h, LPDWORD high)
{
	if (dirh_find(h, NULL))
	{
		if (high)
			*high = 0;
		SetLastError(NO_ERROR);
		return 0;
	}
	return GetFileSize(h, high);
}

/* MAKE_EXPORT FlushFileBuffers_new=FlushFileBuffers */
BOOL WINAPI FlushFileBuffers_new(HANDLE h)
{
	if (np_is(h))
		return np_flush(h);   /* until the other end has read it all */
	if (dirh_find(h, NULL))
		return TRUE;	/* nothing buffered for a folder */
	return FlushFileBuffers(h);
}

/* MAKE_EXPORT CloseHandle_new=CloseHandle */
BOOL WINAPI CloseHandle_new(HANDLE h)
{
	dirh_forget(h);
	np_close(h);
	return CloseHandle(h);
}

/* used by GetFileSizeEx and ReadFile_fix/WriteFile: is h a directory handle? */
BOOL dirh_is(HANDLE h)
{
	return dirh_find(h, NULL);
}

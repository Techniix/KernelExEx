/*
 *  KernelEx
 *  Copyright (C) 2026, KernelEx contributors
 *
 *  This file is part of KernelEx source code.
 *
 *  KernelEx is free software; you can redistribute it and/or modify
 *  it under the terms of the GNU General Public License as published
 *  by the Free Software Foundation; version 2 of the License.
 */

/* local named pipes (NamedPipes.c) and the I/O completion ports they report to
 * (CompletionPorts.c) */
#ifndef __NAMEDPIPES_H
#define __NAMEDPIPES_H

BOOL np_is(HANDLE h);
BOOL np_is_local_name(LPCSTR name);
HANDLE np_open_client(LPCSTR name, DWORD access, DWORD flags, LPSECURITY_ATTRIBUTES sa);
BOOL np_read(HANDLE h, LPVOID buf, DWORD len, LPDWORD done, LPOVERLAPPED ov);
BOOL np_write(HANDLE h, LPCVOID buf, DWORD len, LPDWORD done, LPOVERLAPPED ov);
void np_close(HANDLE h);
BOOL np_flush(HANDLE h);
BOOL np_associate(HANDLE h, HANDLE port, ULONG_PTR key);
BOOL np_set_notify(HANDLE h, UCHAR flags);
void np_process_attach(void);
void np_process_detach(void);

BOOL iocp_post(HANDLE port, DWORD bytes, ULONG_PTR key, LPOVERLAPPED ov, DWORD error);
BOOL iocp_is(HANDLE port);

#endif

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
 */

/*
 * Local named pipes (\\.\pipe\name) for Windows 98/ME.
 *
 * Windows 9x is only a named-pipe client: CreateNamedPipe returns a handle that no
 * client can reach ("network path not found") and ConnectNamedPipe fails. Programs
 * built on Chromium's IPC need a local pipe server: Firefox 68 / Mypal starts each
 * content process with a duplex, overlapped, byte-mode pipe \\.\pipe\chrome.<id> that the
 * parent creates (FILE_FLAG_FIRST_PIPE_INSTANCE) and connects with an overlapped
 * ConnectNamedPipe, the child opens with CreateFile, and both read and write through an
 * I/O completion port. Without it every content process ended at once with a channel
 * error and Mypal's tabs stayed blank (2026-12-13, docs/WIN98.md).
 *
 * Here the pipes are implemented in user mode, the way NT's NPFS behaves (semantics and
 * error codes after Wine's server/named_pipe.c and ReactOS's npfs; no code taken):
 *
 *  - Instances live in a table in this shared library's data (one copy for all
 *    processes), guarded by an interlocked spin lock. Each instance's two buffers (server
 *    to client, client to server) are rings in an anonymous file mapping that each end
 *    maps for itself.
 *  - A pipe handle is a real kernel handle (a manual-reset event, signalled when I/O on
 *    it completes, as a file object is), so CloseHandle and waits behave. Each process
 *    keeps its handles in its own heap; the shared table only maps process ids to that.
 *  - Reads, writes and connects that cannot finish at once are queued per process and
 *    finished by a service thread of that process (user buffers are only reachable
 *    there). Peers wake it through a named event per process. On completion: the
 *    OVERLAPPED's Internal/InternalHigh and event, the handle's event, and a packet on the
 *    associated completion port (also for immediate success, as NT does; Chromium's IPC
 *    relies on that), unless the event's low bit is set or the handle skips it.
 *  - Byte and message pipes (messages may be larger than the buffer: they are streamed,
 *    and a reader with a smaller buffer gets ERROR_MORE_DATA), byte and message read
 *    modes, PIPE_NOWAIT, several instances per name, DisconnectNamedPipe and reuse,
 *    ERROR_PIPE_CONNECTED / ERROR_NO_DATA / ERROR_BROKEN_PIPE / ERROR_PIPE_LISTENING /
 *    ERROR_PIPE_NOT_CONNECTED as NT gives them. A peer that ends without closing (killed)
 *    is noticed within about a second.
 *
 *  - DuplicateHandle works on pipe handles, in the same process and into another one
 *    (with or without DUPLICATE_CLOSE_SOURCE): Firefox makes every further IPC channel
 *    (PBackground, the compositor...) by creating the server pipe and handing the handle
 *    to the process that serves it. An end may so be held by handles in several
 *    processes; it closes when the last one does. A handle given to another process is
 *    taken up there the first time that process uses it.
 *
 *  - A pipe handle a child process inherits (an inheritable handle, CreateProcess with
 *    bInheritHandles) works there too: 9x's kernel objects are global, and the shared
 *    table below remembers which event objects are pipe handles. A process meeting a
 *    handle it does not know looks up the object behind it in its own handle table
 *    (PDB+44h); a match is a copy of that pipe end, however it got there.
 *
 *  - ReadFileEx/WriteFileEx: the completion routine is queued (QueueUserAPC) to the
 *    calling thread when the operation finishes, also at once, and runs at that thread's
 *    next alertable wait (SleepEx, WaitForSingleObjectEx...), as on NT.
 *
 * Not yet: remote clients (other machines still go to 9x's own client,
 * \\server\pipe\name).
 */

#include <windows.h>
#include "common.h"
#include "NamedPipes.h"

#define NP_MAX 128              /* instances, all processes */
#define NP_NAMELEN 260
#define NP_CTX_MAX 64           /* processes using pipes at once */
#define NP_MINBUF 65536         /* ring size: at least this, at most NP_MAXBUF */
#define NP_MAXBUF (1024 * 1024)

#ifndef PIPE_REJECT_REMOTE_CLIENTS
#define PIPE_REJECT_REMOTE_CLIENTS 8
#endif
#ifndef FILE_FLAG_FIRST_PIPE_INSTANCE
#define FILE_FLAG_FIRST_PIPE_INSTANCE 0x00080000
#endif
#ifndef PIPE_UNLIMITED_INSTANCES
#define PIPE_UNLIMITED_INSTANCES 255
#endif
#ifndef ERROR_PIPE_LISTENING
#define ERROR_PIPE_LISTENING 536
#endif
#ifndef ERROR_NOT_FOUND
#define ERROR_NOT_FOUND 1168
#endif
#define FILE_SKIP_COMPLETION_PORT_ON_SUCCESS_ 1
#define FILE_SKIP_SET_EVENT_ON_HANDLE_ 2

enum { NPS_FREE, NPS_LISTENING, NPS_CONNECTED, NPS_CLOSING, NPS_DISCONNECTED };
enum { OP_READ, OP_WRITE, OP_CONNECT, OP_FLUSH };
#define PENDING 0xFFFFFFFF
#define NP_ORPHAN 0xFFFFFFFF   /* an owner "pid": handles in a process not known yet */

/* ---------------- shared state (one copy for all processes) ---------------- */

typedef struct
{
	DWORD size;             /* data bytes */
	volatile DWORD head;    /* bytes ever written */
	volatile DWORD tail;    /* bytes ever read */
	DWORD msgleft;          /* message pipes: bytes of the current message not yet read */
} RING;                     /* followed by the data */

typedef struct
{
	DWORD state;
	DWORD gen;              /* changes each time the slot is reused */
	DWORD conn;             /* changes at each DisconnectNamedPipe */
	char name[NP_NAMELEN];
	DWORD openmode, pipemode, maxinst, bufsize, timeout;
	DWORD own[2][4];        /* processes holding the server end, the client end */
	LONG cnt[2][4];         /* their handles to it; an end with none is closed */
	PVOID orphan[2];        /* owner NP_ORPHAN: the event object whose other handles hold the
	                         * end (inherited, not used yet by the process that has them) */
	char map[32];           /* the buffers' mapping */
} NPINST;

static NPINST npi[NP_MAX];
static LONG np_lock_v;
static LONG np_handles;     /* pipe handles open in all processes: a quick "none" */

/* handles given to another process by DuplicateHandle, not yet taken up there */
typedef struct
{
	DWORD pid;              /* 0: free */
	HANDLE h;
	int inst;
	DWORD gen, conn;
	int side;
	DWORD flags, access;
	BOOL readmsg, nowait;
	HANDLE map;             /* the buffers' mapping, already in that process: keeps them
	                         * alive until it takes the handle up */
} NPXFER;

#define NP_XFER_MAX 64
static NPXFER npx[NP_XFER_MAX];
static LONG np_xfers;

/* the kernel objects (events) behind pipe handles, for handles that reach another
 * process by inheritance */
typedef struct
{
	PVOID obj;              /* NULL: free */
	LONG refs;              /* handles to it known here */
	int inst;
	DWORD gen, conn;
	int side;
	DWORD flags, access;
	BOOL readmsg, nowait;
} NPOBJ;

#define NP_OBJ_MAX 256
static NPOBJ npo[NP_OBJ_MAX];
static LONG np_objs;

typedef struct NPH NPH;
typedef struct NPOP NPOP;
typedef struct NPCTX NPCTX;

static struct
{
	DWORD pid;
	NPCTX* ctx;             /* in that process's heap: only that process may use it */
} npctx[NP_CTX_MAX];

/* ---------------- per process ---------------- */

struct NPH
{
	NPH* next;
	HANDLE h;
	int inst;
	DWORD gen, conn;
	int side;               /* 0 server, 1 client */
	DWORD flags;            /* CreateFile / CreateNamedPipe flags (FILE_FLAG_OVERLAPPED) */
	DWORD access;
	BOOL readmsg;           /* message read mode */
	BOOL nowait;
	HANDLE map;
	BYTE* view;
	HANDLE port;
	ULONG_PTR key;
	UCHAR notify;           /* SetFileCompletionNotificationModes */
	PVOID obj;              /* the event object behind h */
};

struct NPOP
{
	NPOP* next;
	int kind;
	NPH* ph;
	BYTE* buf;
	DWORD len, done;
	BOOL hdr;               /* message write: header written */
	LPOVERLAPPED ov;
	HANDLE waitev;          /* synchronous operation: its waiter */
	DWORD tid;
	DWORD err;
	LPOVERLAPPED_COMPLETION_ROUTINE cr;   /* ReadFileEx/WriteFileEx */
	HANDLE thread;          /* where cr runs */
};

#define NP_MAGIC 0x50704E4B   /* "KNpP" */

struct NPCTX
{
	DWORD magic;
	DWORD pid;
	CRITICAL_SECTION cs;
	NPH* handles;
	NPOP* ops;
	HANDLE wake;
	HANDLE svc;
	DWORD lastcheck;
};

/* held only for short copies; a holder that was killed (TerminateThread, a crash)
 * would stop every process, so after 2 s the lock is taken over */
static void np_lock(void)
{
	DWORD t0 = 0, n = 0;
	while (InterlockedExchange(&np_lock_v, 1))
	{
		if (++n < 64)
		{
			Sleep(0);
			continue;
		}
		if (!t0)
			t0 = GetTickCount();
		else if (GetTickCount() - t0 > 2000)
			return;
		Sleep(1);
	}
}

static void np_unlock(void)
{
	InterlockedExchange(&np_lock_v, 0);
}

static BOOL process_alive(DWORD pid)
{
	HANDLE p;
	DWORD code = 0;
	BOOL alive;
	if (pid == GetCurrentProcessId())
		return TRUE;
	p = OpenProcess(PROCESS_QUERY_INFORMATION, FALSE, pid);
	if (!p)
		return FALSE;
	alive = GetExitCodeProcess(p, &code) && code == STILL_ACTIVE;
	CloseHandle(p);
	return alive;
}

static void wake_name(char* buf, DWORD pid)
{
	wsprintfA(buf, "KexNpWake.%08lX", pid);
}

/* wake the service thread of process pid (its pending operations may now finish) */
static void wake_pid(DWORD pid)
{
	char n[32];
	HANDLE e;
	if (!pid)
		return;
	wake_name(n, pid);
	e = OpenEventA(EVENT_MODIFY_STATE, FALSE, n);
	if (e)
	{
		SetEvent(e);
		CloseHandle(e);
	}
}

/* ---------------- end owners (global lock held) ---------------- */

static BOOL end_open(NPINST* in, int side)
{
	int i;
	for (i = 0; i < 4; i++)
		if (in->own[side][i])
			return TRUE;
	return FALSE;
}

static DWORD end_first(NPINST* in, int side)
{
	int i;
	for (i = 0; i < 4; i++)
		if (in->own[side][i])
			return in->own[side][i];
	return 0;
}

static BOOL end_add(NPINST* in, int side, DWORD pid)
{
	int i, free = -1;
	for (i = 0; i < 4; i++)
	{
		if (in->own[side][i] == pid)
		{
			in->cnt[side][i]++;
			return TRUE;
		}
		if (free < 0 && !in->own[side][i])
			free = i;
	}
	if (free < 0)
		return FALSE;
	in->own[side][free] = pid;
	in->cnt[side][free] = 1;
	return TRUE;
}

static void end_del(NPINST* in, int side, DWORD pid)
{
	int i;
	for (i = 0; i < 4; i++)
		if (in->own[side][i] == pid)
		{
			if (--in->cnt[side][i] <= 0)
			{
				in->own[side][i] = 0;
				in->cnt[side][i] = 0;
			}
			return;
		}
}

static void end_clear(NPINST* in, int side)
{
	int i;
	for (i = 0; i < 4; i++)
		in->own[side][i] = in->cnt[side][i] = 0;
}

/* the owners of a side, to wake them after the lock is let go */
static int end_pids(NPINST* in, int side, DWORD* out)
{
	int i, n = 0;
	for (i = 0; i < 4; i++)
		if (in->own[side][i])
			out[n++] = in->own[side][i];
	return n;
}

static void wake_side(NPINST* in, int side)
{
	int i;
	for (i = 0; i < 4; i++)
		if (in->own[side][i] && in->own[side][i] != NP_ORPHAN)
			wake_pid(in->own[side][i]);
}

/* the instance has no handle left: free it */
static void maybe_free(NPINST* in)
{
	if (!end_open(in, 0) && !end_open(in, 1))
	{
		in->state = NPS_FREE;
		in->gen++;
	}
}

/* the kernel object behind this process's handle h (9x: PDB+44h, the handle table:
 * a count, then {flags, object} per handle, handle = index * 4), if it is an event */
static PVOID handle_object(HANDLE h)
{
	BYTE* pdb;
	DWORD *table, i = (DWORD) h / 4;
	BYTE* obj;
	if (!h || ((DWORD) h & 3) || h == INVALID_HANDLE_VALUE)
		return NULL;
	__asm__ volatile ("movl %%fs:0x30, %0" : "=r" (pdb));
	table = *(DWORD**) (pdb + 0x44);
	if (!table || IsBadReadPtr(table, 4) || i >= table[0] || IsBadReadPtr(table + 1 + i * 2, 8))
		return NULL;
	obj = (BYTE*) table[2 + i * 2];
	if (!obj || IsBadReadPtr(obj, 2) || (*(WORD*) obj & 0x7FFF) != 2)   /* WIN98_K32OBJ_EVENT (the top bit is a flag: 8002h) */
		return NULL;
	return obj;
}

/* an orphaned end's event object still has handles (9x object header: WORD type, WORD
 * reference count) */
static BOOL orphan_ok(NPINST* in, int side)
{
	BYTE* o = (BYTE*) in->orphan[side];
	return o && !IsBadReadPtr(o, 4) && (*(WORD*) o & 0x7FFF) == 2 && *(WORD*) (o + 2) > 0;
}

/* this owner of a side is gone (pid ended, or an orphan whose handles are gone) */
static BOOL owner_gone(NPINST* in, int side, DWORD pid)
{
	return pid == NP_ORPHAN ? !orphan_ok(in, side) : !process_alive(pid);
}

/* a handle entry's object is remembered (global lock held) */
static void obj_add(NPH* ph)
{
	int i, free = -1;
	if (!ph->obj)
		return;
	for (i = 0; i < NP_OBJ_MAX; i++)
	{
		if (npo[i].obj == ph->obj)
		{
			npo[i].refs++;
			return;
		}
		if (free < 0 && !npo[i].obj)
			free = i;
	}
	if (free < 0)
		return;
	npo[free].obj = ph->obj;
	npo[free].refs = 1;
	npo[free].inst = ph->inst;
	npo[free].gen = ph->gen;
	npo[free].conn = ph->conn;
	npo[free].side = ph->side;
	npo[free].flags = ph->flags;
	npo[free].access = ph->access;
	npo[free].readmsg = ph->readmsg;
	npo[free].nowait = ph->nowait;
	InterlockedIncrement(&np_objs);
}

static void obj_del(PVOID obj)
{
	int i;
	if (!obj)
		return;
	for (i = 0; i < NP_OBJ_MAX; i++)
		if (npo[i].obj == obj)
		{
			if (--npo[i].refs <= 0)
			{
				npo[i].obj = NULL;
				InterlockedDecrement(&np_objs);
			}
			return;
		}
}

/* this process's context; created if create. An entry is only trusted if the memory it
 * points to is this process's context: kexbases gets no attach/detach call per process,
 * so the entry of an ended process stays, and 9x gives its process id (its PDB address,
 * obfuscated) to the next process often */
static NPCTX* get_ctx(BOOL create)
{
	DWORD pid = GetCurrentProcessId();
	NPCTX* c = NULL;
	int i, freeslot = -1;
	np_lock();
	for (i = 0; i < NP_CTX_MAX; i++)
	{
		if (npctx[i].pid == pid)
		{
			NPCTX* e = npctx[i].ctx;
			if (e && !IsBadReadPtr(e, sizeof(NPCTX)) && e->magic == NP_MAGIC && e->pid == pid)
			{
				c = e;
				break;
			}
			npctx[i].pid = 0;   /* an ended process's */
		}
		if (freeslot < 0 && !npctx[i].pid)
			freeslot = i;
	}
	if (!c && create)
	{
		if (freeslot < 0)   /* reuse the slot of a process that has ended */
			for (i = 0; i < NP_CTX_MAX && freeslot < 0; i++)
				if (!process_alive(npctx[i].pid))
					freeslot = i;
		if (freeslot >= 0)
		{
			c = (NPCTX*) HeapAlloc(GetProcessHeap(), HEAP_ZERO_MEMORY, sizeof(NPCTX));
			if (c)
			{
				char n[32];
				c->magic = NP_MAGIC;
				c->pid = pid;
				InitializeCriticalSection(&c->cs);
				wake_name(n, pid);
				c->wake = CreateEventA(NULL, FALSE, FALSE, n);
				npctx[freeslot].ctx = c;
				npctx[freeslot].pid = pid;
			}
		}
	}
	np_unlock();
	return c;
}

static NPH* find_handle(NPCTX* c, HANDLE h)
{
	NPH* p;
	for (p = c->handles; p; p = p->next)
		if (p->h == h)
			return p;
	return NULL;
}

static NPH* lookup(NPCTX** pc, HANDLE h);

BOOL np_is(HANDLE h)
{
	NPCTX* c;
	if ((!np_handles && !np_xfers && !np_objs) || !h || h == INVALID_HANDLE_VALUE)
		return FALSE;
	return lookup(&c, h) != NULL;
}

BOOL np_is_local_name(LPCSTR name)
{
	return name && !strnicmp(name, "\\\\.\\pipe\\", 9) && name[9];
}

/* ---------------- rings (global lock held) ---------------- */

static RING* ring_of(NPH* ph, int dir)
{
	DWORD size = npi[ph->inst].bufsize;
	return (RING*) (ph->view + dir * (sizeof(RING) + size));
}

#define RING_DATA(r) ((BYTE*) ((r) + 1))
#define RING_AVAIL(r) ((r)->head - (r)->tail)
#define RING_SPACE(r) ((r)->size - RING_AVAIL(r))

static void ring_put(RING* r, const BYTE* src, DWORD n)
{
	DWORD at = r->head % r->size, first = r->size - at;
	if (first > n)
		first = n;
	memcpy(RING_DATA(r) + at, src, first);
	memcpy(RING_DATA(r), src + first, n - first);
	r->head += n;
}

/* copy n bytes from offset off past the tail; consume them if take */
static void ring_get(RING* r, DWORD off, BYTE* dst, DWORD n, BOOL take)
{
	DWORD at = (r->tail + off) % r->size, first = r->size - at;
	if (first > n)
		first = n;
	if (dst)
	{
		memcpy(dst, RING_DATA(r) + at, first);
		memcpy(dst + first, RING_DATA(r), n - first);
	}
	if (take)
		r->tail += n;
}

/* the pipe type is message */
static BOOL is_msgpipe(NPINST* in)
{
	return (in->pipemode & PIPE_TYPE_MESSAGE) != 0;
}

/* the end's connection state as an error (0: connected and usable) */
static DWORD end_state(NPH* ph)
{
	NPINST* in = &npi[ph->inst];
	if (in->gen != ph->gen)
		return ERROR_INVALID_HANDLE;
	if (ph->conn != in->conn)
		return ERROR_PIPE_NOT_CONNECTED;
	if (ph->side == 0)
	{
		if (in->state == NPS_LISTENING)
			return ERROR_PIPE_LISTENING;
		if (in->state == NPS_DISCONNECTED)
			return ERROR_PIPE_NOT_CONNECTED;
	}
	return 0;
}

static BOOL peer_gone(NPH* ph)
{
	return !end_open(&npi[ph->inst], 1 - ph->side);
}

/* one attempt at op; PENDING, or its result (0 or an error) with op->done set */
static DWORD try_op(NPOP* op)
{
	NPH* ph = op->ph;
	NPINST* in = &npi[ph->inst];
	DWORD st = end_state(ph);
	RING* r;

	if (op->kind == OP_CONNECT)
	{
		if (in->gen != ph->gen)
			return ERROR_INVALID_HANDLE;
		if (in->state == NPS_LISTENING)
			return ph->nowait ? ERROR_PIPE_LISTENING : PENDING;
		return 0;   /* a client came (it may have gone again since) */
	}
	if (st)
		return st;

	if (op->kind == OP_READ)
	{
		DWORD got = 0;
		r = ring_of(ph, 1 - ph->side);
		if (!is_msgpipe(in))
		{
			DWORD a = RING_AVAIL(r);
			if (!a)
				return peer_gone(ph) ? ERROR_BROKEN_PIPE : ph->nowait ? ERROR_NO_DATA : (op->len ? PENDING : 0);
			got = a < op->len ? a : op->len;
			ring_get(r, 0, op->buf, got, TRUE);
			op->done = got;
		}
		else if (ph->readmsg)
		{
			DWORD a, want;
			if (!r->msgleft)
			{
				DWORD hdr;
				if (RING_AVAIL(r) < 4)
					return peer_gone(ph) ? ERROR_BROKEN_PIPE : ph->nowait ? ERROR_NO_DATA : PENDING;
				ring_get(r, 0, (BYTE*) &hdr, 4, TRUE);
				r->msgleft = hdr;
				if (!hdr)
				{
					op->done = 0;
					wake_side(in, 1 - ph->side);
					return 0;   /* an empty message */
				}
			}
			a = RING_AVAIL(r);
			if (a > r->msgleft)
				a = r->msgleft;
			/* wait for the whole message, or as much as fits the buffer or the ring */
			want = r->msgleft < op->len ? r->msgleft : op->len;
			if (want > r->size / 2)
				want = r->size / 2;
			if (a < want && !peer_gone(ph))
				return ph->nowait && !a ? ERROR_NO_DATA : PENDING;
			got = a < op->len ? a : op->len;
			ring_get(r, 0, op->buf, got, TRUE);
			r->msgleft -= got;
			op->done = got;
			if (!got && peer_gone(ph))
				return ERROR_BROKEN_PIPE;
			wake_side(in, 1 - ph->side);
			return r->msgleft ? ERROR_MORE_DATA : 0;
		}
		else   /* byte read mode on a message pipe: the data of several messages */
		{
			while (op->done < op->len)
			{
				DWORD a, n;
				if (!r->msgleft)
				{
					DWORD hdr;
					if (RING_AVAIL(r) < 4)
						break;
					ring_get(r, 0, (BYTE*) &hdr, 4, TRUE);
					r->msgleft = hdr;
					continue;
				}
				a = RING_AVAIL(r);
				if (!a)
					break;
				n = a < r->msgleft ? a : r->msgleft;
				if (n > op->len - op->done)
					n = op->len - op->done;
				ring_get(r, 0, op->buf + op->done, n, TRUE);
				r->msgleft -= n;
				op->done += n;
			}
			if (!op->done && op->len)
				return peer_gone(ph) ? ERROR_BROKEN_PIPE : ph->nowait ? ERROR_NO_DATA : PENDING;
		}
		wake_side(in, 1 - ph->side);
		return 0;
	}

	if (op->kind == OP_WRITE)
	{
		DWORD sp, n;
		BOOL moved = FALSE;
		if (peer_gone(ph))
			return ERROR_NO_DATA;
		r = ring_of(ph, ph->side);
		if (is_msgpipe(in) && !op->hdr)
		{
			/* small messages go in whole; big ones are streamed after their header */
			DWORD need = 4 + (op->len < r->size - 4 ? op->len : r->size - 4);
			if (RING_SPACE(r) < need)
				return ph->nowait ? (op->done = 0, 0) : PENDING;
			ring_put(r, (BYTE*) &op->len, 4);
			op->hdr = TRUE;
			moved = TRUE;
		}
		sp = RING_SPACE(r);
		n = op->len - op->done;
		if (n > sp)
			n = sp;
		if (n)
		{
			ring_put(r, op->buf + op->done, n);
			op->done += n;
			moved = TRUE;
		}
		if (moved)
			wake_side(in, 1 - ph->side);
		if (op->done < op->len && !ph->nowait)
			return PENDING;
		return 0;
	}

	/* OP_FLUSH: until the peer has read everything this end wrote */
	if (peer_gone(ph))
		return 0;
	r = ring_of(ph, ph->side);
	return RING_AVAIL(r) ? PENDING : 0;
}

/* ---------------- completion ---------------- */

static DWORD to_status(DWORD err)
{
	switch (err)
	{
	case 0: return 0;
	case ERROR_MORE_DATA: return 0x80000005;           /* STATUS_BUFFER_OVERFLOW */
	case ERROR_BROKEN_PIPE: return 0xC000014B;         /* STATUS_PIPE_BROKEN */
	case ERROR_OPERATION_ABORTED: return 0xC0000120;   /* STATUS_CANCELLED */
	case ERROR_PIPE_NOT_CONNECTED: return 0xC00000B0;  /* STATUS_PIPE_DISCONNECTED */
	case ERROR_NO_DATA: return 0xC00000B1;             /* STATUS_PIPE_CLOSING */
	case ERROR_PIPE_LISTENING: return 0xC00000B3;      /* STATUS_PIPE_LISTENING */
	case ERROR_INVALID_HANDLE: return 0xC0000008;
	default: return 0xC0000001;                         /* STATUS_UNSUCCESSFUL */
	}
}

static DWORD from_status(DWORD st)
{
	switch (st)
	{
	case 0: return 0;
	case 0x80000005: return ERROR_MORE_DATA;
	case 0xC000014B: return ERROR_BROKEN_PIPE;
	case 0xC0000120: return ERROR_OPERATION_ABORTED;
	case 0xC00000B0: return ERROR_PIPE_NOT_CONNECTED;
	case 0xC00000B1: return ERROR_NO_DATA;
	case 0xC00000B3: return ERROR_PIPE_LISTENING;
	case 0xC0000008: return ERROR_INVALID_HANDLE;
	default: return ERROR_GEN_FAILURE;
	}
}

/* report a finished asynchronous operation (ctx lock held, global lock not) */
static void signal_done(NPH* ph, LPOVERLAPPED ov, DWORD err, DWORD done, BOOL post)
{
	ov->Internal = to_status(err);
	ov->InternalHigh = done;
	if (ov->hEvent)
		SetEvent((HANDLE) ((DWORD) ov->hEvent & ~1));
	if (!(ph->notify & FILE_SKIP_SET_EVENT_ON_HANDLE_))
		SetEvent(ph->h);
	/* NT queues a packet for success and warnings (more data), and for failures of an
	 * operation that had gone pending; not if the event's low bit is set */
	if (post && ph->port && !((DWORD) ov->hEvent & 1))
		iocp_post(ph->port, done, ph->key, ov, err);
}

typedef struct
{
	LPOVERLAPPED_COMPLETION_ROUTINE cr;
	DWORD err, done;
	LPOVERLAPPED ov;
} NPAPC;

static VOID CALLBACK apc_call(ULONG_PTR p)
{
	NPAPC a = *(NPAPC*) p;
	HeapFree(GetProcessHeap(), 0, (void*) p);
	a.cr(a.err, a.done, a.ov);
}

/* the completion routine of a ReadFileEx/WriteFileEx, to its thread; the thread handle
 * is closed */
static void queue_routine(HANDLE thread, LPOVERLAPPED_COMPLETION_ROUTINE cr, DWORD err, DWORD done,
	LPOVERLAPPED ov)
{
	NPAPC* a = (NPAPC*) HeapAlloc(GetProcessHeap(), 0, sizeof(NPAPC));
	ov->Internal = to_status(err);
	ov->InternalHigh = done;
	if (a)
	{
		a->cr = cr;
		a->err = err;
		a->done = done;
		a->ov = ov;
		if (!QueueUserAPC(apc_call, thread, (ULONG_PTR) a))
			HeapFree(GetProcessHeap(), 0, a);
	}
	CloseHandle(thread);
}

static void finish(NPCTX* c, NPOP* op, DWORD err)
{
	NPOP** pp;
	for (pp = &c->ops; *pp; pp = &(*pp)->next)
		if (*pp == op)
		{
			*pp = op->next;
			break;
		}
	op->err = err;
	if (op->waitev)   /* a synchronous call waits for it and frees it */
	{
		SetEvent(op->waitev);
		return;
	}
	if (op->cr)
		queue_routine(op->thread, op->cr, err, op->done, op->ov);
	else
		signal_done(op->ph, op->ov, err, op->done, TRUE);
	HeapFree(GetProcessHeap(), 0, op);
}

/* an earlier operation of the same kind on the same end is still waiting */
static BOOL queued_before(NPCTX* c, NPOP* op)
{
	NPOP* p;
	for (p = c->ops; p && p != op; p = p->next)
		if (p->kind == op->kind && p->ph->inst == op->ph->inst && p->ph->side == op->ph->side &&
				p->ph->gen == op->ph->gen)
			return TRUE;
	return FALSE;
}

/* the other end's process has ended without closing: treat that end as closed */
static void check_peers(NPCTX* c)
{
	NPH* ph;
	for (ph = c->handles; ph; ph = ph->next)
	{
		DWORD other[4];
		int n, i;
		NPINST* in = &npi[ph->inst];
		np_lock();
		n = in->gen == ph->gen ? end_pids(in, 1 - ph->side, other) : 0;
		np_unlock();
		for (i = 0; i < n; i++)
			if (owner_gone(in, 1 - ph->side, other[i]))
			{
				int k;
				np_lock();
				for (k = 0; k < 4; k++)
					if (in->gen == ph->gen && in->own[1 - ph->side][k] == other[i])
						in->own[1 - ph->side][k] = in->cnt[1 - ph->side][k] = 0;
				if (ph->side == 0 && in->state == NPS_CONNECTED && !end_open(in, 1))
					in->state = NPS_CLOSING;
				np_unlock();
			}
	}
}

/* try every waiting operation, in order (ctx lock held) */
static void run_ops(NPCTX* c)
{
	NPOP *op, *next;
	for (op = c->ops; op; op = next)
	{
		DWORD r;
		next = op->next;
		if (queued_before(c, op))
			continue;
		np_lock();
		r = try_op(op);
		np_unlock();
		if (r != PENDING)
			finish(c, op, r);
	}
}

static DWORD WINAPI service_thread(LPVOID arg)
{
	NPCTX* c = (NPCTX*) arg;
	for (;;)
	{
		WaitForSingleObject(c->wake, 250);
		EnterCriticalSection(&c->cs);
		if (GetTickCount() - c->lastcheck >= 1000)
		{
			c->lastcheck = GetTickCount();
			check_peers(c);
		}
		run_ops(c);
		LeaveCriticalSection(&c->cs);
	}
	return 0;
}

static void ensure_service(NPCTX* c)
{
	DWORD tid;
	if (!c->svc)
	{
		c->lastcheck = 0;
		c->svc = CreateThread(NULL, 0, service_thread, c, 0, &tid);
	}
}

/* start op on ph; the Win32 result of ReadFile/WriteFile/ConnectNamedPipe/FlushFileBuffers */
static BOOL start_op_cr(NPCTX* c, NPH* ph, int kind, BYTE* buf, DWORD len, LPDWORD done, LPOVERLAPPED ov,
	LPOVERLAPPED_COMPLETION_ROUTINE cr);

static BOOL start_op(NPCTX* c, NPH* ph, int kind, BYTE* buf, DWORD len, LPDWORD done, LPOVERLAPPED ov)
{
	return start_op_cr(c, ph, kind, buf, len, done, ov, NULL);
}

static BOOL start_op_cr(NPCTX* c, NPH* ph, int kind, BYTE* buf, DWORD len, LPDWORD done, LPOVERLAPPED ov,
	LPOVERLAPPED_COMPLETION_ROUTINE cr)
{
	NPOP local, *op;
	DWORD r;
	BOOL async = ((ph->flags & FILE_FLAG_OVERLAPPED) && ov && kind != OP_FLUSH) || cr;

	ZeroMemory(&local, sizeof(local));
	local.kind = kind;
	local.ph = ph;
	local.buf = buf;
	local.len = len;
	local.ov = ov;
	local.tid = GetCurrentThreadId();
	local.cr = cr;
	if (cr && !DuplicateHandle(GetCurrentProcess(), GetCurrentThread(), GetCurrentProcess(), &local.thread, 0,
			FALSE, DUPLICATE_SAME_ACCESS))
		return FALSE;
	if (done)
		*done = 0;

	EnterCriticalSection(&c->cs);
	local.next = NULL;
	r = PENDING;
	if (!queued_before(c, &local))   /* only when nothing of its kind waits before it */
	{
		np_lock();
		r = try_op(&local);
		np_unlock();
	}
	if (r != PENDING)
	{
		LeaveCriticalSection(&c->cs);
		if (done)
			*done = local.done;
		if (cr)   /* ReadFileEx/WriteFileEx: the routine runs later, also now */
		{
			if (r && r != ERROR_MORE_DATA)
			{
				CloseHandle(local.thread);
				SetLastError(r);
				return FALSE;
			}
			queue_routine(local.thread, cr, r, local.done, ov);
			SetLastError(0);
			return TRUE;
		}
		if (async)
		{
			if (kind == OP_CONNECT)
			{
				/* ConnectNamedPipe never completes at once: a client already connected
				 * is ERROR_PIPE_CONNECTED (no packet), one that came and went is
				 * ERROR_NO_DATA */
				if (!r)
				{
					DWORD state;
					np_lock();
					state = npi[ph->inst].state;
					np_unlock();
					SetLastError(state == NPS_CLOSING ? ERROR_NO_DATA : ERROR_PIPE_CONNECTED);
					return FALSE;
				}
				SetLastError(r);
				return FALSE;
			}
			if (r && r != ERROR_MORE_DATA)
			{
				SetLastError(r);
				return FALSE;
			}
			EnterCriticalSection(&c->cs);
			ov->Internal = to_status(r);
			ov->InternalHigh = local.done;
			if (ov->hEvent)
				SetEvent((HANDLE) ((DWORD) ov->hEvent & ~1));
			if (!(ph->notify & FILE_SKIP_SET_EVENT_ON_HANDLE_))
				SetEvent(ph->h);
			if (ph->port && !((DWORD) ov->hEvent & 1) &&
					!(ph->notify & FILE_SKIP_COMPLETION_PORT_ON_SUCCESS_))
				iocp_post(ph->port, local.done, ph->key, ov, r);
			LeaveCriticalSection(&c->cs);
			if (r)
			{
				SetLastError(r);
				return FALSE;
			}
			return TRUE;
		}
		if (kind == OP_CONNECT && !r)
		{
			DWORD state;
			np_lock();
			state = npi[ph->inst].state;
			np_unlock();
			if (state == NPS_CLOSING)
			{
				SetLastError(ERROR_NO_DATA);
				return FALSE;
			}
			SetLastError(ERROR_PIPE_CONNECTED);   /* NT: FALSE + this when already connected */
			return FALSE;
		}
		if (r)
		{
			SetLastError(r);
			return FALSE;
		}
		return TRUE;
	}

	/* it has to wait */
	op = (NPOP*) HeapAlloc(GetProcessHeap(), 0, sizeof(NPOP));
	if (!op)
	{
		LeaveCriticalSection(&c->cs);
		SetLastError(ERROR_NOT_ENOUGH_MEMORY);
		return FALSE;
	}
	*op = local;
	if (!async)
		op->waitev = CreateEventA(NULL, TRUE, FALSE, NULL);
	else
	{
		ov->Internal = 0x103;   /* STATUS_PENDING */
		ov->InternalHigh = 0;
		if (ov->hEvent)
			ResetEvent((HANDLE) ((DWORD) ov->hEvent & ~1));
		ResetEvent(ph->h);
	}
	{
		NPOP** pp = &c->ops;   /* to the end of the queue */
		while (*pp)
			pp = &(*pp)->next;
		*pp = op;
	}
	ensure_service(c);
	LeaveCriticalSection(&c->cs);
	SetEvent(c->wake);

	if (cr)
	{
		SetLastError(0);
		return TRUE;   /* queued: the routine runs when it finishes */
	}
	if (async)
	{
		SetLastError(ERROR_IO_PENDING);
		return FALSE;
	}
	WaitForSingleObject(op->waitev, INFINITE);
	CloseHandle(op->waitev);
	r = op->err;
	if (done)
		*done = op->done;
	HeapFree(GetProcessHeap(), 0, op);
	if (kind == OP_CONNECT && !r)
		return TRUE;   /* waited for the client: success */
	if (r)
	{
		SetLastError(r);
		return FALSE;
	}
	return TRUE;
}

/* ---------------- handles ---------------- */

/* a handle entry for an end: a new event handle, or h (a duplicated one); map: a
 * handle to the buffers' mapping to use, else it is opened by name */
static NPH* add_handle_h(NPCTX* c, int inst, int side, DWORD flags, DWORD access, HANDLE h, HANDLE map,
	BOOL inherit)
{
	SECURITY_ATTRIBUTES sa = { sizeof(sa), NULL, inherit };
	NPH* ph = (NPH*) HeapAlloc(GetProcessHeap(), HEAP_ZERO_MEMORY, sizeof(NPH));
	if (!ph)
		return NULL;
	ph->h = h ? h : CreateEventA(&sa, TRUE, TRUE, NULL);
	if (!ph->h)
	{
		HeapFree(GetProcessHeap(), 0, ph);
		return NULL;
	}
	ph->inst = inst;
	ph->gen = npi[inst].gen;
	ph->conn = npi[inst].conn;
	ph->side = side;
	ph->flags = flags;
	ph->access = access;
	ph->readmsg = side == 0 && (npi[inst].pipemode & PIPE_READMODE_MESSAGE);
	ph->nowait = side == 0 && (npi[inst].pipemode & PIPE_NOWAIT);
	ph->map = map ? map : OpenFileMappingA(FILE_MAP_ALL_ACCESS, FALSE, npi[inst].map);
	ph->view = ph->map ? (BYTE*) MapViewOfFile(ph->map, FILE_MAP_ALL_ACCESS, 0, 0, 0) : NULL;
	if (!ph->view)
	{
		if (ph->map)
			CloseHandle(ph->map);
		if (!h)
			CloseHandle(ph->h);
		HeapFree(GetProcessHeap(), 0, ph);
		return NULL;
	}
	ph->obj = handle_object(ph->h);
	EnterCriticalSection(&c->cs);
	ph->next = c->handles;
	c->handles = ph;
	LeaveCriticalSection(&c->cs);
	InterlockedIncrement(&np_handles);
	return ph;
}

static NPH* add_handle(NPCTX* c, int inst, int side, DWORD flags, DWORD access, BOOL inherit)
{
	NPH* ph = add_handle_h(c, inst, side, flags, access, NULL, NULL, inherit);
	if (ph)
	{
		np_lock();
		obj_add(ph);
		np_unlock();
	}
	return ph;
}

/* h was given to this process by DuplicateHandle in another: take it up */
static NPH* adopt(NPCTX* c, HANDLE h)
{
	DWORD pid = GetCurrentProcessId();
	NPXFER x;
	NPH* ph;
	int i;
	BOOL found = FALSE;
	np_lock();
	for (i = 0; i < NP_XFER_MAX; i++)
		if (npx[i].pid == pid && npx[i].h == h)
		{
			x = npx[i];
			npx[i].pid = 0;
			InterlockedDecrement(&np_xfers);
			found = TRUE;
			break;
		}
	np_unlock();
	if (!found)
		return NULL;
	ph = add_handle_h(c, x.inst, x.side, x.flags, x.access, h, x.map, FALSE);
	if (!ph)
		return NULL;
	ph->gen = x.gen;   /* the end as it was handed over (owners were counted then) */
	ph->conn = x.conn;
	ph->readmsg = x.readmsg;
	ph->nowait = x.nowait;
	np_lock();
	obj_add(ph);
	np_unlock();
	return ph;
}

/* h is not known here: an inherited (or otherwise copied) pipe handle? */
static NPH* adopt_obj(NPCTX** pc, HANDLE h)
{
	PVOID obj = handle_object(h);
	NPOBJ o;
	NPCTX* c;
	NPH* ph;
	int i;
	BOOL found = FALSE;
	if (!obj)
		return NULL;
	np_lock();
	for (i = 0; i < NP_OBJ_MAX; i++)
		if (npo[i].obj == obj)
		{
			o = npo[i];
			/* only for a live end (a freed event's memory can hold a new object) */
			found = npi[o.inst].gen == o.gen && end_open(&npi[o.inst], o.side);
			if (!found)
			{
				npo[i].obj = NULL;
				InterlockedDecrement(&np_objs);
			}
			break;
		}
	if (found)
	{
		NPINST* in = &npi[o.inst];
		int k;
		end_add(in, o.side, GetCurrentProcessId());
		for (k = 0; k < 4; k++)
			if (in->own[o.side][k] == NP_ORPHAN && in->orphan[o.side] == obj)
			{
				/* this process takes over from the handle that held it */
				int j;
				BOOL more = FALSE;
				end_del(in, o.side, NP_ORPHAN);
				for (j = 0; j < 4; j++)
					more |= in->own[o.side][j] == NP_ORPHAN;
				if (!more)
					in->orphan[o.side] = NULL;
				obj_del(obj);
				break;
			}
	}
	np_unlock();
	if (!found)
		return NULL;
	c = get_ctx(TRUE);
	ph = c ? add_handle_h(c, o.inst, o.side, o.flags, o.access, h, NULL, FALSE) : NULL;
	if (!ph)
	{
		np_lock();
		end_del(&npi[o.inst], o.side, GetCurrentProcessId());
		np_unlock();
		return NULL;
	}
	ph->gen = o.gen;
	ph->conn = o.conn;
	ph->readmsg = o.readmsg;
	ph->nowait = o.nowait;
	np_lock();
	obj_add(ph);
	np_unlock();
	*pc = c;
	return ph;
}

static NPH* lookup(NPCTX** pc, HANDLE h)
{
	NPCTX* c;
	NPH* ph = NULL;
	if (!np_handles && !np_xfers && !np_objs)
		return NULL;
	c = get_ctx(np_xfers != 0);
	if (c)
	{
		EnterCriticalSection(&c->cs);
		ph = find_handle(c, h);
		LeaveCriticalSection(&c->cs);
		if (!ph && np_xfers)
			ph = adopt(c, h);
		*pc = c;
	}
	if (!ph && np_objs)
		ph = adopt_obj(pc, h);
	return ph;
}

/* the instances called name, and the first one (-1: none); global lock held. Instances
 * whose processes have all ended are freed on the way */
static int count_instances(LPCSTR name, int* first)
{
	int i, n = 0;
	*first = -1;
	for (i = 0; i < NP_MAX; i++)
	{
		NPINST* in = &npi[i];
		if (in->state == NPS_FREE || lstrcmpiA(in->name, name))
			continue;
		{
			int s, k;
			for (s = 0; s < 2; s++)
				for (k = 0; k < 4; k++)
					if (in->own[s][k] && owner_gone(in, s, in->own[s][k]))
						in->own[s][k] = in->cnt[s][k] = 0;
		}
		maybe_free(in);
		if (in->state == NPS_FREE)
			continue;
		if (!end_open(in, 0))
			continue;   /* the server end is closed: no longer an instance */
		if (*first < 0)
			*first = i;
		n++;
	}
	return n;
}

/* MAKE_EXPORT CreateNamedPipeA_new=CreateNamedPipeA */
HANDLE WINAPI CreateNamedPipeA_new(LPCSTR name, DWORD openmode, DWORD pipemode, DWORD maxinst, DWORD outsize,
	DWORD insize, DWORD timeout, LPSECURITY_ATTRIBUTES sa)
{
	NPCTX* c;
	NPH* ph;
	int i, first, slot = -1;
	DWORD size, n;
	HANDLE map;
	if (!np_is_local_name(name))
	{
		SetLastError(ERROR_INVALID_NAME);
		return INVALID_HANDLE_VALUE;
	}
	if (lstrlenA(name) >= NP_NAMELEN || !(openmode & 3) || maxinst == 0 || maxinst > PIPE_UNLIMITED_INSTANCES ||
			((pipemode & PIPE_READMODE_MESSAGE) && !(pipemode & PIPE_TYPE_MESSAGE)))
	{
		SetLastError(ERROR_INVALID_PARAMETER);
		return INVALID_HANDLE_VALUE;
	}
	c = get_ctx(TRUE);
	if (!c)
	{
		SetLastError(ERROR_NOT_ENOUGH_MEMORY);
		return INVALID_HANDLE_VALUE;
	}
	size = outsize > insize ? outsize : insize;
	if (size < NP_MINBUF)
		size = NP_MINBUF;
	if (size > NP_MAXBUF)
		size = NP_MAXBUF;

	np_lock();
	n = count_instances(name, &first);
	if (n && (openmode & FILE_FLAG_FIRST_PIPE_INSTANCE))
	{
		np_unlock();
		SetLastError(ERROR_ACCESS_DENIED);
		return INVALID_HANDLE_VALUE;
	}
	if (n && (n >= npi[first].maxinst || (npi[first].openmode & 3) != (openmode & 3) ||
			(npi[first].pipemode & PIPE_TYPE_MESSAGE) != (pipemode & PIPE_TYPE_MESSAGE)))
	{
		np_unlock();
		SetLastError(n >= npi[first].maxinst ? ERROR_PIPE_BUSY : ERROR_ACCESS_DENIED);
		return INVALID_HANDLE_VALUE;
	}
	for (i = 0; i < NP_MAX && slot < 0; i++)
		if (npi[i].state == NPS_FREE)
			slot = i;
	if (slot < 0)
	{
		np_unlock();
		SetLastError(ERROR_NO_SYSTEM_RESOURCES);
		return INVALID_HANDLE_VALUE;
	}
	npi[slot].state = NPS_LISTENING;   /* claimed; filled in below */
	npi[slot].gen++;
	npi[slot].conn++;
	end_clear(&npi[slot], 0);
	end_clear(&npi[slot], 1);
	end_add(&npi[slot], 0, GetCurrentProcessId());
	lstrcpyA(npi[slot].name, name);
	npi[slot].openmode = openmode;
	npi[slot].pipemode = pipemode;
	npi[slot].maxinst = n ? npi[first].maxinst : maxinst;
	npi[slot].bufsize = size;
	npi[slot].timeout = timeout ? timeout : 50;
	wsprintfA(npi[slot].map, "KexNpBuf.%d.%lu", slot, npi[slot].gen);
	np_unlock();

	/* the buffers: two rings */
	map = CreateFileMappingA(INVALID_HANDLE_VALUE, NULL, PAGE_READWRITE, 0, 2 * (sizeof(RING) + size),
		npi[slot].map);
	if (map)
	{
		RING* r = (RING*) MapViewOfFile(map, FILE_MAP_ALL_ACCESS, 0, 0, 0);
		if (r)
		{
			ZeroMemory(r, sizeof(RING));
			r->size = size;
			r = (RING*) ((BYTE*) r + sizeof(RING) + size);
			ZeroMemory(r, sizeof(RING));
			r->size = size;
			UnmapViewOfFile((BYTE*) r - sizeof(RING) - size);
		}
	}
	ph = map ? add_handle(c, slot, 0, openmode, 0, sa && sa->bInheritHandle) : NULL;
	if (map)
		CloseHandle(map);   /* each end keeps its own handle to it */
	if (!ph)
	{
		np_lock();
		end_clear(&npi[slot], 0);
		npi[slot].state = NPS_FREE;
		np_unlock();
		SetLastError(ERROR_NOT_ENOUGH_MEMORY);
		return INVALID_HANDLE_VALUE;
	}
	SetLastError(0);
	return ph->h;
}

/* MAKE_EXPORT CreateNamedPipeW_new=CreateNamedPipeW */
HANDLE WINAPI CreateNamedPipeW_new(LPCWSTR nameW, DWORD openmode, DWORD pipemode, DWORD maxinst, DWORD outsize,
	DWORD insize, DWORD timeout, LPSECURITY_ATTRIBUTES sa)
{
	ALLOC_WtoA(name);
	return CreateNamedPipeA_new(nameA, openmode, pipemode, maxinst, outsize, insize, timeout, sa);
}

/* CreateFile on \\.\pipe\name (from CreateFileA_fix) */
HANDLE np_open_client(LPCSTR name, DWORD access, DWORD flags, LPSECURITY_ATTRIBUTES sa)
{
	NPCTX* c;
	NPH* ph;
	int i, first, slot = -1;
	DWORD n;

	c = get_ctx(TRUE);
	if (!c)
	{
		SetLastError(ERROR_NOT_ENOUGH_MEMORY);
		return INVALID_HANDLE_VALUE;
	}
	np_lock();
	n = count_instances(name, &first);
	if (!n)
	{
		np_unlock();
		SetLastError(ERROR_FILE_NOT_FOUND);
		return INVALID_HANDLE_VALUE;
	}
	for (i = 0; i < NP_MAX && slot < 0; i++)
		if (npi[i].state == NPS_LISTENING && end_open(&npi[i], 0) && !lstrcmpiA(npi[i].name, name))
			slot = i;
	if (slot < 0)
	{
		np_unlock();
		SetLastError(ERROR_PIPE_BUSY);
		return INVALID_HANDLE_VALUE;
	}
	if (((access & GENERIC_WRITE) && (npi[slot].openmode & 3) == PIPE_ACCESS_OUTBOUND) ||
			((access & GENERIC_READ) && (npi[slot].openmode & 3) == PIPE_ACCESS_INBOUND))
	{
		np_unlock();
		SetLastError(ERROR_ACCESS_DENIED);
		return INVALID_HANDLE_VALUE;
	}
	npi[slot].state = NPS_CONNECTED;
	end_clear(&npi[slot], 1);
	end_add(&npi[slot], 1, GetCurrentProcessId());
	{
		/* a new connection starts with empty buffers */
		RING* r;
		HANDLE map = OpenFileMappingA(FILE_MAP_ALL_ACCESS, FALSE, npi[slot].map);
		r = map ? (RING*) MapViewOfFile(map, FILE_MAP_ALL_ACCESS, 0, 0, 0) : NULL;
		if (r)
		{
			r->head = r->tail = r->msgleft = 0;
			r = (RING*) ((BYTE*) r + sizeof(RING) + npi[slot].bufsize);
			r->head = r->tail = r->msgleft = 0;
			UnmapViewOfFile((BYTE*) r - sizeof(RING) - npi[slot].bufsize);
		}
		if (map)
			CloseHandle(map);
	}
	np_unlock();

	ph = add_handle(c, slot, 1, flags, access, sa && sa->bInheritHandle);
	if (!ph)
	{
		np_lock();
		end_clear(&npi[slot], 1);
		npi[slot].state = NPS_LISTENING;
		np_unlock();
		SetLastError(ERROR_NOT_ENOUGH_MEMORY);
		return INVALID_HANDLE_VALUE;
	}
	np_lock();
	wake_side(&npi[slot], 0);   /* its ConnectNamedPipe may be waiting */
	np_unlock();
	SetLastError(0);
	return ph->h;
}

/* cancel ph's waiting operations (all threads if tid is 0, or just ov) (ctx lock held);
 * how many */
static int cancel_ops(NPCTX* c, NPH* ph, DWORD tid, LPOVERLAPPED ov)
{
	NPOP *op, *next;
	int n = 0;
	for (op = c->ops; op; op = next)
	{
		next = op->next;
		if (op->ph == ph && (!tid || op->tid == tid) && (!ov || op->ov == ov))
		{
			finish(c, op, ERROR_OPERATION_ABORTED);
			n++;
		}
	}
	return n;
}

/* CloseHandle on a pipe handle (from CloseHandle_new, before the event is closed) */
void np_close(HANDLE h)
{
	BOOL shared;
	NPCTX* c;
	NPH *ph, **pp;
	DWORD peer = 0;
	ph = lookup(&c, h);
	if (!ph)
		return;
	EnterCriticalSection(&c->cs);
	cancel_ops(c, ph, 0, NULL);
	for (pp = &c->handles; *pp; pp = &(*pp)->next)
		if (*pp == ph)
		{
			*pp = ph->next;
			break;
		}
	LeaveCriticalSection(&c->cs);

	np_lock();
	shared = npi[ph->inst].gen == ph->gen && ph->obj && !IsBadReadPtr(ph->obj, 4) &&
		*(WORD*) ((BYTE*) ph->obj + 2) > 1;
	if (shared)
	{
		/* other handles to this event exist (a child inherited it): the end stays open,
		 * held for them, and the object stays known */
		end_del(&npi[ph->inst], ph->side, GetCurrentProcessId());
		end_add(&npi[ph->inst], ph->side, NP_ORPHAN);
		npi[ph->inst].orphan[ph->side] = ph->obj;
	}
	else
		obj_del(ph->obj);
	if (!shared && npi[ph->inst].gen == ph->gen && (npi[ph->inst].conn == ph->conn || ph->side == 0))
	{
		NPINST* in = &npi[ph->inst];
		end_del(in, ph->side, GetCurrentProcessId());
		if (!end_open(in, ph->side))   /* the last handle to this end */
		{
			if (ph->side == 1 && in->state == NPS_CONNECTED)
				in->state = NPS_CLOSING;
			wake_side(in, 1 - ph->side);
			maybe_free(in);
		}
	}
	np_unlock();
	(void) peer;
	if (!shared)   /* else the buffers stay mapped here until the inheriting process has them */
	{
		UnmapViewOfFile(ph->view);
		CloseHandle(ph->map);
	}
	HeapFree(GetProcessHeap(), 0, ph);
	InterlockedDecrement(&np_handles);
}

BOOL np_read(HANDLE h, LPVOID buf, DWORD len, LPDWORD done, LPOVERLAPPED ov)
{
	NPCTX* c;
	NPH* ph = lookup(&c, h);
	if (!ph)
		return FALSE;
	if (ph->side == 1 && !(ph->access & GENERIC_READ))
	{
		SetLastError(ERROR_ACCESS_DENIED);
		return FALSE;
	}
	return start_op(c, ph, OP_READ, (BYTE*) buf, len, done, ov);
}

BOOL np_write(HANDLE h, LPCVOID buf, DWORD len, LPDWORD done, LPOVERLAPPED ov)
{
	NPCTX* c;
	NPH* ph = lookup(&c, h);
	if (!ph)
		return FALSE;
	if (ph->side == 1 && !(ph->access & GENERIC_WRITE))
	{
		SetLastError(ERROR_ACCESS_DENIED);
		return FALSE;
	}
	return start_op(c, ph, OP_WRITE, (BYTE*) buf, len, done, ov);
}

BOOL np_flush(HANDLE h)
{
	NPCTX* c;
	NPH* ph = lookup(&c, h);
	if (!ph)
		return FALSE;
	return start_op(c, ph, OP_FLUSH, NULL, 0, NULL, NULL);
}

BOOL np_associate(HANDLE h, HANDLE port, ULONG_PTR key)
{
	NPCTX* c;
	NPH* ph = lookup(&c, h);
	if (!ph)
		return FALSE;
	EnterCriticalSection(&c->cs);
	ph->port = port;
	ph->key = key;
	LeaveCriticalSection(&c->cs);
	return TRUE;
}

BOOL np_set_notify(HANDLE h, UCHAR flags)
{
	NPCTX* c;
	NPH* ph = lookup(&c, h);
	if (!ph)
		return FALSE;
	ph->notify = flags;
	return TRUE;
}

DWORD WINAPI GetProcessId_new(HANDLE process);   /* GetProcessId.c */

/* MAKE_EXPORT DuplicateHandle_new=DuplicateHandle */
BOOL WINAPI DuplicateHandle_new(HANDLE srcproc, HANDLE src, HANDLE dstproc, LPHANDLE dst, DWORD access, BOOL inherit,
	DWORD options)
{
	NPCTX* c;
	NPH* ph = NULL;
	DWORD me = GetCurrentProcessId(), target;
	HANDLE out = NULL;
	NPH copy;

	if ((np_handles || np_xfers || np_objs) && GetProcessId_new(srcproc) == me)
		ph = lookup(&c, src);
	if (!ph)
		return DuplicateHandle(srcproc, src, dstproc, dst, access, inherit, options);

	copy = *ph;
	target = GetProcessId_new(dstproc);
	if (!target)
	{
		SetLastError(ERROR_INVALID_HANDLE);
		return FALSE;
	}
	if (options & DUPLICATE_CLOSE_SOURCE)
	{
		/* the source handle goes: its waiting I/O ends, its entry goes (the end stays,
		 * held by the copy) */
		EnterCriticalSection(&c->cs);
		cancel_ops(c, ph, 0, NULL);
		LeaveCriticalSection(&c->cs);
	}
	/* the event itself (DUPLICATE_SAME_ACCESS: an event takes no file rights) */
	if (!DuplicateHandle(srcproc, src, dstproc, &out, 0, inherit,
			DUPLICATE_SAME_ACCESS | (options & DUPLICATE_CLOSE_SOURCE)))
		return FALSE;
	if (dst)
		*dst = out;

	np_lock();
	if (npi[copy.inst].gen == copy.gen)
		end_add(&npi[copy.inst], copy.side, target);
	np_unlock();

	if (target == me)
	{
		NPH* nh = add_handle_h(c, copy.inst, copy.side, copy.flags, copy.access, out, NULL, FALSE);
		if (nh)
		{
			nh->gen = copy.gen;
			nh->conn = copy.conn;
			nh->readmsg = copy.readmsg;
			nh->nowait = copy.nowait;
			np_lock();
			obj_add(nh);
			np_unlock();
		}
	}
	else
	{
		int i;
		HANDLE tmap = NULL;
		DuplicateHandle(GetCurrentProcess(), copy.map, dstproc, &tmap, 0, FALSE, DUPLICATE_SAME_ACCESS);
		np_lock();
		for (i = 0; i < NP_XFER_MAX; i++)
			if (!npx[i].pid || (npx[i].pid == target && npx[i].h == out))
			{
				if (!npx[i].pid)
					InterlockedIncrement(&np_xfers);
				npx[i].pid = target;
				npx[i].h = out;
				npx[i].inst = copy.inst;
				npx[i].gen = copy.gen;
				npx[i].conn = copy.conn;
				npx[i].side = copy.side;
				npx[i].flags = copy.flags;
				npx[i].access = copy.access;
				npx[i].readmsg = copy.readmsg;
				npx[i].nowait = copy.nowait;
				npx[i].map = tmap;
				break;
			}
		np_unlock();
	}

	if (options & DUPLICATE_CLOSE_SOURCE)
	{
		NPH** pp;
		EnterCriticalSection(&c->cs);
		for (pp = &c->handles; *pp; pp = &(*pp)->next)
			if (*pp == ph)
			{
				*pp = ph->next;
				break;
			}
		LeaveCriticalSection(&c->cs);
		np_lock();
		if (npi[copy.inst].gen == copy.gen)
			end_del(&npi[copy.inst], copy.side, me);
		obj_del(ph->obj);
		np_unlock();
		UnmapViewOfFile(ph->view);
		CloseHandle(ph->map);
		HeapFree(GetProcessHeap(), 0, ph);
		InterlockedDecrement(&np_handles);
	}
	return TRUE;
}

/* MAKE_EXPORT ConnectNamedPipe_new=ConnectNamedPipe */
BOOL WINAPI ConnectNamedPipe_new(HANDLE h, LPOVERLAPPED ov)
{
	NPCTX* c;
	NPH* ph = lookup(&c, h);
	if (!ph)
		return ConnectNamedPipe(h, ov);
	if (ph->side != 0)
	{
		SetLastError(ERROR_INVALID_FUNCTION);
		return FALSE;
	}
	np_lock();
	if (npi[ph->inst].gen == ph->gen && npi[ph->inst].state == NPS_DISCONNECTED)
	{
		npi[ph->inst].state = NPS_LISTENING;   /* ready for the next client */
		ph->conn = npi[ph->inst].conn;
	}
	np_unlock();
	return start_op(c, ph, OP_CONNECT, NULL, 0, NULL, ov);
}

/* MAKE_EXPORT DisconnectNamedPipe_new=DisconnectNamedPipe */
BOOL WINAPI DisconnectNamedPipe_new(HANDLE h)
{
	NPCTX* c;
	NPH* ph = lookup(&c, h);
	DWORD client = 0;
	if (!ph)
		return DisconnectNamedPipe(h);
	if (ph->side != 0)
	{
		SetLastError(ERROR_INVALID_FUNCTION);
		return FALSE;
	}
	np_lock();
	if (npi[ph->inst].gen == ph->gen)
	{
		NPINST* in = &npi[ph->inst];
		wake_side(in, 1);
		end_clear(in, 1);
		in->conn++;
		in->state = NPS_DISCONNECTED;
		ring_of(ph, 0)->tail = ring_of(ph, 0)->head = ring_of(ph, 0)->msgleft = 0;
		ring_of(ph, 1)->tail = ring_of(ph, 1)->head = ring_of(ph, 1)->msgleft = 0;
		ph->conn = in->conn;
	}
	np_unlock();
	EnterCriticalSection(&c->cs);
	run_ops(c);   /* the server's own waiting reads and writes fail now */
	LeaveCriticalSection(&c->cs);
	(void) client;
	return TRUE;
}

/* MAKE_EXPORT PeekNamedPipe_new=PeekNamedPipe */
BOOL WINAPI PeekNamedPipe_new(HANDLE h, LPVOID buf, DWORD size, LPDWORD read, LPDWORD avail, LPDWORD left)
{
	NPCTX* c;
	NPH* ph = lookup(&c, h);
	DWORD st, total = 0, msg = 0, copied = 0;
	RING* r;
	if (!ph)
		return PeekNamedPipe(h, buf, size, read, avail, left);
	np_lock();
	st = end_state(ph);
	if (!st)
	{
		NPINST* in = &npi[ph->inst];
		r = ring_of(ph, 1 - ph->side);
		if (!is_msgpipe(in))
		{
			total = RING_AVAIL(r);
			copied = total < size ? total : size;
			if (buf)
				ring_get(r, 0, (BYTE*) buf, copied, FALSE);
		}
		else
		{
			/* walk the messages: data bytes in all, and the current message */
			DWORD off = 0, a = RING_AVAIL(r), cur = r->msgleft;
			BOOL first = TRUE;
			for (;;)
			{
				DWORD n;
				if (!cur)
				{
					if (a - off < 4)
						break;
					ring_get(r, off, (BYTE*) &cur, 4, FALSE);
					off += 4;
					if (first && !r->msgleft)
						msg = cur;
					if (!cur)
					{
						first = FALSE;
						continue;
					}
				}
				else if (first)
					msg = cur;
				n = a - off < cur ? a - off : cur;
				if (first && buf)
				{
					copied = n < size ? n : size;
					ring_get(r, off, (BYTE*) buf, copied, FALSE);
				}
				total += n;
				off += n;
				cur -= n;
				first = FALSE;
				if (cur)
					break;   /* the rest has not arrived */
			}
			if (msg > copied)
				msg -= copied;
			else
				msg = 0;
		}
		if (!total && peer_gone(ph))
			st = ERROR_BROKEN_PIPE;
	}
	np_unlock();
	if (st)
	{
		SetLastError(st);
		return FALSE;
	}
	if (read)
		*read = copied;
	if (avail)
		*avail = total;
	if (left)
		*left = msg;
	return TRUE;
}

/* MAKE_EXPORT GetNamedPipeInfo_new=GetNamedPipeInfo */
BOOL WINAPI GetNamedPipeInfo_new(HANDLE h, LPDWORD flags, LPDWORD outsize, LPDWORD insize, LPDWORD maxinst)
{
	NPCTX* c;
	NPH* ph = lookup(&c, h);
	if (!ph)
		return GetNamedPipeInfo(h, flags, outsize, insize, maxinst);
	if (flags)
		*flags = (ph->side == 0 ? PIPE_SERVER_END : 0) | (is_msgpipe(&npi[ph->inst]) ? PIPE_TYPE_MESSAGE : 0);
	if (outsize)
		*outsize = npi[ph->inst].bufsize;
	if (insize)
		*insize = npi[ph->inst].bufsize;
	if (maxinst)
		*maxinst = npi[ph->inst].maxinst;
	return TRUE;
}

/* MAKE_EXPORT GetNamedPipeHandleStateA_new=GetNamedPipeHandleStateA */
BOOL WINAPI GetNamedPipeHandleStateA_new(HANDLE h, LPDWORD state, LPDWORD curinst, LPDWORD maxcoll,
	LPDWORD timeout, LPSTR user, DWORD usersize)
{
	NPCTX* c;
	NPH* ph = lookup(&c, h);
	if (!ph)
		return GetNamedPipeHandleStateA(h, state, curinst, maxcoll, timeout, user, usersize);
	if (state)
		*state = (ph->nowait ? PIPE_NOWAIT : 0) | (ph->readmsg ? PIPE_READMODE_MESSAGE : 0);
	if (curinst)
	{
		int first;
		np_lock();
		*curinst = count_instances(npi[ph->inst].name, &first);
		np_unlock();
	}
	if (maxcoll)
		*maxcoll = 0;
	if (timeout)
		*timeout = 0;
	if (user && usersize)
		user[0] = 0;   /* no user accounts on 9x */
	return TRUE;
}

/* MAKE_EXPORT GetNamedPipeHandleStateW_new=GetNamedPipeHandleStateW */
BOOL WINAPI GetNamedPipeHandleStateW_new(HANDLE h, LPDWORD state, LPDWORD curinst, LPDWORD maxcoll,
	LPDWORD timeout, LPWSTR user, DWORD usersize)
{
	char buf[256];
	BOOL r = GetNamedPipeHandleStateA_new(h, state, curinst, maxcoll, timeout, user ? buf : NULL, sizeof(buf));
	if (r && user && usersize)
		MultiByteToWideChar(CP_ACP, 0, buf, -1, user, usersize);
	return r;
}

/* MAKE_EXPORT SetNamedPipeHandleState_new=SetNamedPipeHandleState */
BOOL WINAPI SetNamedPipeHandleState_new(HANDLE h, LPDWORD mode, LPDWORD maxcoll, LPDWORD timeout)
{
	NPCTX* c;
	NPH* ph = lookup(&c, h);
	if (!ph)
		return SetNamedPipeHandleState(h, mode, maxcoll, timeout);
	if (mode)
	{
		if ((*mode & PIPE_READMODE_MESSAGE) && !is_msgpipe(&npi[ph->inst]))
		{
			SetLastError(ERROR_INVALID_PARAMETER);
			return FALSE;
		}
		ph->readmsg = (*mode & PIPE_READMODE_MESSAGE) != 0;
		ph->nowait = (*mode & PIPE_NOWAIT) != 0;
	}
	return TRUE;
}

/* MAKE_EXPORT WaitNamedPipeA_new=WaitNamedPipeA */
BOOL WINAPI WaitNamedPipeA_new(LPCSTR name, DWORD timeout)
{
	DWORD t0 = GetTickCount();
	if (!np_is_local_name(name))
		return WaitNamedPipeA(name, timeout);
	for (;;)
	{
		int i, first;
		BOOL ready = FALSE;
		DWORD n, deftime;
		np_lock();
		n = count_instances(name, &first);
		deftime = n ? npi[first].timeout : 0;
		for (i = 0; i < NP_MAX && !ready; i++)
			if (npi[i].state == NPS_LISTENING && end_open(&npi[i], 0) && !lstrcmpiA(npi[i].name, name))
				ready = TRUE;
		np_unlock();
		if (!n)
		{
			SetLastError(ERROR_FILE_NOT_FOUND);
			return FALSE;
		}
		if (ready)
			return TRUE;
		if (timeout == NMPWAIT_USE_DEFAULT_WAIT)
			timeout = deftime;
		if (timeout != NMPWAIT_WAIT_FOREVER && GetTickCount() - t0 >= timeout)
		{
			SetLastError(ERROR_SEM_TIMEOUT);
			return FALSE;
		}
		Sleep(10);
	}
}

/* MAKE_EXPORT WaitNamedPipeW_new=WaitNamedPipeW */
BOOL WINAPI WaitNamedPipeW_new(LPCWSTR nameW, DWORD timeout)
{
	ALLOC_WtoA(name);
	return WaitNamedPipeA_new(nameA, timeout);
}

/* MAKE_EXPORT TransactNamedPipe_new=TransactNamedPipe */
BOOL WINAPI TransactNamedPipe_new(HANDLE h, LPVOID in, DWORD inlen, LPVOID out, DWORD outlen, LPDWORD read,
	LPOVERLAPPED ov)
{
	NPCTX* c;
	NPH* ph = lookup(&c, h);
	DWORD wrote;
	if (!ph)
		return TransactNamedPipe(h, in, inlen, out, outlen, read, ov);
	if (!ph->readmsg)
	{
		SetLastError(ERROR_BAD_PIPE);
		return FALSE;
	}
	if (!start_op(c, ph, OP_WRITE, (BYTE*) in, inlen, &wrote, NULL))
		return FALSE;
	return start_op(c, ph, OP_READ, (BYTE*) out, outlen, read, ov);
}

/* MAKE_EXPORT CallNamedPipeA_new=CallNamedPipeA */
BOOL WINAPI CallNamedPipeA_new(LPCSTR name, LPVOID in, DWORD inlen, LPVOID out, DWORD outlen, LPDWORD read,
	DWORD timeout)
{
	HANDLE h;
	DWORD mode = PIPE_READMODE_MESSAGE;
	BOOL r;
	if (!np_is_local_name(name))
		return CallNamedPipeA(name, in, inlen, out, outlen, read, timeout);
	h = np_open_client(name, GENERIC_READ | GENERIC_WRITE, 0, NULL);
	if (h == INVALID_HANDLE_VALUE && GetLastError() == ERROR_PIPE_BUSY)
	{
		if (!WaitNamedPipeA_new(name, timeout))
			return FALSE;
		h = np_open_client(name, GENERIC_READ | GENERIC_WRITE, 0, NULL);
	}
	if (h == INVALID_HANDLE_VALUE)
		return FALSE;
	r = SetNamedPipeHandleState_new(h, &mode, NULL, NULL) &&
		TransactNamedPipe_new(h, in, inlen, out, outlen, read, NULL);
	np_close(h);
	CloseHandle(h);
	return r;
}

/* MAKE_EXPORT CallNamedPipeW_new=CallNamedPipeW */
BOOL WINAPI CallNamedPipeW_new(LPCWSTR nameW, LPVOID in, DWORD inlen, LPVOID out, DWORD outlen, LPDWORD read,
	DWORD timeout)
{
	ALLOC_WtoA(name);
	return CallNamedPipeA_new(nameA, in, inlen, out, outlen, read, timeout);
}

static BOOL pipe_pid(HANDLE h, int side, PULONG pid)
{
	NPCTX* c;
	NPH* ph = lookup(&c, h);
	if (!ph)
	{
		SetLastError(ERROR_INVALID_HANDLE);
		return FALSE;
	}
	if (!pid)
	{
		SetLastError(ERROR_INVALID_PARAMETER);
		return FALSE;
	}
	np_lock();
	*pid = npi[ph->inst].gen == ph->gen ? end_first(&npi[ph->inst], side) : 0;
	np_unlock();
	if (!*pid)
	{
		SetLastError(ERROR_PIPE_NOT_CONNECTED);
		return FALSE;
	}
	return TRUE;
}

/* MAKE_EXPORT GetNamedPipeClientProcessId_new=GetNamedPipeClientProcessId */
BOOL WINAPI GetNamedPipeClientProcessId_new(HANDLE h, PULONG pid)
{
	return pipe_pid(h, 1, pid);
}

/* MAKE_EXPORT GetNamedPipeServerProcessId_new=GetNamedPipeServerProcessId */
BOOL WINAPI GetNamedPipeServerProcessId_new(HANDLE h, PULONG pid)
{
	return pipe_pid(h, 0, pid);
}

/* MAKE_EXPORT GetNamedPipeClientSessionId_new=GetNamedPipeClientSessionId */
BOOL WINAPI GetNamedPipeClientSessionId_new(HANDLE h, PULONG id)
{
	ULONG pid;
	if (!pipe_pid(h, 1, &pid))
		return FALSE;
	if (id)
		*id = 0;   /* one session on 9x */
	return TRUE;
}

/* MAKE_EXPORT GetNamedPipeServerSessionId_new=GetNamedPipeServerSessionId */
BOOL WINAPI GetNamedPipeServerSessionId_new(HANDLE h, PULONG id)
{
	ULONG pid;
	if (!pipe_pid(h, 0, &pid))
		return FALSE;
	if (id)
		*id = 0;
	return TRUE;
}

/* MAKE_EXPORT GetOverlappedResult_new=GetOverlappedResult */
BOOL WINAPI GetOverlappedResult_new(HANDLE h, LPOVERLAPPED ov, LPDWORD done, BOOL wait)
{
	DWORD err;
	if (!np_is(h))
		return GetOverlappedResult(h, ov, done, wait);
	if (ov->Internal == 0x103)   /* STATUS_PENDING */
	{
		if (!wait)
		{
			SetLastError(ERROR_IO_INCOMPLETE);
			return FALSE;
		}
		while (*(volatile ULONG_PTR*) &ov->Internal == 0x103)
			WaitForSingleObject(ov->hEvent ? (HANDLE) ((DWORD) ov->hEvent & ~1) : h, 100);
	}
	if (done)
		*done = ov->InternalHigh;
	err = from_status(ov->Internal);
	if (err)
	{
		SetLastError(err);
		return FALSE;
	}
	return TRUE;
}

/* MAKE_EXPORT ReadFileEx_new=ReadFileEx */
BOOL WINAPI ReadFileEx_new(HANDLE h, LPVOID buf, DWORD len, LPOVERLAPPED ov, LPOVERLAPPED_COMPLETION_ROUTINE cr)
{
	NPCTX* c;
	NPH* ph = lookup(&c, h);
	if (!ph)
		return ReadFileEx(h, buf, len, ov, cr);
	if (!ov || !cr)
	{
		SetLastError(ERROR_INVALID_PARAMETER);
		return FALSE;
	}
	return start_op_cr(c, ph, OP_READ, (BYTE*) buf, len, NULL, ov, cr);
}

/* MAKE_EXPORT WriteFileEx_new=WriteFileEx */
BOOL WINAPI WriteFileEx_new(HANDLE h, LPCVOID buf, DWORD len, LPOVERLAPPED ov, LPOVERLAPPED_COMPLETION_ROUTINE cr)
{
	NPCTX* c;
	NPH* ph = lookup(&c, h);
	if (!ph)
		return WriteFileEx(h, buf, len, ov, cr);
	if (!ov || !cr)
	{
		SetLastError(ERROR_INVALID_PARAMETER);
		return FALSE;
	}
	return start_op_cr(c, ph, OP_WRITE, (BYTE*) buf, len, NULL, ov, cr);
}

/* MAKE_EXPORT CancelIo_new=CancelIo */
BOOL WINAPI CancelIo_new(HANDLE h)
{
	NPCTX* c;
	NPH* ph = lookup(&c, h);
	if (!ph)
		return CancelIo(h);
	EnterCriticalSection(&c->cs);
	cancel_ops(c, ph, GetCurrentThreadId(), NULL);
	LeaveCriticalSection(&c->cs);
	return TRUE;
}

/* MAKE_EXPORT CancelIoEx_new=CancelIoEx */
BOOL WINAPI CancelIoEx_new(HANDLE h, LPOVERLAPPED ov)
{
	NPCTX* c;
	NPH* ph = lookup(&c, h);
	int n;
	if (!ph)
	{
		/* 9x devices: CancelIo is per thread; this is the nearest */
		if (!CancelIo(h))
			return FALSE;
		return TRUE;
	}
	EnterCriticalSection(&c->cs);
	n = cancel_ops(c, ph, 0, ov);
	LeaveCriticalSection(&c->cs);
	if (!n)
	{
		SetLastError(ERROR_NOT_FOUND);
		return FALSE;
	}
	return TRUE;
}

void np_process_attach(void)
{
	DWORD pid = GetCurrentProcessId();
	int i;
	/* a stale entry of an ended process that had this id */
	np_lock();
	for (i = 0; i < NP_CTX_MAX; i++)
		if (npctx[i].pid == pid)
			npctx[i].pid = 0;
	np_unlock();
}

/* the process is ending: its ends close, so its peers see the pipe broken at once.
 * Its other threads are gone already (and may have held the context's lock), so the
 * handles are walked without it and nothing is freed */
void np_process_detach(void)
{
	NPCTX* c = get_ctx(FALSE);
	DWORD pid = GetCurrentProcessId();
	int i;
	if (c)
	{
		NPH* ph;
		for (ph = c->handles; ph; ph = ph->next)
		{
			DWORD peer = 0;
			NPINST* in = &npi[ph->inst];
			np_lock();
			obj_del(ph->obj);
			if (in->gen == ph->gen && (in->conn == ph->conn || ph->side == 0))
			{
				end_del(in, ph->side, pid);
				if (!end_open(in, ph->side))
				{
					if (ph->side == 1 && in->state == NPS_CONNECTED)
						in->state = NPS_CLOSING;
					wake_side(in, 1 - ph->side);
					maybe_free(in);
				}
			}
			np_unlock();
			(void) peer;
			InterlockedDecrement(&np_handles);
		}
		c->handles = NULL;
	}
	np_lock();
	for (i = 0; i < NP_CTX_MAX; i++)
		if (npctx[i].pid == pid)
			npctx[i].pid = 0;
	np_unlock();
}

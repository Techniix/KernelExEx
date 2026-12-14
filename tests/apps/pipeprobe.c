/*
 * pipeprobe.exe: local named pipes and I/O completion ports on Windows 9x + KernelExEx
 * (apilibs/kexbases/Kernel32/NamedPipes.c). Output: C:\PIPEPROBE.TXT, one PASS/FAIL line
 * per check. Run without arguments: it is the server and starts itself as the client
 * ("client", "killme"). GPLv2.
 *
 * The first part is Firefox 68's IPC channel (ipc_channel_win.cc): a duplex, overlapped,
 * byte-mode first instance, an overlapped ConnectNamedPipe, the client opening it with
 * CreateFile, reads and writes reported through a completion port (also when they finish
 * at once), a message bigger than the pipe's buffer, and the broken pipe when the client
 * ends.
 */
#include <windows.h>

/* no C runtime */
int memcmp(const void *a, const void *b, size_t n)
{
	const BYTE *x = a, *y = b;
	for (; n; n--, x++, y++)
		if (*x != *y)
			return *x - *y;
	return 0;
}

void *memset(void *d, int c, size_t n)
{
	BYTE *p = d;
	while (n--)
		*p++ = (BYTE) c;
	return d;
}

void *memcpy(void *d, const void *s, size_t n)
{
	BYTE *p = d;
	const BYTE *q = s;
	while (n--)
		*p++ = *q++;
	return d;
}

char *strstr(const char *h, const char *n)
{
	int l = lstrlenA(n);
	for (; *h; h++)
		if (!memcmp(h, n, l))
			return (char *) h;
	return NULL;
}

#define NAME_FF L"\\\\.\\pipe\\chrome.kexprobe.1"
#define NAME_MSG "\\\\.\\pipe\\kexprobe.msg"
#define NAME_KILL "\\\\.\\pipe\\kexprobe.kill"
#define NAME_INH "\\\\.\\pipe\\kexprobe.inherit"
#define NAME_DUP "\\\\.\\pipe\\chrome.kexprobe.dup"
#define BIG (300 * 1024)

static HANDLE out;
static int fails;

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

static void check(BOOL ok, const char *what, DWORD a, DWORD b)
{
	put("%s %s (%lu, %lu)\r\n", ok ? "PASS" : "FAIL", what, a, b);
	if (!ok)
		fails++;
}

static BYTE big[BIG], got[BIG];

static void fill(BYTE *p, DWORD n, BYTE seed)
{
	DWORD i;
	for (i = 0; i < n; i++)
		p[i] = (BYTE) (i * 7 + seed);
}

static HANDLE spawn_inherit(const char *arg, BOOL inherit);

static HANDLE spawn(const char *arg)
{
	return spawn_inherit(arg, FALSE);
}

static HANDLE spawn_inherit(const char *arg, BOOL inherit)
{
	char me[MAX_PATH], cmd[MAX_PATH + 32];
	STARTUPINFOA si;
	PROCESS_INFORMATION pi;
	GetModuleFileNameA(NULL, me, sizeof(me));
	wsprintfA(cmd, "\"%s\" %s", me, arg);
	ZeroMemory(&si, sizeof(si));
	si.cb = sizeof(si);
	if (!CreateProcessA(NULL, cmd, NULL, NULL, inherit, 0, NULL, NULL, &si, &pi))
		return NULL;
	CloseHandle(pi.hThread);
	return pi.hProcess;
}

/* the client process of the Firefox-style part */
static void client(void)
{
	HANDLE p, ev;
	OVERLAPPED ov;
	DWORD n = 0, i;
	char buf[64];
	BOOL ok;
	for (i = 0; i < 50; i++)
	{
		p = CreateFileW(NAME_FF, GENERIC_READ | GENERIC_WRITE, 0, NULL, OPEN_EXISTING,
			SECURITY_SQOS_PRESENT | SECURITY_IDENTIFICATION | FILE_FLAG_OVERLAPPED, NULL);
		if (p != INVALID_HANDLE_VALUE)
			break;
		Sleep(100);
	}
	if (p == INVALID_HANDLE_VALUE)
		ExitProcess(10);
	ev = CreateEventA(NULL, TRUE, FALSE, NULL);
	ZeroMemory(&ov, sizeof(ov));
	ov.hEvent = ev;
	ok = WriteFile(p, "hello from the child", 20, &n, &ov);
	if (!ok && GetLastError() == ERROR_IO_PENDING)
		ok = GetOverlappedResult(p, &ov, &n, TRUE);
	if (!ok || n != 20)
		ExitProcess(11);
	ZeroMemory(&ov, sizeof(ov));
	ov.hEvent = ev;
	ok = ReadFile(p, buf, sizeof(buf), &n, &ov);
	if (!ok && GetLastError() == ERROR_IO_PENDING)
		ok = GetOverlappedResult(p, &ov, &n, TRUE);
	if (!ok || n != 5 || memcmp(buf, "reply", 5))
		ExitProcess(12);
	fill(big, BIG, 3);
	ZeroMemory(&ov, sizeof(ov));
	ov.hEvent = ev;
	ok = WriteFile(p, big, BIG, &n, &ov);
	if (!ok && GetLastError() == ERROR_IO_PENDING)
		ok = GetOverlappedResult(p, &ov, &n, TRUE);
	if (!ok || n != BIG)
		ExitProcess(13);
	ExitProcess(0);   /* without closing: the end closes as the process ends */
}

/* the child of the DuplicateHandle part: serves a pipe whose handle the parent made */
static void dupserver(void)
{
	HANDLE h = NULL, f;
	DWORD n, i;
	char buf[64];
	BOOL ok;
	for (i = 0; i < 100 && !h; i++)   /* the parent writes the handle value here */
	{
		f = CreateFileA("C:\\PIPEDUP.TXT", GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_WRITE, NULL, OPEN_EXISTING,
			0, NULL);
		if (f != INVALID_HANDLE_VALUE)
		{
			if (ReadFile(f, &h, 4, &n, NULL) && n != 4)
				h = NULL;
			CloseHandle(f);
		}
		if (!h)
			Sleep(100);
	}
	if (!h)
		ExitProcess(30);
	if (GetFileType(h) != FILE_TYPE_PIPE)
		ExitProcess(31);
	ok = ConnectNamedPipe(h, NULL) || GetLastError() == ERROR_PIPE_CONNECTED;
	if (!ok)
		ExitProcess(32);
	if (!ReadFile(h, buf, sizeof(buf), &n, NULL) || n != 9 || memcmp(buf, "dup hello", 9))
		ExitProcess(33);
	if (!WriteFile(h, "dup reply", 9, &n, NULL))
		ExitProcess(34);
	FlushFileBuffers(h);
	CloseHandle(h);
	ExitProcess(0);
}

static void dup_part(void)
{
	HANDLE s, s2, child, sent = NULL, f, c;
	DWORD n, code;
	char buf[64];
	BOOL ok;
	/* Firefox's CreateTransport: the server pipe, a duplicate in this process, the
	 * original closed, then the duplicate handed to the serving process */
	s = CreateNamedPipeA(NAME_DUP, PIPE_ACCESS_DUPLEX | FILE_FLAG_FIRST_PIPE_INSTANCE, PIPE_TYPE_BYTE, 1, 4096,
		4096, 5000, NULL);
	ok = DuplicateHandle(GetCurrentProcess(), s, GetCurrentProcess(), &s2, 0, FALSE, DUPLICATE_SAME_ACCESS);
	check(ok && s2 != s, "DuplicateHandle(pipe) in the same process", (DWORD) s2, GetLastError());
	CloseHandle(s);
	check(GetFileType(s2) == FILE_TYPE_PIPE, "the duplicate is still the pipe after the original is closed",
		GetFileType(s2), 0);
	DeleteFileA("C:\\PIPEDUP.TXT");
	child = spawn("dupserver");
	ok = DuplicateHandle(GetCurrentProcess(), s2, child, &sent, 0, FALSE,
		DUPLICATE_CLOSE_SOURCE | DUPLICATE_SAME_ACCESS);
	check(ok, "DuplicateHandle(pipe) into the child, closing the source", (DWORD) sent, GetLastError());
	f = CreateFileA("C:\\PIPEDUP.TXT", GENERIC_WRITE, FILE_SHARE_READ, NULL, CREATE_ALWAYS, 0, NULL);
	WriteFile(f, &sent, 4, &n, NULL);
	CloseHandle(f);
	c = CreateFileA(NAME_DUP, GENERIC_READ | GENERIC_WRITE, 0, NULL, OPEN_EXISTING, 0, NULL);
	check(c != INVALID_HANDLE_VALUE, "a client opens the pipe now served by the child", (DWORD) c, GetLastError());
	ok = WriteFile(c, "dup hello", 9, &n, NULL);
	ok = ok && ReadFile(c, buf, sizeof(buf), &n, NULL) && n == 9 && !memcmp(buf, "dup reply", 9);
	check(ok, "the child reads and answers through the handed-over handle", n, GetLastError());
	WaitForSingleObject(child, 15000);
	GetExitCodeProcess(child, &code);
	check(code == 0, "the serving child's own checks passed (exit code)", code, 0);
	ok = ReadFile(c, buf, sizeof(buf), &n, NULL);
	check(!ok && GetLastError() == ERROR_BROKEN_PIPE, "the child closed it: ERROR_BROKEN_PIPE", ok, GetLastError());
	CloseHandle(c);
	CloseHandle(child);
}

/* the child of the inheritance part: its command line names an inherited server end */
static void inhserver(const char *cmd)
{
	const char *p = strstr(cmd, " inhserver ") + 11;
	DWORD h = 0, n;
	char buf[32];
	while (*p >= '0' && *p <= '9')
		h = h * 10 + (*p++ - '0');
	if (GetFileType((HANDLE) h) != FILE_TYPE_PIPE)
		ExitProcess(40);
	if (!ConnectNamedPipe((HANDLE) h, NULL) && GetLastError() != ERROR_PIPE_CONNECTED)
		ExitProcess(41);
	if (!ReadFile((HANDLE) h, buf, sizeof(buf), &n, NULL) || n != 7 || memcmp(buf, "inherit", 7))
		ExitProcess(42);
	if (!WriteFile((HANDLE) h, "it works", 8, &n, NULL))
		ExitProcess(43);
	FlushFileBuffers((HANDLE) h);
	ExitProcess(0);
}

/* what 9x's handle table says about handle h: the object, its type and reference count */
static void show_handle(const char *what, HANDLE h)
{
	BYTE *pdb, *obj = NULL;
	DWORD *table, i = (DWORD) h / 4;
	__asm__ volatile ("movl %%fs:0x30, %0" : "=r" (pdb));
	table = *(DWORD **) (pdb + 0x44);
	if (table && i < table[0])
		obj = (BYTE *) table[2 + i * 2];
	put("  %s: handle %lx flags %lx object %lx type %x refs %x\r\n", what, (DWORD) h,
		table && i < table[0] ? table[1 + i * 2] : 0, (DWORD) obj, obj ? *(WORD *) obj : 0, obj ? *(WORD *) (obj + 2) : 0);
}

static void inherit_part(void)
{
	SECURITY_ATTRIBUTES sa = { sizeof(sa), NULL, TRUE };
	HANDLE s, child, c;
	DWORD n, code = 99;
	char arg[32], buf[32];
	BOOL ok;
	s = CreateNamedPipeA(NAME_INH, PIPE_ACCESS_DUPLEX, PIPE_TYPE_BYTE, 1, 4096, 4096, 0, &sa);
	check(s != INVALID_HANDLE_VALUE, "CreateNamedPipeA with an inheritable handle", (DWORD) s, GetLastError());
	wsprintfA(arg, "inhserver %lu", (DWORD) s);
	show_handle("before the child", s);
	child = spawn_inherit(arg, TRUE);
	show_handle("after the child started", s);
	CloseHandle(s);   /* only the child's copy serves it now */
	c = CreateFileA(NAME_INH, GENERIC_READ | GENERIC_WRITE, 0, NULL, OPEN_EXISTING, 0, NULL);
	check(c != INVALID_HANDLE_VALUE, "a client opens the pipe the child inherited", (DWORD) c, GetLastError());
	ok = WriteFile(c, "inherit", 7, &n, NULL) && ReadFile(c, buf, sizeof(buf), &n, NULL) && n == 8 &&
		!memcmp(buf, "it works", 8);
	check(ok, "the child serves it through the inherited handle", n, GetLastError());
	if (child)
	{
		WaitForSingleObject(child, 15000);
		GetExitCodeProcess(child, &code);
		CloseHandle(child);
	}
	check(code == 0, "the inheriting child's own checks passed (exit code)", code, 0);
	CloseHandle(c);
}

static DWORD apc_err[2], apc_bytes[2];
static int apc_calls[2];

static VOID CALLBACK read_done(DWORD err, DWORD n, LPOVERLAPPED ov)
{
	(void) ov;
	apc_err[0] = err;
	apc_bytes[0] = n;
	apc_calls[0]++;
}

static VOID CALLBACK write_done(DWORD err, DWORD n, LPOVERLAPPED ov)
{
	(void) ov;
	apc_err[1] = err;
	apc_bytes[1] = n;
	apc_calls[1]++;
}

/* ReadFileEx/WriteFileEx: completion routines at the next alertable wait */
static void routine_part(void)
{
	HANDLE s, c;
	OVERLAPPED ro, wo;
	char buf[32];
	BOOL ok;
	s = CreateNamedPipeA("\\\\.\\pipe\\kexprobe.apc", PIPE_ACCESS_DUPLEX | FILE_FLAG_OVERLAPPED, PIPE_TYPE_BYTE,
		1, 4096, 4096, 0, NULL);
	c = CreateFileA("\\\\.\\pipe\\kexprobe.apc", GENERIC_READ | GENERIC_WRITE, 0, NULL, OPEN_EXISTING,
		FILE_FLAG_OVERLAPPED, NULL);
	ZeroMemory(&ro, sizeof(ro));
	ZeroMemory(&wo, sizeof(wo));
	ok = ReadFileEx(s, buf, sizeof(buf), &ro, read_done);
	check(ok && apc_calls[0] == 0, "ReadFileEx on a pipe with no data is queued", ok, GetLastError());
	ok = WriteFileEx(c, "routine", 7, &wo, write_done);
	check(ok && apc_calls[1] == 0, "WriteFileEx: the routine waits for an alertable wait", ok, GetLastError());
	SleepEx(3000, TRUE);
	SleepEx(500, TRUE);
	check(apc_calls[1] == 1 && apc_err[1] == 0 && apc_bytes[1] == 7, "the write's routine ran (7 bytes)",
		apc_calls[1], apc_bytes[1]);
	check(apc_calls[0] == 1 && apc_err[0] == 0 && apc_bytes[0] == 7 && !memcmp(buf, "routine", 7),
		"the read's routine ran with the data", apc_calls[0], apc_bytes[0]);
	CloseHandle(c);
	CloseHandle(s);
}

static void killme(void)
{
	HANDLE p = CreateFileA(NAME_KILL, GENERIC_READ | GENERIC_WRITE, 0, NULL, OPEN_EXISTING, 0, NULL);
	DWORD n;
	if (p == INVALID_HANDLE_VALUE)
		ExitProcess(20);
	WriteFile(p, "x", 1, &n, NULL);
	Sleep(INFINITE);   /* the server ends this process */
}

static void firefox_part(void)
{
	HANDLE p, p2, port, child, ev;
	OVERLAPPED ovc, ovr, ovw, *pov;
	DWORD n, key, code, total;
	BOOL ok;
	char buf[64];

	p = CreateNamedPipeW(NAME_FF, PIPE_ACCESS_DUPLEX | FILE_FLAG_OVERLAPPED | FILE_FLAG_FIRST_PIPE_INSTANCE,
		PIPE_TYPE_BYTE | PIPE_READMODE_BYTE, 1, 4096, 4096, 5000, NULL);
	check(p != INVALID_HANDLE_VALUE, "CreateNamedPipeW (duplex, overlapped, first instance)", (DWORD) p,
		GetLastError());
	if (p == INVALID_HANDLE_VALUE)
		return;
	p2 = CreateNamedPipeW(NAME_FF, PIPE_ACCESS_DUPLEX | FILE_FLAG_OVERLAPPED | FILE_FLAG_FIRST_PIPE_INSTANCE,
		PIPE_TYPE_BYTE | PIPE_READMODE_BYTE, 1, 4096, 4096, 5000, NULL);
	check(p2 == INVALID_HANDLE_VALUE && GetLastError() == ERROR_ACCESS_DENIED,
		"a second first instance is refused (ERROR_ACCESS_DENIED)", (DWORD) p2, GetLastError());
	check(GetFileType(p) == FILE_TYPE_PIPE, "GetFileType is FILE_TYPE_PIPE", GetFileType(p), 0);
	port = CreateIoCompletionPort(p, NULL, 7, 1);
	check(port != NULL, "CreateIoCompletionPort(pipe)", (DWORD) port, GetLastError());

	ZeroMemory(&ovc, sizeof(ovc));
	ok = ConnectNamedPipe(p, &ovc);
	check(!ok && GetLastError() == ERROR_IO_PENDING, "ConnectNamedPipe(overlapped) is pending", ok, GetLastError());
	child = spawn("client");
	check(child != NULL, "client process started", (DWORD) child, GetLastError());
	ok = GetQueuedCompletionStatus(port, &n, &key, &pov, 15000);
	check(ok && key == 7 && pov == &ovc, "the connect completes through the port", ok, GetLastError());

	ZeroMemory(&ovr, sizeof(ovr));
	ok = ReadFile(p, buf, sizeof(buf), &n, &ovr);
	check(ok || GetLastError() == ERROR_IO_PENDING, "ReadFile(overlapped)", ok, GetLastError());
	ok = GetQueuedCompletionStatus(port, &n, &key, &pov, 15000);
	check(ok && pov == &ovr && n == 20 && !memcmp(buf, "hello from the child", 20),
		"the read completes through the port with the child's data", n, GetLastError());

	ZeroMemory(&ovw, sizeof(ovw));
	ok = WriteFile(p, "reply", 5, &n, &ovw);
	check(ok || GetLastError() == ERROR_IO_PENDING, "WriteFile(overlapped)", ok, GetLastError());
	ok = GetQueuedCompletionStatus(port, &n, &key, &pov, 15000);
	check(ok && pov == &ovw && n == 5, "the write completes through the port (also when at once)", n,
		GetLastError());

	/* a message bigger than the pipe's buffer */
	total = 0;
	while (total < BIG)
	{
		ZeroMemory(&ovr, sizeof(ovr));
		ok = ReadFile(p, got + total, BIG - total, &n, &ovr);
		if (!ok && GetLastError() != ERROR_IO_PENDING)
			break;
		ok = GetQueuedCompletionStatus(port, &n, &key, &pov, 15000);
		if (!ok)
			break;
		total += n;
	}
	fill(big, BIG, 3);
	check(total == BIG && !memcmp(big, got, BIG), "300 KB from the child arrive whole and in order", total, 0);

	/* the child has ended: the next read fails with a broken pipe */
	WaitForSingleObject(child, 15000);
	GetExitCodeProcess(child, &code);
	check(code == 0, "the client's own checks passed (exit code)", code, 0);
	ZeroMemory(&ovr, sizeof(ovr));
	ok = ReadFile(p, buf, sizeof(buf), &n, &ovr);
	if (!ok && GetLastError() == ERROR_IO_PENDING)
	{
		ok = GetQueuedCompletionStatus(port, &n, &key, &pov, 15000);
		check(!ok && pov == &ovr && GetLastError() == ERROR_BROKEN_PIPE,
			"the read ends with ERROR_BROKEN_PIPE through the port", ok, GetLastError());
	}
	else
		check(!ok && GetLastError() == ERROR_BROKEN_PIPE, "the read fails with ERROR_BROKEN_PIPE", ok,
			GetLastError());
	CloseHandle(child);

	/* GetOverlappedResult and the handle as the wait object */
	ev = CreateEventA(NULL, TRUE, FALSE, NULL);
	ZeroMemory(&ovr, sizeof(ovr));
	ovr.hEvent = ev;
	ok = PostQueuedCompletionStatus(port, 3, 9, &ovr);
	ok = ok && GetQueuedCompletionStatus(port, &n, &key, &pov, 1000) && n == 3 && key == 9 && pov == &ovr;
	check(ok, "PostQueuedCompletionStatus / GetQueuedCompletionStatus", ok, GetLastError());
	ok = GetQueuedCompletionStatus(port, &n, &key, &pov, 200);
	check(!ok && !pov && GetLastError() == WAIT_TIMEOUT, "an empty port times out", ok, GetLastError());
	CloseHandle(ev);
	CloseHandle(p);
	CloseHandle(port);
}

static DWORD WINAPI msg_client(LPVOID arg)
{
	HANDLE c = CreateFileA(NAME_MSG, GENERIC_READ | GENERIC_WRITE, 0, NULL, OPEN_EXISTING, 0, NULL);
	DWORD n, mode = PIPE_READMODE_MESSAGE;
	char buf[64];
	(void) arg;
	if (c == INVALID_HANDLE_VALUE)
		return 1;
	WriteFile(c, "first", 5, &n, NULL);
	WriteFile(c, "", 0, &n, NULL);
	WriteFile(c, "the third message", 17, &n, NULL);
	/* answer one transaction */
	SetNamedPipeHandleState(c, &mode, NULL, NULL);
	if (ReadFile(c, buf, sizeof(buf), &n, NULL) && n == 4 && !memcmp(buf, "ping", 4))
		WriteFile(c, "pong!", 5, &n, NULL);
	Sleep(500);
	CloseHandle(c);
	return 0;
}

static void message_part(void)
{
	HANDLE s, t;
	DWORD n, avail, left, flags = 0, maxi = 0, cpid = 0, tid, mode;
	char buf[64];
	BOOL ok;

	s = CreateNamedPipeA(NAME_MSG, PIPE_ACCESS_DUPLEX, PIPE_TYPE_MESSAGE | PIPE_READMODE_MESSAGE, 2, 512, 512, 0,
		NULL);
	check(s != INVALID_HANDLE_VALUE, "CreateNamedPipeA (message pipe)", (DWORD) s, GetLastError());
	if (s == INVALID_HANDLE_VALUE)
		return;
	ok = GetNamedPipeInfo(s, &flags, NULL, NULL, &maxi);
	check(ok && flags == (PIPE_SERVER_END | PIPE_TYPE_MESSAGE) && maxi == 2, "GetNamedPipeInfo", flags, maxi);
	t = CreateThread(NULL, 0, msg_client, NULL, 0, &tid);
	ok = ConnectNamedPipe(s, NULL);
	check(ok || GetLastError() == ERROR_PIPE_CONNECTED, "ConnectNamedPipe (synchronous)", ok, GetLastError());
	Sleep(300);
	ok = PeekNamedPipe(s, buf, 2, &n, &avail, &left);
	check(ok && n == 2 && avail == 22 && left == 3, "PeekNamedPipe: 2 of 5 copied, 22 bytes in all, 3 left", avail,
		left);
	ok = ReadFile(s, buf, 3, &n, NULL);
	check(!ok && GetLastError() == ERROR_MORE_DATA && n == 3, "a small buffer gets ERROR_MORE_DATA", n,
		GetLastError());
	ok = ReadFile(s, buf, sizeof(buf), &n, NULL);
	check(ok && n == 2 && !memcmp(buf, "st", 2), "then the rest of the message", n, GetLastError());
	ok = ReadFile(s, buf, sizeof(buf), &n, NULL);
	check(ok && n == 0, "an empty message", n, GetLastError());
	ok = ReadFile(s, buf, sizeof(buf), &n, NULL);
	check(ok && n == 17, "the third message whole", n, GetLastError());
	{
		typedef BOOL (WINAPI *gcp_t)(HANDLE, PULONG);
		gcp_t gcp = (gcp_t) GetProcAddress(GetModuleHandleA("kernel32.dll"), "GetNamedPipeClientProcessId");
		ok = gcp && gcp(s, &cpid);
	}
	check(ok && cpid == GetCurrentProcessId(), "GetNamedPipeClientProcessId", cpid, GetLastError());
	ok = TransactNamedPipe(s, "ping", 4, buf, sizeof(buf), &n, NULL);
	check(ok && n == 5 && !memcmp(buf, "pong!", 5), "TransactNamedPipe", n, GetLastError());
	WaitForSingleObject(t, 5000);
	CloseHandle(t);
	ok = ReadFile(s, buf, sizeof(buf), &n, NULL);
	check(!ok && GetLastError() == ERROR_BROKEN_PIPE, "after the client closes: ERROR_BROKEN_PIPE", ok,
		GetLastError());
	ok = ConnectNamedPipe(s, NULL);
	check(!ok && GetLastError() == ERROR_NO_DATA, "ConnectNamedPipe before Disconnect: ERROR_NO_DATA", ok,
		GetLastError());
	ok = DisconnectNamedPipe(s);
	check(ok, "DisconnectNamedPipe", ok, GetLastError());
	mode = PIPE_READMODE_MESSAGE | PIPE_NOWAIT;
	SetNamedPipeHandleState(s, &mode, NULL, NULL);
	ok = ConnectNamedPipe(s, NULL);
	check(!ok && GetLastError() == ERROR_PIPE_LISTENING, "PIPE_NOWAIT connect with no client: ERROR_PIPE_LISTENING",
		ok, GetLastError());
	ok = WaitNamedPipeA(NAME_MSG, 100);
	check(ok, "WaitNamedPipeA sees the listening instance", ok, GetLastError());
	{
		HANDLE c = CreateFileA(NAME_MSG, GENERIC_READ | GENERIC_WRITE, 0, NULL, OPEN_EXISTING, 0, NULL);
		HANDLE c2 = CreateFileA(NAME_MSG, GENERIC_READ | GENERIC_WRITE, 0, NULL, OPEN_EXISTING, 0, NULL);
		check(c != INVALID_HANDLE_VALUE, "a new client after DisconnectNamedPipe", (DWORD) c, GetLastError());
		check(c2 == INVALID_HANDLE_VALUE && GetLastError() == ERROR_PIPE_BUSY, "a second client: ERROR_PIPE_BUSY",
			(DWORD) c2, GetLastError());
		ok = ConnectNamedPipe(s, NULL);
		check(!ok && GetLastError() == ERROR_PIPE_CONNECTED, "ConnectNamedPipe after it: ERROR_PIPE_CONNECTED", ok,
			GetLastError());
		DisconnectNamedPipe(s);
		ok = WriteFile(c, "x", 1, &n, NULL);
		check(!ok && GetLastError() == ERROR_PIPE_NOT_CONNECTED, "the disconnected client: ERROR_PIPE_NOT_CONNECTED",
			ok, GetLastError());
		CloseHandle(c);
	}
	CloseHandle(s);
	{
		HANDLE c = CreateFileA(NAME_MSG, GENERIC_READ, 0, NULL, OPEN_EXISTING, 0, NULL);
		check(c == INVALID_HANDLE_VALUE && GetLastError() == ERROR_FILE_NOT_FOUND,
			"the closed pipe is gone: ERROR_FILE_NOT_FOUND", (DWORD) c, GetLastError());
	}
}

static void kill_part(void)
{
	HANDLE s, child;
	DWORD n, t0;
	char buf[8];
	BOOL ok;
	s = CreateNamedPipeA(NAME_KILL, PIPE_ACCESS_DUPLEX, PIPE_TYPE_BYTE, 1, 0, 0, 0, NULL);
	child = spawn("killme");
	ok = ConnectNamedPipe(s, NULL) || GetLastError() == ERROR_PIPE_CONNECTED;
	ok = ok && ReadFile(s, buf, 1, &n, NULL);
	check(ok && n == 1, "a second client process connects and writes", n, GetLastError());
	TerminateProcess(child, 1);
	CloseHandle(child);
	t0 = GetTickCount();
	ok = ReadFile(s, buf, 1, &n, NULL);
	check(!ok && GetLastError() == ERROR_BROKEN_PIPE && GetTickCount() - t0 < 5000,
		"a killed client is a broken pipe within 5 s", GetTickCount() - t0, GetLastError());
	CloseHandle(s);
}

void entrypoint(void)
{
	char *cmd = GetCommandLineA();
	if (strstr(cmd, " client"))
		client();
	if (strstr(cmd, " killme"))
		killme();
	if (strstr(cmd, " dupserver"))
		dupserver();
	if (strstr(cmd, " inhserver "))
		inhserver(cmd);
	out = CreateFileA("C:\\PIPEPROBE.TXT", GENERIC_WRITE, FILE_SHARE_READ, NULL, CREATE_ALWAYS, 0, NULL);
	firefox_part();
	message_part();
	kill_part();
	dup_part();
	inherit_part();
	routine_part();
	put("%d failed\r\n", fails);
	CloseHandle(out);
	ExitProcess(fails);
}

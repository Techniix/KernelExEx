/*
 *  KernelExEx - kexguest.exe: Windows 98 / ME in a virtual machine, joined to its host.
 *  Copyright (C) 2026, KernelExEx contributors. GPLv2.
 *
 *  One serial port is the channel (QEMU, VirtualBox, VMware, 86Box and PCem can all
 *  connect a guest COM port to a host pipe or socket); tools/kexguest_host.py is the
 *  other end. Our own design; the idea of a COM-port clipboard bridge is also in
 *  giulioz's clip98 (MIT), and Windows 95 Electron's W95TOOLS joins a guest to its
 *  host the same way over VMware's port (no code from either).
 *
 *  - clipboard: text copied in Windows goes to the host; text the host sends becomes
 *    the Windows clipboard;
 *  - files: the host puts and gets files (and lists folders); "Send To > Host" in
 *    Explorer (kexguest /send FILE) sends a file to the host;
 *  - programs: the host runs a program, optionally through COMMAND.COM with its output
 *    captured, and gets the exit code (and the output);
 *  - the host can read the windows on screen as text (error boxes, crash details), end
 *    programs (by file name) and restart or shut down Windows.
 *
 *  kexguest            run (from the Run key): COM1, or the port in
 *                      HKLM\Software\KernelEx\kexguest "Port" ("COM2", ...)
 *  kexguest /com2      run on COM2 (any /comN)
 *  kexguest /any       run even when no hypervisor is detected (a real serial cable)
 *  kexguest /send F    give file F to the running agent, which sends it to the host
 *  kexguest /stop      end the running agent
 *
 *  Without /any (or the registry value "Any"=1) the agent runs only when CPUID reports
 *  a hypervisor, so on real hardware it never touches a serial port.
 *
 *  Frame (both directions): 'K' 'X' type seq len[4] payload[len] crc32[4] (of type..payload).
 */
#include <windows.h>
#include <tlhelp32.h>
#include <string.h>

#define VERSION "kexguest 1.0"
#define MAXLEN (32u << 20)
#define WM_KXG_CLIP (WM_USER + 1)

static HANDLE com = INVALID_HANDLE_VALUE;
static CRITICAL_SECTION wlock;
static HWND wnd, next_viewer;
static volatile LONG host_seen, ignore_clip;
static DWORD crctab[256];

/* ---------------- frames ---------------- */
static void crc_init(void)
{
	DWORD i, j, c;
	for (i = 0; i < 256; i++)
	{
		for (c = i, j = 0; j < 8; j++)
			c = c & 1 ? 0xEDB88320u ^ (c >> 1) : c >> 1;
		crctab[i] = c;
	}
}

static DWORD crc_upd(DWORD c, const BYTE *p, DWORD n)
{
	while (n--)
		c = crctab[(c ^ *p++) & 0xFF] ^ (c >> 8);
	return c;
}

static int write_all(const void *p, DWORD n)
{
	const BYTE *b = (const BYTE *) p;
	while (n)
	{
		DWORD w = 0;
		if (!WriteFile(com, b, n > 4096 ? 4096 : n, &w, NULL))
			return 0;
		if (!w)
		{
			Sleep(1);
			continue;
		}
		b += w;
		n -= w;
	}
	return 1;
}

/* payload in up to two parts (a header and data) */
static void send2(BYTE type, BYTE seq, const void *a, DWORD na, const void *b, DWORD nb)
{
	BYTE h[8];
	DWORD c, n = na + nb;
	h[0] = 'K';
	h[1] = 'X';
	h[2] = type;
	h[3] = seq;
	h[4] = (BYTE) n;
	h[5] = (BYTE) (n >> 8);
	h[6] = (BYTE) (n >> 16);
	h[7] = (BYTE) (n >> 24);
	c = crc_upd(0xFFFFFFFFu, h + 2, 6);
	c = crc_upd(c, (const BYTE *) a, na);
	c = crc_upd(c, (const BYTE *) b, nb);
	c = ~c;
	EnterCriticalSection(&wlock);
	write_all(h, 8);
	if (na)
		write_all(a, na);
	if (nb)
		write_all(b, nb);
	write_all(&c, 4);
	LeaveCriticalSection(&wlock);
}

static void send_status(BYTE type, BYTE seq, DWORD status)
{
	send2(type, seq, &status, 4, NULL, 0);
}

/* The port's settings, applied at start and again while the line is idle: Windows'
 * serial enumerator probes COM ports for mice and modems around logon (DTR/RTS toggles,
 * 1200 baud), and a kexguest started from the Run key at that moment was left deaf
 * (English 98 SE test image, 2026-12-13: running, never answering until restarted). */
static char port[16] = "COM1";

static void port_settings(void)
{
	DCB dcb;
	COMMTIMEOUTS to;
	memset(&dcb, 0, sizeof(dcb));
	dcb.DCBlength = sizeof(dcb);
	GetCommState(com, &dcb);
	dcb.BaudRate = CBR_115200;
	dcb.ByteSize = 8;
	dcb.Parity = NOPARITY;
	dcb.StopBits = ONESTOPBIT;
	dcb.fBinary = TRUE;
	dcb.fOutxCtsFlow = dcb.fOutxDsrFlow = FALSE;
	dcb.fDtrControl = DTR_CONTROL_ENABLE;
	dcb.fRtsControl = RTS_CONTROL_ENABLE;
	dcb.fOutX = dcb.fInX = FALSE;
	SetCommState(com, &dcb);
	memset(&to, 0, sizeof(to));
	to.ReadIntervalTimeout = 20;
	to.ReadTotalTimeoutConstant = 50;
	to.WriteTotalTimeoutConstant = 5000;
	SetCommTimeouts(com, &to);
}

static int port_open(void)
{
	com = CreateFileA(port, GENERIC_READ | GENERIC_WRITE, 0, NULL, OPEN_EXISTING, 0, NULL);
	if (com == INVALID_HANDLE_VALUE)
		return 0;
	SetupComm(com, 65536, 65536);
	port_settings();
	return 1;
}

/* a read that failed: clear the error; after many in a row the port is closed and opened
 * again (under the write lock, so no reply is cut in two) */
static void port_recover(void)
{
	static int fails;
	DWORD errs;
	ClearCommError(com, &errs, NULL);
	Sleep(100);
	if (++fails < 20)
		return;
	fails = 0;
	EnterCriticalSection(&wlock);
	CloseHandle(com);
	while (!port_open())
		Sleep(1000);
	LeaveCriticalSection(&wlock);
}

static int read_all(void *p, DWORD n, DWORD timeout_ms)
{
	BYTE *b = (BYTE *) p;
	DWORD t0 = GetTickCount(), idle0 = GetTickCount();
	while (n)
	{
		DWORD r = 0;
		if (!ReadFile(com, b, n, &r, NULL))
		{
			port_recover();
			return 0;
		}
		if (!r && GetTickCount() - idle0 > 5000)
		{
			port_settings();   /* idle for 5 s: make sure the port is still ours */
			idle0 = GetTickCount();
		}
		if (!r)
		{
			if (GetTickCount() - t0 > timeout_ms)
				return 0;
			continue;
		}
		t0 = idle0 = GetTickCount();
		b += r;
		n -= r;
	}
	return 1;
}

/* ---------------- helpers ---------------- */
static void *alloc(DWORD n)
{
	return HeapAlloc(GetProcessHeap(), 0, n ? n : 1);
}

static void release(void *p)
{
	if (p)
		HeapFree(GetProcessHeap(), 0, p);
}

static void make_dirs(const char *path)   /* every folder of a file's path */
{
	char d[MAX_PATH];
	int i;
	lstrcpynA(d, path, sizeof(d));
	for (i = 3; d[i]; i++)
		if (d[i] == '\\')
		{
			d[i] = 0;
			CreateDirectoryA(d, NULL);
			d[i] = '\\';
		}
}

static BYTE *read_file(const char *path, DWORD *n)
{
	HANDLE f = CreateFileA(path, GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_WRITE, NULL, OPEN_EXISTING, 0, NULL);
	BYTE *b;
	DWORD r;
	if (f == INVALID_HANDLE_VALUE)
		return NULL;
	*n = GetFileSize(f, NULL);
	if (*n > MAXLEN || !(b = (BYTE *) alloc(*n)))
	{
		CloseHandle(f);
		return NULL;
	}
	if (!ReadFile(f, b, *n, &r, NULL) || r != *n)
	{
		release(b);
		b = NULL;
	}
	CloseHandle(f);
	return b;
}

/* ---------------- clipboard ---------------- */
static void clip_set(const char *text, DWORD n)
{
	HGLOBAL g = GlobalAlloc(GMEM_MOVEABLE | GMEM_DDESHARE, n + 1);
	char *p;
	if (!g)
		return;
	p = (char *) GlobalLock(g);
	memcpy(p, text, n);
	p[n] = 0;
	GlobalUnlock(g);
	InterlockedExchange(&ignore_clip, 1);   /* not sent back to the host */
	if (OpenClipboard(wnd))
	{
		EmptyClipboard();
		SetClipboardData(CF_TEXT, g);
		CloseClipboard();
	}
	else
		GlobalFree(g);
}

static void clip_send(void)
{
	HANDLE h;
	if (InterlockedExchange(&ignore_clip, 0) || !host_seen)
		return;
	if (!OpenClipboard(wnd))
		return;
	h = GetClipboardData(CF_TEXT);
	if (h)
	{
		const char *p = (const char *) GlobalLock(h);
		if (p)
		{
			send2('k', 0, p, (DWORD) lstrlenA(p), NULL, 0);
			GlobalUnlock(h);
		}
	}
	CloseClipboard();
}

/* ---------------- programs ---------------- */
static void run_program(BYTE seq, const BYTE *p, DWORD n)
{
	/* payload: flags[4] (1: through COMMAND.COM, output captured) timeout_ms[4] cmdline */
	DWORD flags, tmo, code = 0xFFFFFFFFu, outn = 0;
	char cmd[1024], out[MAX_PATH];
	STARTUPINFOA si;
	PROCESS_INFORMATION pi;
	BYTE *o = NULL;
	if (n < 9)
	{
		send_status('x', seq, 0xFFFFFFFEu);
		return;
	}
	memcpy(&flags, p, 4);
	memcpy(&tmo, p + 4, 4);
	GetWindowsDirectoryA(out, sizeof(out));
	lstrcpyA(out + 3, "KXGOUT.TXT");
	if (flags & 1)
	{
		lstrcpyA(cmd, "COMMAND.COM /C ");
		lstrcpynA(cmd + 15, (const char *) p + 8, (int) (n - 8 < 900 ? n - 8 + 1 : 900));
		lstrcatA(cmd, " > ");
		lstrcatA(cmd, out);
		DeleteFileA(out);
	}
	else
		lstrcpynA(cmd, (const char *) p + 8, (int) (n - 8 < 1000 ? n - 8 + 1 : 1000));
	memset(&si, 0, sizeof(si));
	si.cb = sizeof(si);
	si.dwFlags = STARTF_USESHOWWINDOW;
	si.wShowWindow = (WORD) (flags & 1 ? SW_HIDE : SW_SHOWNORMAL);
	if (CreateProcessA(NULL, cmd, NULL, NULL, FALSE, 0, NULL, NULL, &si, &pi))
	{
		if (WaitForSingleObject(pi.hProcess, tmo ? tmo : INFINITE) == WAIT_OBJECT_0)
			GetExitCodeProcess(pi.hProcess, &code);
		else
			code = 0xFFFFFFFDu;   /* still running */
		CloseHandle(pi.hThread);
		CloseHandle(pi.hProcess);
		if (flags & 1)
			o = read_file(out, &outn);
	}
	send2('x', seq, &code, 4, o, o ? outn : 0);
	release(o);
}

/* ---------------- requests from the host ---------------- */
/* end every process whose program file is called name ("vlc.exe" or a full path);
 * the count goes back */
static DWORD kill_by_name(const char *name)
{
	PROCESSENTRY32 pe;
	HANDLE snap;
	DWORD count = 0;
	const char *want = strrchr(name, '\\') ? strrchr(name, '\\') + 1 : name;
	snap = CreateToolhelp32Snapshot(TH32CS_SNAPPROCESS, 0);
	if (snap == INVALID_HANDLE_VALUE)
		return 0;
	pe.dwSize = sizeof(pe);
	if (Process32First(snap, &pe))
		do
		{
			const char *b = strrchr(pe.szExeFile, '\\') ? strrchr(pe.szExeFile, '\\') + 1 : pe.szExeFile;
			if (!lstrcmpiA(b, want) && pe.th32ProcessID != GetCurrentProcessId())
			{
				HANDLE h = OpenProcess(PROCESS_TERMINATE, FALSE, pe.th32ProcessID);
				if (h)
				{
					if (TerminateProcess(h, 1))
						count++;
					CloseHandle(h);
				}
			}
		} while (Process32Next(snap, &pe));
	CloseHandle(snap);
	return count;
}

/* top-level windows as text: "title" [class] then the text of each child control,
 * one per line; error boxes (and the details of Windows' "illegal operation" box,
 * whose edit control is filled before "Details" is pressed) can be read this way */
typedef struct
{
	char *buf;
	DWORD n, cap;
} textbuf;

static void tb_add(textbuf *t, const char *s)
{
	DWORD l = lstrlenA(s);
	if (t->n + l + 1 >= t->cap)
		return;
	memcpy(t->buf + t->n, s, l);
	t->n += l;
	t->buf[t->n] = 0;
}

static BOOL CALLBACK child_text(HWND h, LPARAM lp)
{
	textbuf *t = (textbuf *) lp;
	char cls[64], *txt;
	LRESULT len = SendMessageA(h, WM_GETTEXTLENGTH, 0, 0);
	if (len <= 0 || len > 16384)
		return TRUE;
	txt = (char *) alloc((DWORD) len + 1);
	if (!txt)
		return TRUE;
	SendMessageA(h, WM_GETTEXT, (WPARAM) len + 1, (LPARAM) txt);
	GetClassNameA(h, cls, sizeof(cls));
	tb_add(t, "  [");
	tb_add(t, cls);
	tb_add(t, "] ");
	tb_add(t, txt);
	tb_add(t, "\r\n");
	release(txt);
	return TRUE;
}

static BOOL CALLBACK top_text(HWND h, LPARAM lp)
{
	textbuf *t = (textbuf *) lp;
	char title[256], cls[64];
	if (!IsWindowVisible(h) || h == wnd)
		return TRUE;
	title[0] = 0;
	GetWindowTextA(h, title, sizeof(title));
	GetClassNameA(h, cls, sizeof(cls));
	if (!lstrcmpA(cls, "Progman") || !lstrcmpA(cls, "Shell_TrayWnd"))
		return TRUE;
	tb_add(t, "\"");
	tb_add(t, title);
	tb_add(t, "\" [");
	tb_add(t, cls);
	tb_add(t, "]\r\n");
	EnumChildWindows(h, child_text, lp);
	return TRUE;
}

static void list_windows(BYTE seq)
{
	textbuf t;
	t.cap = 256u << 10;
	t.n = 0;
	t.buf = (char *) alloc(t.cap);
	if (!t.buf)
	{
		send_status('w', seq, 1);
		return;
	}
	t.buf[0] = 0;
	EnumWindows(top_text, (LPARAM) &t);
	send2('w', seq, t.buf, t.n, NULL, 0);
	release(t.buf);
}

/* running processes, one per line: "pid parent threads path" (decimal pid and parent as
 * 9x gives them, hex) */
static void list_processes(BYTE seq)
{
	textbuf t;
	PROCESSENTRY32 pe;
	HANDLE snap;
	char line[MAX_PATH + 64];
	t.cap = 64u << 10;
	t.n = 0;
	t.buf = (char *) alloc(t.cap);
	if (!t.buf)
	{
		send_status('o', seq, 1);
		return;
	}
	t.buf[0] = 0;
	snap = CreateToolhelp32Snapshot(TH32CS_SNAPPROCESS, 0);
	pe.dwSize = sizeof(pe);
	if (snap != INVALID_HANDLE_VALUE && Process32First(snap, &pe))
		do
		{
			wsprintfA(line, "%08lx %08lx %lu %s\r\n", pe.th32ProcessID, pe.th32ParentProcessID, pe.cntThreads,
				pe.szExeFile);
			tb_add(&t, line);
		} while (Process32Next(snap, &pe));
	if (snap != INVALID_HANDLE_VALUE)
		CloseHandle(snap);
	send2('o', seq, t.buf, t.n, NULL, 0);
	release(t.buf);
}

static void list_dir(BYTE seq, const char *dir)
{
	char pat[MAX_PATH], *buf;
	WIN32_FIND_DATAA fd;
	HANDLE h;
	DWORD used = 0, cap = 65536;
	buf = (char *) alloc(cap);
	lstrcpynA(pat, dir, MAX_PATH - 4);
	if (pat[0] && pat[lstrlenA(pat) - 1] != '\\')
		lstrcatA(pat, "\\");
	lstrcatA(pat, "*.*");
	h = FindFirstFileA(pat, &fd);
	if (h != INVALID_HANDLE_VALUE)
	{
		do
		{
			char line[MAX_PATH + 32];
			int k = wsprintfA(line, "%c %lu %s\r\n", fd.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY ? 'd' : 'f',
			                  fd.nFileSizeLow, fd.cFileName);
			if (used + (DWORD) k < cap)
			{
				memcpy(buf + used, line, (DWORD) k);
				used += (DWORD) k;
			}
		} while (FindNextFileA(h, &fd));
		FindClose(h);
	}
	send2('l', seq, buf, used, NULL, 0);
	release(buf);
}

static void handle(BYTE type, BYTE seq, BYTE *p, DWORD n)
{
	switch (type)
	{
	case 'P':   /* ping */
		send2('p', seq, VERSION, sizeof(VERSION) - 1, NULL, 0);
		break;
	case 'F':   /* put file: path NUL data */
	case 'A':   /* append to it (the host sends big files in pieces) */
	{
		DWORD k = 0, w, st = 1;
		HANDLE f;
		while (k < n && p[k])
			k++;
		if (k < n)
		{
			make_dirs((char *) p);
			f = CreateFileA((char *) p, GENERIC_WRITE, 0, NULL, type == 'F' ? CREATE_ALWAYS : OPEN_ALWAYS,
			                FILE_ATTRIBUTE_NORMAL, NULL);
			if (f != INVALID_HANDLE_VALUE && type == 'A')
				SetFilePointer(f, 0, NULL, FILE_END);
			if (f != INVALID_HANDLE_VALUE)
			{
				st = WriteFile(f, p + k + 1, n - k - 1, &w, NULL) && w == n - k - 1 ? 0 : 2;
				CloseHandle(f);
			}
		}
		send_status(type == 'F' ? 'f' : 'a', seq, st);
		break;
	}
	case 'G':   /* get file: path */
	{
		DWORD fn = 0, st;
		BYTE *b;
		b = read_file((char *) p, &fn);
		st = b ? 0 : 1;
		send2('g', seq, &st, 4, b, b ? fn : 0);
		release(b);
		break;
	}
	case 'L':
		list_dir(seq, (char *) p);
		break;
	case 'D':   /* delete file */
		send_status('d', seq, DeleteFileA((char *) p) ? 0 : 1);
		break;
	case 'W':   /* the windows on the screen, as text */
		list_windows(seq);
		break;
	case 'O':   /* the running processes, as text */
		list_processes(seq);
		break;
	case 'Q':   /* quit programs: file name */
		send_status('q', seq, kill_by_name((char *) p));
		break;
	case 'X':
		run_program(seq, p, n);
		break;
	case 'B':   /* clipboard text from the host */
		{   /* the window thread owns the clipboard */
			char *copy = (char *) alloc(n + 1);
			if (copy)
			{
				memcpy(copy, p, n);
				copy[n] = 0;
				PostMessageA(wnd, WM_KXG_CLIP, (WPARAM) n, (LPARAM) copy);
			}
		}
		send_status('b', seq, 0);
		break;
	case 'R':   /* restart (0) or shut down (1) Windows */
		send_status('r', seq, 0);
		Sleep(200);
		ExitWindowsEx(n >= 1 && p[0] == 1 ? EWX_SHUTDOWN | EWX_FORCE : EWX_REBOOT | EWX_FORCE, 0);
		break;
	default:
		send_status('?', seq, type);
	}
}

static DWORD WINAPI reader(LPVOID unused)
{
	(void) unused;
	for (;;)
	{
		BYTE h[8], *p;
		DWORD n, crc, c;
		/* sync on 'K' 'X' */
		if (!read_all(h, 1, 0x7FFFFFFF) || h[0] != 'K')
			continue;
		if (!read_all(h + 1, 1, 1000) || h[1] != 'X')
			continue;
		if (!read_all(h + 2, 6, 1000))
			continue;
		n = h[4] | (h[5] << 8) | (h[6] << 16) | ((DWORD) h[7] << 24);
		if (n > MAXLEN || !(p = (BYTE *) alloc(n + 1)))
			continue;
		if (!read_all(p, n, 5000) || !read_all(&crc, 4, 1000))
		{
			release(p);
			continue;
		}
		c = ~crc_upd(crc_upd(0xFFFFFFFFu, h + 2, 6), p, n);
		if (c != crc)
		{
			send_status('e', h[3], 1);   /* bad frame: the host sends it again */
			release(p);
			continue;
		}
		p[n] = 0;
		InterlockedExchange(&host_seen, 1);
		handle(h[2], h[3], p, n);
		release(p);
	}
	return 0;
}

/* ---------------- window: clipboard chain, Send To, hello ---------------- */
static LRESULT CALLBACK wndproc(HWND h, UINT m, WPARAM w, LPARAM l)
{
	switch (m)
	{
	case WM_CREATE:
		next_viewer = SetClipboardViewer(h);
		SetTimer(h, 1, 2000, NULL);
		return 0;
	case WM_CHANGECBCHAIN:
		if ((HWND) w == next_viewer)
			next_viewer = (HWND) l;
		else if (next_viewer)
			SendMessageA(next_viewer, m, w, l);
		return 0;
	case WM_DRAWCLIPBOARD:
		clip_send();
		if (next_viewer)
			SendMessageA(next_viewer, m, w, l);
		return 0;
	case WM_KXG_CLIP:
		if (l)
		{
			clip_set((const char *) l, (DWORD) w);
			release((void *) l);
		}
		return 0;
	case WM_TIMER:   /* until the host has spoken: hello every 2 s, so it finds us */
		if (!host_seen)
			send2('h', 0, VERSION, sizeof(VERSION) - 1, NULL, 0);
		return 0;
	case WM_COPYDATA:   /* kexguest /send FILE, from another copy */
	{
		COPYDATASTRUCT *cd = (COPYDATASTRUCT *) l;
		if (cd && cd->dwData == 0x4B584753 && cd->cbData && cd->cbData < MAX_PATH)
		{
			char path[MAX_PATH];
			DWORD fn = 0;
			BYTE *b;
			const char *name;
			memcpy(path, cd->lpData, cd->cbData);
			path[cd->cbData - 1] = 0;
			name = path + lstrlenA(path);
			while (name > path && name[-1] != '\\' && name[-1] != ':')
				name--;
			b = read_file(path, &fn);
			if (b)
			{
				send2('t', 0, name, (DWORD) lstrlenA(name) + 1, b, fn);
				release(b);
				return TRUE;
			}
		}
		return FALSE;
	}
	case WM_DESTROY:
		ChangeClipboardChain(h, next_viewer);
		PostQuitMessage(0);
		return 0;
	}
	return DefWindowProcA(h, m, w, l);
}

static int hypervisor(void)
{
	DWORD c;
	__asm__ __volatile__("cpuid" : "=c"(c) : "a"(1) : "ebx", "edx");
	return (c >> 31) & 1;
}

static int has_switch(const char *cmd, const char *sw)
{
	const char *p;
	int n = lstrlenA(sw);
	for (p = cmd; *p; p++)
		if ((*p == '/' || *p == '-') && CompareStringA(LOCALE_SYSTEM_DEFAULT, NORM_IGNORECASE, p + 1, n, sw, n) == 2)
			return 1;
	return 0;
}

void entrypoint(void)
{
	const char *cmd = GetCommandLineA(), *p;
	HKEY k;
	DWORD any = 0, sz;
	WNDCLASSA wc;
	MSG msg;
	HANDLE mutex;
	DWORD id;
	if (has_switch(cmd, "send"))
	{
		/* the file follows /send */
		HWND agent = FindWindowA("KexGuest", NULL);
		COPYDATASTRUCT cd;
		for (p = cmd; *p && !((*p == '/' || *p == '-') && (p[1] | 0x20) == 's' && (p[2] | 0x20) == 'e'); p++)
			;
		p += 5;
		while (*p == ' ' || *p == '"')
			p++;
		{
			char f[MAX_PATH];
			int i = 0;
			while (*p && *p != '"' && i < MAX_PATH - 1)
				f[i++] = *p++;
			while (i && f[i - 1] == ' ')
				i--;
			f[i] = 0;
			if (!agent)
			{
				MessageBoxA(NULL, "kexguest is not running (only in a virtual machine).", "Send to Host", MB_ICONERROR);
				ExitProcess(1);
			}
			cd.dwData = 0x4B584753;
			cd.cbData = (DWORD) i + 1;
			cd.lpData = f;
			if (!SendMessageA(agent, WM_COPYDATA, 0, (LPARAM) &cd))
				MessageBoxA(NULL, "The file could not be read.", "Send to Host", MB_ICONERROR);
		}
		ExitProcess(0);
	}
	if (has_switch(cmd, "stop"))
	{
		HWND agent = FindWindowA("KexGuest", NULL);
		if (agent)
			PostMessageA(agent, WM_CLOSE, 0, 0);
		ExitProcess(0);
	}
	mutex = CreateMutexA(NULL, FALSE, "KernelExEx.kexguest");
	if (!mutex || GetLastError() == ERROR_ALREADY_EXISTS)
		ExitProcess(0);
	if (RegOpenKeyExA(HKEY_LOCAL_MACHINE, "Software\\KernelEx\\kexguest", 0, KEY_READ, &k) == ERROR_SUCCESS)
	{
		sz = sizeof(port);
		RegQueryValueExA(k, "Port", NULL, NULL, (BYTE *) port, &sz);
		sz = sizeof(any);
		RegQueryValueExA(k, "Any", NULL, NULL, (BYTE *) &any, &sz);
		RegCloseKey(k);
	}
	for (p = cmd; *p; p++)
		if ((*p == '/' || *p == '-') && (p[1] | 0x20) == 'c' && (p[2] | 0x20) == 'o' && (p[3] | 0x20) == 'm' &&
		    p[4] >= '1' && p[4] <= '9')
			wsprintfA(port, "COM%c", p[4]);
	if (has_switch(cmd, "any"))
		any = 1;
	if (!any && !hypervisor())
		ExitProcess(0);   /* real hardware: leave the serial ports alone */
	if (!port_open())
		ExitProcess(1);
	crc_init();
	InitializeCriticalSection(&wlock);
	memset(&wc, 0, sizeof(wc));
	wc.lpfnWndProc = wndproc;
	wc.hInstance = GetModuleHandleA(NULL);
	wc.lpszClassName = "KexGuest";
	RegisterClassA(&wc);
	wnd = CreateWindowA("KexGuest", "kexguest", 0, 0, 0, 0, 0, NULL, NULL, wc.hInstance, NULL);
	CreateThread(NULL, 0, reader, NULL, 0, &id);
	while (GetMessageA(&msg, NULL, 0, 0) > 0)
	{
		TranslateMessage(&msg);
		DispatchMessageA(&msg);
	}
	ExitProcess(0);
}

/*
 *  KernelExEx - kexidle.exe: runs at Windows start (Run key); a thread at idle
 *  priority halts the CPU through KEXIDLE.VXD whenever nothing else runs.
 *  Copyright (C) 2026, KernelExEx contributors. GPLv2.
 *
 *  kexidle /stop ends a running copy.
 */
#include <windows.h>

#define KEXIDLE_IOCTL_HALT 0x4B490001u

static volatile LONG stop;

static DWORD WINAPI idler(LPVOID dev)
{
	DWORD n, got;
	while (!stop)
		if (!DeviceIoControl((HANDLE) dev, KEXIDLE_IOCTL_HALT, NULL, 0, &n, sizeof(n), &got, NULL))
			break;
	return 0;
}

void entrypoint(void)
{
	const char *cmd = GetCommandLineA();
	HANDLE ev, dev, th;
	DWORD id;
	int quit = 0;
	const char *p;
	for (p = cmd; *p; p++)
		if ((*p == '/' || *p == '-') && (p[1] | 0x20) == 's')
			quit = 1;
	ev = CreateEventA(NULL, TRUE, FALSE, "KernelExEx.kexidle.stop");
	if (quit)
	{
		if (ev)
			SetEvent(ev);
		ExitProcess(0);
	}
	if (!ev || GetLastError() == ERROR_ALREADY_EXISTS)
		ExitProcess(0);   /* already running */
	dev = CreateFileA("\\\\.\\KEXIDLE.VXD", 0, 0, NULL, 0, FILE_FLAG_DELETE_ON_CLOSE, NULL);
	if (dev == INVALID_HANDLE_VALUE)
		ExitProcess(1);
	th = CreateThread(NULL, 4096, idler, dev, 0, &id);
	if (!th)
		ExitProcess(1);
	SetThreadPriority(th, THREAD_PRIORITY_IDLE);
	WaitForSingleObject(ev, INFINITE);
	stop = 1;
	WaitForSingleObject(th, 1000);
	ExitProcess(0);
}

/*
 *  KernelExEx - kexidle.exe: runs at Windows start (Run key); a thread at idle
 *  priority halts the CPU through KEXIDLE.VXD whenever nothing else runs, and on
 *  processors with SpeedStep a governor sets the clock from the load.
 *  Copyright (C) 2026, KernelExEx contributors. GPLv2.
 *
 *  kexidle /stop       ends a running copy
 *  kexidle /maxperf    no governor: full clock all the time (as Windows 98 runs it)
 *  kexidle /powersave  no governor: the lowest clock all the time
 *
 *  Governor: every 250 ms the share of time the idle thread spent halted (TSC, which
 *  runs at a constant rate on every processor KEXIDLE.VXD drives) gives the load.
 *  Above 60% busy: straight to the highest ratio, with Turbo Boost where the processor
 *  has it (a game or a compile gets the whole CPU at once); below 20% busy for 1 s: one step down at a time; in between: the
 *  ratio that would make the load about 50%.
 */
#include <windows.h>

#define KEXIDLE_IOCTL_HALT 0x4B490001u
#define KEXIDLE_IOCTL_PSTATE_INFO 0x4B490002u
#define KEXIDLE_IOCTL_PSTATE_SET 0x4B490003u

struct kexidle_pstate
{
	DWORD supported, min_ratio, max_ratio, cur_ratio, bus_mhz, turbo, temp_c;
};

static volatile LONG stop;
static volatile unsigned long long halted_tsc;   /* written by the idle thread only */

static unsigned long long tsc(void)
{
	unsigned long lo, hi;
	__asm__ __volatile__("rdtsc" : "=a"(lo), "=d"(hi));
	return ((unsigned long long) hi << 32) | lo;
}

static DWORD WINAPI idler(LPVOID dev)
{
	DWORD n, got;
	while (!stop)
	{
		unsigned long long t0 = tsc();
		if (!DeviceIoControl((HANDLE) dev, KEXIDLE_IOCTL_HALT, NULL, 0, &n, sizeof(n), &got, NULL))
			break;
		halted_tsc += tsc() - t0;
	}
	return 0;
}

static void set_ratio(HANDLE dev, DWORD r)
{
	DWORD got;
	DeviceIoControl(dev, KEXIDLE_IOCTL_PSTATE_SET, &r, sizeof(r), NULL, 0, &got, NULL);
}

static void governor(HANDLE dev, HANDLE ev, const struct kexidle_pstate *ps)
{
	DWORD top = ps->max_ratio + (ps->turbo ? 1 : 0);   /* one above the maximum: Turbo Boost */
	DWORD ratio = ps->max_ratio, calm = 0;
	unsigned long long t0 = tsc(), h0 = halted_tsc;
	set_ratio(dev, ratio);
	while (WaitForSingleObject(ev, 250) == WAIT_TIMEOUT)
	{
		unsigned long long t1 = tsc(), h1 = halted_tsc;
		unsigned long long all = t1 - t0, idle = h1 - h0;
		DWORD busy = all ? (DWORD) (100 - (idle >= all ? 100 : idle * 100 / all)) : 100, want;
		t0 = t1;
		h0 = h1;
		if (busy > 60)
		{
			want = top;
			calm = 0;
		}
		else if (busy < 20)
		{
			want = ratio;
			if (++calm >= 4 && ratio > ps->min_ratio)   /* 1 s calm: one step down */
			{
				want = ratio - 1;
				calm = 0;
			}
		}
		else
		{
			/* the ratio at which this work would keep the CPU about half busy */
			want = (ratio * busy + 49) / 50;
			if (want < ps->min_ratio)
				want = ps->min_ratio;
			if (want > ps->max_ratio)
				want = ps->max_ratio;   /* turbo only for real load */
			calm = 0;
		}
		if (want != ratio)
		{
			ratio = want;
			set_ratio(dev, ratio);
		}
	}
	set_ratio(dev, ps->max_ratio);   /* as Windows had it */
}

void entrypoint(void)
{
	const char *cmd = GetCommandLineA();
	HANDLE ev, dev, th;
	DWORD id, got;
	int quit = 0, maxperf = 0, powersave = 0;
	struct kexidle_pstate ps;
	const char *p;
	for (p = cmd; *p; p++)
		if (*p == '/' || *p == '-')
		{
			if ((p[1] | 0x20) == 's')
				quit = 1;
			if ((p[1] | 0x20) == 'm')
				maxperf = 1;
			if ((p[1] | 0x20) == 'p')
				powersave = 1;
		}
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
	ps.supported = 0;
	if (!DeviceIoControl(dev, KEXIDLE_IOCTL_PSTATE_INFO, NULL, 0, &ps, sizeof(ps), &got, NULL) || !ps.supported ||
	    maxperf)
		WaitForSingleObject(ev, INFINITE);   /* no SpeedStep (or not wanted): halting only */
	else if (powersave)
	{
		set_ratio(dev, ps.min_ratio);
		WaitForSingleObject(ev, INFINITE);
		set_ratio(dev, ps.max_ratio);
	}
	else
		governor(dev, ev, &ps);
	stop = 1;
	WaitForSingleObject(th, 1000);
	ExitProcess(0);
}

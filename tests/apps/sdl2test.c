/*
 * sdl2test.exe: checks the parts of SDL2 programs use on Windows 98 SE + KernelExEx
 * (tests/vm/apptest.py sdl2). Built without a C runtime against the official
 * SDL2.dll (SDL2-devel-*-mingw import library); results go to the file named on the
 * command line (default C:\SDL2TEST.TXT), one "name: result" line each, last line
 * "RESULT: PASS" or "RESULT: FAIL".
 *
 *   init      SDL_Init(VIDEO | TIMER | EVENTS | JOYSTICK | GAMECONTROLLER)
 *   video     the video driver, a 320x240 window and a software renderer; a frame is
 *             drawn and read back (SDL_RenderReadPixels): the centre pixel must be the
 *             colour drawn
 *   timer     SDL_GetTicks advances across SDL_Delay(200), and an SDL_AddTimer
 *             callback runs (SDL's timer thread)
 *   events    SDL_PushEvent of a user event comes back from SDL_PollEvent
 *   thread    SDL_CreateThread + SDL_WaitThread, a mutex and a semaphore
 *   audio     SDL_InitSubSystem(AUDIO) and the audio drivers; with no sound card
 *             opening a device may fail: recorded, not a failure
 *   joystick  the number of joysticks (0 is fine)
 *
 * Copyright (C) 2026, KernelEx contributors. GPLv2.
 */
#define SDL_MAIN_HANDLED
#include <windows.h>
#include <SDL.h>

/* no C runtime here: SDL's macro passes msvcrt's _beginthreadex; NULL makes SDL use
 * CreateThread */
#undef SDL_CreateThread

static HANDLE out;
static int failed;

static void put(const char *s)
{
	DWORD w;
	WriteFile(out, s, lstrlenA(s), &w, NULL);
}

static void line(const char *name, int ok, const char *fmt, ...)
{
	char buf[512];
	va_list ap;
	int n = wsprintfA(buf, "%s: %s ", name, ok ? "ok" : "FAILED");
	va_start(ap, fmt);
	wvsprintfA(buf + n, fmt, ap);
	va_end(ap);
	lstrcatA(buf, "\r\n");
	put(buf);
	if (!ok)
		failed = 1;
}

static volatile LONG timer_hits;
static Uint32 SDLCALL on_timer(Uint32 interval, void *p)
{
	(void) p;
	InterlockedIncrement((LONG *) &timer_hits);
	return interval;
}

static SDL_sem *sem;
static int SDLCALL worker(void *p)
{
	SDL_mutex *m = p;
	SDL_LockMutex(m);
	SDL_UnlockMutex(m);
	SDL_SemPost(sem);
	return 42;
}

static void run(void)
{
	SDL_version v;
	SDL_GetVersion(&v);
	{
		char b[64];
		wsprintfA(b, "SDL %d.%d.%d\r\n", v.major, v.minor, v.patch);
		put(b);
	}

	if (SDL_Init(SDL_INIT_VIDEO | SDL_INIT_TIMER | SDL_INIT_EVENTS | SDL_INIT_JOYSTICK |
			SDL_INIT_GAMECONTROLLER) != 0) {
		line("init", 0, "%s", SDL_GetError());
		return;
	}
	line("init", 1, "");

	/* video */
	{
		SDL_Window *w = SDL_CreateWindow("sdl2test", 40, 40, 320, 240, SDL_WINDOW_SHOWN);
		SDL_Renderer *r = w ? SDL_CreateRenderer(w, -1, SDL_RENDERER_SOFTWARE) : NULL;
		Uint32 px = 0;
		SDL_Rect c = { 160, 120, 1, 1 };
		if (!r) {
			line("video", 0, "driver %s: %s", SDL_GetCurrentVideoDriver(), SDL_GetError());
		} else {
			SDL_SetRenderDrawColor(r, 0x20, 0xC0, 0x40, 0xFF);
			SDL_RenderClear(r);
			SDL_RenderPresent(r);
			SDL_SetRenderDrawColor(r, 0x20, 0xC0, 0x40, 0xFF);
			SDL_RenderClear(r);
			if (SDL_RenderReadPixels(r, &c, SDL_PIXELFORMAT_ARGB8888, &px, 4) != 0)
				line("video", 0, "driver %s, read back: %s", SDL_GetCurrentVideoDriver(), SDL_GetError());
			else
				line("video", (px & 0xFFFFFF) == 0x20C040, "driver %s, pixel %x",
					SDL_GetCurrentVideoDriver(), (unsigned) (px & 0xFFFFFF));
			SDL_DestroyRenderer(r);
		}
		if (w)
			SDL_DestroyWindow(w);
	}

	/* timer */
	{
		Uint32 t0 = SDL_GetTicks();
		SDL_TimerID id = SDL_AddTimer(50, on_timer, NULL);
		Uint32 dt;
		SDL_Delay(300);
		dt = SDL_GetTicks() - t0;
		SDL_RemoveTimer(id);
		line("timer", dt >= 250 && dt < 2000 && timer_hits > 0, "300 ms delay took %u ms, %d timer callbacks",
			(unsigned) dt, (int) timer_hits);
	}

	/* events */
	{
		SDL_Event e, g;
		Uint32 type = SDL_RegisterEvents(1);
		int found = 0;
		SDL_zero(e);
		e.type = type;
		e.user.code = 1234;
		SDL_PushEvent(&e);
		while (SDL_PollEvent(&g))
			if (g.type == type && g.user.code == 1234)
				found = 1;
		line("events", found, "");
	}

	/* threads */
	{
		SDL_mutex *m = SDL_CreateMutex();
		SDL_Thread *t;
		int rc = 0;
		sem = SDL_CreateSemaphore(0);
		t = SDL_CreateThread(worker, "worker", m, NULL, NULL);
		if (t)
			SDL_WaitThread(t, &rc);
		line("thread", t && rc == 42 && SDL_SemWaitTimeout(sem, 1000) == 0, "%s", t ? "" : SDL_GetError());
		SDL_DestroySemaphore(sem);
		SDL_DestroyMutex(m);
	}

	/* audio: no sound card in the bench VM, so only the subsystem must come up */
	{
		int ok = SDL_InitSubSystem(SDL_INIT_AUDIO) == 0;
		char b[200];
		int i, n = SDL_GetNumAudioDrivers();
		b[0] = 0;
		for (i = 0; i < n && lstrlenA(b) < 150; i++) {
			lstrcatA(b, SDL_GetAudioDriver(i));
			lstrcatA(b, " ");
		}
		line("audio", ok, "drivers [%s] current %s, %d output devices", b,
			ok && SDL_GetCurrentAudioDriver() ? SDL_GetCurrentAudioDriver() : "-",
			ok ? SDL_GetNumAudioDevices(0) : -1);
	}

	line("joystick", 1, "%d joysticks", SDL_NumJoysticks());
	SDL_Quit();
}

void entrypoint(void)
{
	char *cmd = GetCommandLineA(), *arg;
	/* skip the program name */
	if (*cmd == '"') { cmd++; while (*cmd && *cmd != '"') cmd++; if (*cmd) cmd++; }
	else while (*cmd && *cmd != ' ') cmd++;
	while (*cmd == ' ') cmd++;
	arg = *cmd ? cmd : "C:\\SDL2TEST.TXT";
	out = CreateFileA(arg, GENERIC_WRITE, FILE_SHARE_READ, NULL, CREATE_ALWAYS, 0, NULL);
	if (out == INVALID_HANDLE_VALUE)
		ExitProcess(2);
	SDL_SetMainReady();
	run();
	put(failed ? "RESULT: FAIL\r\n" : "RESULT: PASS\r\n");
	CloseHandle(out);
	ExitProcess(failed);
}

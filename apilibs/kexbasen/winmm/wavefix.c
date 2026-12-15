/*
 *  KernelExEx - waveOut formats Windows 98 SE's kernel mixer cannot take.
 *  Copyright (C) 2026, KernelExEx contributors. GPLv2.
 *
 *  KMIXER.SYS (the WDM audio mixer every WDM sound driver plays through) faults
 *  with exception 0E when a program plays mono 32-bit float samples
 *  (WAVE_FORMAT_IEEE_FLOAT, or WAVE_FORMAT_EXTENSIBLE with the float subformat):
 *  the machine stops. It also plays a mono WAVE_FORMAT_EXTENSIBLE stream whose
 *  channel mask is 0 as silence. Firefox (Mypal) opens exactly such formats for a
 *  video with mono sound (cubeb's winmm backend: EXTENSIBLE, float, the clip's
 *  channel count). Found with tests/apps/sndprobe.c in QEMU (docs/WIN98.md, Sound).
 *
 *  So, for programs KernelEx extends:
 *   - mono EXTENSIBLE with channel mask 0 is opened with mask SPEAKER_FRONT_CENTER;
 *   - mono float is opened as mono 16-bit PCM, and every buffer the program writes
 *     is converted into a buffer of our own (a "shadow" header). The program's
 *     headers, callbacks, events, window and thread messages and positions behave
 *     as if its own format were playing: WOM_DONE carries the program's header, its
 *     WHDR_DONE flag is set, TIME_BYTES positions are given in its bytes.
 *  Everything else goes to winmm unchanged.
 */

#include "common.h"
#include <mmsystem.h>
#include <mmreg.h>

#define SUB_FLOAT_DATA1 0x00000003   /* KSDATAFORMAT_SUBTYPE_IEEE_FLOAT */
#define SUB_PCM_DATA1 0x00000001     /* KSDATAFORMAT_SUBTYPE_PCM */
#define SPEAKER_CENTER 0x4
#define MAX_FIX 16

/* a waveOut handle we convert for */
struct wfix
{
	HWAVEOUT h;            /* the real handle, also the one the program holds */
	DWORD type;            /* the program's CALLBACK_* */
	DWORD_PTR cb, inst;    /* the program's callback and instance */
};

static struct wfix fixes[MAX_FIX];
static CRITICAL_SECTION fix_cs;
static LONG fix_cs_ready;

static void fix_lock(void)
{
	if (InterlockedExchange(&fix_cs_ready, 1) == 0)
		InitializeCriticalSection(&fix_cs);
	EnterCriticalSection(&fix_cs);
}

static struct wfix *fix_find(HWAVEOUT h)
{
	int i;
	for (i = 0; i < MAX_FIX; i++)
		if (fixes[i].h && fixes[i].h == h)
			return &fixes[i];
	return NULL;
}

/* the GUID's first DWORD, if the format is EXTENSIBLE with the KSDATAFORMAT base GUID */
static DWORD ext_sub(const WAVEFORMATEX *f)
{
	const WAVEFORMATEXTENSIBLE *x = (const WAVEFORMATEXTENSIBLE *) f;
	static const BYTE tail[8] = { 0x80, 0x00, 0x00, 0xaa, 0x00, 0x38, 0x9b, 0x71 };
	if (f->wFormatTag != WAVE_FORMAT_EXTENSIBLE || f->cbSize < 22 || x->SubFormat.Data2 != 0 ||
	    x->SubFormat.Data3 != 0x0010 || memcmp(x->SubFormat.Data4, tail, 8))
		return 0;
	return x->SubFormat.Data1;
}

static int is_mono_float(const WAVEFORMATEX *f)
{
	if (!f || f->nChannels != 1 || f->wBitsPerSample != 32)
		return 0;
	return f->wFormatTag == WAVE_FORMAT_IEEE_FLOAT || ext_sub(f) == SUB_FLOAT_DATA1;
}

/* our callback for converted handles: hand WOM_DONE back with the program's header */
static void CALLBACK fix_proc(HWAVEOUT h, UINT msg, DWORD_PTR inst, DWORD_PTR p1, DWORD_PTR p2)
{
	struct wfix *f = (struct wfix *) inst;
	DWORD_PTR arg = p1;
	(void) p2;
	if (msg == WOM_DONE && p1)
	{
		WAVEHDR *shadow = (WAVEHDR *) p1;
		WAVEHDR *app = (WAVEHDR *) shadow->dwUser;
		if (app)
		{
			app->dwFlags = (app->dwFlags & ~WHDR_INQUEUE) | WHDR_DONE;
			arg = (DWORD_PTR) app;
		}
	}
	switch (f->type & CALLBACK_TYPEMASK)
	{
	case CALLBACK_FUNCTION:
		if (f->cb)
			((LPWAVECALLBACK) f->cb)((HDRVR) h, msg, f->inst, arg, 0);
		break;
	case CALLBACK_EVENT:
		SetEvent((HANDLE) f->cb);
		break;
	case CALLBACK_WINDOW:
		PostMessageA((HWND) f->cb, msg == WOM_DONE ? MM_WOM_DONE : msg == WOM_OPEN ? MM_WOM_OPEN : MM_WOM_CLOSE,
		             (WPARAM) h, (LPARAM) arg);
		break;
	case CALLBACK_THREAD:
		PostThreadMessageA((DWORD) f->cb, msg == WOM_DONE ? MM_WOM_DONE : msg == WOM_OPEN ? MM_WOM_OPEN : MM_WOM_CLOSE,
		                   (WPARAM) h, (LPARAM) arg);
		break;
	}
}

/* MAKE_EXPORT waveOutOpen_new=waveOutOpen */
MMRESULT WINAPI waveOutOpen_new(LPHWAVEOUT phwo, UINT dev, LPCWAVEFORMATEX fmt, DWORD_PTR cb, DWORD_PTR inst,
                                DWORD flags)
{
	WAVEFORMATEXTENSIBLE x;
	struct wfix *f = NULL;
	MMRESULT r;
	int i;
	if (!fmt)
		return waveOutOpen(phwo, dev, fmt, cb, inst, flags);
	if (fmt->nChannels == 1 && fmt->wFormatTag == WAVE_FORMAT_EXTENSIBLE && fmt->cbSize >= 22 &&
	    ((const WAVEFORMATEXTENSIBLE *) fmt)->dwChannelMask == 0 && !is_mono_float(fmt))
	{
		/* mono with no speaker position: KMixer plays it as silence */
		memcpy(&x, fmt, sizeof(x));
		x.dwChannelMask = SPEAKER_CENTER;
		return waveOutOpen(phwo, dev, &x.Format, cb, inst, flags);
	}
	if (!is_mono_float(fmt))
		return waveOutOpen(phwo, dev, fmt, cb, inst, flags);
	/* mono float: 16-bit integer samples instead */
	memset(&x, 0, sizeof(x));
	x.Format.wFormatTag = WAVE_FORMAT_PCM;
	x.Format.nChannels = 1;
	x.Format.nSamplesPerSec = fmt->nSamplesPerSec;
	x.Format.wBitsPerSample = 16;
	x.Format.nBlockAlign = 2;
	x.Format.nAvgBytesPerSec = fmt->nSamplesPerSec * 2;
	if (flags & WAVE_FORMAT_QUERY)
		return waveOutOpen(phwo, dev, &x.Format, cb, inst, flags);
	fix_lock();
	for (i = 0; i < MAX_FIX && !f; i++)
		if (!fixes[i].h && !fixes[i].type)
			f = &fixes[i];
	if (!f)
	{
		LeaveCriticalSection(&fix_cs);
		return MMSYSERR_NOMEM;
	}
	f->type = (flags & CALLBACK_TYPEMASK) | 0x80000000;   /* taken (the handle comes below) */
	f->cb = cb;
	f->inst = inst;
	LeaveCriticalSection(&fix_cs);
	r = waveOutOpen(phwo, dev, &x.Format, (DWORD_PTR) fix_proc, (DWORD_PTR) f,
	                (flags & ~CALLBACK_TYPEMASK) | CALLBACK_FUNCTION);
	fix_lock();
	if (r == MMSYSERR_NOERROR && phwo)
		f->h = *phwo;
	else
		f->h = NULL, f->type = 0;
	LeaveCriticalSection(&fix_cs);
	return r;
}

/* MAKE_EXPORT waveOutPrepareHeader_new=waveOutPrepareHeader */
MMRESULT WINAPI waveOutPrepareHeader_new(HWAVEOUT h, LPWAVEHDR hdr, UINT size)
{
	struct wfix *f;
	WAVEHDR *shadow;
	MMRESULT r;
	fix_lock();
	f = fix_find(h);
	LeaveCriticalSection(&fix_cs);
	if (!f || !hdr)
		return waveOutPrepareHeader(h, hdr, size);
	if (hdr->dwFlags & WHDR_PREPARED)
		return MMSYSERR_NOERROR;
	/* the shadow header and its 16-bit buffer in one block (half the float size) */
	shadow = (WAVEHDR *) HeapAlloc(GetProcessHeap(), HEAP_ZERO_MEMORY, sizeof(WAVEHDR) + hdr->dwBufferLength / 2 + 4);
	if (!shadow)
		return MMSYSERR_NOMEM;
	shadow->lpData = (LPSTR) (shadow + 1);
	shadow->dwBufferLength = hdr->dwBufferLength / 2;
	shadow->dwUser = (DWORD_PTR) hdr;
	r = waveOutPrepareHeader(h, shadow, sizeof(WAVEHDR));
	if (r)
	{
		HeapFree(GetProcessHeap(), 0, shadow);
		return r;
	}
	hdr->reserved = (DWORD_PTR) shadow;
	hdr->dwFlags = (hdr->dwFlags & ~WHDR_DONE) | WHDR_PREPARED;
	return MMSYSERR_NOERROR;
}

/* MAKE_EXPORT waveOutUnprepareHeader_new=waveOutUnprepareHeader */
MMRESULT WINAPI waveOutUnprepareHeader_new(HWAVEOUT h, LPWAVEHDR hdr, UINT size)
{
	struct wfix *f;
	WAVEHDR *shadow;
	MMRESULT r;
	fix_lock();
	f = fix_find(h);
	LeaveCriticalSection(&fix_cs);
	if (!f || !hdr)
		return waveOutUnprepareHeader(h, hdr, size);
	if (!(hdr->dwFlags & WHDR_PREPARED))
		return MMSYSERR_NOERROR;
	if (hdr->dwFlags & WHDR_INQUEUE)
		return WAVERR_STILLPLAYING;
	shadow = (WAVEHDR *) hdr->reserved;
	if (shadow)
	{
		r = waveOutUnprepareHeader(h, shadow, sizeof(WAVEHDR));
		if (r)
			return r;
		HeapFree(GetProcessHeap(), 0, shadow);
	}
	hdr->reserved = 0;
	hdr->dwFlags &= ~WHDR_PREPARED;
	return MMSYSERR_NOERROR;
}

/* MAKE_EXPORT waveOutWrite_new=waveOutWrite */
MMRESULT WINAPI waveOutWrite_new(HWAVEOUT h, LPWAVEHDR hdr, UINT size)
{
	struct wfix *f;
	WAVEHDR *shadow;
	const float *src;
	short *dst;
	DWORD i, n;
	MMRESULT r;
	fix_lock();
	f = fix_find(h);
	LeaveCriticalSection(&fix_cs);
	if (!f || !hdr)
		return waveOutWrite(h, hdr, size);
	if (!(hdr->dwFlags & WHDR_PREPARED) || !(shadow = (WAVEHDR *) hdr->reserved))
		return WAVERR_UNPREPARED;
	if (hdr->dwFlags & WHDR_INQUEUE)
		return WAVERR_STILLPLAYING;
	/* float [-1, 1] to 16-bit, clipped */
	src = (const float *) hdr->lpData;
	dst = (short *) shadow->lpData;
	n = hdr->dwBufferLength / 4;
	for (i = 0; i < n; i++)
	{
		float v = src[i] * 32767.0f;
		dst[i] = (short) (v >= 32767.0f ? 32767 : v <= -32768.0f ? -32768 : (int) v);
	}
	shadow->dwBufferLength = n * 2;
	shadow->dwFlags &= ~WHDR_DONE;
	shadow->dwLoops = hdr->dwLoops;
	shadow->dwFlags = (shadow->dwFlags & ~(WHDR_BEGINLOOP | WHDR_ENDLOOP)) | (hdr->dwFlags & (WHDR_BEGINLOOP | WHDR_ENDLOOP));
	hdr->dwFlags = (hdr->dwFlags & ~WHDR_DONE) | WHDR_INQUEUE;
	r = waveOutWrite(h, shadow, sizeof(WAVEHDR));
	if (r)
		hdr->dwFlags &= ~WHDR_INQUEUE;
	return r;
}

/* MAKE_EXPORT waveOutGetPosition_new=waveOutGetPosition */
MMRESULT WINAPI waveOutGetPosition_new(HWAVEOUT h, LPMMTIME t, UINT size)
{
	struct wfix *f;
	MMRESULT r;
	fix_lock();
	f = fix_find(h);
	LeaveCriticalSection(&fix_cs);
	r = waveOutGetPosition(h, t, size);
	/* bytes of the program's format: two float bytes for each 16-bit byte played */
	if (f && r == MMSYSERR_NOERROR && t && t->wType == TIME_BYTES)
		t->u.cb *= 2;
	return r;
}

/* MAKE_EXPORT waveOutClose_new=waveOutClose */
MMRESULT WINAPI waveOutClose_new(HWAVEOUT h)
{
	struct wfix *f;
	MMRESULT r = waveOutClose(h);
	if (r == MMSYSERR_NOERROR)
	{
		fix_lock();
		f = fix_find(h);
		if (f)
			f->h = NULL, f->type = 0;
		LeaveCriticalSection(&fix_cs);
	}
	return r;
}

/*
 * sndprobe.exe: Windows' sound devices and a 1 s 440 Hz tone through the first one
 * (waveOut, 44.1 kHz 16-bit stereo), for checking a sound driver from the host (QEMU's
 * WAV capture). Output: C:\SNDPROBE.TXT. GPLv2.
 */
#include <windows.h>
#include <mmsystem.h>
#include <mmreg.h>

static HANDLE out;

void *memset(void *d, int c, size_t n)   /* no C runtime (ZeroMemory) */
{
	BYTE *p = d;
	while (n--)
		*p++ = (BYTE) c;
	return d;
}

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

#define RATE 44100

/* the formats a program may ask for, as waveOutOpen(WAVE_FORMAT_QUERY) answers them:
   Firefox's cubeb (winmm backend) opens WAVE_FORMAT_EXTENSIBLE, with 32-bit float
   samples when it can */
static const GUID SUB_PCM = { 0x00000001, 0x0000, 0x0010, { 0x80, 0x00, 0x00, 0xaa, 0x00, 0x38, 0x9b, 0x71 } };
static const GUID SUB_FLOAT = { 0x00000003, 0x0000, 0x0010, { 0x80, 0x00, 0x00, 0xaa, 0x00, 0x38, 0x9b, 0x71 } };

static void query(const char *name, WORD tag, WORD bits, DWORD rate, const GUID *sub)
{
	WAVEFORMATEXTENSIBLE x;
	ZeroMemory(&x, sizeof(x));
	x.Format.wFormatTag = tag;
	x.Format.nChannels = 2;
	x.Format.nSamplesPerSec = rate;
	x.Format.wBitsPerSample = bits;
	x.Format.nBlockAlign = (WORD) (2 * bits / 8);
	x.Format.nAvgBytesPerSec = rate * x.Format.nBlockAlign;
	if (sub)
	{
		x.Format.cbSize = 22;
		x.Samples.wValidBitsPerSample = bits;
		x.dwChannelMask = 3;   /* front left, front right */
		x.SubFormat = *sub;
	}
	put("  query %s %lu Hz: %u\r\n", name, rate, waveOutOpen(NULL, WAVE_MAPPER, &x.Format, 0, 0, WAVE_FORMAT_QUERY));
}
static short buf[RATE * 2];

/* a sine without the C library: a rotating vector (one step = 440 Hz) */
static void make_tone(void)
{
	/* cos and sin of 2*pi*440/44100, to 1e-9 */
	const double c = 0.9980356644, s = 0.0626483242;   /* were 626 Hz values */
	double x = 1.0, y = 0.0;
	int i;
	for (i = 0; i < RATE; i++)
	{
		double nx = x * c - y * s, ny = x * s + y * c;
		short v = (short) (ny * 16000.0);
		buf[2 * i] = buf[2 * i + 1] = v;
		x = nx;
		y = ny;
		if ((i & 1023) == 0)   /* keep the length at 1 */
		{
			double r = x * x + y * y;
			x /= (1.0 + (r - 1.0) / 2.0);
			y /= (1.0 + (r - 1.0) / 2.0);
		}
	}
}

/* "sndprobe /cubeb": the tone the way Firefox's cubeb (winmm backend) plays: 32-bit
   float in WAVE_FORMAT_EXTENSIBLE, four short buffers refilled from a thread woken by a
   CALLBACK_FUNCTION that signals an event */
#define CB_BUFS 4
#define CB_FRAMES (RATE / 16)
static float fbuf[CB_BUFS][CB_FRAMES * 2];
static WAVEHDR cbh[CB_BUFS];
static HANDLE cb_event;
static volatile LONG cb_done;

static void CALLBACK cb_proc(HWAVEOUT w, UINT msg, DWORD_PTR inst, DWORD_PTR p1, DWORD_PTR p2)
{
	(void) w, (void) inst, (void) p1, (void) p2;
	if (msg == WOM_DONE)
	{
		InterlockedIncrement((LONG *) &cb_done);
		SetEvent(cb_event);
	}
}

static int cb_mono;   /* "/cubeb /mono": one channel, mask front centre (a mono clip) */
static int cb_tag3;   /* "/tag3": WAVE_FORMAT_IEEE_FLOAT instead of EXTENSIBLE */
static int cb_mask0;  /* "/zero": channel mask 0 (no speaker positions) */
static int cb_pcm;    /* "/pcm": 16-bit integer samples instead of float */

static int play_cubeb(void)
{
	WAVEFORMATEXTENSIBLE x;
	HWAVEOUT wo;
	MMRESULT r;
	int next = 0, queued = 0, i, j, k;
	DWORD t0;
	ZeroMemory(&x, sizeof(x));
	x.Format.wFormatTag = WAVE_FORMAT_EXTENSIBLE;
	x.Format.nChannels = cb_mono ? 1 : 2;
	x.Format.nSamplesPerSec = RATE;
	x.Format.wBitsPerSample = 32;
	x.Format.nBlockAlign = (WORD) (4 * x.Format.nChannels);
	x.Format.nAvgBytesPerSec = RATE * x.Format.nBlockAlign;
	x.Format.cbSize = 22;
	x.Samples.wValidBitsPerSample = 32;
	x.dwChannelMask = cb_mono ? 4 : 3;
	x.SubFormat = SUB_FLOAT;
	if (cb_mask0)
		x.dwChannelMask = 0;
	if (cb_pcm)
	{
		x.Format.wBitsPerSample = x.Samples.wValidBitsPerSample = 16;
		x.Format.nBlockAlign = (WORD) (2 * x.Format.nChannels);
		x.Format.nAvgBytesPerSec = RATE * x.Format.nBlockAlign;
		x.SubFormat = SUB_PCM;
	}
	if (cb_tag3)
	{
		x.Format.wFormatTag = 3;   /* WAVE_FORMAT_IEEE_FLOAT */
		x.Format.cbSize = 0;
	}
	put("format tag %u, %u ch, %u bits, mask %lu\r\n", x.Format.wFormatTag, x.Format.nChannels,
	    x.Format.wBitsPerSample, x.dwChannelMask);
	cb_event = CreateEventA(NULL, FALSE, FALSE, NULL);
	r = waveOutOpen(&wo, WAVE_MAPPER, &x.Format, (DWORD_PTR) cb_proc, 0, CALLBACK_FUNCTION);
	put("cubeb-style waveOutOpen (float, callback): %u\r\n", r);
	if (r)
		return 2;
	/* 16 buffers of 1/16 s (one second), at most four queued */
	t0 = GetTickCount();
	for (k = 0; k < 16; k++)
	{
		WAVEHDR *h = &cbh[next];
		while (queued >= CB_BUFS)
		{
			if (WaitForSingleObject(cb_event, 5000) == WAIT_TIMEOUT && GetTickCount() - t0 > 30000)
			{
				put("cubeb-style: no buffer came back in 30 s (%ld played)\r\n", cb_done);
				waveOutReset(wo);
				waveOutClose(wo);
				return 3;
			}
			queued = k - cb_done;
		}
		if (h->dwFlags & WHDR_PREPARED)
			waveOutUnprepareHeader(wo, h, sizeof(*h));
		for (i = 0, j = k * CB_FRAMES; i < CB_FRAMES; i++, j++)
			if (cb_pcm)
			{
				short *s = (short *) fbuf[next];
				if (cb_mono)
					s[i] = buf[2 * (j % RATE)];
				else
					s[2 * i] = s[2 * i + 1] = buf[2 * (j % RATE)];
			}
			else if (cb_mono)
				fbuf[next][i] = buf[2 * (j % RATE)] / 32768.0f;
			else
				fbuf[next][2 * i] = fbuf[next][2 * i + 1] = buf[2 * (j % RATE)] / 32768.0f;
		ZeroMemory(h, sizeof(*h));
		h->lpData = (LPSTR) fbuf[next];
		h->dwBufferLength = sizeof(fbuf[0]) / (cb_mono ? 2 : 1) / (cb_pcm ? 2 : 1);
		waveOutPrepareHeader(wo, h, sizeof(*h));
		r = waveOutWrite(wo, h, sizeof(*h));
		if (r)
		{
			put("cubeb-style waveOutWrite: %u\r\n", r);
			return 4;
		}
		queued++;
		next = (next + 1) % CB_BUFS;
	}
	{
		/* the stream clock: Firefox moves its media time by waveOutGetPosition (samples) */
		MMTIME m1, m2;
		m1.wType = TIME_SAMPLES;
		waveOutGetPosition(wo, &m1, sizeof(m1));
		Sleep(200);
		m2.wType = TIME_SAMPLES;
		waveOutGetPosition(wo, &m2, sizeof(m2));
		put("cubeb-style position: type %u %lu -> type %u %lu samples in 200 ms\r\n", m1.wType, m1.u.sample,
		    m2.wType, m2.u.sample);
	}
	while (cb_done < 16 && GetTickCount() - t0 < 30000)
		WaitForSingleObject(cb_event, 1000);
	put("cubeb-style: %ld of 16 buffers played (%lu ms)\r\n", cb_done, GetTickCount() - t0);
	for (i = 0; i < CB_BUFS; i++)
		if (cbh[i].dwFlags & WHDR_PREPARED)
			waveOutUnprepareHeader(wo, &cbh[i], sizeof(cbh[i]));
	waveOutClose(wo);
	return cb_done == 16 ? 0 : 3;
}

void entrypoint(void)
{
	UINT n = waveOutGetNumDevs(), i;
	WAVEFORMATEX wf;
	WAVEHDR h;
	HWAVEOUT wo;
	MMRESULT r;
	out = CreateFileA("C:\\SNDPROBE.TXT", GENERIC_WRITE, FILE_SHARE_READ, NULL, CREATE_ALWAYS, 0, NULL);
	put("waveOut devices: %u\r\n", n);
	for (i = 0; i < n; i++)
	{
		WAVEOUTCAPSA caps;
		if (!waveOutGetDevCapsA(i, &caps, sizeof(caps)))
			put("  %u: %s\r\n", i, caps.szPname);
	}
	if (!n)
	{
		put("FAIL no sound device\r\n");
		CloseHandle(out);
		ExitProcess(1);
	}
	query("PCM 16-bit", WAVE_FORMAT_PCM, 16, 44100, NULL);
	query("PCM 16-bit", WAVE_FORMAT_PCM, 16, 48000, NULL);
	query("IEEE float 32-bit", 3, 32, 48000, NULL);
	query("EXTENSIBLE PCM 16-bit", WAVE_FORMAT_EXTENSIBLE, 16, 48000, &SUB_PCM);
	query("EXTENSIBLE float 32-bit", WAVE_FORMAT_EXTENSIBLE, 32, 48000, &SUB_FLOAT);
	query("EXTENSIBLE float 32-bit", WAVE_FORMAT_EXTENSIBLE, 32, 44100, &SUB_FLOAT);
	/* "sndprobe /silence": the same second of zeros. Silence must come out silent: a
	   driver that plays stale or misplaced buffer data shows up as clicks */
	{
		const char *c = GetCommandLineA();
		int silence = 0;
		for (; *c; c++)
			if (c[0] == '/' && (c[1] | 0x20) == 's')
				silence = 1;
		make_tone();
		if (silence)
		{
			ZeroMemory(buf, sizeof(buf));
			put("playing silence\r\n");
		}
	}
	{
		const char *c = GetCommandLineA();
		for (; *c; c++)
			if (c[0] == '/' && (c[1] | 0x20) == 'c')
			{
				int rc;
				const char *d;
				for (d = GetCommandLineA(); *d; d++)
					if (d[0] == '/')
					{
						cb_mono |= (d[1] | 0x20) == 'm';
						cb_tag3 |= (d[1] | 0x20) == 't';
						cb_mask0 |= (d[1] | 0x20) == 'z';
						cb_pcm |= (d[1] | 0x20) == 'p';
					}
				rc = play_cubeb();
				CloseHandle(out);
				ExitProcess(rc);
			}
	}
	ZeroMemory(&wf, sizeof(wf));
	wf.wFormatTag = WAVE_FORMAT_PCM;
	wf.nChannels = 2;
	wf.nSamplesPerSec = RATE;
	wf.wBitsPerSample = 16;
	wf.nBlockAlign = 4;
	wf.nAvgBytesPerSec = RATE * 4;
	r = waveOutOpen(&wo, WAVE_MAPPER, &wf, 0, 0, CALLBACK_NULL);
	put("waveOutOpen: %u\r\n", r);
	if (r)
	{
		CloseHandle(out);
		ExitProcess(2);
	}
	ZeroMemory(&h, sizeof(h));
	h.lpData = (LPSTR) buf;
	h.dwBufferLength = sizeof(buf);
	waveOutPrepareHeader(wo, &h, sizeof(h));
	r = waveOutWrite(wo, &h, sizeof(h));
	put("waveOutWrite: %u\r\n", r);
	/* 30 s for a 1 s tone: an emulated machine under load runs well behind real time */
	for (i = 0; i < 300 && !(h.dwFlags & WHDR_DONE); i++)
		Sleep(100);
	put("played: %s (%u ms)\r\n", (h.dwFlags & WHDR_DONE) ? "done" : "not finished after 30 s", i * 100);
	waveOutUnprepareHeader(wo, &h, sizeof(h));
	waveOutClose(wo);
	CloseHandle(out);
	ExitProcess((h.dwFlags & WHDR_DONE) ? 0 : 3);
}

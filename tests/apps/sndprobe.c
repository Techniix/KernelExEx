/*
 * sndprobe.exe: Windows' sound devices and a 1 s 440 Hz tone through the first one
 * (waveOut, 44.1 kHz 16-bit stereo), for checking a sound driver from the host (QEMU's
 * WAV capture). Output: C:\SNDPROBE.TXT. GPLv2.
 */
#include <windows.h>
#include <mmsystem.h>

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
	make_tone();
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

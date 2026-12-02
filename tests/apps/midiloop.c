/* midiloop.exe: MIDI out and in through a USB MIDI interface (usb-wdm-free's usbmidi on
 * 98 SE). Lists winmm's MIDI devices in C:\MIDI.TXT, opens the first output and input
 * whose name has "USB" or "wdm-free" (else the last ones), sends a note on/off and a
 * controller change and waits for them to come back (usbmidi's test emulator echoes
 * every cable). Exit code 0 when all three short messages came back, 3 when they went
 * out but nothing returned, 2 when no device. winmm is loaded at run time.
 * Built by build_core.py --only rtstart. GPLv2. */
#include <windows.h>
#include <mmsystem.h>

typedef UINT (WINAPI *num_fn)(void);
typedef MMRESULT (WINAPI *ocaps_fn)(UINT_PTR, LPMIDIOUTCAPSA, UINT);
typedef MMRESULT (WINAPI *icaps_fn)(UINT_PTR, LPMIDIINCAPSA, UINT);
typedef MMRESULT (WINAPI *oopen_fn)(LPHMIDIOUT, UINT, DWORD_PTR, DWORD_PTR, DWORD);
typedef MMRESULT (WINAPI *iopen_fn)(LPHMIDIIN, UINT, DWORD_PTR, DWORD_PTR, DWORD);
typedef MMRESULT (WINAPI *short_fn)(HMIDIOUT, DWORD);
typedef MMRESULT (WINAPI *in_fn)(HMIDIIN);
typedef MMRESULT (WINAPI *out_fn)(HMIDIOUT);

static HANDLE out;
static volatile LONG got;
static DWORD back[16];

static void say(const char *s)
{
	DWORD n;
	WriteFile(out, s, lstrlenA(s), &n, NULL);
}

static void CALLBACK on_in(HMIDIIN h, UINT msg, DWORD_PTR inst, DWORD_PTR p1, DWORD_PTR p2)
{
	LONG i;
	(void) h; (void) inst; (void) p2;
	if (msg != MIM_DATA)
		return;
	i = InterlockedIncrement((LONG *) &got) - 1;
	if (i < 16)
		back[i] = (DWORD) p1;
}

static int has(const char *s, const char *w)
{
	int i;
	for (; *s; s++)
	{
		for (i = 0; w[i] && (s[i] | 0x20) == (w[i] | 0x20); i++)
			;
		if (!w[i])
			return 1;
	}
	return 0;
}

static int pick(const char *name)
{
	return has(name, "usb") || has(name, "wdm-free");
}

int entrypoint(void)
{
	static const DWORD sent[3] = {0x00643C90, 0x00003C80, 0x00400AB0};   /* note on, off, CC 10 */
	HMODULE m = LoadLibraryA("WINMM.DLL");
	num_fn onum, inum;
	ocaps_fn ocaps;
	icaps_fn icaps;
	oopen_fn oopen;
	iopen_fn iopen;
	short_fn shortmsg;
	in_fn istart, istop, iclose;
	out_fn oclose;
	HMIDIOUT ho;
	HMIDIIN hi;
	MIDIOUTCAPSA oc;
	MIDIINCAPSA ic;
	UINT n, i, oi = (UINT) -1, ii = (UINT) -1;
	MMRESULT r;
	int k, ok;
	char line[200];
	out = CreateFileA("C:\\MIDI.TXT", GENERIC_WRITE, 0, NULL, CREATE_ALWAYS, 0, NULL);
	if (!m)
	{
		say("no winmm\r\n");
		ExitProcess(2);
	}
	onum = (num_fn) GetProcAddress(m, "midiOutGetNumDevs");
	inum = (num_fn) GetProcAddress(m, "midiInGetNumDevs");
	ocaps = (ocaps_fn) GetProcAddress(m, "midiOutGetDevCapsA");
	icaps = (icaps_fn) GetProcAddress(m, "midiInGetDevCapsA");
	oopen = (oopen_fn) GetProcAddress(m, "midiOutOpen");
	iopen = (iopen_fn) GetProcAddress(m, "midiInOpen");
	shortmsg = (short_fn) GetProcAddress(m, "midiOutShortMsg");
	istart = (in_fn) GetProcAddress(m, "midiInStart");
	istop = (in_fn) GetProcAddress(m, "midiInStop");
	iclose = (in_fn) GetProcAddress(m, "midiInClose");
	oclose = (out_fn) GetProcAddress(m, "midiOutClose");
	n = onum();
	for (i = 0; i < n; i++)
		if (ocaps(i, &oc, sizeof(oc)) == MMSYSERR_NOERROR)
		{
			wsprintfA(line, "out %u: %s\r\n", i, oc.szPname);
			say(line);
			if (oi == (UINT) -1 || pick(oc.szPname))
				oi = i;
		}
	n = inum();
	for (i = 0; i < n; i++)
		if (icaps(i, &ic, sizeof(ic)) == MMSYSERR_NOERROR)
		{
			wsprintfA(line, "in %u: %s\r\n", i, ic.szPname);
			say(line);
			if (ii == (UINT) -1 || pick(ic.szPname))
				ii = i;
		}
	if (oi == (UINT) -1)
	{
		say("no MIDI output\r\n");
		ExitProcess(2);
	}
	if (ii != (UINT) -1)
	{
		r = iopen(&hi, ii, (DWORD_PTR) on_in, 0, CALLBACK_FUNCTION);
		wsprintfA(line, "midiInOpen(%u): %u\r\n", ii, r);
		say(line);
		if (r)
			ii = (UINT) -1;
		else
			istart(hi);
	}
	r = oopen(&ho, oi, 0, 0, CALLBACK_NULL);
	wsprintfA(line, "midiOutOpen(%u): %u\r\n", oi, r);
	say(line);
	if (r)
		ExitProcess(2);
	for (k = 0; k < 3; k++)
	{
		r = shortmsg(ho, sent[k]);
		wsprintfA(line, "sent %06lx: %u\r\n", sent[k], r);
		say(line);
		Sleep(100);
	}
	for (k = 0; k < 50 && got < 3; k++)
		Sleep(100);
	ok = got >= 3;
	for (k = 0; k < got && k < 16; k++)
	{
		wsprintfA(line, "back %06lx\r\n", back[k]);
		say(line);
		if (k < 3 && (back[k] & 0xFFFFFF) != sent[k])
			ok = 0;
	}
	oclose(ho);
	if (ii != (UINT) -1)
	{
		istop(hi);
		iclose(hi);
	}
	say(ok ? "loopback ok\r\n" : "loopback FAILED\r\n");
	CloseHandle(out);
	ExitProcess(ok ? 0 : (ii == (UINT) -1 ? 2 : 3));
	return 0;
}

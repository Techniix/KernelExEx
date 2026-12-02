/* capgrab.exe: one frame from the first Video for Windows capture driver (on 98 SE, the
 * "Microsoft WDM Image Capture" mapper in front of a WDM camera driver such as
 * usb-wdm-free's uvc98), saved as C:\CAP.BMP; C:\CAP.TXT lists the drivers and the
 * result. Exit code 0 when a frame was saved. avicap32 is loaded at run time.
 * Built by build_core.py --only rtstart. GPLv2. */
#include <windows.h>

#define WM_CAP_START 0x0400
#define WM_CAP_DRIVER_CONNECT (WM_CAP_START + 10)
#define WM_CAP_DRIVER_DISCONNECT (WM_CAP_START + 11)
#define WM_CAP_FILE_SAVEDIBA (WM_CAP_START + 25)
#define WM_CAP_GRAB_FRAME (WM_CAP_START + 60)

typedef HWND (WINAPI *create_fn)(LPCSTR, DWORD, int, int, int, int, HWND, int);
typedef BOOL (WINAPI *desc_fn)(WORD, LPSTR, int, LPSTR, int);

static HANDLE out;

static void say(const char *s)
{
	DWORD n;
	WriteFile(out, s, lstrlenA(s), &n, NULL);
}

int entrypoint(void)
{
	HMODULE m;
	create_fn create;
	desc_fn desc;
	HWND w;
	int i, ok = 0, have = -1;
	char name[128], ver[128], line[300];
	out = CreateFileA("C:\\CAP.TXT", GENERIC_WRITE, 0, NULL, CREATE_ALWAYS, 0, NULL);
	DeleteFileA("C:\\CAP.BMP");
	m = LoadLibraryA("AVICAP32.DLL");
	create = m ? (create_fn) GetProcAddress(m, "capCreateCaptureWindowA") : NULL;
	desc = m ? (desc_fn) GetProcAddress(m, "capGetDriverDescriptionA") : NULL;
	if (!create || !desc)
	{
		say("no avicap32\r\n");
		ExitProcess(2);
	}
	for (i = 0; i < 10; i++)
		if (desc((WORD) i, name, sizeof(name), ver, sizeof(ver)))
		{
			wsprintfA(line, "driver %d: %s (%s)\r\n", i, name, ver);
			say(line);
			if (have < 0)
				have = i;
		}
	if (have < 0)
	{
		say("no capture driver\r\n");
		ExitProcess(3);
	}
	w = create("capgrab", WS_POPUP, 0, 0, 320, 240, NULL, 0);
	if (!w)
	{
		say("no capture window\r\n");
		ExitProcess(4);
	}
	if (!SendMessageA(w, WM_CAP_DRIVER_CONNECT, (WPARAM) have, 0))
	{
		say("connect failed\r\n");
		ExitProcess(5);
	}
	for (i = 0; i < 3 && !ok; i++)   /* the first frame can take a moment */
		ok = (int) SendMessageA(w, WM_CAP_GRAB_FRAME, 0, 0);
	if (ok)
		ok = (int) SendMessageA(w, WM_CAP_FILE_SAVEDIBA, 0, (LPARAM) "C:\\CAP.BMP");
	say(ok ? "frame saved: C:\\CAP.BMP\r\n" : "grab failed\r\n");
	SendMessageA(w, WM_CAP_DRIVER_DISCONNECT, 0, 0);
	DestroyWindow(w);
	CloseHandle(out);
	ExitProcess(ok ? 0 : 6);
	return 0;
}

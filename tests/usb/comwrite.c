/* comwrite: writes "KEXHELLO COMn" to each COM port that opens (COM1-COM9), for
   tests/bench/drvtest.py's usbcom case. Win32, kernel32 only, Windows 95 and later. */
#include <windows.h>

void __stdcall start(void)
{
	char name[] = "\\\\.\\COM1", msg[] = "KEXHELLO COM1\r\n";
	int i;
	for (i = 1; i <= 9; i++)
	{
		HANDLE h;
		DWORD n;
		name[7] = msg[12] = (char) ('0' + i);
		h = CreateFileA(name, GENERIC_READ | GENERIC_WRITE, 0, NULL, OPEN_EXISTING, 0, NULL);
		if (h == INVALID_HANDLE_VALUE)
			continue;
		WriteFile(h, msg, sizeof(msg) - 1, &n, NULL);
		FlushFileBuffers(h);
		CloseHandle(h);
	}
	ExitProcess(0);
}

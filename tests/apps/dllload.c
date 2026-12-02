/* dllload.exe PATH: load one DLL as a program would (its folder first in the search, as
 * the program's EXE folder would be) and report: exit code 0 loaded, else GetLastError();
 * C:\DLLLOAD.TXT says the same. Windows 98 shows its own box for a missing import or
 * export, which kexguest's window reader catches. Built by build_core.py --only rtstart. GPLv2. */
#include <windows.h>

static void report(const char *path, DWORD err, HMODULE h)
{
	char line[512];
	DWORD n;
	HANDLE f = CreateFileA("C:\\DLLLOAD.TXT", GENERIC_WRITE, 0, NULL, CREATE_ALWAYS, 0, NULL);
	wsprintfA(line, "%s: %s (error %lu)\r\n", path, h ? "loaded" : "NOT loaded", err);
	if (f != INVALID_HANDLE_VALUE)
	{
		WriteFile(f, line, lstrlenA(line), &n, NULL);
		CloseHandle(f);
	}
}

int entrypoint(void)
{
	char *cmd = GetCommandLineA(), dir[MAX_PATH], *slash = NULL, *p;
	HMODULE h;
	DWORD err;
	if (*cmd == '"')
	{
		for (cmd++; *cmd && *cmd != '"'; cmd++)
			;
		if (*cmd)
			cmd++;
	}
	else
		while (*cmd && *cmd != ' ')
			cmd++;
	while (*cmd == ' ')
		cmd++;
	lstrcpynA(dir, cmd, sizeof(dir));
	for (p = dir; *p; p++)
		if (*p == '\\')
			slash = p;
	if (slash)
	{
		*slash = 0;
		SetCurrentDirectoryA(dir);
	}
	SetLastError(0);
	h = LoadLibraryExA(cmd, NULL, LOAD_WITH_ALTERED_SEARCH_PATH);
	err = GetLastError();
	report(cmd, err, h);
	ExitProcess(h ? 0 : (err ? err : 1));
	return 0;
}

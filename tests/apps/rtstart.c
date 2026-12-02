/* rtstart.exe: a program whose EXE imports kexrt functions at load time, with no
 * msvcrt (like programs built with a static Visual C++ runtime). Checks the SList
 * functions; exit code 7 when all is well. Mode "/msvcrt" also loads msvcrt.dll.
 * Built by toolchain/build_core.py (--only rtstart). GPLv2. */
#include <windows.h>

typedef struct { SLIST_ENTRY e; int v; } item;

#ifdef RT_WITH_MSVCRT
__declspec(dllimport) int __cdecl _getpid(void);
#endif

#ifdef RT_RANDOM
__declspec(dllimport) BOOLEAN WINAPI SystemFunction036(PVOID, ULONG);
#endif

int entrypoint(void)
{
#ifdef RT_RANDOM
	{
		unsigned char b[16];
		ExitProcess(SystemFunction036(b, sizeof(b)) ? 7 : 5);
	}
#endif
#ifdef RT_WITH_MSVCRT
	if (_getpid() == 0)
		ExitProcess(4);
#endif
#ifdef RT_TICK_ONLY
	ExitProcess(GetTickCount64() ? 7 : 3);
#endif
	{
	SLIST_HEADER h;
	static item it[4];
	int i, sum = 0;
	PSLIST_ENTRY p;
	ULONGLONG t = GetTickCount64();
	InitializeSListHead(&h);
	for (i = 0; i < 4; i++)
	{
		it[i].v = i + 1;
		InterlockedPushEntrySList(&h, &it[i].e);
	}
	if (QueryDepthSList(&h) != 4)
		ExitProcess(1);
	while ((p = InterlockedPopEntrySList(&h)))
		sum += ((item *) p)->v;
	if (sum != 10 || QueryDepthSList(&h) != 0 || InterlockedFlushSList(&h))
		ExitProcess(2);
	if (!t)
		ExitProcess(3);
	ExitProcess(7);
	}
	return 0;
}

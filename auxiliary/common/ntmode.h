/*
 *  KernelExEx: does the program run in one of KernelEx's Windows 2000-or-later modes?
 *
 *  uxtheme.dll and wtsapi32.dll refuse a dynamic load on a 9x-looking system, so that a
 *  program probing for them with LoadLibrary takes its 9x path. Their own GetVersionEx
 *  always says 4.x (KernelEx's own DLLs are not extended), so a program in XP mode that
 *  imports them from a DLL it loads later (Mypal's xul.dll) failed to load that DLL
 *  ("Couldn't load XPCOM", QEMU 2026-12-02). They now follow the program's EXE mode.
 *  Copyright (C) 2026, KernelExEx contributors. GPLv2.
 */
#ifndef KEX_NTMODE_H
#define KEX_NTMODE_H
#include <windows.h>
#include "kexcoresdk.h"

static int kex_exe_in_nt5_mode(void)
{
	static const char *const nt5[] = { "NT2K", "WINXP", "WIN2K3", "VISTA", "WIN2K8", "WIN7" };
	char exe[MAX_PATH], conf[256];
	DWORD flags = 0;
	int i;
	if (!GetModuleFileNameA(NULL, exe, sizeof(exe)))
		return 0;
	CharUpperA(exe);
	conf[0] = 0;
	kexGetModuleSettings(exe, conf, &flags);
	for (i = 0; i < (int) (sizeof(nt5) / sizeof(nt5[0])); i++)
		if (!lstrcmpiA(conf, nt5[i]))
			return 1;
	return 0;
}
#endif

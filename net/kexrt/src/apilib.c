/*
 *  KernelEx kexrt: KernelEx API library interface and DLL entry.
 *  Copyright (C) 2026, KernelEx contributors
 *  Licensed under the GNU General Public License version 2.
 *
 *  A non-shared API library (image base below 2 GB): loaded into a process
 *  the first time it binds to one of these functions, with private state.
 *  Thread notifications are kept on (no DisableThreadLibraryCalls) because
 *  FLS callbacks and per-thread wait events are cleaned up at thread exit.
 */
#include <windows.h>
#include "kexrt.h"

typedef struct
{
	const char *target_library;
	const kexrt_api *named_apis;
	int named_apis_count;
	const void *ordinal_apis;
	int ordinal_apis_count;
} apilib_api_table;

static apilib_api_table tables[13];

__declspec(dllexport) const apilib_api_table *get_api_table(void)
{
	tables[0].target_library = "KERNEL32.DLL";
	tables[0].named_apis = kexrt_kernel32_apis;
	tables[0].named_apis_count = kexrt_kernel32_count;
	tables[1].target_library = "WS2_32.DLL";
	tables[1].named_apis = kexrt_ws2_32_apis;
	tables[1].named_apis_count = kexrt_ws2_32_count;
	tables[2].target_library = "MSVCRT.DLL";
	tables[2].named_apis = kexrt_msvcrt_apis;
	tables[2].named_apis_count = kexrt_msvcrt_count;
	tables[3].target_library = "IPHLPAPI.DLL";
	tables[3].named_apis = kexrt_iphlpapi_apis;
	tables[3].named_apis_count = kexrt_iphlpapi_count;
	tables[4].target_library = "NETAPI32.DLL";
	tables[4].named_apis = kexrt_netapi32_apis;
	tables[4].named_apis_count = kexrt_netapi32_count;
	tables[5].target_library = "SETUPAPI.DLL";
	tables[5].named_apis = kexrt_setupapi_apis;
	tables[5].named_apis_count = kexrt_setupapi_count;
	tables[6].target_library = "NTDLL.DLL";
	tables[6].named_apis = kexrt_ntdll_apis;
	tables[6].named_apis_count = kexrt_ntdll_count;
	tables[7].target_library = "ADVAPI32.DLL";
	tables[7].named_apis = kexrt_advapi32_apis;
	tables[7].named_apis_count = kexrt_advapi32_count;
	tables[8].target_library = "SHLWAPI.DLL";
	tables[8].named_apis = kexrt_shlwapi_apis;
	tables[8].named_apis_count = kexrt_shlwapi_count;
	tables[9].target_library = "USER32.DLL";
	tables[9].named_apis = kexrt_user32_apis;
	tables[9].named_apis_count = kexrt_user32_count;
	tables[10].target_library = "OLE32.DLL";
	tables[10].named_apis = kexrt_ole32_apis;
	tables[10].named_apis_count = kexrt_ole32_count;
	tables[11].target_library = "OLEAUT32.DLL";
	tables[11].named_apis = kexrt_oleaut32_apis;
	tables[11].named_apis_count = kexrt_oleaut32_count;
	tables[11].ordinal_apis = kexrt_oleaut32_ords;
	tables[11].ordinal_apis_count = kexrt_oleaut32_ord_count;
	tables[12].target_library = NULL;
	return tables;
}

BOOL WINAPI DllMain(HINSTANCE inst, DWORD reason, LPVOID reserved)
{
	(void)inst;
	switch (reason)
	{
	case DLL_THREAD_DETACH:
		kexrt_fls_thread_exit();
		kx_sync_thread_detach();
		break;
	case DLL_PROCESS_DETACH:
		if (!reserved) /* FreeLibrary, not process exit */
		{
			kexrt_fls_thread_exit();
			kx_sync_thread_detach();
		}
		break;
	}
	return TRUE;
}

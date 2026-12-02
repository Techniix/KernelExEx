/* KernelEx kexrt: internal declarations. GPL version 2. */
#ifndef KEXRT_H
#define KEXRT_H

typedef struct
{
	const char *name;
	unsigned long addr;
} kexrt_api;

typedef struct
{
	unsigned short ord;
	unsigned long addr;
} kexrt_ord_api;   /* apilib_unnamed_api */

extern const kexrt_api kexrt_kernel32_apis[];
extern const int kexrt_kernel32_count;
extern const kexrt_api kexrt_ws2_32_apis[];
extern const int kexrt_ws2_32_count;
extern const kexrt_api kexrt_msvcrt_apis[];
extern const int kexrt_msvcrt_count;
extern const kexrt_api kexrt_iphlpapi_apis[];
extern const int kexrt_iphlpapi_count;
extern const kexrt_api kexrt_netapi32_apis[];
extern const int kexrt_netapi32_count;
extern const kexrt_api kexrt_setupapi_apis[];
extern const int kexrt_setupapi_count;
extern const kexrt_api kexrt_ntdll_apis[];
extern const int kexrt_ntdll_count;
extern const kexrt_api kexrt_advapi32_apis[];
extern const int kexrt_advapi32_count;
extern const kexrt_api kexrt_shlwapi_apis[];
extern const int kexrt_shlwapi_count;
extern const kexrt_api kexrt_user32_apis[];
extern const int kexrt_user32_count;
extern const kexrt_api kexrt_ole32_apis[];
extern const int kexrt_ole32_count;
extern const kexrt_api kexrt_oleaut32_apis[];
extern const int kexrt_oleaut32_count;
extern const kexrt_ord_api kexrt_oleaut32_ords[];
extern const int kexrt_oleaut32_ord_count;

void kexrt_fls_thread_exit(void);
void kx_sync_thread_detach(void);

#endif

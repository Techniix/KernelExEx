/* KernelExEx WDM toolchain: mingw-w64's portcls.h for C++ miniports. In kernel mode no
 * winnt.h defines DECLSPEC_NOVTABLE or DECLSPEC_NOTHROW, which the COM macros use. GPLv2. */
#ifndef KEX_PORTCLS_WRAP_H
#define KEX_PORTCLS_WRAP_H
#ifndef DECLSPEC_NOVTABLE
#define DECLSPEC_NOVTABLE __declspec(novtable)
#endif
#ifndef DECLSPEC_NOTHROW
#define DECLSPEC_NOTHROW __declspec(nothrow)
#endif
#include_next <portcls.h>
/* the 2000/98 DDK spells this GUID's name without the second e */
#define IID_IAdapterPowerManagment IID_IAdapterPowerManagement
#endif

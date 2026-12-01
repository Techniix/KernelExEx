/* KernelExEx: mingw-w64's wdm.h, plus what the Windows 2000 DDK's adds for drivers
 * written for it (built with wdm.MSVC_COMPAT, which defines KEX_MSVC_DDK). */
#include_next <wdm.h>
#if defined(KEX_MSVC_DDK) && !defined(KEX_WDM_DDK_EXTRAS)
#define KEX_WDM_DDK_EXTRAS
/* the DDK's POOL_TAGGING: every ExAllocatePool is a tagged allocation, as Microsoft's
 * compiler builds of these drivers import it */
#define ExAllocatePool(type, size) ExAllocatePoolWithTag(type, size, ' mdW')
#endif

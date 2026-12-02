/* KernelExEx WDM toolchain: the old MinGW DDK's <ddk/winddk.h> (libusb-win32 includes it
 * under __GNUC__): mingw-w64's wdm.h, plus the DDKAPI calling convention it defined.
 * GPLv2. */
#include <wdm.h>
#ifndef DDKAPI
#define DDKAPI __stdcall
#endif

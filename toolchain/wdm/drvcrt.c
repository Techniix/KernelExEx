/* KernelExEx WDM toolchain: C library functions some drivers import from NTOSKRNL that
 * Windows 98 SE's NTKERN does not provide (not on net/tools/exports/win98se-wdm): linked
 * into the driver instead, with the __imp_ pointers a dllimport declaration (NTSYSAPI)
 * calls through. _vsnprintf is net/rt/vsnfmt.h's (host-tested). GPLv2. */
#include <stddef.h>
#include <stdarg.h>
#include "../../net/rt/vsnfmt.h"

char *__cdecl _strlwr(char *s)
{
	char *p;
	for (p = s; *p; p++)
		if (*p >= 'A' && *p <= 'Z')
			*p += 'a' - 'A';
	return s;
}

/* i686: C name _imp__X is the symbol __imp__X */
void *_imp___vsnprintf = (void *) _vsnprintf;
void *_imp___strlwr = (void *) _strlwr;

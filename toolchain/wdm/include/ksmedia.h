/* KernelExEx WDM toolchain: mingw-w64's ksmedia.h needs TCHAR, which kernel-mode builds do
 * not define (Microsoft's DDK headers bring it). GPLv2. */
#ifndef KEX_KSMEDIA_WRAP_H
#define KEX_KSMEDIA_WRAP_H
#ifndef _TCHAR_DEFINED
#define _TCHAR_DEFINED
typedef char TCHAR, *PTCHAR;
#endif
#include_next <ksmedia.h>
#endif

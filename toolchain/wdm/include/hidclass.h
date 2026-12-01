/* mingw-w64's hidclass.h includes hidpi.h, which needs USAGE from hidusage.h
 * (the DDK's hidclass.h works on its own). */
#include <hidusage.h>
#include_next <hidclass.h>

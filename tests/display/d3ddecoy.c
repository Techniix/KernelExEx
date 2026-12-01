/* stands in for Microsoft's d3d9.dll / d3d8.dll in the KnownDLLs test */
#include <windows.h>
__declspec(dllexport) void *__stdcall Direct3DCreate9(UINT v) { return NULL; }
__declspec(dllexport) void *__stdcall Direct3DCreate8(UINT v) { return NULL; }
__declspec(dllexport) int KexDecoy(void) { return 1; }

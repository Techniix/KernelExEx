/* KernelExEx WDM toolchain: mingw-w64's strmini.h, with Microsoft's DDK prototypes for the
 * two notification functions: they are variadic there (usb-wdm-free's uvc98 passes 2-6
 * arguments), mingw-w64 declares six fixed ones. GPLv2. */
#ifndef KEX_STRMINI_WRAP_H
#define KEX_STRMINI_WRAP_H
#define StreamClassDeviceNotification kex_mingw_StreamClassDeviceNotification
#define StreamClassStreamNotification kex_mingw_StreamClassStreamNotification
#include_next <strmini.h>
#undef StreamClassDeviceNotification
#undef StreamClassStreamNotification
VOID __cdecl StreamClassDeviceNotification(STREAM_MINIDRIVER_DEVICE_NOTIFICATION_TYPE NotificationType,
                                           PVOID HwDeviceExtension, ...);
VOID __cdecl StreamClassStreamNotification(STREAM_MINIDRIVER_STREAM_NOTIFICATION_TYPE NotificationType,
                                           PHW_STREAM_OBJECT StreamObject, ...);
#endif

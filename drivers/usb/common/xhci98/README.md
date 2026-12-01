# Code from xHCI98

`xhci_func.c` and `xhci_func.h` are copied unchanged from xHCI98 by Yeo Kheng Meng
(https://github.com/yeokm1/xhci98, GPL-2.0-or-later, copyright (c) 2026 Yeo Kheng Meng;
the project's licence: COPYING.txt). They are xHCI98's "pure half" of composite device
splitting: how Windows' composite parent groups a device's interfaces into functions
(IADs, the audio rule, one interface each), each function's own configuration
descriptor, which SETUP packets a function may send, and the ids. kexehci uses them so
that a composite device (a webcam with its microphone, a headset, ...) gets one device
node per function, as on Windows 98's own USB stack.

`xhci_compat.h` and `xhci_hub.h` here are ours: the few names xhci_func.c needs from
xHCI98's headers of those names.

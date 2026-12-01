Direct3D 8 and 9 for Windows 98: Wine9x
=======================================

Wine9x by Jaroslav Hensl (JHRobotics), https://github.com/JHRobotics/wine9x, is a
port of WineD3D from Wine 1.7.55 to Windows 9x. Licence: GNU LGPL 2.1 or later
(LICENSE.TXT); it builds with nocrt (MIT No Attribution, NOCRT.TXT) and pthread9x
(mingw-w64 licence, PTHREAD9X.TXT). KernelExEx's build: toolchain/build_wine9x.sh,
from a pinned commit, unchanged. Wine is by the Wine project authors.

What it does: programs that use Direct3D 8 or 9 get Wine's implementation, which
draws with OpenGL through your display driver (WINVBE's OpenGL 2.1, Mesa).
DirectDraw and Direct3D 1-7 stay with the display driver.

DirectX: most games also need Microsoft's DirectX 9.0c runtime (its helper DLLs,
sound and input), which KernelExEx cannot include. Install it whenever you like,
before or after KernelExEx: setup puts the Wine9x switchers in WINDOWS\SYSTEM as
kexd3d8.dll and kexd3d9.dll and tells Windows (registry, KnownDLLs) to load them
for d3d8.dll and d3d9.dll. Microsoft's own d3d8.dll and d3d9.dll are not moved or
changed, so a DirectX install cannot undo this, and uninstalling simply removes
the KnownDLLs entries.

Per program: under HKEY_LOCAL_MACHINE\Software\D9Switcher (Direct3D 9) or
D8Switcher (Direct3D 8) add a string value named after the program, e.g.
  "game.exe"="system"   Microsoft's d3d9.dll (from the DirectX runtime)
  "game.exe"="wine"     Wine9x (the default)
A value "global" sets the default for every program.

Rendering is in software (Mesa on the processor): games up to about 2003 run,
newer ones slowly.

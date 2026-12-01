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

Before installing: install the DirectX 9.0c runtime from Microsoft. Setup keeps its
d3d8.dll and d3d9.dll as msd3d8.dll and msd3d9.dll in WINDOWS\SYSTEM and puts
Wine9x's switchers in their place. If you install DirectX again later, run
KernelExEx setup again: it moves the new Microsoft files aside the same way.
Uninstall puts Microsoft's files back.

Per program: under HKEY_LOCAL_MACHINE\Software\D9Switcher (Direct3D 9) or
D8Switcher (Direct3D 8) add a string value named after the program, e.g.
  "game.exe"="system"   Microsoft's DLL (the program's own Direct3D)
  "game.exe"="wine"     Wine9x (the default)
A value "global" sets the default for every program.

Rendering is in software (Mesa on the processor): games up to about 2003 run,
newer ones slowly.

kexguest - Windows 98 / ME in a virtual machine, joined to its host
===================================================================

kexguest.exe runs at Windows start (only inside a virtual machine) and talks to
kexguest_host.py on the host through the guest's first serial port (COM1).

1. Give the VM a serial port that reaches the host:
   QEMU:       -chardev socket,id=kxg,path=/tmp/kxg.sock,server=on,wait=off
               -serial chardev:kxg
   VirtualBox: Settings > Serial Ports > Port 1 enabled, Host Pipe, a path
               (Linux/macOS: /tmp/kxg.sock; Windows: \\.\pipe\kxg),
               'Connect to existing pipe' unticked
   VMware:     a serial port to a named pipe
2. On the host (Python 3), copy kexguest_host.py and run, for example:
     python3 kexguest_host.py --sock /tmp/kxg.sock sync
   Clipboard text then goes both ways; files you put in ./ToGuest appear in
   C:\FROMHOST; files you send with Explorer's Send To > Host (virtual
   machine) land in ./FromGuest. Other commands: ping, put, get, ls, rm,
   exec, clip, restart, shutdown (python3 kexguest_host.py --help).
3. Another COM port: HKLM\Software\KernelEx\kexguest, string "Port" = "COM2".
   On a real serial cable between two computers: DWORD "Any" = 1.

Drag and drop straight between the host's desktop and the VM's window needs the
VM program's own cooperation; the drop folder and Send To do that job.

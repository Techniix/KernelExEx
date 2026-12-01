# kexpad.sys

A WDM HID minidriver for USB game pads that speak the Xbox 360 protocol
(vendor class FF, subclass 5D, protocol 01) or the Xbox One/Series protocol
(GIP, FF/47/D0), for Windows 98 SE and ME. Both kinds give the same report, so
XInput's mappings are the same for every pad. It
does the same job as Microsoft's `hidusb.sys`: it reads the pad's interrupt
endpoint and hands HIDCLASS a standard HID game pad report. DirectInput, the
joystick API and KernelExEx's XInput then see the pad like any other.

| File | Purpose |
|---|---|
| `kexpad.c` | Driver: PnP start, configuration, read loop, LEDs |
| `x360.c`, `x360.h` | Report descriptor and 360-to-HID translation (host-tested) |
| `hidmini.h` | HID minidriver interface (HIDCLASS) |
| `imp/*.def` | Import lists; `usbd98.def` needs the decorated names 98 SE exports |
| `xpad98/` | From usb-wdm-free's xpad98 (Yeo Kheng Meng, GPL-2.0-or-later, adapted from Linux xpad): `gip.c` (Xbox One/Series start packets and input parser, built in), `devtab.c` (device table, read by gen_inf.py), `xpcore.h`; unchanged |
| `gen_inf.py` | Makes `kexpad.inf` from Linux `xpad.c`, xpad98's `devtab.c` and the previous `kexpad.inf` |
| `kexpad.inf` | Generated; 254 pads (Xbox 360, One, Series) plus both compatible IDs |

Build: `python3 toolchain/wdm/build_kexpad.py`. The build fails if any import
is missing from the 98 SE export tables (`net/tools/exports/win98se-wdm`) or
if FPU or SIMD instructions appear.

## Report

13 bytes: buttons 1-11 (A B X Y LB RB Back Start LS RS Guide), a 4-bit hat,
X/Y = left stick, Rx/Ry = right stick (signed 16-bit, Y up = negative), then
Z = left trigger and Rz = right trigger.

## Open items

- Not yet run on hardware. 86Box and QEMU cannot pass a USB pad through
  here, so the first test is on real hardware.
- Check which joystick axes (Z/R/U/V) Windows' HID joystick mapping gives
  the right stick and the triggers, then add a matching line to
  `input/gamepad/gamecontrollerdb.txt` if the default layout does not fit.
- Rumble: the descriptor has no output report yet, so `IOCTL_HID_WRITE_REPORT`
  (already handled) is never sent. Needs an output report or a private IOCTL
  for XInputSetState.
- Xbox 360 wireless receiver (different protocol), Xbox One/Series pads.

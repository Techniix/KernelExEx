#!/usr/bin/env python3
"""Build usb-wdm-free's Windows 98 SE drivers from source with our toolchain.

usb-wdm-free (Yeo Kheng Meng, https://github.com/yeokm1/usb-wdm-free,
GPL-2.0-or-later) is written for MSVC 6.0 and the Windows 2000/98 DDKs. Its
sources build here unchanged with wdm.MSVC_COMPAT (__stdcall by default, MS
inline assembly, BINARY_COMPATIBLE NDIS) and wdm.msvc_runtime(). The module
lists and defines are those of each package's build.cmd (98 SE profile).

Building from source lets us fix and extend these drivers like our own.
Each build's imports are compared with the project's released binary of the
same commit (toolchain/fetch_usbwdm.py): a difference is printed, since it
usually means a header of ours differs from Microsoft's DDK for Windows 98.

usage: build_usbwdm.py [--src DIR] [--out DIR] [--sdk DIR] [--only NAME ...]
"""
import argparse
import subprocess
import sys
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parent))
import wdm  # noqa: E402

NDIS5 = ["-DNDIS_MINIPORT_DRIVER=1", "-DNDIS50_MINIPORT=1", "-DNDIS_WDM=1"]

# name: (package directory, modules, defines, released binary)
DRIVERS = {
    "rtl815x": ("net/rtl815x", "netcore netusb netchip rtlchip", NDIS5, "net/rtl815x/w98se-me/RTL815X.SYS"),
    "ax179f": ("net/ax88179", "netcore netusb netchip axchip axframe", NDIS5, "net/ax88179/w98se-me/AX179F.SYS"),
    "ax772f": ("net/ax88772", "netcore netusb netchip ax7chip", NDIS5 + ["-DNET_CHIP_STATE=2048"], "net/ax88772/w98se-me/AX772F.SYS"),
    "sr9700f": ("net/sr9700", "netcore netusb netchip srchip", NDIS5, "net/sr9700/w98se-me/SR9700F.SYS"),
    "usbprn": ("print/usbprn", "usbprn prncore", [], "print/usbprn/w98se/USBPRN.SYS"),
    "absptr": ("hid/absptr", "absptr usbio apcore", [], "hid/absptr/w98se-me/absptr.sys"),
    "xpad98": ("hid/xpad98", "xpad98 usbio xusb gip devtab xpcfg report", [], "hid/xpad98/w98se-me/xpad98.sys"),
    "cdcnet": ("net/cdcnet", "cdcnet cdcusb cdcdesc cdcncm cdcrndis", NDIS5 + ["-DCDC_WITH_RNDIS=1"],
               "net/cdcnet/w98se-me/CDCNET.SYS"),
    # the port VxD (USBCOMV.VXD, VCOMM) stays usb-wdm-free's build: it needs the 98 DDK's VxD headers
    "usbcom": ("serial/usbcom", "usbcom ucio acmcore chipcore ftdibaud", [], "serial/usbcom/w98se-me/USBCOM.SYS"),
    # USB video class (webcams): a STREAM.SYS minidriver
    "uvcm2": ("video/uvc98", "uvcm1 uvcwork uvcport uvcportn uvcflow uvcown uvcgen uvcusb uvcdesc uvcctrl uvcneg "
              "uvciso uvcpay uvcfmt", ["-DUVWORK_USB=1", "-D_WIN32_WINNT=0x0500"], "video/uvc98/w98se-me/uvcm2.sys"),
    # audio: PortCls miniports in C++ (MSVC 6 class layout = COM vtables; clang's
    # Itanium vtables agree for interfaces without virtual destructors)
    "uac1wdm": ("audio/uac1", "../common/uacwdm.cpp ../common/uacdesc ../common/uacrate ../common/uacusb "
                "../common/uactopo ../common/uacplan ../common/uacvol ../common/uaclevel ../common/uacctl "
                "../common/uaccap uac1desc uacfmt uac1model ../common/uacconv",
                ["-DUAC_V1=1", "-DUAC1_BUILD=5", "-DDEVL=1"], "audio/uac1/w98se/uac1wdm.sys"),
    "uac2wdm": ("audio/uac2", "../common/uacwdm.cpp ../common/uacdesc ../common/uacrate ../common/uacusb "
                "../common/uactopo ../common/uacplan ../common/uacvol ../common/uaclevel ../common/uacctl "
                "../common/uaccap", ["-DDEVL=1"], "audio/uac2/w98se-me/uac2wdm.sys"),
    # libusb-win32's driver (LGPL), as usb-wdm-free builds it for 98 SE
    "libusb0": ("generic/libusb0", " ".join("src/driver/" + m for m in (
        "abort_endpoint claim_interface clear_feature dispatch driver_registry get_configuration get_descriptor "
        "get_interface get_status ioctl libusb_driver pnp power release_interface reset_device reset_endpoint "
        "set_configuration set_descriptor set_feature set_interface transfer vendor_request driver_debug").split()),
                ["-I", str(wdm.ROOT / "toolchain/wdm/include/gnuddk"), "-DDEVL=1", "-DVERSION_MAJOR=0", "-DVERSION_MINOR=1", "-DVERSION_MICRO=13", "-DVERSION_NANO=1"],
                "generic/libusb0/w98se-me/LIBUSB0.SYS"),
    "usbmtp": ("image/usbmtp", "sys/usbmtp sys/slot sys/cfgwalk", ["-DDEVL=1"], None),
    "usbmidi": ("audio/usbmidi", "usbmidi.cpp umusb umpkt msdesc", ["-DDEVL=1"], "audio/usbmidi/w98se/usbmidi.sys"),
}

# drivers whose upstream build imports C library functions 98 SE's NTKERN lacks
DRV_CRT = {"libusb0"}

CXX = ["-fno-exceptions", "-fno-rtti", "-fno-threadsafe-statics", "-fno-use-cxa-atexit"]


def sources(d, mods):
    """module names: a stem is <stem>.c; a name with an extension is taken as it is"""
    return [d / (m if Path(m).suffix else f"{m}.c") for m in mods.split()]


def imports(sysf):
    out = subprocess.run(["i686-w64-mingw32-objdump", "-p", str(sysf)], capture_output=True, text=True).stdout
    names, dll = set(), None
    for line in out.splitlines():
        if "DLL Name:" in line:
            dll = line.split()[-1].upper()
        elif dll and line.startswith("\t") and len(line.split()) == 3 and line.split()[1].isdigit():
            names.add(f"{dll}!{line.split()[2]}")
    return names


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("--src", default=str(wdm.ROOT.parent / "build" / "usbwdm.src"),
                    help="usb-wdm-free checkout (toolchain/fetch_usbwdm.py)")
    ap.add_argument("--out", default=str(wdm.ROOT.parent / "build" / "usbwdm-src"))
    ap.add_argument("--sdk", default=str(wdm.ROOT.parent / "build" / "sdk"))
    ap.add_argument("--only", nargs="*")
    ap.add_argument("-D", dest="defines", action="append", default=[],
                    help="an extra define for every driver built (e.g. -D UAC_TRACE_E9=1 for a trace build)")
    a = ap.parse_args()
    src, out, sdk = Path(a.src), Path(a.out), Path(a.sdk)
    out.mkdir(parents=True, exist_ok=True)
    differ = 0
    for name, (pkg, mods, defs, rel) in DRIVERS.items():
        if a.only and name not in a.only:
            continue
        d = src / "src" / pkg
        dout = out / name
        dout.mkdir(exist_ok=True)
        flags = wdm.MSVC_COMPAT + ["-DDBG=0", "-I", str(d), "-I", str(d.parent / "common")] + defs + \
            ["-D" + x for x in a.defines]
        srcs = sources(d, mods)
        objs = wdm.compile([c for c in srcs if c.suffix == ".c"], dout, sdk, flags)
        objs += wdm.compile([c for c in srcs if c.suffix == ".cpp"], dout, sdk, flags + CXX)
        objs += wdm.compile(wdm.msvc_runtime(), dout, sdk)
        if name in DRV_CRT:
            objs += wdm.compile(wdm.drv_crt(), dout, sdk)
        if any(c.suffix == ".cpp" for c in srcs):   # PortCls miniports: the KS GUIDs as data
            objs += wdm.compile([wdm.ROOT / "toolchain/wdm/ksguids.c"], dout, sdk)
        sysf = wdm.link(name, objs, dout)
        (out / f"{name}.sys").write_bytes(sysf.read_bytes())
        if not rel:   # not released yet
            print(f"{out / name}.sys: {(out / f'{name}.sys').stat().st_size} bytes (no release to compare)")
            continue
        ours, theirs = imports(out / f"{name}.sys"), imports(src / "free" / rel)
        note = "imports as released" if ours == theirs else \
            f"imports differ: only ours {sorted(ours - theirs)}, only theirs {sorted(theirs - ours)}"
        differ += ours != theirs
        print(f"{out / name}.sys: {(out / f'{name}.sys').stat().st_size} bytes, {note}")
    sys.exit(1 if differ else 0)


if __name__ == "__main__":
    main()

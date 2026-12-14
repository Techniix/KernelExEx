#!/usr/bin/env python3
"""Build the KernelExEx installer on Linux with NSIS (makensis).

Stages the outputs of toolchain/build_core.py and net/tools/build_win9x.py
in the directory layout KernelEx.nsi expects (the layout the Visual C++
build used to leave behind), then runs makensis on it.

makensis comes from NSIS 3.x built for this host, with ANSI stubs and the
Banner, nsDialogs, NSISdl and System plug-ins cross-compiled for Windows 9x
(see toolchain/README.md). ANSI installers run on Windows 98 SE and ME;
Unicode NSIS installers do not.

Usage: build_installer.py --core <build/core> --net <build/win9x> --nsis <prefix> --out <dir>
"""
import argparse
import shutil
import subprocess
import sys
from pathlib import Path

ROOT = Path(__file__).resolve().parent.parent

# path in the installer script -> where it comes from
# ("core:" = build_core.py output, "net:" = build_win9x.py output,
#  "kexpad:" = toolchain/wdm/build_kexpad.py output, "kexnet:" = build_kexnet.py,
#  "kexaudio:" = build_kexaudio.py
#  "kexusb:" = build_kexusb.py
#  "kexstor:" = build_kexstor.py
#  output, else repository)
LAYOUT = {
    "Core/Release/KernelEx.dll": "core:KernelEx.dll",
    "apilibs/kexbases/Release/kexbases.dll": "core:kexbases.dll",
    "apilibs/kexbasen/Release/kexbasen.dll": "core:kexbasen.dll",
    "sheet/Release/sheet.dll": "core:sheet.dll",
    "kexCOM/Release/kexCOM.dll": "core:kexCOM.dll",
    "vxd/Release/VKrnlEx.vxd": "core:VKrnlEx.vxd",
    "verify/Release/verify.exe": "core:verify.exe",
    "auxiliary/msimg32.dll": "core:auxiliary/msimg32.dll",
    "auxiliary/pdh.dll": "core:auxiliary/pdh.dll",
    "auxiliary/psapi.dll": "core:auxiliary/psapi.dll",
    "auxiliary/uxtheme.dll": "core:auxiliary/uxtheme.dll",
    "auxiliary/wtsapi32.dll": "core:auxiliary/wtsapi32.dll",
    "auxiliary/userenv.dll": "core:auxiliary/userenv.dll",
    "net-out/kextls.dll": "net:kextls.dll",
    "net-out/bcrypt.dll": "net:bcrypt.dll",
    "net-out/winhttp.dll": "net:winhttp.dll",
    "net-out/dbghelp.dll": "net:dbghelp.dll",
    "net-out/normaliz.dll": "net:normaliz.dll",
    "net-out/dnsapi.dll": "net:dnsapi.dll",
    "net-out/kexrt.dll": "net:kexrt.dll",
    "net-out/xinput1_3.dll": "net:xinput1_3.dll",
    "net-out/kexuni.dll": "net:kexuni.dll",
    "net-out/kexntp.exe": "net:kexntp.exe",
    "input/gamepad/gamecontrollerdb.txt": "input/gamepad/gamecontrollerdb.txt",
    "input/kexpad/kexpad.sys": "kexpad:kexpad.sys",
    "drivers/audio/kexac97.sys": "kexaudio:kexac97.sys",
    "drivers/audio/kexac97.inf": "drivers/audio/ac97/kexac97.inf",
    "drivers/audio/kexhda.sys": "kexaudio:kexhda.sys",
    "drivers/audio/kexhda.inf": "drivers/audio/hda/kexhda.inf",
    # WINVBE (ages2001, GPLv3; drivers/display/build_winvbe.sh): a separate program
    "drivers/display/winvbe/winvbe.inf": "winvbe:WINVBE.INF",
    "drivers/display/winvbe/WINVBE.DRV": "winvbe:WINVBE.DRV",
    "drivers/display/winvbe/WINVBE.386": "winvbe:WINVBE.386",
    "drivers/display/winvbe/915PATCH.VXD": "winvbe:915PATCH.VXD",
    "drivers/display/winvbe/WVBDD32.DLL": "winvbe:WVBDD32.DLL",
    "drivers/display/winvbe/WVBGL32.DLL": "winvbe:WVBGL32.DLL",
    "drivers/display/winvbe/WVBGLX.DLL": "winvbe:WVBGLX.DLL",
    "drivers/display/winvbe/WVBGLS.DLL": "winvbe:WVBGLS.DLL",
    "drivers/display/winvbe/WINVBECF.EXE": "winvbe:WINVBECF.EXE",
    "drivers/display/winvbe/WVBPOWER.SCR": "winvbe:WVBPOWER.SCR",
    "drivers/display/winvbe/LICENSE.TXT": "winvbe:LICENSE.TXT",
    "drivers/display/winvbe/MESA.TXT": "winvbe:MESA.TXT",
    "drivers/display/winvbe/X86EMU.TXT": "winvbe:X86EMU.TXT",
    "drivers/display/winvbe/README.TXT": "winvbe:README.TXT",
    "drivers/usb2/kexehci.sys": "kexusb:kexehci.sys",
    "drivers/usbstor/kexumass.sys": "kexusb:kexumass.sys",
    "drivers/usbstor/kexumass.inf": "drivers/usb/storage/kexumass.inf",
    "drivers/storage/kexata.mpd": "kexstor:kexata.mpd",
    "drivers/storage/kexata.inf": "drivers/storage/ata/kexata.inf",
    "drivers/storage/kexahci.mpd": "kexstor:kexahci.mpd",
    "drivers/storage/kexahci.inf": "drivers/storage/ahci/kexahci.inf",
    "drivers/storage/kexnvme.mpd": "kexstor:kexnvme.mpd",
    "drivers/storage/kexnvme.inf": "drivers/storage/nvme/kexnvme.inf",
    "drivers/storage/kexsdhc.mpd": "kexstor:kexsdhc.mpd",
    "drivers/storage/kexsdhc.inf": "drivers/storage/sdhc/kexsdhc.inf",
    "drivers/usb2/kexehci.inf": "drivers/usb/ehci/kexehci.inf",
    "input/kexpad/kexpad.inf": "input/kexpad/kexpad.inf",
    "drivers/chipset/kexchip.inf": "drivers/chipset/kexchip.inf",
    "drivers/chipset/kexide.inf": "drivers/chipset/kexide.inf",
    "drivers/chipset/kexuhci.inf": "drivers/chipset/kexuhci.inf",
    "drivers/chipset/kexchip_ids.nsh": "drivers/chipset/kexchip_ids.nsh",
    "drivers/kexnet/kexem.sys": "kexnet:kexem.sys",
    "drivers/kexnet/kexrl.sys": "kexnet:kexrl.sys",
    "drivers/kexnet/kexrl.inf": "drivers/kexnet/rl/kexrl.inf",
    "drivers/kexnet/kexbsd.sys": "kexnet:kexbsd/kexbsd.sys",
    "drivers/kexnet/kexem.inf": "drivers/kexnet/kexem.inf",
    "drivers/kexnet/kexathn.sys": "kexnet:kexathn.sys",
    "drivers/kexnet/kexathn.inf": "drivers/kexnet/athn/kexathn.inf",
    "drivers/kexnet/kexrndis.sys": "kexnet:kexrndis.sys",
    "drivers/kexnet/kexrndis.inf": "drivers/kexnet/kexrndis.inf",
    "drivers/kexnet/kexcdce.sys": "kexnet:kexcdce.sys",
    "drivers/kexnet/kexcdce.inf": "drivers/kexnet/cdce/kexcdce.inf",
    "drivers/kexnet/kexrtwn.sys": "kexnet:kexrtwn.sys",
    "drivers/kexnet/kexrtwn.inf": "drivers/kexnet/rtwn/kexrtwn.inf",
    "drivers/kexnet/rtwn-fw/RW88EU.FW": "drivers/kexnet/rtwn/firmware/RW88EU.FW",
    "drivers/kexnet/rtwn-fw/RW88EE.FW": "drivers/kexnet/rtwn/firmware/RW88EE.FW",
    "drivers/kexnet/rtwn-fw/RW88FU.FW": "drivers/kexnet/rtwn/firmware/RW88FU.FW",
    "drivers/kexnet/rtwn-fw/RW92CE.FW": "drivers/kexnet/rtwn/firmware/RW92CE.FW",
    "drivers/kexnet/rtwn-fw/RW92CEB.FW": "drivers/kexnet/rtwn/firmware/RW92CEB.FW",
    "drivers/kexnet/rtwn-fw/RW92CT.FW": "drivers/kexnet/rtwn/firmware/RW92CT.FW",
    "drivers/kexnet/rtwn-fw/RW92CU.FW": "drivers/kexnet/rtwn/firmware/RW92CU.FW",
    "drivers/kexnet/rtwn-fw/RW92EU.FW": "drivers/kexnet/rtwn/firmware/RW92EU.FW",
    "drivers/kexnet/rtwn-fw/RW23BU.FW": "drivers/kexnet/rtwn/firmware/RW23BU.FW",
    "drivers/kexnet/rtwn-fw/RW12AU.FW": "drivers/kexnet/rtwn/firmware/RW12AU.FW",
    "drivers/kexnet/rtwn-fw/RW21AU.FW": "drivers/kexnet/rtwn/firmware/RW21AU.FW",
    "drivers/kexnet/rtwn-fw/LICENSE.TXT": "drivers/kexnet/rtwn/firmware/LICENSE.TXT",
    "drivers/kexnet/kexurtwn.sys": "kexnet:kexurtwn.sys",
    "drivers/kexnet/kexurtwn.inf": "drivers/kexnet/urtwn/kexurtwn.inf",
    "drivers/kexnet/urtwn-fw/8188EU.FW": "drivers/kexnet/urtwn/firmware/8188EU.FW",
    "drivers/kexnet/urtwn-fw/8192CU.FW": "drivers/kexnet/urtwn/firmware/8192CU.FW",
    "drivers/kexnet/urtwn-fw/8192CT.FW": "drivers/kexnet/urtwn/firmware/8192CT.FW",
    "drivers/kexnet/urtwn-fw/8192EU.FW": "drivers/kexnet/urtwn/firmware/8192EU.FW",
    "drivers/kexnet/urtwn-fw/LICENSE.TXT": "drivers/kexnet/urtwn/firmware/LICENSE.TXT",
    "net/certs/roots.pem": "net/certs/roots.pem",
    "apilibs/core.ini": "apilibs/CORE.INI",
    "apilibs/settings.reg": "apilibs/settings.reg",
    "license.txt": "License.txt",
    "License.txt": "License.txt",  # the script uses both spellings
    "Release Notes.txt": "Release Notes.txt",
    "util/sdbcreate/sdbdb/KernelEx.sdb": "util/sdbcreate/sdbdb/KernelEx.sdb",
    "util/sdbcreate/sdbdb/kexsdb.i.reg": "util/sdbcreate/sdbdb/kexsdb.i.reg",
    "util/sdbcreate/sdbdb/kexsdb.u.reg": "util/sdbcreate/sdbdb/kexsdb.u.reg",
    "kexwifi/kexwifi.exe": "core:kexwifi.exe",
    "kexwifi/kexwifi.cpl": "core:kexwifi.cpl",
    "kexvmm/kexvmm.exe": "core:kexvmm.exe",
    "kexvmm/KEXVMM.VXD": "core:KEXVMM.VXD",
    "fs/exfat/KEXFAT.VXD": "core:KEXFAT.VXD",
    "drivers/acpi/KEXACPI.VXD": "core:KEXACPI.VXD",
    "kexpower/kexpower.exe": "core:kexpower.exe",
    "kexpower/kexpower.cpl": "core:kexpower.cpl",
    "media/KEXMEM.SYS": "core:KEXMEM.SYS",
    "media/KEXRES.EXE": "core:KEXRES.EXE",
    "ramdisk/KEXRAM.VXD": "core:KEXRAM.VXD",
    "drivers/touch/KEXTOUCH.VXD": "core:KEXTOUCH.VXD",
    "drivers/touch/kextouch.exe": "core:kextouch.exe",
    "kexkeys/kexkeys.exe": "core:kexkeys.exe",
    "kexidle/KEXIDLE.VXD": "core:KEXIDLE.VXD",
    "kexidle/kexidle.exe": "core:kexidle.exe",
    "kexguest/kexguest.exe": "core:kexguest.exe",
    "kexguest/kexguest_host.py": "tools/kexguest_host.py",
    "kexguest/README.TXT": "kexguest/README.TXT",
    "kexinfo/kexinfo.exe": "core:kexinfo.exe",
    "kexinfo/KEXVBE.COM": "core:KEXVBE.COM",
    "kexinfo/KEXRES.EXE": "core:KEXRES.EXE",
    "kexinfo/KEXDIAG.VXD": "core:KEXDIAG.VXD",
    "kexpatch/kexpatch.exe": "core:kexpatch.exe",
    "kexkeys/kexkeyh.dll": "core:kexkeyh.dll",
    "drivers/kexnet/kexvio.sys": "kexnet:kexvio.sys",
    "drivers/kexnet/kexvio.inf": "drivers/kexnet/vio/kexvio.inf",
    "docs/logo/kexex.ico": "docs/logo/kexex.ico",
    "docs/logo/installer-welcome.bmp": "docs/logo/installer-welcome.bmp",
    "docs/logo/installer-header.bmp": "docs/logo/installer-header.bmp",
    "KernelEx.nsi": "KernelEx.nsi",
    "UpdateDLL.nsh": "UpdateDLL.nsh",
    # Velocity9x (Michael Dale, GPL-3.0; toolchain/fetch_velocity9x.py): a separate program
    "drivers/display/velocity9x/ATI3DCIF.DLL": "velocity9x:ATI3DCIF.DLL",
    "drivers/display/velocity9x/FIRSTBOOT.TXT": "velocity9x:FIRSTBOOT.TXT",
    "drivers/display/velocity9x/GLIDE2X.DLL": "velocity9x:GLIDE2X.DLL",
    "drivers/display/velocity9x/GLIDE3X.DLL": "velocity9x:GLIDE3X.DLL",
    "drivers/display/velocity9x/INSTALL.TXT": "velocity9x:INSTALL.TXT",
    "drivers/display/velocity9x/MANIFEST.TXT": "velocity9x:MANIFEST.TXT",
    "drivers/display/velocity9x/NOTICES.TXT": "velocity9x:NOTICES.TXT",
    "drivers/display/velocity9x/RECOVER.TXT": "velocity9x:RECOVER.TXT",
    "drivers/display/velocity9x/SHA256.TXT": "velocity9x:SHA256.TXT",
    "drivers/display/velocity9x/SOURCE.TXT": "velocity9x:SOURCE.TXT",
    "drivers/display/velocity9x/V9X16LD.EXE": "velocity9x:V9X16LD.EXE",
    "drivers/display/velocity9x/V9X3D.BAT": "velocity9x:V9X3D.BAT",
    "drivers/display/velocity9x/V9XARM.BAT": "velocity9x:V9XARM.BAT",
    "drivers/display/velocity9x/V9XARM5.BAT": "velocity9x:V9XARM5.BAT",
    "drivers/display/velocity9x/V9XARM6.BAT": "velocity9x:V9XARM6.BAT",
    "drivers/display/velocity9x/V9XCOPY.BAT": "velocity9x:V9XCOPY.BAT",
    "drivers/display/velocity9x/V9XDDP.EXE": "velocity9x:V9XDDP.EXE",
    "drivers/display/velocity9x/V9XDISP.DRV": "velocity9x:V9XDISP.DRV",
    "drivers/display/velocity9x/V9XFIX.BAT": "velocity9x:V9XFIX.BAT",
    "drivers/display/velocity9x/V9XGDI.EXE": "velocity9x:V9XGDI.EXE",
    "drivers/display/velocity9x/V9XGL.DLL": "velocity9x:V9XGL.DLL",
    "drivers/display/velocity9x/V9XHAL.DLL": "velocity9x:V9XHAL.DLL",
    "drivers/display/velocity9x/V9XMINI.VXD": "velocity9x:V9XMINI.VXD",
    "drivers/display/velocity9x/V9XMSW.EXE": "velocity9x:V9XMSW.EXE",
    "drivers/display/velocity9x/V9XPAL.EXE": "velocity9x:V9XPAL.EXE",
    "drivers/display/velocity9x/V9XPROBE.VXD": "velocity9x:V9XPROBE.VXD",
    "drivers/display/velocity9x/V9XPWR.EXE": "velocity9x:V9XPWR.EXE",
    "drivers/display/velocity9x/V9XSET.EXE": "velocity9x:V9XSET.EXE",
    "drivers/display/velocity9x/V9XSETP.DLL": "velocity9x:V9XSETP.DLL",
    "drivers/display/velocity9x/V9XSTAGE.EXE": "velocity9x:V9XSTAGE.EXE",
    "drivers/display/velocity9x/V9XTRACE.EXE": "velocity9x:V9XTRACE.EXE",
    "drivers/display/velocity9x/V9XUPD.EXE": "velocity9x:V9XUPD.EXE",
    "drivers/display/velocity9x/V9XWND.EXE": "velocity9x:V9XWND.EXE",
    "drivers/display/velocity9x/VELOCITY9X.INF": "velocity9x:VELOCITY9X.INF",
    # Wine9x (JHRobotics, LGPL-2.1-or-later; toolchain/build_wine9x.sh): Direct3D 8/9 over OpenGL
    "drivers/display/wine9x/wined3d.dll": "wine9x:wined3d.dll",
    "drivers/display/wine9x/wined8.dll": "wine9x:wined8.dll",
    "drivers/display/wine9x/wined9.dll": "wine9x:wined9.dll",
    "drivers/display/wine9x/winedd.dll": "wine9x:winedd.dll",
    "drivers/display/wine9x/d3d8_98.dll": "wine9x:d3d8_98.dll",
    "drivers/display/wine9x/d3d9_98.dll": "wine9x:d3d9_98.dll",
    "drivers/display/wine9x/LICENSE.TXT": "wine9x:LICENSE.TXT",
    "drivers/display/wine9x/NOCRT.TXT": "wine9x:NOCRT.TXT",
    "drivers/display/wine9x/PTHREAD9X.TXT": "wine9x:PTHREAD9X.TXT",
    "drivers/display/wine9x/README.TXT": "drivers/display/wine9x/README.TXT",
    # usb-wdm-free (yeokm1, GPL-2.0-or-later; toolchain/fetch_usbwdm.py): its own builds
    "drivers/usbwdm/LICENSE.TXT": "usbwdm:LICENSE.TXT",
    "drivers/usbwdm/README.TXT": "usbwdm:README.TXT",
    "drivers/usbwdm/absptr/absptr.inf": "usbwdm:absptr/absptr.inf",
    # built from source by toolchain/wdm/build_usbwdm.py (each passes its bench case:
    # absptr, usbcom-src); the rest are usb-wdm-free's own builds
    "drivers/usbwdm/absptr/absptr.sys": "usbwdmsrc:absptr.sys",
    "drivers/usbwdm/ax88179/AX179F.SYS": "usbwdm:ax88179/AX179F.SYS",
    "drivers/usbwdm/ax88179/ax179f98.inf": "usbwdm:ax88179/AX179F98.INF",
    "drivers/usbwdm/ax88772/AX772F.SYS": "usbwdm:ax88772/AX772F.SYS",
    "drivers/usbwdm/ax88772/ax772f98.inf": "usbwdm:ax88772/AX772F98.INF",
    "drivers/usbwdm/libusb0/LIBUSB0.DLL": "usbwdm:libusb0/LIBUSB0.DLL",
    "drivers/usbwdm/libusb0/libusb0.inf": "usbwdm:libusb0/LIBUSB0.INF",
    "drivers/usbwdm/libusb0/LIBUSB0.SYS": "usbwdmsrc:libusb0.sys",
    "drivers/usbwdm/libusb0/README.TXT": "usbwdm:libusb0/README.TXT",
    "drivers/usbwdm/rtl815x/rtl81598.inf": "usbwdm:rtl815x/RTL81598.INF",
    "drivers/usbwdm/rtl815x/RTL815X.SYS": "usbwdm:rtl815x/RTL815X.SYS",
    "drivers/usbwdm/sr9700/sr970098.inf": "usbwdm:sr9700/SR970098.INF",
    "drivers/usbwdm/sr9700/SR9700F.SYS": "usbwdm:sr9700/SR9700F.SYS",
    "drivers/usbwdm/uac2/uac2wdm.inf": "usbwdm:uac2/uac2wdm.inf",
    "drivers/usbwdm/uac2/uac2wdm.sys": "usbwdmsrc:uac2wdm.sys",
    "drivers/usbwdm/usbcom/usbcom.inf": "usbwdm:usbcom/USBCOM.INF",
    "drivers/usbwdm/usbcom/USBCOM.SYS": "usbwdmsrc:usbcom.sys",
    "drivers/usbwdm/usbcom/usbcomp.inf": "usbwdm:usbcom/USBCOMP.INF",
    "drivers/usbwdm/usbcom/USBCOMV.VXD": "usbwdm:usbcom/USBCOMV.VXD",
    "drivers/usbwdm/usbmidi/usbmidi.inf": "usbwdm:usbmidi/usbmidi.inf",
    "drivers/usbwdm/usbmidi/usbmidi.sys": "usbwdmsrc:usbmidi.sys",
    "drivers/usbwdm/usbprn/usbprn.inf": "usbwdm:usbprn/USBPRN.INF",
    "drivers/usbwdm/usbprn/USBPRN.SYS": "usbwdm:usbprn/USBPRN.SYS",
    "drivers/usbwdm/usbprn/USBPRNMN.DLL": "usbwdm:usbprn/USBPRNMN.DLL",
    "drivers/usbwdm/uvc98/uvcm298.inf": "usbwdm:uvc98/UVCM298.INF",
    "drivers/usbwdm/uvc98/uvcm2.sys": "usbwdmsrc:uvcm2.sys",
}


sys.path.insert(0, str(Path(__file__).resolve().parent))


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("--core", required=True, type=Path)
    ap.add_argument("--net", required=True, type=Path)
    ap.add_argument("--kexpad", type=Path, default=ROOT.parent / "build" / "kexpad")
    ap.add_argument("--kexnet", type=Path, default=ROOT.parent / "build" / "kexnet")
    ap.add_argument("--kexaudio", type=Path, default=ROOT.parent / "build" / "kexaudio")
    ap.add_argument("--kexusb", type=Path, default=ROOT.parent / "build" / "kexusb")
    ap.add_argument("--kexstor", type=Path, default=ROOT.parent / "build" / "kexstor")
    ap.add_argument("--winvbe", type=Path, default=ROOT.parent / "build" / "winvbe")
    ap.add_argument("--usbwdm", type=Path, default=ROOT.parent / "build" / "usbwdm")
    ap.add_argument("--usbwdmsrc", type=Path, default=ROOT.parent / "build" / "usbwdm-src")
    ap.add_argument("--velocity9x", type=Path, default=ROOT.parent / "build" / "velocity9x")
    ap.add_argument("--wine9x", type=Path, default=ROOT.parent / "build" / "wine9x")
    ap.add_argument("--apisets", type=Path, default=ROOT.parent / "build" / "apisets",
                    help="net/apisets/gen_apisets.py output (api-ms-win-*.dll forwarders)")
    ap.add_argument("--nsis", required=True, type=Path, help="NSIS install prefix (bin/makensis)")
    ap.add_argument("--out", required=True, type=Path)
    ap.add_argument("--testbuild", type=int, help="name it \"1.0.0 test build N\"")
    a = ap.parse_args()

    # Windows 98 reads these only with CRLF line ends (an LF-only CORE.INI loads no API
    # configuration at all: every program for a newer Windows then "expects a newer
    # version of Windows", docs/WIN98.md)
    for f in ("apilibs/CORE.INI", "apilibs/settings.reg"):
        data = (ROOT / f).read_bytes()
        if data.count(b"\n") != data.count(b"\r\n"):
            sys.exit(f"{f}: lines must end in CRLF")

    stage = a.out / "stage"
    shutil.rmtree(stage, ignore_errors=True)
    missing = []
    for dst, src in LAYOUT.items():
        # "name:file" = file in the --name directory, else a repository path
        pre, sep, rest = src.partition(":")
        path = getattr(a, pre) / rest if sep else ROOT / src
        if not path.is_file():
            missing.append(str(path))
            continue
        (stage / dst).parent.mkdir(parents=True, exist_ok=True)
        shutil.copy2(path, stage / dst)
    if missing:
        sys.exit("missing inputs:\n  " + "\n  ".join(missing))

    # our API-set forwarders (api-ms-win-*.dll): files under $INSTDIR\apisets and their
    # KernelEx KnownDLLs entries (apisets.nsh: install and uninstall macros)
    sets = sorted(a.apisets.glob("api-ms-win-*.dll"))
    if not sets:
        sys.exit(f"no API-set forwarders in {a.apisets} (run net/apisets/gen_apisets.py)")
    (stage / "apisets").mkdir(exist_ok=True)
    ins, uns = [], []
    for f in sets:
        shutil.copy2(f, stage / "apisets" / f.name)
        ins += [f'  File "/oname=apisets\\{f.name}" "apisets\\{f.name}"',
                f'  WriteRegStr HKLM "Software\\KernelEx\\KnownDLLs" "{f.stem.upper()}" "apisets\\{f.name}"']
        uns += [f'  Delete /REBOOTOK "$INSTDIR\\apisets\\{f.name}"',
                f'  DeleteRegValue HKLM "Software\\KernelEx\\KnownDLLs" "{f.stem.upper()}"']
    (stage / "apisets.nsh").write_text("; generated by toolchain/build_installer.py\n!macro KexApiSets\n"
                                       "  CreateDirectory \"$INSTDIR\\apisets\"\n" + "\n".join(ins) +
                                       "\n!macroend\n!macro un.KexApiSets\n" + "\n".join(uns) +
                                       "\n  RMDir \"$INSTDIR\\apisets\"\n!macroend\n")

    # driver INFs for INF\OTHER (Windows 98 finds drivers only there)
    import infother
    infother.generate(stage, [d for d in LAYOUT if d.lower().endswith(".inf")])
    makensis = a.nsis / "bin" / "makensis"
    # -WX: any warning fails the build (one once hid the kextls install line)
    defs = [f"-DTESTBUILD={a.testbuild}"] if a.testbuild else []
    p = subprocess.run([str(makensis), "-V2", "-WX", "-INPUTCHARSET", "CP1252", *defs, "KernelEx.nsi"], cwd=stage,
                       capture_output=True, text=True)
    sys.stdout.write(p.stdout[-4000:])
    if p.returncode:
        sys.stderr.write(p.stderr)
        sys.exit("makensis failed")
    built = stage / "KernelEx-dev.exe"
    a.out.mkdir(parents=True, exist_ok=True)
    final = a.out / "KernelExEx-setup.exe"
    shutil.move(built, final)
    print(f"{final}: {final.stat().st_size} bytes")


if __name__ == "__main__":
    main()

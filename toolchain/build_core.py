#!/usr/bin/env python3
"""Cross-build the KernelEx core with clang + lld (no Visual C++ 6 needed).

  kexcrt        static C runtime used by every KernelEx module
  KernelEx.dll  the core (shared DLL at 0xBFA00000, all sections shared)
  kexbases.dll  shared API library     kexbasen.dll  non-shared API library
  sheet.dll     Properties-page shell extension
  kexCOM.dll, auxiliary DLLs (msimg32, pdh, psapi, userenv, uxtheme, wtsapi32)

The original projects (.dsp) stay usable; this script reads the same
sources. Differences from the MSVC build are handled here, not in the
sources, wherever possible:
  * API library sources are copied to <out>/gen with lower-case directory
    names and LF line ends, then util/prep (built for the host) fills in the
    generated API lists, exactly as the MSVC custom build step does.
  * A case-insensitive include overlay stands in for the Windows file system.
  * -fno-auto-import keeps clang from routing data references through
    .refptr stubs, which would clobber a register inside the hand-written
    kernel32 thunks. The build fails if any object contains such a stub.
  * PE section flags (SHARED) are set after linking.

Usage: build_core.py --sdk <dir from net/tools/prepare_sdk.py> --out <dir> [-j N] [--only NAME]
"""
import argparse
import concurrent.futures
import json
import os
import re
import shutil
import struct
import subprocess
import sys
from pathlib import Path

ROOT = Path(__file__).resolve().parent.parent
TARGET = ["--target=i686-w64-windows-gnu", "-march=i586", "-mtune=pentium2"]
IMAGE_SCN_MEM_SHARED = 0x10000000


def run(cmd, **kw):
    p = subprocess.run([str(c) for c in cmd], capture_output=True, text=True, **kw)
    if p.returncode != 0:
        sys.exit("FAILED: " + " ".join(str(c) for c in cmd) + "\n" + p.stdout + p.stderr)
    return p.stdout


class Build:
    def __init__(self, sdk: Path, out: Path, jobs: int, debugcon: bool = False):
        self.sdk, self.out, self.jobs = sdk, out, jobs
        self.obj = out / "obj"
        self.lib = out / "lib"
        self.gen = out / "gen"
        for d in (self.obj, self.lib, self.gen):
            d.mkdir(parents=True, exist_ok=True)
        mingw_inc = (sdk / "MINGW_INCLUDE").read_text().strip()
        res = run(["clang", "-print-resource-dir"]).strip()
        self.sysinc = ["-nostdinc", "-nostdinc++",
                       "-isystem", ROOT / "toolchain/cxx",
                       "-isystem", res + "/include",
                       "-isystem", sdk / "include",
                       "-isystem", Path(mingw_inc).parent / "crt",
                       "-isystem", mingw_inc,
                       "-isystem", Path(mingw_inc).parent / "ddk/include/ddk"]
        self.base = TARGET + [
            "-O2", "-g0", "-fms-extensions", "-fno-auto-import",
            "-fno-exceptions", "-fno-rtti", "-fno-strict-aliasing", "-fwrapv",
            "-fno-asynchronous-unwind-tables", "-fno-stack-protector", "-fno-ident",
            "-fno-builtin", "-fno-threadsafe-statics", "-fno-use-cxa-atexit",
            "-DWIN32", "-D_WINDOWS", "-DNDEBUG", "-D_MBCS",
            "-DWINVER=0x0500", "-D__MSVCRT_VERSION__=0x600", "-D__USE_MINGW_ANSI_STDIO=0",
            "-D__CRT__NO_INLINE", "-D_CRTIMP=", "-D__NO_CTYPE_INLINES", "-D__NO_ISOCEXT",
            "-w",
        ]
        self.debugcon = debugcon
        if debugcon:
            # debug messages to I/O port 0xE9 (QEMU -debugcon, Bochs); for emulators only
            self.base = [f for f in self.base if f != "-DNDEBUG"] + ["-D_DEBUG", "-DKEX_DEBUGCON", 
                                                                         "-include", str(ROOT / "common/kexdbgcon.h")]
        self.overlay = None
        self.apihook = False

    # ---- compiling -------------------------------------------------
    def compile(self, name, sources, flags, cxx_for_c=False):
        """Compile sources into <out>/obj/<name>/; returns object paths."""
        odir = self.obj / name
        jobs = []
        for src in sources:
            src = Path(src)
            rel = re.sub(r"[^A-Za-z0-9_.]", "_", str(src.relative_to(src.anchor)))[-120:]
            obj = odir / (rel + ".o")
            jobs.append((src, obj))
        odir.mkdir(parents=True, exist_ok=True)

        def one(job):
            src, obj = job
            is_cxx = src.suffix.lower() == ".cpp" or cxx_for_c
            lang = ["-x", "c++", "-std=gnu++03"] if is_cxx else ["-x", "c", "-std=gnu89"]
            if src.suffix == ".S":
                lang = []
            cmd = ["clang", *self.base, *lang, *self.sysinc, *flags, "-c", src, "-o", obj]
            if self.overlay:
                cmd[1:1] = ["-ivfsoverlay", self.overlay]
            p = subprocess.run([str(c) for c in cmd], capture_output=True, text=True)
            return None if p.returncode == 0 else f"{src}:\n{p.stderr}"

        with concurrent.futures.ThreadPoolExecutor(self.jobs) as ex:
            errors = [e for e in ex.map(one, jobs) if e]
        if errors:
            (self.out / f"{name}.errors.txt").write_text("\n".join(errors))
            sys.exit(f"{name}: {len(errors)} of {len(jobs)} file(s) failed, see {self.out / (name + '.errors.txt')}")
        (self.out / f"{name}.errors.txt").unlink(missing_ok=True)
        objs = [o for _, o in jobs]
        self.check_objects(name, objs)
        return objs

    def check_objects(self, name, objs):
        syms = run(["llvm-nm", *objs])
        bad = sorted(set(re.findall(r"\.refptr\.\S+", syms)))
        if "kex_seh_unsupported_filter" in syms:
            sys.exit(f"{name}: __except with a filter other than EXCEPTION_EXECUTE_HANDLER is not supported")
        if bad:
            sys.exit(f"{name}: auto-import stubs present (would clobber registers in thunks): {bad[:5]}")
        # Inline assembly naming a dllimport function ("call dword ptr [HeapAlloc]") is
        # miscompiled by clang into: mov reg,[__imp__X] / call dword ptr [reg], which
        # dereferences the function's code. See common/asmimp.h for the fix.
        bad = []
        bigframe = []
        for i in range(0, len(objs), 40):
            dis = run(["llvm-objdump", "-d", "-r", "--no-show-raw-insn", "--x86-asm-syntax=intel", *objs[i:i + 40]])
            lines = [l for l in dis.splitlines() if l.strip()]
            # Windows grows stacks one guard page at a time: a frame of a page or more must
            # be probed (__alloca / ___chkstk_ms). Ring 0 (the VxD) has a fixed stack instead.
            if name != "vxd":
                func = "?"
                for line in lines:
                    if line.endswith(">:"):
                        func = line.split("<", 1)[-1][:-2]
                    m = re.search(r"\bsub\s+esp, (0x[0-9a-f]+)", line)
                    if m and int(m.group(1), 16) >= 0x1000:
                        bigframe.append(f"{func}: {line.strip()}")
            for k, line in enumerate(lines):
                m = re.search(r"IMAGE_REL_I386_DIR32\s+(__imp__\S+)", line)
                if not m or k == 0 or k + 1 >= len(lines):
                    continue
                load = re.search(r"\bmov\s+(e\w\w), dword ptr \[", lines[k - 1])
                if load and re.search(r"ptr \[%s\]" % load.group(1), lines[k + 1]):
                    bad.append(f"{m.group(1)}: {lines[k + 1].strip()}")
        if bigframe:
            sys.exit(f"{name}: stack frames of 4 KB or more without a stack probe:\n  " + "\n  ".join(bigframe[:10]))
        if bad:
            sys.exit(f"{name}: inline assembly dereferences an imported function (use IMP() from asmimp.h):\n  "
                     + "\n  ".join(bad[:10]))

    def archive(self, name, objs):
        lib = self.lib / f"lib{name}.a"
        lib.unlink(missing_ok=True)
        run(["llvm-ar", "rcs", lib, *objs])
        return lib

    # ---- linking ---------------------------------------------------
    def link(self, name, objs, libs, base, entry, kind="dll", ext=None, defs=None, extra=(), implib=None,
             kill_at=False, shared_sections=False, subsystem="windows"):
        outfile = self.out / (name + (ext or (".dll" if kind == "dll" else ".exe")))
        cmd = ["clang", *TARGET, "-fuse-ld=lld", "-nostdlib", "-o", outfile, *objs]
        if kind == "dll":
            cmd.append("-shared")
        if defs:
            cmd.append(defs)
        cmd += [f"-L{self.lib}", f"-L{self.sdk / 'lib'}"]
        cmd += ["-Wl,--start-group", *[f"-l{l}" for l in libs], "-Wl,--end-group"]
        cmd += [f"-Wl,--entry={entry}" if entry else "-Wl,--no-entry",
                f"-Wl,--subsystem,{subsystem}:4.0",
                "-Wl,--major-os-version,4", "-Wl,--minor-os-version,0",
                "-Wl,--major-image-version,4", "-Wl,--minor-image-version,0",
                f"-Wl,--image-base,{base}",
                "-Wl,--disable-dynamicbase", "-Wl,--disable-nxcompat", "-Wl,--disable-high-entropy-va",
                "-Wl,--file-alignment,4096", "-Wl,--no-insert-timestamp",
                "-Wl,--disable-auto-import", "-Wl,--disable-runtime-pseudo-reloc",
                "-Wl,--enable-stdcall-fixup", "-Wl,--build-id=none",
                f"-Wl,-Map,{self.out / (name + '.map')}"]
        if kill_at:
            cmd.append("-Wl,--kill-at")
        if implib:
            cmd.append(f"-Wl,--out-implib,{self.lib / ('lib' + implib + '.a')}")
        cmd += list(extra)
        run(cmd)
        if shared_sections:
            self.mark_shared(outfile)
        self.set_timestamp(outfile)
        return outfile

    @staticmethod
    def set_timestamp(pe: Path):
        """Give the image a fixed, non-zero PE timestamp (the build epoch).

        Windows 9x lets a shared DLL (base above 2 GB) that another process
        already uses into a new process only if all of its imports are bound,
        which it judges by the import descriptor's time stamp matching the
        target's PE time stamp. With --no-insert-timestamp that stamp is 0, so
        kexbases.dll, which imports KernelEx.dll, could never be loaded into a
        second process. A constant keeps the build reproducible."""
        stamp = int((ROOT / "net/certs/EPOCH").read_text().strip())
        data = bytearray(pe.read_bytes())
        off = struct.unpack_from("<I", data, 0x3C)[0]
        struct.pack_into("<I", data, off + 8, stamp)
        pe.write_bytes(data)

    @staticmethod
    def mark_shared(pe: Path):
        """Set IMAGE_SCN_MEM_SHARED on every section except .rsrc and .reloc,
        as core.def / the apilib .def files request (SECTIONS ... SHARED)."""
        data = bytearray(pe.read_bytes())
        off = struct.unpack_from("<I", data, 0x3C)[0]
        nsec = struct.unpack_from("<H", data, off + 6)[0]
        opt = struct.unpack_from("<H", data, off + 20)[0]
        sec = off + 24 + opt
        for i in range(nsec):
            s = sec + 40 * i
            name = bytes(data[s:s + 8]).rstrip(b"\0").decode()
            if name in (".rsrc", ".reloc"):
                continue
            ch = struct.unpack_from("<I", data, s + 36)[0]
            struct.pack_into("<I", data, s + 36, ch | IMAGE_SCN_MEM_SHARED)
        pe.write_bytes(data)

    def resource(self, name, rc: Path, incs=()):
        """Compile a .rc file to a COFF object."""
        res = self.obj / name / (rc.stem + ".res.o")
        res.parent.mkdir(parents=True, exist_ok=True)
        mingw_inc = (self.sdk / "MINGW_INCLUDE").read_text().strip()
        windres = shutil.which("llvm-windres") or shutil.which("llvm-windres-18") or "/usr/lib/llvm-18/bin/llvm-windres"
        cmd = [windres, "--target=pe-i386", "-I", rc.parent, "-I", ROOT / "common",
               "-I", mingw_inc, "-I", Path(mingw_inc).parent / "crt", "-I", self.sdk / "include"]
        for i in incs:
            cmd += ["-I", i]
        cmd += ["-DNDEBUG", rc, "-o", res]
        run(cmd)
        return res

    def clean_def(self, d: Path):
        """lld does not accept BASE= on the LIBRARY line or a SECTIONS block.
        Returns (path of a cleaned copy, image base or None)."""
        text = d.read_text(errors="replace").replace("\r\n", "\n")
        m = re.search(r"BASE\s*=\s*(0x[0-9A-Fa-f]+)", text)
        text = re.sub(r"[ \t]+BASE\s*=\s*0x[0-9A-Fa-f]+", "", text)
        text = re.sub(r"^SECTIONS\n(?:[ \t]+.*\n)+", "", text, flags=re.M)
        out = self.obj / "defs" / d.name
        out.parent.mkdir(parents=True, exist_ok=True)
        out.write_text(text)
        return out, (m.group(1) if m else None)

    # ---- helpers ---------------------------------------------------
    def implib_from_def(self, name, text):
        d = self.lib / f"{name}.def"
        d.write_text(text)
        run(["llvm-dlltool", "-m", "i386", "-k", "-d", d, "-l", self.lib / f"lib{name}.a"])

    def case_overlay(self, roots):
        """clang VFS overlay that makes the given trees case-insensitive."""
        def node(p: Path):
            if p.is_dir():
                return {"type": "directory", "name": p.name,
                        "contents": [node(c) for c in sorted(p.iterdir()) if c.name != ".git"]}
            return {"type": "file", "name": p.name, "external-contents": str(p)}
        ov = {"version": 0, "case-sensitive": "false", "roots": []}
        for r in roots:
            n = node(r)
            n["name"] = str(r)
            ov["roots"].append(n)
        path = self.out / "case-overlay.yaml"
        path.write_text(json.dumps(ov))
        self.overlay = path


# ---------------------------------------------------------------------------

COMPAT = ["-include", str(ROOT / "toolchain/rt/msvc_compat.h")]


def build_kexcrt(b: Build):
    d = ROOT / "kexcrt"
    # same file list as kexcrt/makefile (atox.c and strtox.c are templates)
    names = re.search(r"OBJ = (.*?)\n\n", (d / "makefile").read_text().replace("\\\n", " "), re.S).group(1).split()
    srcs = []
    for n in names:
        stem = d / n[:-2]
        srcs.append(stem.with_suffix(".cpp") if stem.with_suffix(".cpp").exists() else stem.with_suffix(".c"))
    renamed = [s for s in srcs if s.name in ("snprintf.c", "vsnprintf.c")]
    plain = [s for s in srcs if s not in renamed]
    flags = [f"-I{d}", "-D_CTYPE_DISABLE_MACROS", "-DKEX_NO_PRINTF_REDIRECT"]
    objs = b.compile("kexcrt", plain + sorted((ROOT / "toolchain/rt").glob("*.[cS]")), flags)
    objs += b.compile("kexcrt", renamed, flags + ["-include", str(ROOT / "toolchain/rt/kexcrt_pre.h")])
    b.archive("kexcrt", objs)
    # getaddrinfo fallbacks that the Platform SDK supplies inline in wspiapi.h
    mingw = Path((b.sdk / "MINGW_INCLUDE").read_text().strip()).parents[1]
    wsp = sorted((mingw / "mingw-w64-crt/libsrc/wspiapi").glob("*.c"))
    b.archive("wspiapi", b.compile("wspiapi", wsp, ["-D_WIN32_WINNT=0x0500"]))
    # GUID definitions (uuid.lib of the Platform SDK)
    am = (mingw / "mingw-w64-crt/Makefile.am").read_text().replace("\\\n", " ")
    uuid = [mingw / "mingw-w64-crt" / f for f in re.search(r"^src_libuuid=(.*)$", am, re.M).group(1).split()]
    b.archive("uuid", b.compile("uuid", uuid, ["-D_WIN32_WINNT=0x0601"]))


def build_k32ord(b: Build):
    """Import library for the unnamed kernel32 exports KernelEx relies on."""
    hdr = ROOT / "common/k32ord.h"
    obj = b.obj / "k32ord.o"
    run(["clang", *b.base, "-x", "c", *b.sysinc, "-DK32ORD_IMPLIB", "-c", hdr, "-o", obj])
    deco = {}
    for line in run(["llvm-nm", "--defined-only", "-g", obj]).splitlines():
        parts = line.split()
        if len(parts) == 3 and parts[2].startswith("_") and "@" in parts[2]:
            deco[parts[2][1:].split("@")[0]] = parts[2][1:]
    lines = ["LIBRARY KERNEL32.dll", "EXPORTS"]
    for raw in (ROOT / "common/k32ord.def").read_text().splitlines():
        m = re.match(r"\s+(\w+)(?:\s+@(\d+)\s+NONAME)?\s*$", raw)
        if not m:
            continue
        name, ordinal = m.group(1), m.group(2)
        if name not in deco:
            sys.exit(f"k32ord: {name} is in k32ord.def but not declared in k32ord.h")
        lines.append(f"{deco[name]} @{ordinal} NONAME" if ordinal else deco[name])
    b.implib_from_def("k32ord", "\n".join(lines) + "\n")
    # shell32 functions that Windows 9x exports by ordinal only (the names
    # appeared with Windows 2000/XP); ordinals are the documented ones.
    b.implib_from_def("shl32ord", "LIBRARY SHELL32.dll\nEXPORTS\n"
                      "SHGetSpecialFolderPath@16 @175 NONAME\n"
                      "ILFindLastID@4 @16 NONAME\nILRemoveLastID@4 @17 NONAME\nILClone@4 @18 NONAME\n"
                      "SHILCreateFromPath@12 @28 NONAME\nILFree@4 @155 NONAME\nSHCreateDirectory@8 @165 NONAME\n")


def dsp_sources(dsp: Path, exts=(".c", ".cpp")):
    """Source files of a .dsp, in project order."""
    out = []
    for m in re.finditer(r"^SOURCE=(.+?)\s*$", dsp.read_text(errors="replace"), re.M):
        rel = m.group(1).strip('"').replace("\\", "/")
        if rel.lower().endswith(exts):
            out.append((dsp.parent / rel).resolve())
    return out


def ctor_order(srcs):
    """MSVC runs static constructors in link order; kexcrt's gcc start-up
    walks .ctors backwards. Reverse the objects so the order is unchanged."""
    return list(reversed(srcs))


def build_core(b: Build):
    d = ROOT / "core"
    release_skip = {"debug.cpp", "debugproto.cpp", "apihook.cpp"}
    if b.debugcon:
        release_skip.discard("debug.cpp")
    hook = []
    if b.apihook:   # KernelEx's API hook (ApiHook/: kexApiHook.dll logs a program's API calls)
        release_skip.discard("apihook.cpp")
        hook = ["-D_ENABLE_APIHOOK"]
    srcs = [f for f in dsp_sources(d / "core.dsp") if f.name not in release_skip]
    objs = b.compile("core", ctor_order(srcs), [f"-I{d}", f"-I{ROOT / 'common'}", "-DKEXCORE_EXPORTS", "-D_USRDLL",
                                                "-D_WIN32_WINNT=0x0410", *hook, *COMPAT])
    res = b.resource("core", d / "Core.rc")
    b.link("KernelEx", [*objs, res], ["kexcrt", "k32ord", "kernel32", "user32", "gdi32", "advapi32", "comctl32"],
           base="0xBFA00000", entry="PreDllMain@12", implib="KernelEx", shared_sections=True,
           defs=ROOT / "toolchain/defs/KernelEx.def")


def build_apilog(b: Build):
    """kexApiHook.dll: KernelEx's API logging DLL (ApiHook/ApiLog), for a core built with
    --apihook only: put it in C:\\WINDOWS\\KernelEx and set flag 8 (LDR_HOOK_APIS) for the
    program in HKLM\\Software\\KernelEx\\AppSettings\\Flags; logs go to <module>.log.
    A diagnostic tool, never shipped."""
    if not b.apihook:
        return
    d = ROOT / "ApiHook/ApiLog"
    objs = b.compile("apilog", [d / "apilog.cpp", d / "apilog_params.cpp", d / "writer.cpp"],
                     [f"-I{d}", f"-I{ROOT / 'common'}", "-fno-omit-frame-pointer", "-D_WIN32_WINNT=0x0410", *COMPAT])
    b.link("kexApiHook", objs, ["kexcrt", "kernel32", "user32"], base="0x77000000", entry="DllMain@12",
           defs=ROOT / "toolchain/defs/kexApiHook.def")   # apilog.def's BASE= is not for lld


def prepare_apilibs(b: Build):
    """Copy apilibs to <out>/gen/apilibs (lower-case directories, LF line
    ends), then run util/prep to regenerate the API lists there."""
    host = b.out / "host"
    host.mkdir(exist_ok=True)
    prep = host / "prep"
    run(["g++", "-std=gnu++98", "-w", "-O1", f"-I{ROOT / 'toolchain/hostshim'}", ROOT / "util/prep/prep.cpp",
         "-o", prep])
    dst = b.gen / "apilibs"
    shutil.rmtree(dst, ignore_errors=True)
    for lib in ("kexbases", "kexbasen"):
        src = ROOT / "apilibs" / lib
        for root, _, files in os.walk(src):
            rel = Path(root).relative_to(ROOT / "apilibs")
            out = dst / str(rel).lower()
            out.mkdir(parents=True, exist_ok=True)
            for f in files:
                data = (Path(root) / f).read_bytes()
                if f == "dirlist" or f.lower().endswith((".c", ".cpp", ".h", ".hpp", ".def", ".rc", ".inc")):
                    data = data.replace(b"\r\n", b"\n")
                (out / f).write_bytes(data)
        run([prep, "."], cwd=dst / lib)
    for link in ("common", "kexcrt", "core"):
        l = b.gen / link
        if not l.exists():
            l.symlink_to(ROOT / link)


def build_apilib(b: Build, name, base, shared, libs, delay=()):
    d = b.gen / "apilibs" / name
    dirs = [x.strip() for x in (d / "dirlist").read_text().split() if x.strip()]
    srcs = sorted(d.glob("*.c")) + sorted(d.glob("*.cpp"))
    for sub in dirs:
        for root, _, files in os.walk(d / sub):
            srcs += [Path(root) / f for f in sorted(files) if f.lower().endswith((".c", ".cpp"))]
    srcs += [ROOT / "common/common.c"] + ([ROOT / "common/pemanip.cpp"] if False else [])
    in_dsp = {p.name.lower() for p in dsp_sources(ROOT / "apilibs" / name / f"{name}.dsp")}
    srcs = [s for s in srcs if s.name.lower() in in_dsp]
    flags = [f"-I{d}", f"-I{ROOT / 'common'}", "-D_USRDLL", "-D_WIN32_WINNT=0x0500", "-D_SSIZE_T_DEFINED", *COMPAT]
    objs = b.compile(name, ctor_order(srcs), flags, cxx_for_c=True)  # /TP: everything is C++
    res = b.resource(name, d / f"{name}.rc")
    extra = [f"-Wl,--delayload={x}" for x in delay]
    b.link(name, [*objs, res], libs + ["KernelEx", "kexcrt", "k32ord"], base=base, entry="__DllMainCRTStartup@12",
           shared_sections=shared, extra=extra)


def build_kexbases(b: Build):
    build_apilib(b, "kexbases", "0xBFA40000", True,
                 ["kernel32", "user32", "gdi32", "winspool", "comdlg32", "advapi32", "shell32", "version"])


def build_kexbasen(b: Build):
    build_apilib(b, "kexbasen", "0x7D000000", False,
                 # usp10 before gdi32: mingw-w64's gdi32 also lists the Script* functions
                 # (Windows 10 forwards them), which 9x gdi32 does not have
                 ["usp10", "kernel32", "user32", "gdi32", "winspool", "cryptui", "comdlg32", "advapi32", "shlwapi",
                  "shl32ord", "shell32", "rpcrt4", "winmm", "ws2_32", "wspiapi"],
                 delay=["shell32.dll", "rpcrt4.dll", "usp10.dll", "comdlg32.dll", "winspool.drv", "shlwapi.dll",
                        "winmm.dll", "ws2_32.dll", "cryptui.dll"])


def build_sheet(b: Build):
    d = ROOT / "sheet"
    objs = b.compile("sheet", ctor_order(dsp_sources(d / "sheet.dsp")),
                     [f"-I{d}", f"-I{ROOT / 'common'}", "-D_USRDLL", "-DSHEET_EXPORTS", "-D_WIN32_WINNT=0x0410", *COMPAT,
                      "-include", "stdio.h"])  # the VC6 headers pulled in stdio.h indirectly
    res = b.resource("sheet", d / "sheet.rc")
    b.link("sheet", [*objs, res], ["kexcrt", "kernel32", "user32", "gdi32", "comctl32", "advapi32", "shell32",
                                   "shlwapi", "ole32", "uuid"],
           base="0x7D200000", entry="__DllMainCRTStartup@12", defs=d / "server.def", kill_at=True)


def build_kexcom(b: Build):
    d = ROOT / "kexCOM"
    objs = b.compile("kexCOM", ctor_order(dsp_sources(d / "kexCOM.dsp")),
                     [f"-I{d}", f"-I{ROOT / 'common'}", "-D_USRDLL", "-DKEXCOM_EXPORTS", "-D_WIN32_WINNT=0x0410", *COMPAT,
                      "-include", "shlobj.h"])  # CLSID_ShellLink lives in shobjidl.h in mingw-w64
    # the MSVC project uses /entry:DllMain@12 (no static constructors)
    b.link("kexCOM", objs, ["kexcrt", "kernel32", "user32", "gdi32", "advapi32", "shell32", "ole32", "oleaut32",
                            "uuid"],
           base="0x7D300000", entry="DllMain@12", defs=d / "server.def", kill_at=True)


AUX = {
    # name: (libs, kill_at, resource)
    "msimg32": (["kernel32", "gdi32"], True, "msimgme.rc"),
    "pdh": (["k32ord", "kernel32"], False, None),
    "psapi": (["kernel32", "KernelEx"], False, None),
    "uxtheme": (["k32ord", "kernel32", "user32", "gdi32", "KernelEx"], False, None),
    "wtsapi32": (["kernel32", "user32", "gdi32", "KernelEx"], True, None),
    "userenv": (["kernel32", "gdi32", "shell32", "shlwapi"], False, None),
}


def build_auxiliary(b: Build):
    (b.out / "auxiliary").mkdir(exist_ok=True)
    base = 0x7D400000
    for name, (libs, kill_at, rc) in AUX.items():
        d = ROOT / "auxiliary" / name
        objs = b.compile("aux_" + name, sorted(d.glob("*.c")), [f"-I{d}", f"-I{ROOT / 'common'}",
                                                                "-D_WIN32_WINNT=0x0500", *COMPAT])
        if rc:
            objs.append(b.resource("aux_" + name, d / rc))
        has_main = "DllMain" in "".join(f.read_text(errors="replace") for f in d.glob("*.c"))
        defs, def_base = b.clean_def(d / f"{name}.def")
        out = b.link(name, objs, libs + ["kexcrt"], base=def_base or hex(base),
                     entry="DllMain@12" if has_main else None, defs=defs, kill_at=kill_at)
        shutil.move(out, b.out / "auxiliary" / out.name)
        base += 0x100000


def build_verify(b: Build):
    d = ROOT / "verify"
    objs = b.compile("verify", [d / "main.c"], [f"-I{d}", f"-I{ROOT / 'common'}", "-D_WIN32_WINNT=0x0410", *COMPAT])
    res = b.resource("verify", d / "verify.rc")
    b.link("verify", [*objs, res], ["kexcrt", "kernel32", "user32", "advapi32", "comctl32", "shell32"],
           base="0x400000", entry="entrypoint", kind="exe")


def build_kexwifi(b: Build):
    """kexwifi.exe (Wi-Fi taskbar icon and window) and kexwifi.cpl (its
    Control Panel icon). Plain Win32, no KernelEx needed to run."""
    d = ROOT / "kexwifi"
    flags = [f"-I{d}", f"-I{ROOT / 'common'}", "-D_WIN32_WINNT=0x0400", *COMPAT]
    objs = b.compile("kexwifi", [d / "kexwifi.c", d / "sha1.c"], flags)
    res = b.resource("kexwifi", d / "kexwifi.rc")
    b.link("kexwifi", [*objs, res], ["kexcrt", "kernel32", "user32", "gdi32", "advapi32", "comctl32", "shell32"],
           base="0x400000", entry="entrypoint", kind="exe")
    cobjs = b.compile("kexwcpl", [d / "kexwcpl.c"], flags)
    cres = b.resource("kexwcpl", d / "kexwcpl.rc")
    b.link("kexwifi", [*cobjs, cres], ["kexcrt", "kernel32", "user32", "shell32"], base="0x66E00000",
           entry="DllMain@12", ext=".cpl", defs=d / "kexwcpl.def", kill_at=True)


def build_kexpower(b: Build):
    """kexpower.exe (battery taskbar icon and window, reads KEXACPI.VXD) and
    kexpower.cpl (its Control Panel icon). Plain Win32."""
    d = ROOT / "kexpower"
    flags = [f"-I{d}", f"-I{ROOT / 'common'}", "-D_WIN32_WINNT=0x0400", *COMPAT]
    objs = b.compile("kexpower", [d / "kexpower.c"], flags)
    res = b.resource("kexpower", d / "kexpower.rc")
    b.link("kexpower", [*objs, res], ["kexcrt", "kernel32", "user32", "gdi32", "advapi32", "comctl32", "shell32"],
           base="0x400000", entry="entrypoint", kind="exe")
    cobjs = b.compile("kexpcpl", [d / "kexpcpl.c"], flags)
    cres = b.resource("kexpcpl", d / "kexpcpl.rc")
    b.link("kexpower", [*cobjs, cres], ["kexcrt", "kernel32", "user32", "shell32"], base="0x66D00000",
           entry="DllMain@12", ext=".cpl", defs=d / "kexpcpl.def", kill_at=True)


def build_kexvmm(b: Build):
    """kexvmm.exe: mouse integration in QEMU and VMware (vmmouse)."""
    d = ROOT / "kexvmm"
    objs = b.compile("kexvmm", [d / "kexvmm.c"], [f"-I{d}", f"-I{ROOT / 'common'}", *COMPAT])
    res = b.resource("kexvmm", d / "kexvmm.rc")
    b.link("kexvmm", [*objs, res], ["kexcrt", "kernel32", "user32"], base="0x400000", entry="entrypoint", kind="exe")
    # KEXVMM.VXD: its ring-0 half (the backdoor port is trapped for Win32 programs)
    tv = ROOT / "toolchain/vxd"
    vobjs = b.compile("kexvmmd", [d / "vxd" / "kexvmmd.c"],
                      [f"-I{tv / 'include'}", "-mgeneral-regs-only", "-fno-jump-tables", "-mno-stack-arg-probe", *COMPAT])
    defs = b.obj / "defs" / "kexvmmd.def"
    defs.parent.mkdir(parents=True, exist_ok=True)
    defs.write_text("LIBRARY KEXVMM.dll\nEXPORTS\n    KEXVMM_DDB @1 DATA\n")
    pe = b.link("kexvmmd", vobjs, ["kexcrt"], base="0x10000000", entry="KEXVMM_CTRL", defs=defs, ext=".pe")
    out = run([sys.executable, tv / "le_link.py", pe, b.out / "KEXVMM.VXD", "--name", "KEXVMM",
               "--description", "KernelExEx mouse integration"])
    print("  " + out.strip())
    run([sys.executable, tv / "check_vxd.py", pe, b.out / "KEXVMM.VXD", "--allow", "0x00010000"])


def build_kexramt(b: Build):
    """KEXRAMT.VXD: test-only probe for the RAM disk: maps RAM above 4 GB through a
    PSE-36 window at Device_Init and logs to port 0xE9. Never installed by setup."""
    d = ROOT / "drivers/storage/ramdisk"
    tv = ROOT / "toolchain/vxd"
    objs = b.compile("kexramt", [d / "ramtest.c"],
                     [f"-I{tv / 'include'}", "-mgeneral-regs-only", "-fno-jump-tables", "-mno-stack-arg-probe", *COMPAT])
    defs = b.obj / "defs" / "kexramt.def"
    defs.parent.mkdir(parents=True, exist_ok=True)
    defs.write_text("LIBRARY KEXRAMT.dll\nEXPORTS\n    KEXRAMT_DDB @1 DATA\n")
    pe = b.link("kexramt", objs, ["kexcrt"], base="0x10000000", entry="KEXRAMT_CTRL", defs=defs, ext=".pe")
    out = run([sys.executable, tv / "le_link.py", pe, b.out / "KEXRAMT.VXD", "--name", "KEXRAMT",
               "--description", "KernelExEx RAM window probe (test only)"])
    print("  " + out.strip())
    run([sys.executable, tv / "check_vxd.py", pe, b.out / "KEXRAMT.VXD", "--allow", "0x0001006C"])


def build_kexram(b: Build):
    """KEXRAM.VXD: RAM disk for the swap file from RAM Windows does not use (above
    KEXMEM's limit and above 4 GB); drivers/storage/ramdisk."""
    d = ROOT / "drivers/storage/ramdisk"
    tv = ROOT / "toolchain/vxd"
    objs = b.compile("kexram", [d / "kexram.c", d / "ramcore.c", tv / "vxdwraps.c"],
                     [f"-I{tv / 'include'}", "-mgeneral-regs-only", "-fno-jump-tables", "-mno-stack-arg-probe", *COMPAT])
    defs = b.obj / "defs" / "kexram.def"
    defs.parent.mkdir(parents=True, exist_ok=True)
    defs.write_text("LIBRARY KEXRAM.dll\nEXPORTS\n    KEXRAM_DDB @1 DATA\n")
    pe = b.link("kexram", objs, ["kexcrt"], base="0x10000000", entry="KEXRAM_CTRL", defs=defs, ext=".pe")
    out = run([sys.executable, tv / "le_link.py", pe, b.out / "KEXRAM.VXD", "--name", "KEXRAM",
               "--description", "KernelExEx RAM disk"])
    print("  " + out.strip())
    run([sys.executable, tv / "check_vxd.py", pe, b.out / "KEXRAM.VXD",
         "--allow", "0x0001006C,0x0001011D,0x00100007,0x0017000E,0x0001004F,0x00010051,0x00010052,0x00010053,0x00010063,0x0001012D"])


def build_kexfatp(b: Build):
    """KEXFATP.VXD: test-only probe for the exFAT driver's development: logs
    IFSMgr's mount requests to port 0xE9. Never installed by setup."""
    d = ROOT / "fs/exfat/win98"
    tv = ROOT / "toolchain/vxd"
    objs = b.compile("kexfatp", [d / "kexfat_probe.c"],
                     [f"-I{tv / 'include'}", "-mgeneral-regs-only", "-fno-jump-tables", "-mno-stack-arg-probe", *COMPAT])
    defs = b.obj / "defs" / "kexfatp.def"
    defs.parent.mkdir(parents=True, exist_ok=True)
    defs.write_text("LIBRARY KEXFATP.dll\nEXPORTS\n    KEXFATP_DDB @1 DATA\n")
    pe = b.link("kexfatp", objs, ["kexcrt"], base="0x10000000", entry="KEXFATP_CTRL", defs=defs, ext=".pe")
    out = run([sys.executable, tv / "le_link.py", pe, b.out / "KEXFATP.VXD", "--name", "KEXFATP",
               "--description", "KernelExEx exFAT probe (test only)"])
    print("  " + out.strip())
    run([sys.executable, tv / "check_vxd.py", pe, b.out / "KEXFATP.VXD", "--allow", "0x00400001,0x00400036,0x00010090,0x00400014,0x00100004"])


def build_kexfat(b: Build):
    """KEXFAT.VXD: exFAT file system driver (fs/exfat; in development)."""
    d = ROOT / "fs/exfat"
    tv = ROOT / "toolchain/vxd"
    objs = b.compile("kexfat", [d / "win98" / "kexfat.c", d / "exfat.c", tv / "vxdwraps.c"],
                     [f"-I{tv / 'include'}", "-mgeneral-regs-only", "-fno-jump-tables", "-mno-stack-arg-probe", *COMPAT])
    defs = b.obj / "defs" / "kexfat.def"
    defs.parent.mkdir(parents=True, exist_ok=True)
    defs.write_text("LIBRARY KEXFAT.dll\nEXPORTS\n    KEXFAT_DDB @1 DATA\n")
    pe = b.link("kexfat", [*objs, *[]], ["kexcrt"], base="0x10000000", entry="KEXFAT_CTRL", defs=defs, ext=".pe")
    out = run([sys.executable, tv / "le_link.py", pe, b.out / "KEXFAT.VXD", "--name", "KEXFAT",
               "--description", "KernelExEx exFAT file system"])
    print("  " + out.strip())
    run([sys.executable, tv / "check_vxd.py", pe, b.out / "KEXFAT.VXD",
         "--allow", "0x00400001,0x00400007,0x00400012,0x00400036,0x00400013,0x00400014,0x00400039,0x00100004,0x00100007,0x0017000E,0x0001004F,0x00010051,0x00010052,0x00010053,0x00010063,0x0001012D,0x00010041"])


def build_kexacpi(b: Build):
    """KEXACPI.VXD: laptop batteries, AC adapter and lid from the firmware's ACPI
    methods (drivers/acpi), with ACPICA (drivers/acpi/acpica, BSD-3/GPLv2)."""
    d = ROOT / "drivers/acpi"
    tv = ROOT / "toolchain/vxd"
    acpica = d / "acpica"
    srcs = [d / "kexacpi.c", d / "osl98.c"]
    for comp in ("dispatcher", "events", "executer", "hardware", "namespace", "parser", "tables", "utilities",
                 "resources"):
        srcs += sorted(f for f in (acpica / "components" / comp).glob("*.c") if not f.name.startswith("rsdump"))
    flags = [f"-I{acpica / 'include'}", f"-I{d}", "-D_KEX98", "-DACPI_LIBRARY_NOT", "-mgeneral-regs-only",
             "-fno-jump-tables", "-mno-stack-arg-probe", "-Wno-everything"]
    objs = b.compile("kexacpi", srcs, flags)
    defs = b.obj / "defs" / "kexacpi.def"
    defs.parent.mkdir(parents=True, exist_ok=True)
    defs.write_text("LIBRARY KEXACPI.dll\nEXPORTS\n    KEXACPI_DDB @1 DATA\n")
    pe = b.link("kexacpi", objs, [], base="0x10000000", entry="KEXACPI_CTRL", defs=defs, ext=".pe")
    dis = run(["llvm-objdump", "-d", "--no-show-raw-insn", pe])
    fpu = sorted(set(re.findall(r"^\s+[0-9a-f]+:\s+(f[a-z]+|emms|movq|movd|\w*xmm\w*)\b", dis, re.M)) -
                 {"fs", "fwait"})
    if fpu:
        sys.exit(f"kexacpi: FPU/SIMD instructions in ring-0 code: {fpu}")
    out = run([sys.executable, tv / "le_link.py", pe, b.out / "KEXACPI.VXD", "--name", "KEXACPI",
               "--description", "KernelExEx ACPI batteries"])
    print("  " + out.strip())
    # _HeapAllocate, _HeapFree, _MapPhysToLinear, Get_System_Time
    run([sys.executable, tv / "check_vxd.py", pe, b.out / "KEXACPI.VXD",
         "--allow", "0x0001004F,0x00010051,0x0001006C,0x0001003F"])
    # test client (not shipped)
    tobjs = b.compile("acpitest", [ROOT / "tests/acpi/acpitest.c"], [f"-I{d}", f"-I{ROOT / 'common'}", *COMPAT])
    b.link("acpitest", tobjs, ["kexcrt", "kernel32"], base="0x400000", entry="entrypoint", kind="exe",
           subsystem="console")


def build_kextouch(b: Build):
    """KEXTOUCH.VXD: PS/2 touchpad, TrackPoint and wheel mouse driver (VMOUSE minidriver):
    drivers/input/touch (portable core, host-tested in tests/touch) on the KEDCL VxD
    backend (drivers/kedcl)."""
    d = ROOT / "drivers/input/touch"
    k = ROOT / "drivers/kedcl"
    srcs = [d / "kextouch.c", d / "tp_core.c", d / "tp_alps.c", d / "tp_syn.c", d / "tp_elan.c", k / "kexos_vxd.c", k / "kexos_common.c"]
    flags = [f"-I{d}", f"-I{k}", "-mgeneral-regs-only", "-fno-jump-tables", "-mno-stack-arg-probe",
             "-fno-builtin", "-ffreestanding"]
    if b.debugcon:
        flags.append("-DKEX_DEBUGCON")
    objs = b.compile("kextouch", srcs, flags)
    defs = b.obj / "defs" / "kextouch.def"
    defs.parent.mkdir(parents=True, exist_ok=True)
    defs.write_text("LIBRARY KEXTOUCH.dll\nEXPORTS\n    KEXTOUCH_DDB @1 DATA\n")
    pe = b.link("kextouch", objs, [], base="0x10000000", entry="KEXTOUCH_CTRL", defs=defs, ext=".pe")
    dis = run(["llvm-objdump", "-d", "--no-show-raw-insn", pe])
    fpu = sorted(set(re.findall(r"^\s+[0-9a-f]+:\s+(f[a-z]+|emms|movq|movd|\w*xmm\w*)\b", dis, re.M)) - {"fs", "fwait"})
    if fpu:
        sys.exit(f"kextouch: FPU/SIMD instructions in ring-0 code: {fpu}")
    out = run([sys.executable, ROOT / "toolchain/vxd/le_link.py", pe, b.out / "KEXTOUCH.VXD", "--name", "KEXTOUCH",
               "--description", "KernelExEx touchpad and TrackPoint"])
    print("  " + out.strip())
    # every VMM/VPICD/VMD service it may call (Get_System_Time, Set_Global_Time_Out,
    # VPICD_Virtualize_IRQ/Phys_EOI/Physically_Mask/Unmask, VMD_Post_Pointer_Message,
    # Hook_V86_Int_Chain)
    run([sys.executable, ROOT / "toolchain/vxd/check_vxd.py", pe, b.out / "KEXTOUCH.VXD", "--allow",
         "0x0001003F,0x0001003C,0x00010041,0x00030001,0x00030004,0x00030008,0x00030009,0x000C0003,0x00010053,0x00010055,0x0001006C"])


def build_kexdiag(b: Build):
    """KEXDIAG.VXD: read-only physical memory and PCI configuration reads for kexinfo
    (drivers/diag): a dynamic VxD on KEDCL."""
    d = ROOT / "drivers/diag"
    k = ROOT / "drivers/kedcl"
    flags = [f"-I{d}", f"-I{k}", "-mgeneral-regs-only", "-fno-jump-tables", "-mno-stack-arg-probe",
             "-fno-builtin", "-ffreestanding"]
    objs = b.compile("kexdiag", [d / "kexdiag.c", k / "kexos_vxd.c", k / "kexos_common.c"], flags)
    defs = b.obj / "defs" / "kexdiag.def"
    defs.parent.mkdir(parents=True, exist_ok=True)
    defs.write_text("LIBRARY KEXDIAG.dll\nEXPORTS\n    KEXDIAG_DDB @1 DATA\n")
    pe = b.link("kexdiag", objs, [], base="0x10000000", entry="KEXDIAG_CTRL", defs=defs, ext=".pe")
    out = run([sys.executable, ROOT / "toolchain/vxd/le_link.py", pe, b.out / "KEXDIAG.VXD", "--name", "KEXDIAG",
               "--description", "KernelExEx read-only hardware diagnostics"])
    print("  " + out.strip())
    # the same VMM services KEDCL's VxD backend may call as kextouch's
    run([sys.executable, ROOT / "toolchain/vxd/check_vxd.py", pe, b.out / "KEXDIAG.VXD", "--allow",
         "0x0001003F,0x0001003C,0x00010041,0x00030001,0x00030004,0x00030008,0x00030009,0x000C0003,0x00010053,0x00010055,0x0001006C"])


def build_kexidle(b: Build):
    """KEXIDLE.VXD + kexidle.exe: halt the CPU when Windows is idle (drivers/power)."""
    d = ROOT / "drivers/power"
    flags = ["-mgeneral-regs-only", "-fno-jump-tables", "-mno-stack-arg-probe", "-fno-builtin", "-ffreestanding"]
    objs = b.compile("kexidle", [d / "kexidle.c"], flags)
    defs = b.obj / "defs" / "kexidle.def"
    defs.parent.mkdir(parents=True, exist_ok=True)
    defs.write_text("LIBRARY KEXIDLE.dll\nEXPORTS\n    KEXIDLE_DDB @1 DATA\n")
    pe = b.link("kexidle", objs, [], base="0x10000000", entry="KEXIDLE_CTRL", defs=defs, ext=".pe")
    out = run([sys.executable, ROOT / "toolchain/vxd/le_link.py", pe, b.out / "KEXIDLE.VXD", "--name", "KEXIDLE",
               "--description", "KernelExEx CPU idle"])
    print("  " + out.strip())
    # no VMM services at all: HLT only
    run([sys.executable, ROOT / "toolchain/vxd/check_vxd.py", pe, b.out / "KEXIDLE.VXD", "--allow", "0x00010000"])
    e = ROOT / "kexidle"
    objs = b.compile("kexidlex", [e / "kexidle.c"], ["-D_WIN32_WINNT=0x0400", *COMPAT])
    b.link("kexidle", objs, ["kexcrt", "kernel32"], base="0x400000", entry="entrypoint", kind="exe")


def build_kexguest(b: Build):
    """kexguest.exe: a VM guest agent (clipboard, files, programs) over a serial port;
    the host side is tools/kexguest_host.py."""
    d = ROOT / "kexguest"
    objs = b.compile("kexguest", [d / "kexguest.c"], ["-D_WIN32_WINNT=0x0400", *COMPAT])
    b.link("kexguest", objs, ["kexcrt", "kernel32", "user32", "advapi32"], base="0x400000", entry="entrypoint",
           kind="exe")


def build_rtstart(b: Build):
    """tests/apps/rtstart.exe: an EXE that imports kexrt functions at load time and no
    msvcrt (the Notepad++ case); exit code 7 when the SList functions work."""
    d = ROOT / "tests/apps"
    objs = b.compile("rtstart", [d / "rtstart.c"], ["-D_WIN32_WINNT=0x0600", *COMPAT])
    b.link("rtstart", objs, ["kexcrt", "kernel32"], base="0x400000", entry="entrypoint", kind="exe")
    objs = b.compile("rttick", [d / "rtstart.c"], ["-D_WIN32_WINNT=0x0600", "-DRT_TICK_ONLY", *COMPAT])
    b.link("rttick", objs, ["kexcrt", "kernel32"], base="0x400000", entry="entrypoint", kind="exe")
    objs = b.compile("rttickm", [d / "rtstart.c"], ["-D_WIN32_WINNT=0x0600", "-DRT_TICK_ONLY", "-DRT_WITH_MSVCRT",
                                                    *COMPAT])
    b.link("rttickm", objs, ["kexcrt", "msvcrt", "kernel32"], base="0x400000", entry="entrypoint", kind="exe")
    objs = b.compile("rtrand", [d / "rtstart.c"], ["-D_WIN32_WINNT=0x0600", "-DRT_RANDOM", *COMPAT])
    b.link("rtrand", objs, ["kexcrt", "advapi32", "kernel32"], base="0x400000", entry="entrypoint", kind="exe")
    objs = b.compile("capgrab", [d / "capgrab.c"], ["-D_WIN32_WINNT=0x0400", *COMPAT])
    b.link("capgrab", objs, ["kexcrt", "user32", "kernel32"], base="0x400000", entry="entrypoint", kind="exe")
    objs = b.compile("midiloop", [d / "midiloop.c"], ["-D_WIN32_WINNT=0x0400", *COMPAT])
    b.link("midiloop", objs, ["kexcrt", "user32", "kernel32"], base="0x400000", entry="entrypoint", kind="exe")
    objs = b.compile("dllload", [d / "dllload.c"], ["-D_WIN32_WINNT=0x0400", *COMPAT])
    b.link("dllload", objs, ["kexcrt", "user32", "kernel32"], base="0x400000", entry="entrypoint", kind="exe")


def build_kextouch_exe(b: Build):
    """kextouch.exe: KEXTOUCH.VXD's helper (wheel events, settings window, report)."""
    d = ROOT / "kextouch"
    objs = b.compile("kextouchx", [d / "kextouch.c"], [f"-I{d}", f"-I{ROOT / 'common'}", "-D_WIN32_WINNT=0x0400",
                                                        "-D_WIN32_IE=0x0400", *COMPAT])
    res = b.resource("kextouchx", d / "kextouch.rc")
    b.link("kextouch", [*objs, res], ["kexcrt", "kernel32", "user32", "advapi32", "comctl32"], base="0x400000",
           entry="entrypoint", kind="exe")


def build_kexkeys(b: Build):
    """kexkeys.exe + kexkeyh.dll: multimedia keys (laptop Fn keys via a keyboard hook,
    USB consumer-control keys via hid.dll) -> master volume / mute, Winamp."""
    d = ROOT / "kexkeys"
    flags = [f"-I{d}", "-D_WIN32_WINNT=0x0400", *COMPAT]
    hobjs = b.compile("kexkeyh", [d / "kexkeyh.c"], flags)
    b.link("kexkeyh", hobjs, ["kexcrt", "kernel32", "user32"], base="0x66E00000", entry="DllMain@12", ext=".dll",
           defs=d / "kexkeyh.def", kill_at=True)
    objs = b.compile("kexkeys", [d / "kexkeys.c"], flags)
    b.link("kexkeys", objs, ["kexcrt", "kernel32", "user32", "winmm"], base="0x400000", entry="entrypoint", kind="exe")


def build_kexinfo(b: Build):
    """kexinfo.exe: the hardware report (docs/KEDCL.md) -> C:\\KEXINFO.TXT."""
    d = ROOT / "kexinfo"
    objs = b.compile("kexinfo", [d / "kexinfo.c"], [f"-I{d}", "-D_WIN32_WINNT=0x0400", *COMPAT])
    b.link("kexinfo", objs, ["kexcrt", "kernel32", "user32", "advapi32"], base="0x400000", entry="entrypoint", kind="exe")


def build_kexmem(b: Build):
    """KEXMEM.SYS: DOS driver, first in CONFIG.SYS, that limits the RAM reported to
    Windows (1 GB) and resets CPU control registers (media/dos/kexmem.asm, NASM)."""
    run(["nasm", "-f", "bin", "-I", str(ROOT / "media/dos") + "/", "-o", b.out / "KEXMEM.SYS", ROOT / "media/dos/kexmem.asm"])
    # KEXLOG.COM: the install stick shows the end of Windows' start-up log with it
    run(["nasm", "-f", "bin", "-o", b.out / "KEXLOG.COM", ROOT / "media/dos/kexlog.asm"])
    # KEXVBE.COM: the VESA mode list for the hardware report (kexinfo runs it)
    run(["nasm", "-f", "bin", "-o", b.out / "KEXVBE.COM", ROOT / "media/dos/kexvbe.asm"])
    # KEXUNDO.COM: the install stick undoes the more-than-1-GB patch with it
    run(["nasm", "-f", "bin", "-o", b.out / "KEXUNDO.COM", ROOT / "media/dos/kexundo.asm"])


def build_dostools(b: Build):
    """The DOS programs in C (Open Watcom 2 at /home/claude/ow, small model, our crt0, no C
    library): KEXPREP.EXE (install stick: prepares the disk) and KEXRES.EXE (the panel's
    native resolution in an Intel video BIOS, from AUTOEXEC.BAT)."""
    ow = Path(os.environ.get("WATCOM", "/home/claude/ow"))
    env = dict(os.environ, WATCOM=str(ow), INCLUDE=str(ow / "h"), PATH=f"{ow / 'binl64'}:{os.environ['PATH']}")
    w = b.out / "dos"
    w.mkdir(exist_ok=True)
    d = ROOT / "media/dos"
    subprocess.run(["wasm", "-zq", "-ms", d / "crt0.asm", f"-fo={w / 'crt0.obj'}"], check=True, env=env)
    progs = {"KEXPREP.EXE": ["kexprep.c"], "KEXRES.EXE": ["kexres.c", "vbiosmod.c"]}
    for exe, srcs in progs.items():
        objs = [w / "crt0.obj"]
        for c in srcs:
            o = w / (Path(c).stem + ".obj")
            subprocess.run(["wcc", "-zq", "-ms", "-s", "-zl", "-os", "-3", "-w4", "-we", f"-i={d}", f"-fo={o}", d / c],
                           check=True, env=env)
            objs.append(o)
        subprocess.run(["wlink", "op", "q", "system", "dos", "file", ",".join(map(str, objs)), "name",
                        b.out / exe], check=True, env=env)


def build_kexmedia(b: Build):
    """kexmedia.exe: the install stick maker (one window; builds the stick from the
    user's Windows 98 CD and writes it). Windows XP to 11 (media/win). Its payload
    is appended later by media/pack_media.py."""
    d = ROOT / "media/win"
    objs = b.compile("kexmedia", [d / "kexmedia.c", d / "mkimage.c"], [f"-I{d}", "-D_WIN32_WINNT=0x0501",
                                                                      "-D_WIN32_IE=0x0501", *COMPAT])
    res = b.resource("kexmedia", d / "kexmedia.rc")
    b.link("kexmedia", [*objs, res], ["kexcrt", "kernel32", "user32", "gdi32", "comctl32", "comdlg32"],
           base="0x400000", entry="entrypoint", kind="exe")


def build_kexpatch(b: Build):
    """kexpatch.exe: patches the user's own Windows files (VMM32.VXD for more than
    1 GB of RAM); tools/kexpatch. The installer runs it."""
    d = ROOT / "tools/kexpatch"
    objs = b.compile("kexpatch", [d / "kexpatch.c", d / "mempatch.c", d / "vxdfile.c"],
                     [f"-I{d}", "-D_WIN32_WINNT=0x0400", *COMPAT])
    b.link("kexpatch", objs, ["kexcrt", "kernel32"], base="0x400000", entry="entrypoint", kind="exe",
           subsystem="console")


def build_vxd(b: Build):
    """VKrnlEx.vxd: compiled as ring-0 code, linked as a PE DLL by lld, then
    converted to the LE format by toolchain/vxd/le_link.py."""
    d = ROOT / "vxd"
    tv = ROOT / "toolchain/vxd"
    srcs = [s for s in dsp_sources(d / "vxd.dsp") if b.debugcon or s.name.lower() != "debug.cpp"]
    srcs += [tv / "vxdwraps.c", tv / "vxdrt.c"]
    flags = [f"-I{tv / 'include'}", f"-I{d}", f"-I{ROOT / 'common'}", "-D_WIN32_WINNT=0x0410",
             # ring 0: the stack is fixed and locked, so no page-by-page probing
             "-mgeneral-regs-only", "-fno-jump-tables", "-mno-stack-arg-probe", *COMPAT]
    objs = b.compile("vxd", ctor_order(srcs), flags)
    if run(["llvm-objdump", "-h", *objs]).count(".ctors"):
        sys.exit("vxd: static constructors are not run in a VxD")
    defs = b.obj / "defs" / "VKrnlEx.def"
    defs.parent.mkdir(parents=True, exist_ok=True)
    defs.write_text("LIBRARY VKrnlEx.dll\nEXPORTS\n    VKRNLEX_DDB DATA\n")
    # the entry point is irrelevant to a VxD (le_link.py drops it); name the control procedure
    pe = b.link("VKrnlEx", objs, ["kexcrt"], base="0x10000000", entry="__Z12VKRNLEX_CTRLv", defs=defs, ext=".pe")
    # ring-0 code must not touch the FPU or MMX/SSE state
    dis = run(["llvm-objdump", "-d", "--no-show-raw-insn", pe])
    fpu = sorted(set(re.findall(r"^\s+[0-9a-f]+:\s+(f[a-z]+|emms|movq|movd|\w*xmm\w*)\b", dis, re.M)) -
                 {"fs", "fwait"})
    if fpu:
        sys.exit(f"vxd: FPU/SIMD instructions in ring-0 code: {fpu}")
    out = run([sys.executable, tv / "le_link.py", pe, b.out / "VKrnlEx.vxd", "--name", "VKRNLEX",
               "--description", "KernelEx Virtual Device"])
    print("  " + out.strip())
    # the LE image must equal the relocated PE, and every INT 20h must name a known service
    known = "0x00010000,0x00010004,0x0001004F,0x00010051,0x00010052,0x00010053,0x00010063,0x00010090,0x0001012D"
    run([sys.executable, tv / "check_vxd.py", pe, b.out / "VKrnlEx.vxd", "--allow", known])


STEPS = {"kexcrt": build_kexcrt, "k32ord": build_k32ord, "core": build_core, "gen": prepare_apilibs,
         "kexbases": build_kexbases, "kexbasen": build_kexbasen, "sheet": build_sheet, "kexCOM": build_kexcom,
         "auxiliary": build_auxiliary, "verify": build_verify, "vxd": build_vxd,
         "kexwifi": build_kexwifi, "kexvmm": build_kexvmm, "kexfatp": build_kexfatp, "kexramt": build_kexramt, "kexram": build_kexram, "kexfat": build_kexfat,
         "kexacpi": build_kexacpi, "kexpower": build_kexpower, "kexmem": build_kexmem, "dostools": build_dostools, "kexinfo": build_kexinfo, "kexkeys": build_kexkeys, "kextouch": build_kextouch, "kexdiag": build_kexdiag, "kexidle": build_kexidle, "kexguest": build_kexguest, "rtstart": build_rtstart, "kextouchx": build_kextouch_exe, "kexmedia": build_kexmedia, "kexpatch": build_kexpatch, "apilog": build_apilog}


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("--sdk", required=True, type=Path)
    ap.add_argument("--out", required=True, type=Path)
    ap.add_argument("-j", type=int, default=os.cpu_count() or 4)
    ap.add_argument("--only", action="append")
    ap.add_argument("--apihook", action="store_true",
                    help="core with KernelEx's API hook, plus kexApiHook.dll (API call logging); never ship it")
    ap.add_argument("--debugcon", action="store_true",
                    help="debug build that logs to I/O port 0xE9 (QEMU -debugcon, Bochs); never ship it")
    a = ap.parse_args()
    b = Build(a.sdk.resolve(), a.out.resolve(), a.j, a.debugcon)
    b.apihook = a.apihook
    mingw_inc = Path((b.sdk / "MINGW_INCLUDE").read_text().strip())
    TREES = [ROOT / x for x in ("core", "common", "kexcrt", "sheet", "kexCOM", "auxiliary", "kexcontrol", "verify",
                                "vxd", "kexwifi", "kexvmm")]
    TREES += [mingw_inc, mingw_inc.parent / "crt"]  # sources say <RpcProxy.h>, mingw-w64 has rpcproxy.h
    b.case_overlay(TREES + ([b.gen / "apilibs"] if (b.gen / "apilibs").exists() else []))
    for name, fn in STEPS.items():
        if a.only and name not in a.only:
            continue
        print(f"== {name}", flush=True)
        fn(b)
        if name == "gen":
            b.case_overlay(TREES + [b.gen / "apilibs"])
    if not a.only:
        # docs/API.md and docs/api.json must match the API tables
        run([sys.executable, ROOT / "toolchain/gen_api_inventory.py", "--check"])
    print("done")
    return 0


if __name__ == "__main__":
    sys.exit(main())

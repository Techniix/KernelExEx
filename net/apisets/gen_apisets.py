#!/usr/bin/env python3
"""gen_apisets.py OUTDIR: KernelExEx's own api-ms-win-*.dll forwarders for Windows 98.

Programs built with Visual C++ 2015 and later ship Microsoft's API-set forwarders
(api-ms-win-crt-*.dll, api-ms-win-core-*.dll) next to ucrtbase.dll. Those files have
no relocation table and all want address 10000000h, which Windows 9x cannot load more
than one of ("cannot be relocated"). Ours are relocatable, each at its own base, and
KernelEx's KnownDLLs makes the loader use them instead of the program's copies.

Data (names only): names/<set>.txt, each set's exports and Microsoft's forward targets,
read from the forwarders programs ship (the UCRT redistributable, as with the 98 export
lists in net/tools/exports). A crt set forwards to ucrtbase.dll (the program's own); a
core set forwards each name to the Windows 98 DLL that has it (KERNEL32, NTDLL, ...,
as net/tools/exports/win98se and docs/api.json say). For a set without a names file,
Wine's data (LGPL, commit in WINE_COMMIT) gives the host (wine-apisetschema.spec) and
all its names (wine-ucrtbase.spec, wine-kernelbase.spec). sets.txt: the sets built. GPLv2.
"""
import json
import re
import subprocess
import sys
from pathlib import Path

HERE = Path(__file__).resolve().parent
ROOT = HERE.parents[1]
BASE = 0x6A000000          # one 64 KB slot each from here
HOSTS_98 = ["KERNEL32", "ADVAPI32", "USER32", "GDI32", "SHLWAPI", "SHELL32", "OLE32", "OLEAUT32", "VERSION",
            "NTDLL", "PSAPI", "USERENV", "WS2_32"]


def spec_names(path):
    names = []
    for line in Path(path).read_text().splitlines():
        line = line.strip()
        if not line or line.startswith("#"):
            continue
        toks = line.split()
        if toks[0] not in ("@",) and not toks[0].isdigit():
            continue
        flags = [t for t in toks[2:] if t.startswith("-")]
        if any(f.startswith("-arch=") and "i386" not in f and "win32" not in f for f in flags):
            continue
        rest = [t for t in toks[2:] if not t.startswith("-")]
        if not rest:
            continue
        name = re.split(r"[(\s]", rest[0])[0]
        if name and re.match(r"^[A-Za-z_?@$][\w?@$]*$", name):
            names.append(name)
    return sorted(set(names))


def known_98():
    have = {}
    for f in (ROOT / "net/tools/exports/win98se").glob("*.txt"):
        have.setdefault(f.name[:-8].upper() if f.name.endswith(".dll.txt") else f.stem.upper(), set()).update(
            f.read_text().split())
    api = json.loads((ROOT / "docs/api.json").read_text())
    for dll, info in api["dlls"].items():
        have.setdefault(dll.upper().replace(".DLL", ""), set()).update(fn["name"] for fn in info["functions"])
    return have


def fix_forwarders(path):
    """lld (x86 rules) writes forward targets as "_HOST.name": point each export at the
    string one byte later ("HOST.name")"""
    import struct
    b = bytearray(path.read_bytes())
    pe = struct.unpack_from("<I", b, 0x3C)[0]
    opt = pe + 24
    nsec = struct.unpack_from("<H", b, pe + 6)[0]
    so = opt + struct.unpack_from("<H", b, pe + 20)[0]
    secs = [struct.unpack_from("<IIII", b, so + i * 40 + 8) for i in range(nsec)]  # vsize, va, rsize, raw

    def off(rva):
        for vs, va, rs, raw in secs:
            if va <= rva < va + max(vs, rs):
                return rva - va + raw
        raise ValueError(rva)
    exp_rva, exp_size = struct.unpack_from("<II", b, opt + 96)
    e = off(exp_rva)
    n = struct.unpack_from("<I", b, e + 20)[0]
    eat = off(struct.unpack_from("<I", b, e + 28)[0])
    fixed = 0
    for i in range(n):
        rva = struct.unpack_from("<I", b, eat + 4 * i)[0]
        if exp_rva <= rva < exp_rva + exp_size and b[off(rva)] == ord("_"):
            struct.pack_into("<I", b, eat + 4 * i, rva + 1)
            fixed += 1
    path.write_bytes(bytes(b))
    return fixed


def main():
    out = Path(sys.argv[1])
    out.mkdir(parents=True, exist_ok=True)
    schema = {}
    for line in (HERE / "wine-apisetschema.spec").read_text().splitlines():
        m = re.match(r"apiset\s+(\S+)\s*=\s*(\S+)", line)
        if m:
            schema[m.group(1).lower()] = m.group(2).lower()
    crt = spec_names(HERE / "wine-ucrtbase.spec")
    core = spec_names(HERE / "wine-kernelbase.spec")
    have = known_98()
    sets = [s.strip().lower() for s in (HERE / "sets.txt").read_text().split() if s.strip()]
    target = ["--target=i686-w64-mingw32", "-march=pentium", "-mno-sse"]
    # KernelEx resolves a forwarded export only when its target DLL is already loaded
    # (core/resolver.cpp, GetModuleHandle): each forwarder imports one function of each
    # target, so the loader brings the target in first. Anchors: (def name, C declaration)
    anchors = {"UCRTBASE": ("_errno", "__declspec(dllimport) int *__cdecl _errno(void);", "_errno"),
               "ADVAPI32": ("RegCloseKey@4", "__declspec(dllimport) LONG __stdcall RegCloseKey(HKEY);",
                            "RegCloseKey"),
               "USER32": ("GetDesktopWindow@0", "__declspec(dllimport) HWND __stdcall GetDesktopWindow(void);",
                          "GetDesktopWindow")}
    for dll, (defname, _, _) in anchors.items():
        d = out / f"anchor_{dll.lower()}.def"
        d.write_text(f"LIBRARY {dll.lower()}.dll\nEXPORTS\n{defname}\n")
        subprocess.run(["llvm-dlltool", "-m", "i386", "-k", "-d", str(d), "-l", str(out / f"anchor_{dll.lower()}.lib")],
                       check=True)

    def stub_for(targets):
        key = "_".join(sorted(targets)) or "none"
        obj = out / f"apiset_entry_{key}.o"
        if obj.exists():
            return obj, [out / f"anchor_{t.lower()}.lib" for t in targets]
        src = ["#include <windows.h>"] + [anchors[t][1] for t in targets]
        # one absolute address, so the file has a relocation table (9x relocates only with one)
        src += ["static void *volatile self = (void *) &self;",
                "BOOL WINAPI DllMainCRTStartup(HINSTANCE h, DWORD r, LPVOID p)", "{",
                "\t(void) h; (void) p;", "\tif (r == 0xFFFFFFFF)", "\t{"]
        src += [f"\t\tself = (void *) {anchors[t][2]};" for t in targets]
        src += ["\t}", "\treturn self != NULL;", "}"]
        c = out / f"apiset_entry_{key}.c"
        c.write_text("\n".join(src) + "\n")
        subprocess.run(["clang", *target, "-O2", "-c", "-o", str(obj), str(c)], check=True)
        return obj, [out / f"anchor_{t.lower()}.lib" for t in targets]
    built = []
    for i, name in enumerate(sets):
        host = schema.get(name, "")
        lines = [f"LIBRARY {name}.dll", "EXPORTS"]
        nf = HERE / "names" / f"{name}.txt"
        if nf.exists():
            for row in nf.read_text().split("\n"):
                if not row.strip():
                    continue
                n, tgt = row.split()
                tdll, tfn = tgt.split(".", 1)
                if tdll.lower() == "ucrtbase":
                    lines.append(f"{n}=ucrtbase.{tfn}")
                    host = "ucrtbase.dll"
                    continue
                order = ["KERNEL32"] + [d for d in [tdll.upper()] + HOSTS_98 if d != "KERNEL32"]
                dll98 = next((d for d in order if tfn in have.get(d, ())), None)
                if dll98:
                    lines.append(f"{n}={dll98}.{tfn}")
                host = host or tdll.lower() + ".dll"
        elif host == "ucrtbase.dll":
            lines += [f"{n}=ucrtbase.{n}" for n in crt]
        else:
            for n in core:
                dll = next((d for d in HOSTS_98 if n in have.get(d, ())), None)
                if dll:
                    lines.append(f"{n}={dll}.{n}")
        d = out / f"{name}.def"
        d.write_text("\n".join(lines) + "\n")
        targets = sorted({l.split("=", 1)[1].split(".")[0].upper() for l in lines[2:]} & set(anchors))
        obj, libs = stub_for(targets)
        dll = out / f"{name}.dll"
        # lld-link (MSVC rules): the MinGW driver would prefix forward targets with '_'
        cmd = ["lld-link", "/nologo", "/dll", "/machine:x86", "/nodefaultlib", f"/out:{dll}", str(obj),
               *map(str, libs), f"/def:{d}",
               "/entry:DllMainCRTStartup", "/subsystem:windows,4.0", f"/base:{BASE + i * 0x10000:#x}",
               "/dynamicbase:no", "/nxcompat:no", "/filealign:512", "/fixed:no", "/safeseh:no", "/Brepro"]
        p = subprocess.run(cmd, capture_output=True, text=True)
        if p.returncode:
            sys.exit(f"{name}: {p.stderr}")
        fix_forwarders(dll)
        built.append((name, host, len(lines) - 2))
    (out / "APISETS.TXT").write_text("".join(f"{n} -> {h} ({k} names)\n" for n, h, k in built))
    print(f"{len(built)} API-set forwarders in {out}")


if __name__ == "__main__":
    main()

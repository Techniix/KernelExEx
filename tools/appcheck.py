#!/usr/bin/env python3
"""appcheck.py: which Windows functions an application imports that neither Windows 98 SE
nor KernelExEx provides. The first step of getting a program running: the list says
what KernelExEx's API libraries still lack for it.

usage: appcheck.py [--delay] [--mode=NAME] DIR_OR_FILES...   (every .exe/.dll found; DLLs the application
       ships itself count as present). Without --delay: the ordinary imports, which must all
       resolve for a module to load; --delay: the delay-loaded ones, which only matter when
       the program reaches code that uses them (often guarded by a Windows version check).
Sources: net/tools/exports/win98se (98 SE's own export tables), docs/api.json (what
KernelExEx adds or replaces), and the DLLs KernelExEx ships whole (kexrt, kexuni...).
--mode: the KernelEx compatibility mode the program runs in (apilibs/CORE.INI section, e.g.
WINXP; default DCFG1, KernelEx's default mode, on 98 SE). Functions the mode maps to "none"
are reported as missing in that mode: the API tables have them, but the program does not
get them (SDL2's VerSetConditionMask was hidden like that until 2026-12-13).
"""
import json
import os
import struct
import sys
from collections import defaultdict
from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]


def pe_imports(path, delay_only=None):
    """{dll: {function}}; delay_only=True: only delay-loaded imports (loaded on first
    use, so not needed to start), False: only the ordinary ones, None: both"""
    d = open(path, "rb").read()
    if d[:2] != b"MZ":
        return None
    pe = struct.unpack_from("<I", d, 0x3C)[0]
    if d[pe:pe + 4] != b"PE\0\0":
        return None
    nsec = struct.unpack_from("<H", d, pe + 6)[0]
    opt = pe + 24
    magic = struct.unpack_from("<H", d, opt)[0]
    dd = opt + (96 if magic == 0x10B else 112)
    secs = []
    so = opt + struct.unpack_from("<H", d, pe + 20)[0]
    for i in range(nsec):
        va, vs, raw, rs = struct.unpack_from("<IIII", d, so + i * 40 + 8)[0:4] if False else (
            struct.unpack_from("<I", d, so + i * 40 + 12)[0], struct.unpack_from("<I", d, so + i * 40 + 8)[0],
            struct.unpack_from("<I", d, so + i * 40 + 20)[0], struct.unpack_from("<I", d, so + i * 40 + 16)[0])
        secs.append((va, vs, raw, rs))

    def off(rva):
        for va, vs, raw, rs in secs:
            if va <= rva < va + max(vs, rs):
                return rva - va + raw
        return None

    def cstr(o):
        return d[o:d.index(b"\0", o)].decode("latin-1")

    out = defaultdict(set)
    for idx, ord_size in ((1, 4 if magic == 0x10B else 8), (13, None)):   # imports, delay imports
        rva, size = struct.unpack_from("<II", d, dd + idx * 8)
        if delay_only is not None and (idx == 13) != delay_only:
            continue
        if not rva:
            continue
        o = off(rva)
        if o is None:
            continue
        while True:
            if idx == 1:
                oft, _, _, name, ft = struct.unpack_from("<IIIII", d, o)
                if not name:
                    break
                o += 20
            else:
                attrs, name, _, _, oft, _, _, _ = struct.unpack_from("<IIIIIIII", d, o)
                if not name:
                    break
                o += 32
                if not attrs & 1:   # old VA-based delay descriptors: skip
                    continue
                ft = oft
            dll = cstr(off(name)).upper()
            t = off(oft or ft)
            psize = 4 if magic == 0x10B else 8
            while t is not None:
                v = struct.unpack_from("<Q" if psize == 8 else "<I", d, t)[0]
                if not v:
                    break
                if v >> (psize * 8 - 1):
                    out[dll].add(f"#{v & 0xFFFF}")
                else:
                    out[dll].add(cstr(off(v) + 2))
                t += psize
    return out


def known():
    have = defaultdict(set)
    for f in (ROOT / "net/tools/exports/win98se").glob("*.txt"):
        have[f.name[:-4].upper()] |= set(f.read_text().split())
    api = json.load(open(ROOT / "docs/api.json"))
    for dll, info in api["dlls"].items():
        have[dll.upper()] |= {fn["name"] for fn in info["functions"]}
    return have


def hidden_in_mode(mode, host="98"):
    """{DLL: {function}} that CORE.INI maps to "none" for mode (inherit chain followed;
    [X.names] and the host's [X.names.98]; the nearest section decides)"""
    sec, cur = {}, None
    for line in (ROOT / "apilibs/CORE.INI").read_text(errors="replace").splitlines():
        line = line.strip()
        if line.startswith("[") and line.endswith("]"):
            cur = line[1:-1]
            sec.setdefault(cur, {})
        elif cur and "=" in line and not line.startswith(";"):
            k, v = line.split("=", 1)
            sec[cur][k.strip()] = v.strip()
    chain, m = [], mode
    while m and m not in chain:
        chain.append(m)
        m = sec.get(m, {}).get("inherit")
    decided = {}
    for m in chain:   # nearest first: its entries win
        for s in (f"{m}.names.{host}", f"{m}.names"):
            for k, v in sec.get(s, {}).items():
                decided.setdefault(k.upper(), v)
    out = defaultdict(set)
    for k, v in decided.items():
        if v.lower() == "none" and "." in k:
            dll, fn = k.split(".", 1)
            out[dll + ".DLL"].add(fn)
    return out


def main():
    delay = "--delay" in sys.argv
    mode = next((x.split("=", 1)[1] for x in sys.argv if x.startswith("--mode=")), "DCFG1")
    hidden = {d: {f.upper() for f in fs} for d, fs in hidden_in_mode(mode).items()}
    files = []
    for a in [x for x in sys.argv[1:] if not x.startswith("--")]:
        p = Path(a)
        files += [q for q in p.rglob("*") if q.suffix.lower() in (".exe", ".dll")] if p.is_dir() else [p]
    shipped = {f.name.upper() for f in files}
    have = known()
    missing = defaultdict(lambda: defaultdict(set))   # dll -> function -> users
    unknown_dlls = defaultdict(set)
    for f in files:
        imp = pe_imports(f, delay_only=delay)
        if not imp:
            continue
        for dll, fns in imp.items():
            if dll in shipped:
                continue
            if dll.startswith("API-MS-WIN") or dll.startswith("EXT-MS-WIN"):
                unknown_dlls[dll].add(f.name)
                continue
            if dll not in have:
                unknown_dlls[dll].add(f.name)
                continue
            for fn in fns:
                if fn.startswith("#"):
                    continue
                if fn not in have[dll] or fn.upper() in hidden.get(dll, ()):
                    missing[dll][fn].add(f.name)
    for dll in sorted(unknown_dlls):
        print(f"DLL not on 98 SE / KernelExEx: {dll} (used by {', '.join(sorted(unknown_dlls[dll])[:4])})")
    n = 0
    for dll in sorted(missing):
        for fn in sorted(missing[dll]):
            users = sorted(missing[dll][fn])
            print(f"{dll}!{fn}  ({len(users)}: {', '.join(users[:3])}{'...' if len(users) > 3 else ''})")
            n += 1
    print(f"{n} missing functions in mode {mode}, {len(unknown_dlls)} unknown DLLs, {len(files)} files")


if __name__ == "__main__":
    main()

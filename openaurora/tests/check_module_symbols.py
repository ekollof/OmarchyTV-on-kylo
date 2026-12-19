"""Audit bundle modules for unresolved symbols (preflight parity).

The on-TV runtime preflight (openaurora --check) loads each module in a
bare loader child and fails the whole takeover when a relocation cannot
resolve there -- even when the symbol would resolve in the running core
(the core links libm, a fresh module may not). That failure mode killed
every cold boot after mod_saver shipped without -lm (sinf/sqrtf undefined
in the preflight child while runtime dlopen resolved them fine).

This audit reproduces the check at bundle-build time: every strong
undefined symbol of every module must be provided by the module's own
DT_NEEDED closure (searched in the TV rootfs), and oa_module_entry must
be exported. Extra .so paths may be passed after the bundle dir to audit
additional files against the same rules (used by the negative test).
"""
import glob
import os
import re
import subprocess
import sys


def run(args):
    return subprocess.run(args, capture_output=True, text=True).stdout


def _ver(tag):
    # "@GLIBC_2.27" / "@@GLIBC_2.4" -> (2, 27); "" -> (0, 0); anything
    # else (GLIBC_PRIVATE etc.) -> None (never satisfies a versioned ref).
    if not tag:
        return (0, 0)
    m = re.match(r"GLIBC_(\d+)\.(\d+)$", tag)
    if m:
        return (int(m.group(1)), int(m.group(2)))
    return None


def nm_defined(path):
    # symbol -> set of versions it is defined at (unversioned -> {(0, 0)})
    out = {}
    for line in run(["nm", "-D", path]).splitlines():
        parts = line.split()
        if len(parts) >= 2 and parts[-2] not in ("U", "u"):
            name, _, tag = parts[-1].partition("@")
            ver = _ver(tag.lstrip("@"))
            out.setdefault(name, set()).add(ver)
    return out


def nm_undefined(path):
    # symbol -> required version (strong undefined only; weak resolves to 0)
    out = {}
    for line in run(["nm", "-D", path]).splitlines():
        parts = line.split()
        if len(parts) == 2 and parts[0] == "U":
            name, _, tag = parts[1].partition("@")
            out[name] = _ver(tag.lstrip("@"))
    return out


def needed(path):
    out = []
    for line in run(["readelf", "-d", path]).splitlines():
        m = re.search(r"Shared library: \[(.+)\]", line)
        if m:
            out.append(m.group(1))
    return out


class LibIndex:
    def __init__(self, rootfs):
        self.rootfs = rootfs
        self.by_soname = {}
        for cand in glob.glob(os.path.join(rootfs, "**", "*.so*"), recursive=True):
            base = os.path.basename(cand)
            prev = self.by_soname.get(base)
            if prev is None or len(cand) < len(prev):
                self.by_soname[base] = cand
        self.provides_cache = {}
        self.needed_cache = {}

    def path(self, soname):
        p = self.by_soname.get(soname)
        if p is None:
            hits = glob.glob(os.path.join(self.rootfs, "**", soname),
                             recursive=True)
            p = hits[0] if hits else None
        return p

    def provides(self, soname):
        if soname not in self.provides_cache:
            p = self.path(soname)
            self.provides_cache[soname] = nm_defined(p) if p else {}
        return self.provides_cache[soname]

    def needed_of(self, soname):
        if soname not in self.needed_cache:
            p = self.path(soname)
            self.needed_cache[soname] = needed(p) if p else []
        return self.needed_cache[soname]

    def closure(self, start_needed):
        seen = set()
        stack = list(start_needed)
        out = {}
        while stack:
            lib = stack.pop()
            if lib in seen:
                continue
            seen.add(lib)
            for sym, vers in self.provides(lib).items():
                out.setdefault(sym, set()).update(vers)
            stack.extend(self.needed_of(lib))
        return out


def main():
    rootfs = None
    args = []
    for a in sys.argv[1:]:
        if a.startswith("--rootfs="):
            rootfs = a.split("=", 1)[1]
        else:
            args.append(a)
    here = os.path.dirname(os.path.abspath(__file__))
    openaurora = os.path.dirname(here)
    repo = os.path.dirname(openaurora)
    if rootfs is None:
        rootfs = os.path.join(repo, "artifacts", "workbench", "rootfs")
    bundle = args[0] if args else os.path.join(
        openaurora, "build-tv-v3", "native-replacement")
    extras = args[1:]
    if not os.path.isdir(rootfs):
        print(f"check_module_symbols: rootfs {rootfs} absent, skipping")
        return 0
    idx = LibIndex(rootfs)
    modules = sorted(glob.glob(os.path.join(bundle, "modules", "*.so")))
    modules += extras
    core = os.path.join(bundle, "openaurora")
    targets = ([core] if os.path.exists(core) else []) + modules
    failures = []
    for path in targets:
        name = os.path.relpath(path, bundle) if path.startswith(bundle) else path
        if os.path.basename(path).startswith("mod_"):
            if "oa_module_entry" not in nm_defined(path):
                failures.append(f"{name}: missing oa_module_entry export")
        want = nm_undefined(path)
        have = idx.closure(needed(path))
        missing = []
        for sym, req in want.items():
            vers = have.get(sym)
            if not vers:
                missing.append(sym)
            elif req is None or req == (0, 0):
                continue
            elif not any(v is not None and v >= req for v in vers):
                missing.append(f"{sym} (needs GLIBC_{req[0]}.{req[1]})")
        if missing:
            failures.append(f"{name}: unresolved: {', '.join(sorted(missing))}")
    if failures:
        print("check_module_symbols: FAIL")
        for f in failures:
            print("  " + f)
        return 1
    print(f"check_module_symbols: OK ({len(modules)} modules + core)")
    return 0


if __name__ == "__main__":
    sys.exit(main())

#!/bin/sh
# Host-side preflight for a staged openaurora bundle on the TV.
#
# Two halves, neither executes our stack nor touches scanout:
#  1. Static (host): bundle manifest, ELF NEEDED closure against the
#     firmware/driver library set, and EGL/GLES symbol closure of
#     mod_display against the firmware libmali exports.
#  2. Runtime env (TV, read-only): tools/boot/tv-preflight.sh —
#     sysfs fb1 profile, library presence, process state, /buffer.
#
# Usage: tools/tvpreflight.sh [/path/to/bundle-dir]
# Default bundle: openaurora/build-tv-v3/acceptance-replacement
# On-TV bundle path defaults to /buffer/oa-preflight (override TV_BUNDLE_DIR).
# Exit 0 = GO (all pass), 1 = NO-GO.
set -u

ROOT=$(CDPATH= cd -- "$(dirname -- "$0")/.." && pwd)
BUNDLE=${1:-$ROOT/openaurora/build-tv-v3/acceptance-replacement}
VENDOR=$ROOT/artifacts/workbench/rootfs/vendor/lib
TV_BUNDLE_DIR=${TV_BUNDLE_DIR:-/buffer/oa-preflight}
fail=0
ok() { echo "PASS $1"; }
no() { echo "FAIL $1"; fail=1; }

ARM_NM=$ROOT/artifacts/workbench/gcc-arm-10.2-2020.11-x86_64-arm-none-linux-gnueabihf/bin/arm-none-linux-gnueabihf-nm
ARM_READELF=$ROOT/artifacts/workbench/gcc-arm-10.2-2020.11-x86_64-arm-none-linux-gnueabihf/bin/arm-none-linux-gnueabihf-readelf
[ -x "$ARM_NM" ] || ARM_NM=nm
[ -x "$ARM_READELF" ] || ARM_READELF=readelf

# --- static: bundle manifest -------------------------------------------------
if [ -f "$BUNDLE/manifest.sha256" ] && (cd "$BUNDLE" && sha256sum -c manifest.sha256 >/dev/null 2>&1); then
    ok static-manifest
else
    no static-manifest
fi

# --- static: NEEDED libraries exist in the firmware set ----------------------
# Collect every DT_NEEDED of the core binary and modules, then check each
# is in the vendor lib dirs we extracted (what the TV ships).
needed=$(mktemp)
trap 'rm -f "$needed"' EXIT
{
    "$ARM_READELF" -d "$BUNDLE/openaurora" 2>/dev/null
    for so in "$BUNDLE"/modules/*.so; do
        "$ARM_READELF" -d "$so" 2>/dev/null
    done
} | sed -n 's/.*Shared library: \[\(.*\)\].*/\1/p' | sort -u > "$needed"
while read -r lib; do
    case "$lib" in
        ld-linux*|libc.so.6|libm.so.6|libpthread.so.0|libdl.so.2|librt.so.1|libgcc_s.so.1)
            continue ;; # provided by the TV glibc/runtime
    esac
    found=0
    for d in "$VENDOR" "$VENDOR/libs" "$ROOT/artifacts/workbench/rootfs/root/lib" \
             "$ROOT/artifacts/workbench/rootfs/root/usr/lib"; do
        [ -e "$d/$lib" ] && found=1
    done
    if [ "$found" = 1 ]; then ok "needed $lib"; else no "needed $lib"; fi
done < "$needed"

# --- static: EGL/GLES symbol closure against firmware libmali ----------------
if [ -f "$BUNDLE/modules/mod_display.so" ] && [ -f "$VENDOR/libmali.so" ]; then
    undef=$("$ARM_NM" -D -u "$BUNDLE/modules/mod_display.so" 2>/dev/null |
        awk '{print $NF}' | grep -E '^(egl|gl)[A-Z]' | sort -u)
    exports=$("$ARM_NM" -D "$VENDOR/libmali.so" 2>/dev/null |
        awk '{print $NF}' | sort -u)
    exf=$(mktemp)
    printf '%s\n' "$exports" > "$exf"
    missing=$(printf '%s\n' "$undef" | grep -vxF -f "$exf" || true)
    rm -f "$exf"
    if [ -z "$missing" ]; then
        ok egl-symbol-closure
    else
        no "egl-symbol-closure: $(printf '%s ' $missing)"
    fi
else
    no egl-symbol-closure "(mod_display.so or firmware libmali.so missing)"
fi

# --- runtime env (TV, read-only) ---------------------------------------------
if [ -n "${TV_SSH:-}" ]; then
    sshcmd="$TV_SSH"
elif [ -x /tmp/opencode/tv.sh ]; then
    sshcmd=/tmp/opencode/tv.sh
else
    sshcmd="$ROOT/tools/tvssh.sh"
fi
scpper=""
TVSCP=$ROOT/tools/tvscp.sh
script=$ROOT/openaurora/tools/boot/tv-preflight.sh
if ! $sshcmd 'true' 2>/dev/null; then
    echo "FAIL tv-reachable (ssh probe failed)"; exit 1
fi
# Stage the bundle tarball if that is what we were given, else rsync-ish copy
# is overkill: the preflight script only needs the directory on the TV.
# Caller stages with tvscp/tar; here we just run against TV_BUNDLE_DIR.
"$TVSCP" "$script" root@192.168.178.87:/tmp/tv-preflight.sh >/dev/null 2>&1
if $sshcmd "chmod +x /tmp/tv-preflight.sh && /tmp/tv-preflight.sh $TV_BUNDLE_DIR; rc=\$?; rm -f /tmp/tv-preflight.sh; exit \$rc"; then
    ok tv-env
else
    no tv-env
fi

echo "preflight: $([ $fail = 0 ] && echo GO || echo NO-GO)"
exit $fail

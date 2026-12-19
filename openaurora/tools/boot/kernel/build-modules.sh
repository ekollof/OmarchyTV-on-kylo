#!/bin/sh
# Build oa-peekpoke/oa-scan against a vendor-matched 4.9.118 tree and
# apply the __this_module relocation patch the Novatek loader requires.
#
# Usage: build-modules.sh KERNEL_TREE CROSS_PREFIX [OUTDIR]
#   KERNEL_TREE   linux-4.9.118 prepared with the vendor config
#                 (vermagic "4.9.118+ SMP preempt mod_unload ARMv7 ",
#                 struct module size 0x200; see README.md). After changing
#                 .config run `make olddefconfig modules_prepare`; external
#                 module builds do NOT regenerate include/generated/autoconf.h.
#   CROSS_PREFIX  e.g. .../bin/arm-buildroot-linux-gnueabihf-
#                 (Bootlin GCC 5.4 known-good; GCC 10.2 also works)
#   OUTDIR        default: ./out next to this script
set -eu
KT=${1:?KERNEL_TREE}
CROSS=${2:?CROSS_PREFIX}
HERE=$(cd "$(dirname "$0")" && pwd)
OUT=${3:-$HERE/out}
mkdir -p "$OUT"
for m in oa-peekpoke oa-scan oa-trace oa-drmmaster oa-dummap oa-viu oa-mem; do
    B=$(mktemp -d)
    cp "$HERE/$m/Makefile" "$HERE/$m/$m.c" "$B/"
    cp "$HERE/../../../include/openaurora/oa_viu_uapi.h" \
       "$HERE/../../../include/openaurora/oa_dummap_uapi.h" \
       "$HERE/../../../include/openaurora/oa_mem_uapi.h" "$B/"
    make -C "$KT" ARCH=arm CROSS_COMPILE="$CROSS" HOSTCC="gcc -fcommon" \
        M="$B" modules >/dev/null
    python3 "$HERE/patch_this_module.py" "$B/$m.ko" "$OUT/$m.ko"
    # The Novatek loader requires .plt/.init.plt sections (present in
    # vendor modules and Dec-15 builds from the vendor tree, absent in
    # vanilla-tree builds with any toolchain). Add the 1-byte marker
    # sections if missing; verified live 2026-12-19 (loader then
    # proceeds to symbol resolution).
    [ -f "$HERE/plt-empty.bin" ] || printf x > "$HERE/plt-empty.bin"
    if ! ${CROSS}readelf -SW "$OUT/$m.ko" 2>/dev/null | grep -q '\.plt '; then
        ${CROSS}objcopy --add-section .plt="$HERE/plt-empty.bin" \
            --add-section .init.plt="$HERE/plt-empty.bin" \
            --set-section-flags .plt=alloc,load,data \
            --set-section-flags .init.plt=alloc,load,data \
            "$OUT/$m.ko"
    fi
    echo "$m: $(modinfo "$OUT/$m.ko" | grep vermagic)"
    rm -rf "$B"
done
echo "built: $OUT/oa-peekpoke.ko $OUT/oa-scan.ko $OUT/oa-trace.ko $OUT/oa-drmmaster.ko $OUT/oa-dummap.ko $OUT/oa-viu.ko $OUT/oa-mem.ko"

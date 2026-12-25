#!/bin/sh
# WARNING — DO NOT APPLY: this script was written from a
# misaligned (VA base off by 0x8000) disassembly reading.
# Live word at the site is 0xe2484030, not $ORIG_INSN below,
# so --apply refuses by construction; kept only as a record
# until rewritten for the drain-loop patch (see
# STBC-RESUME-WEDGE-2026-12-25.md correction section).
#
# SUPERVISED ONLY — run by hand in an owner window, TV at arm's reach
# for recovery (reboot restores the stock kernel text; the patch is
# volatile runtime state, reapplied by takeover-full.sh after boot).
#
# Live-patches ONE instruction in the built-in kernel (STBC IPC):
# the claim-attempt return immediate in ipc_send_and_wait_reply
# (+0x54): `mov r4, #0xfe00` (modified imm) followed by
# `movt r4, #0xffff` makes the claim path return -512
# (-ERESTARTSYS), which callers retry unboundedly — a dead or
# suspended claim owner (ctx+436) wedges every STBC caller
# (feeder included) until the MCU watchdog resets the set
# (STBC-RESUME-WEDGE-2026-12-25). The patch rewrites the mov as
# `movw r4, #0xff92`; with the existing movt the claim path now
# returns -110 (-ETIMEDOUT) instead. Callers fail that one
# transaction fast (feeder retries next beat; receive/write
# propagate the error) instead of spinning forever. The
# already-owner (0) and already-owned (-5) paths are unchanged.
#
# Prerequisites:
#   - hardened oa-peekpoke.ko deployed (set_memory_rw window +
#     flush_icache_range; same helper as pq-msleep-*.sh).
#   - run as root from /buffer/openaurora (oa-peekpoke.ko alongside).
#
# Usage:
#   stbc-claim-timeout-patch.sh --check    (read-only: resolve + decode)
#   stbc-claim-timeout-patch.sh --apply    (patch, save original, verify)
#   stbc-claim-timeout-patch.sh --restore  (write original back, verify)
set -eu

KO=./oa-peekpoke.ko
STATE=/tmp/stbc-claim-orig.txt
SITE_OFF=0x54           # ipc_send_and_wait_reply+0x54 = mov r4,#0xfe00
ORIG_INSN=e3a04cfe      # mov r4, #0xfe00 (modified imm, rot=12 imm8=0xfe)
NEW_INSN=e30f4f92       # movw r4, #0xff92  (-> r4 becomes 0xffffff92 = -110 with the following movt #0xffff)

die() { echo "ABORT: $*" >&2; exit 1; }
[ "$(id -u)" = 0 ] || die "must run as root"
[ -f "$KO" ] || die "$KO missing (deploy hardened peekpoke first)"

sym() { awk -v s="$1" '$3 == s { print $1; exit }' /proc/kallsyms; }

peek() {  # $1 = hex VA -> word value (hex, no 0x) via peekpoke read
    v=
    rmmod oa_peekpoke >/dev/null 2>&1 || true
    insmod "$KO" mode=1 amode=2 addr=0x$1 count=1 >/dev/null 2>&1 \
        || die "peekpoke insmod failed at $1"
    v=$(cat /sys/module/oa_peekpoke/parameters/r0 2>/dev/null) \
        || die "r0 sysfs missing"
    rmmod oa_peekpoke >/dev/null 2>&1 || true
    printf '%x' "$((v))"  # sysfs ulong prints decimal; normalize to hex
}
poke() {  # $1 = hex VA, $2 = hex value
    insmod "$KO" mode=2 amode=2 addr=0x$1 value=0x$2 >/dev/null 2>&1 || true
    rmmod oa_peekpoke >/dev/null 2>&1 || true
}

SEND=$(sym ipc_send_and_wait_reply)
[ -n "$SEND" ] || die "ipc_send_and_wait_reply not found in kallsyms"
SITE=$((0x$SEND + SITE_OFF))
echo "ipc_send_and_wait_reply=$SEND site=$(printf %x $SITE)"

CUR=$(peek "$(printf %x $SITE)")
echo "site insn=$CUR (orig $ORIG_INSN | patched $NEW_INSN)"

case "${1:-check}" in
    --check)
        case "$CUR" in
            $ORIG_INSN) echo "check only: would patch site $(printf %x $SITE) $CUR -> $NEW_INSN" ;;
            $NEW_INSN) echo "already patched" ;;
            *) die "site insn $CUR matches neither original nor patched (kernel layout changed?)" ;;
        esac
        ;;
    --apply)
        [ ! -e "$STATE" ] || die "$STATE exists (already applied? use --restore)"
        [ "$CUR" = "$ORIG_INSN" ] || die "site insn $CUR != original $ORIG_INSN; refusing"
        echo "$CUR" > "$STATE"
        poke "$(printf %x $SITE)" "$NEW_INSN"
        BACK=$(peek "$(printf %x $SITE)")
        [ "$BACK" = "$NEW_INSN" ] || die "readback mismatch: $BACK != $NEW_INSN (restore manually)"
        echo "patched: claim path now returns -ETIMEDOUT instead of -ERESTARTSYS"
        echo "rollback: $0 --restore"
        ;;
    --restore)
        [ -f "$STATE" ] || die "no saved original ($STATE)"
        ORIG=$(cat "$STATE")
        [ "$CUR" = "$NEW_INSN" ] || die "current insn $CUR != patched $NEW_INSN; refusing"
        poke "$(printf %x $SITE)" "$ORIG"
        BACK=$(peek "$(printf %x $SITE)")
        [ "$BACK" = "$ORIG" ] || die "restore readback mismatch: $BACK != $ORIG"
        rm -f "$STATE"
        echo "restored original insn $ORIG"
        ;;
    *)
        die "usage: $0 --check|--apply|--restore"
        ;;
esac

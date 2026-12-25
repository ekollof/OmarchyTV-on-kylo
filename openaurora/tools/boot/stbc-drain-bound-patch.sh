#!/bin/sh
# SUPERVISED ONLY — run by hand in an owner window, TV at arm's reach
# for recovery (reboot restores the stock kernel text; the patch is
# volatile runtime state, reapplied by takeover-full.sh after boot).
#
# Live-patches ONE instruction in the built-in kernel (STBC IPC):
# the drain-loop compare in ipc_send_and_wait_reply (+0x78):
#   cmp r0, #0   ->   cmp r0, #1
# The loop drains stale ring entries before sending:
#   ringbuf_pop() (0x803c7140) returns 0 when it popped an entry,
#   -1 when the ring is empty; `bge` back to the dequeue call
#   while the return is >= 0. With the STBC mutex held across the
#   loop, a stale entry that never retires (e.g. ring state
#   desynced across suspend) spins forever holding the mutex —
#   every other STBC caller (feeder included) wedges behind it
#   until the MCU watchdog resets the set
#   (STBC-RESUME-WEDGE-2026-12-25).
# With cmp #1 the loop body runs only while the pop returns
# > 0, which never happens (returns are 0/-1): the drain
# becomes a single pop per send, stale entries retire one per
# transaction (self-healing), reply sequence checks still
# guard correctness, and no caller can spin holding the mutex.
#
# Prerequisites:
#   - hardened oa-peekpoke.ko deployed (set_memory_rw window +
#     flush_icache_range; same helper as pq-msleep-*.sh).
#   - run as root from /buffer/openaurora (oa-peekpoke.ko alongside).
#
# Usage:
#   stbc-drain-bound-patch.sh --check    (read-only: resolve + decode)
#   stbc-drain-bound-patch.sh --apply    (patch, save original, verify)
#   stbc-drain-bound-patch.sh --restore  (write original back, verify)
set -eu

KO=./oa-peekpoke.ko
STATE=/tmp/stbc-drain-orig.txt
SITE_OFF=0x78           # ipc_send_and_wait_reply+0x78 = cmp r0,#0
ORIG_INSN=e3500000      # cmp r0, #0
NEW_INSN=e3500001       # cmp r0, #1
BGE_INSN=aafffff6       # bge back-edge (layout sanity, site+8)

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
BGE=$(peek "$(printf %x $((SITE + 8)))")
echo "site insn=$CUR bge-insn=$BGE (orig $ORIG_INSN | patched $NEW_INSN | bge $BGE_INSN)"
[ "$BGE" = "$BGE_INSN" ] || die "bge insn $BGE != expected $BGE_INSN (layout changed?)"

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
        echo "patched: STBC drain loop bounded to one pop per send"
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

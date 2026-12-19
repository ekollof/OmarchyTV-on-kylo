#!/bin/sh
# SUPERVISED ONLY — run by hand in an owner window, TV at arm's reach
# for recovery (reboot restores the stock module text). Never from
# cron/hooks/background.
#
# Live-patches ONE instruction in the loaded ntkdriver_nondovi.ko:
# the `bl msleep` inside PQ_OS_TaskDelayInMS (+0x14) is retargeted to
# the module's existing msleep_interruptible PLT stub. Effect: every
# PQ-layer delay user (PQ_MPFW_TASK, PQ_SHELL_DBG_TA, PQ debug paths)
# sleeps TASK_INTERRUPTIBLE instead of TASK_UNINTERRUPTIBLE, so those
# threads stop inflating /proc/loadavg. Sleep durations and callers
# are unchanged; kthreads get no signals in practice, so timing is
# identical except a pending signal would shorten one sleep (all
# callers re-check clocks/conditions).
#
# Prerequisites:
#   - hardened oa-peekpoke.ko deployed (set_memory_rw window +
#     flush_icache_range; source in tools/boot/kernel/oa-peekpoke,
#     build per that README's kernel-tree recipe — tree prep is a
#     phase-2 TODO, the stock peekpoke must NOT be used for text VA
#     writes: no icache flush, ROX fault risk).
#   - run as root from /buffer/openaurora (oa-peekpoke.ko alongside).
#
# Usage:
#   pq-msleep-runtime-patch.sh --check    (read-only: resolve + decode)
#   pq-msleep-runtime-patch.sh --apply    (patch, save original, verify)
#   pq-msleep-runtime-patch.sh --restore  (write original back, verify)
set -eu

KO=./oa-peekpoke.ko
STATE=/tmp/pq-msleep-orig.txt
CTRL_OFF=0x253d84     # PLAT_PQ_Mpfw_CtrlTask .text offset (nm-verified)
DELAY_OFF=0x3788d8    # PQ_OS_TaskDelayInMS .text offset (bl msleep at +0x14)
INTSITE_OFF=0x10864   # an existing `bl msleep_interruptible` site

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
    printf '%x' "$v"  # sysfs ulong prints decimal; normalize to hex
}
poke() {  # $1 = hex VA, $2 = hex value
    insmod "$KO" mode=2 amode=2 addr=0x$1 value=0x$2 >/dev/null 2>&1 || true
    rmmod oa_peekpoke >/dev/null 2>&1 || true
}
bl_target() {  # $1 = insn (hex, no 0x), $2 = insn VA (decimal) -> target VA hex
    imm=$(( (0x$1 & 0xffffff) ))
    [ $((imm & 0x800000)) -ne 0 ] && imm=$((imm - 0x1000000))
    printf '%x' $(( $2 + 8 + imm * 4 ))
}

CTRL=$(sym PLAT_PQ_Mpfw_CtrlTask)
DELAY=$(sym PQ_OS_TaskDelayInMS)
[ -n "$CTRL" ] && [ -n "$DELAY" ] || die "symbols not found in kallsyms"
BASE=$((0x$CTRL - CTRL_OFF))
SITE=$((0x$DELAY + 0x14))
INTSITE=$((BASE + INTSITE_OFF))
echo "CtrlTask=$CTRL Delay=$DELAY text-base=$BASE site=$SITE intsite=$INTSITE"
[ $((0x$DELAY - BASE)) -eq $((DELAY_OFF)) ] || die "DELAY offset mismatch (module layout changed?)"

CUR=$(peek "$(printf %x $SITE)")
INTINSN=$(peek "$(printf %x $INTSITE)")
case "$CUR" in *) ;; esac
[ $((0x$CUR >> 24)) = $((0xeb)) ] || die "site insn $CUR is not a BL"
[ $((0x$INTINSN >> 24)) = $((0xeb)) ] || die "intsite insn $INTINSN is not a BL"
T_SLEEP=$(bl_target "$CUR" "$SITE")
T_INT=$(bl_target "$INTINSN" "$INTSITE")
echo "site insn=$CUR -> msleep PLT $T_SLEEP | intsite insn=$INTINSN -> msleep_interruptible PLT $T_INT"
case "$CUR" in
    ebfffffe) : ;;  # stock placeholder addend (linker PLT call)
    *) : ;;         # runtime insn already relocated: imm is real offset
esac

NEWIMM=$(( (0x$T_INT - SITE - 8) / 4 ))
NEWINSN=$(printf '%x' $((0xeb000000 | (NEWIMM & 0xffffff))))
echo "new insn=$NEWINSN"

case "${1:-check}" in
    --check)
        echo "check only: would patch site $(printf %x $SITE) $CUR -> $NEWINSN"
        ;;
    --apply)
        [ ! -e "$STATE" ] || die "$STATE exists (already applied? use --restore)"
        echo "$CUR" > "$STATE"
        poke "$(printf %x $SITE)" "$NEWINSN"
        BACK=$(peek "$(printf %x $SITE)")
        [ "$BACK" = "$NEWINSN" ] || die "readback mismatch: $BACK != $NEWINSN (restore manually)"
        echo "patched. loadavg now: $(cat /proc/loadavg)"
        echo "PQ_MPFW_TASK ps state:"
        for d in /proc/[0-9]*; do
            [ "$(cat $d/comm 2>/dev/null)" = "PQ_MPFW_TASK" ] && \
                awk '{print "state="$3" utime="$14" stime="$15}' $d/stat
        done
        echo "rollback: $0 --restore"
        ;;
    --restore)
        [ -f "$STATE" ] || die "no saved original ($STATE)"
        ORIG=$(cat "$STATE")
        NOW=$(peek "$(printf %x $SITE)")
        [ "$NOW" = "$NEWINSN" ] || die "current insn $NOW != patched $NEWINSN; refusing"
        poke "$(printf %x $SITE)" "$ORIG"
        BACK=$(peek "$(printf %x $SITE)")
        [ "$BACK" = "$ORIG" ] || die "restore readback mismatch: $BACK != $ORIG"
        rm -f "$STATE"
        echo "restored. loadavg now: $(cat /proc/loadavg)"
        ;;
    *)
        die "usage: $0 --check|--apply|--restore"
        ;;
esac

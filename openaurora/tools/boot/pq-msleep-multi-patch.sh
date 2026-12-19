#!/bin/sh
# SUPERVISED ONLY — generalized runtime patch: retarget additional
# `bl msleep` sites in ntkdriver_nondovi.ko to the module's existing
# msleep_interruptible PLT stub (same technique as
# pq-msleep-runtime-patch.sh, which handled PQ_OS_TaskDelayInMS).
# Each site is verified (BL shape, distinct PLT target in the same
# PLT page) and read back after writing; originals are saved to
# $STATE for --restore. Requires hardened oa-peekpoke.ko alongside
# (see pq-msleep-runtime-patch.sh prerequisites).
#
# Sites (.text offsets, from map_msleep_sites.py + Ghidra loop audit):
#   0x384bb0  OS_SHL_TaskDelayInMS+0x14  (SRC_Mode/Monitor/KADC/SCLR delays)
#   0x560dfc  _TVADC_TaskRoutine+0x4c    (direct msleep(20) in deadline loop)
#   0x672d14  _WDT_Task+0x80             (direct msleep(500-elapsed), rechecks)
#   0xccf58   DRV_CI_TaskTimer+0x30      (direct msleep(100) loop)
# Usage: pq-msleep-multi-patch.sh --check|--apply|--restore
set -eu

KO=./oa-peekpoke.ko
STATE=/tmp/pq-msleep-sites.txt
CTRL_OFF=0x253d84
INTSITE_OFF=0x10864
SITES="384bb0 560dfc 672d14 ccf58"

die() { echo "ABORT: $*" >&2; exit 1; }
[ "$(id -u)" = 0 ] || die "must run as root"
[ -f "$KO" ] || die "$KO missing"

sym() { awk -v s="$1" '$3 == s { print $1; exit }' /proc/kallsyms; }

peek() {
    v=
    rmmod oa_peekpoke >/dev/null 2>&1 || true
    insmod "$KO" mode=1 amode=2 addr=0x$1 count=1 >/dev/null 2>&1 \
        || die "peekpoke insmod failed at $1"
    v=$(cat /sys/module/oa_peekpoke/parameters/r0 2>/dev/null) \
        || die "r0 sysfs missing"
    rmmod oa_peekpoke >/dev/null 2>&1 || true
    printf '%x' "$v"
}
poke() {
    rmmod oa_peekpoke >/dev/null 2>&1 || true
    insmod "$KO" mode=2 amode=2 addr=0x$1 value=0x$2 >/dev/null 2>&1 \
        || die "peekpoke insmod failed at $1"
    rmmod oa_peekpoke >/dev/null 2>&1 || true
}
bl_target() {  # $1=insn hex (no 0x) $2=pc decimal -> target hex
    imm=$(( (0x$1 & 0xffffff) ))
    [ $((imm & 0x800000)) -ne 0 ] && imm=$((imm - 0x1000000))
    printf '%x' $(( $2 + 8 + imm * 4 ))
}
new_insn_for() {  # $1=site decimal -> insn hex targeting $T_INT
    imm=$(( (0x$T_INT - $1 - 8) / 4 ))
    printf '%x' $((0xeb000000 | (imm & 0xffffff)))
}

CTRL=$(sym PLAT_PQ_Mpfw_CtrlTask)
[ -n "$CTRL" ] || die "CtrlTask symbol not found"
BASE=$((0x$CTRL - CTRL_OFF))
INTINSN=$(peek "$(printf %x $((BASE + INTSITE_OFF)))")
[ $((0x$INTINSN >> 24)) -eq $((0xeb)) ] || die "intsite insn $INTINSN is not a BL"
T_INT=$(bl_target "$INTINSN" "$((BASE + INTSITE_OFF))")
echo "text-base=$BASE msleep_interruptible PLT=$T_INT (from intsite $INTINSN)"

case "${1:-check}" in
    --check|--apply)
        for off in $SITES; do
            site=$((BASE + 0x$off))
            cur=$(peek "$(printf %x $site)")
            [ $((0x$cur >> 24)) -eq $((0xeb)) ] || die "site $off insn $cur not BL"
            tgt=$(bl_target "$cur" "$site")
            if [ "$tgt" = "$T_INT" ]; then
                echo "site $off already interruptible (skip)"
                continue
            fi
            # PLT stubs live on one page neighborhood: high bits must match.
            [ $((0x$tgt >> 12)) -eq $((0x$T_INT >> 12)) ] \
                || die "site $off target $tgt not in PLT page of $T_INT"
            new=$(new_insn_for "$site")
            echo "site $off: $cur -> $tgt | would write $new"
            if [ "${1:-check}" = "--apply" ]; then
                poke "$(printf %x $site)" "$new"
                back=$(peek "$(printf %x $site)")
                [ "$back" = "$new" ] || die "site $off readback $back != $new"
                echo "$off $cur" >> "$STATE"
                echo "site $off patched (orig $cur saved)"
            fi
        done
        echo "loadavg now: $(cat /proc/loadavg)"
        ;;
    --restore)
        [ -f "$STATE" ] || die "no state file $STATE"
        while read -r off orig; do
            site=$((BASE + 0x$off))
            cur=$(peek "$(printf %x $site)")
            tgt=$(bl_target "$cur" "$site")
            [ "$tgt" = "$T_INT" ] || die "site $off current target $tgt != interruptible PLT; refusing"
            poke "$(printf %x $site)" "$orig"
            back=$(peek "$(printf %x $site)")
            [ "$back" = "$orig" ] || die "site $off restore readback $back != $orig"
            echo "site $off restored to $orig"
        done < "$STATE"
        rm -f "$STATE"
        echo "loadavg now: $(cat /proc/loadavg)"
        ;;
    *)
        die "usage: $0 --check|--apply|--restore"
        ;;
esac

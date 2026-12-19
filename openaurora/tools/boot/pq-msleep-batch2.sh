#!/bin/sh
# SUPERVISED ONLY — batch 2 runtime patch: retarget `bl msleep` sites
# in three vendor modules to msleep_interruptible (same technique as
# pq-msleep-runtime-patch.sh / pq-msleep-multi-patch.sh).
#
# Modules (anchor symbol = runtime .text base derivation):
#   nondovi  PLT mode   (stub decoded from an existing call site)
#   preinit  DIRECT mode (BL straight to kallsyms msleep_interruptible;
#                         no PLT stub exists in that module)
#   ntkndpci DIRECT mode (same)
# Per-site guards: BL shape, current target is the module msleep PLT
# (PLT mode: same page as interruptible stub; DIRECT mode: fits BL
# range and differs from target), write + readback verify.
# Originals saved per module in /tmp/pq-batch2-<mod>.txt for --restore.
#
# Usage: pq-msleep-batch2.sh --check|--apply|--restore [nondovi|preinit|ntkndpci]
set -eu

KO=./oa-peekpoke.ko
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
bl_target() {  # $1=insn hex $2=pc decimal -> target hex
    imm=$(( (0x$1 & 0xffffff) ))
    [ $((imm & 0x800000)) -ne 0 ] && imm=$((imm - 0x1000000))
    printf '%x' $(( $2 + 8 + imm * 4 ))
}
insn_for_target() {  # $1=site decimal $2=target hex -> insn hex (range-checked)
    off=$((0x$2 - $1 - 8))
    [ $((off & 3)) -eq 0 ] || die "target $2 not word-aligned from site $1"
    imm=$((off / 4))
    [ $imm -ge -8388608 ] && [ $imm -le 8388607 ] \
        || die "target $2 out of BL range from site $1"
    printf '%x' $((0xeb000000 | (imm & 0xffffff)))
}

mod_config() {  # sets ANCHOR ANCHOR_OFF MODE SITES for $1
    case "$1" in
        nondovi)
            ANCHOR=PLAT_PQ_Mpfw_CtrlTask; ANCHOR_OFF=0x253d84; MODE=plt
            SITES="18a3c4 6656e0 665744 670230 670248 670518 670600 6706fc 670804 225cd8"
            ;;
        preinit)
            ANCHOR=_tcon_kthread_task; ANCHOR_OFF=0x14aa4; MODE=direct
            SITES="14b50"
            ;;
        ntkndpci)
            ANCHOR=ndp_CI_TaskTimer; ANCHOR_OFF=0x104; MODE=direct
            SITES="138"
            ;;
        *) die "unknown module $1" ;;
    esac
}

run_module() {  # $1=module $2=action
    mod_config "$1"
    state="/tmp/pq-batch2-$1.txt"
    anchor_va=$(sym "$ANCHOR")
    [ -n "$anchor_va" ] || die "$1: anchor $ANCHOR not in kallsyms"
    base=$((0x$anchor_va - ANCHOR_OFF))
    target=""
    if [ "$MODE" = plt ]; then
        intsite=$((base + 0x10864))
        insn=$(peek "$(printf %x $intsite)")
        [ $((0x$insn >> 24)) -eq $((0xeb)) ] || die "$1: intsite insn $insn not BL"
        target=$(bl_target "$insn" "$intsite")
    else
        target=$(sym msleep_interruptible)
        [ -n "$target" ] || die "$1: msleep_interruptible not in kallsyms"
    fi
    echo "== $1 (mode=$MODE target=$target base=$(printf %x $base))"
    case "$2" in
        check|apply)
            for off in $SITES; do
                site=$((base + 0x$off))
                cur=$(peek "$(printf %x $site)")
                [ $((0x$cur >> 24)) -eq $((0xeb)) ] \
                    || die "$1 site $off insn $cur not BL"
                tgt=$(bl_target "$cur" "$site")
                if [ "$tgt" = "$target" ]; then
                    echo "$1 site $off already interruptible (skip)"
                    continue
                fi
                if [ "$MODE" = plt ]; then
                    [ $((0x$tgt >> 12)) -eq $((0x$target >> 12)) ] \
                        || die "$1 site $off target $tgt not in PLT page"
                fi
                new=$(insn_for_target "$site" "$target")
                echo "site $off: $cur -> $tgt | would write $new"
                if [ "$2" = apply ]; then
                    poke "$(printf %x $site)" "$new"
                    back=$(peek "$(printf %x $site)")
                    [ "$back" = "$new" ] || die "$1 site $off readback $back != $new"
                    echo "$off $cur" >> "$state"
                    echo "site $off patched (orig $cur saved)"
                fi
            done
            ;;
        restore)
            [ -f "$state" ] || die "$1: no state file $state"
            while read -r off orig; do
                site=$((base + 0x$off))
                cur=$(peek "$(printf %x $site)")
                tgt=$(bl_target "$cur" "$site")
                [ "$tgt" = "$target" ] \
                    || die "$1 site $off current target $tgt != $target; refusing"
                poke "$(printf %x $site)" "$orig"
                back=$(peek "$(printf %x $site)")
                [ "$back" = "$orig" ] || die "$1 site $off restore readback $back != $orig"
                echo "site $off restored to $orig"
            done < "$state"
            rm -f "$state"
            ;;
    esac
}

action=${1:-check}
only=${2:-all}
case "$only" in
    all) mods="nondovi preinit ntkndpci" ;;
    nondovi|preinit|ntkndpci) mods="$only" ;;
    *) die "usage: $0 --check|--apply|--restore [nondovi|preinit|ntkndpci]" ;;
esac
for m in $mods; do
    run_module "$m" "${action#--}"
done
echo "loadavg now: $(cat /proc/loadavg)"

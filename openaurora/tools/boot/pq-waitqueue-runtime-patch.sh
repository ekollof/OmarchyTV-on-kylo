#!/bin/sh
# SUPERVISED ONLY — run by hand in an owner window, TV at arm's reach
# for recovery (reboot restores stock module text; --restore rewrites
# the saved originals). Never from cron/background.
#
# Live-installs the PQ_MPFW timed-waitqueue replacement into the
# loaded ntkdriver_nondovi.ko (design:
# artifacts/reports/PQ-MPFW-WAITQUEUE-2026-12-19.md phase 2):
#
#   1. Cave (42 words, assembled from
#      artifacts/analysis/pq-mpfw-waitqueue-2026-12-19/phase2/cave.s)
#      is written over the first 168 B of PLAT_PQ_Mpfw_IRQ_Init
#      (.text+0x24f168, 428 B; sole caller is PLAT_PQ_Mpfw_Init at
#      module load, so the body is dead after boot. NOTE: .init.text
#      is NOT used — this kernel frees it after load and the memory
#      is reused by later modules (found live 2026-12-21). If a shell
#      re-init ever re-ran Mpfw_Init, IRQ_Init entry would execute
#      cave_wait with a garbage ms argument and return — degraded
#      but not corrupting; no such path exists in native operation.)
#      It implements cave_wait(ms): manual INIT_LIST_HEAD on
#      AnnowaitQueueHead at first use (zeroed task_list.next at
#      +0x10; calling PQ_OS_Waitqueue_init from the cave clobbered
#      cave word9 live on 2026-12-21 — see cave.s), then
#      prepare_to_wait_event + schedule_timeout_interruptible(
#      __msecs_to_jiffies(ms)) + finish_wait — mirroring
#      PQ_OS_Waitqueue_wait's usage, timed instead of unbounded.
#      cave_notify tail-calls PQ_OS_Waitqueue_Notify and ends with
#      SignalHandler's displaced `ldm sp,{fp,sp,pc}` epilogue.
#      All external addresses are literal-pool words patched in at
#      install time from /proc/kallsyms.
#   2. CtrlTask's single TaskDelayInMS call site (.text+0x253df0,
#      the only R_ARM_CALL reloc to PQ_OS_TaskDelayInMS inside
#      PLAT_PQ_Mpfw_CtrlTask) is retargeted BL -> cave_wait.
#   3. SignalHandler's tail `ldm` (.text+0x24f110, word e89da800)
#      is replaced with B cave_notify, so every PQ event that sets
#      a countdown also wakes the task early.
#
# Prerequisites: hardened oa-peekpoke.ko in /buffer/openaurora
# (same as pq-msleep-runtime-patch.sh), run as root from there.
#
# Usage:
#   pq-waitqueue-runtime-patch.sh --check    (read-only resolve+verify)
#   pq-waitqueue-runtime-patch.sh --apply    (save originals, write cave+sites, verify)
#   pq-waitqueue-runtime-patch.sh --restore  (write originals back, verify)
set -eu

KO=./oa-peekpoke.ko
STATE=/tmp/pq-waitqueue-orig.txt
MODDIR=/sys/module/ntkdriver

CTRL_OFF=0x253d84      # PLAT_PQ_Mpfw_CtrlTask .text offset
SITE_OFF=0x253df0      # its sole TaskDelayInMS BL (reloc-verified)
DELAY_OFF=0x3788d8     # PQ_OS_TaskDelayInMS .text offset
SIG_OFF=0x24f0bc       # PLAT_PQ_Mpfw_SignalHandler .text offset
SIGTAIL_OFF=0x24f110   # its `ldm sp,{fp,sp,pc}` epilogue word
SIGTAIL_ORIG=e89da800
CAVE_OFF=0x24f168      # PLAT_PQ_Mpfw_IRQ_Init .text offset (cave host)
CAVE_NOTIFY_OFF=0x84   # cave_notify offset within cave
CAVE_WORDS=46          # 39 code words + 7 literal words

# cave words (literals zero; substituted at install, indexes 39..45:
# wq, init_wait_entry, prepare, sched, finish, msecs, notify)
CAVE_WORDS_STR="e92d4070 e1a04000 e59f508c e5956010 e3560000 1a000002 e2856010 e5856010 e5856014 e24dd014 e1a0600d e1a00006 e59fc068 e12fff3c e1a00005 e1a01006 e3a02001 e59fc058 e12fff3c e3500000 1a000008 e1a00004 e59fc050 e12fff3c e59fc040 e12fff3c e1a00005 e1a01006 e59fc034 e12fff3c e28dd014 e8bd4070 e12fff1e e52de004 e59f000c e59fc020 e12fff3c e49de004 e89da800 00000000 00000000 00000000 00000000 00000000 00000000 00000000"

die() { echo "ABORT: $*" >&2; exit 1; }
[ "$(id -u)" = 0 ] || die "must run as root"
[ -f "$KO" ] || die "$KO missing (deploy hardened peekpoke first)"
[ -f "$MODDIR/sections/.init.text" ] || die "$MODDIR sections missing (nondovi loaded?)"

sym() { awk -v s="$1" '$3 == s { print $1; exit }' /proc/kallsyms; }

peek() {  # $1 = hex VA -> word value (hex, no 0x)
    rmmod oa_peekpoke >/dev/null 2>&1 || true
    insmod "$KO" mode=1 amode=2 addr=0x$1 count=1 >/dev/null 2>&1 \
        || die "peekpoke insmod failed at $1"
    v=$(cat /sys/module/oa_peekpoke/parameters/r0) || die "r0 sysfs missing"
    rmmod oa_peekpoke >/dev/null 2>&1 || true
    printf '%x' "$v"
}
peek4() {  # $1 = hex VA -> 4 hex words (space-separated)
    rmmod oa_peekpoke >/dev/null 2>&1 || true
    insmod "$KO" mode=1 amode=2 addr=0x$1 count=4 >/dev/null 2>&1 \
        || die "peekpoke insmod failed at $1"
    for i in 0 1 2 3; do
        printf '%x ' "$(cat /sys/module/oa_peekpoke/parameters/r$i)"
    done
    rmmod oa_peekpoke >/dev/null 2>&1 || true
}
poke() {  # $1 = hex VA, $2 = hex value
    insmod "$KO" mode=2 amode=2 addr=0x$1 value=0x$2 >/dev/null 2>&1 \
        || die "peekpoke poke failed at $1"
    rmmod oa_peekpoke >/dev/null 2>&1 || true
}
bl_target() {  # $1 = insn hex, $2 = insn VA decimal -> target VA hex
    imm=$(( (0x$1 & 0xffffff) ))
    [ $((imm & 0x800000)) -ne 0 ] && imm=$((imm - 0x1000000))
    printf '%x' $(( $2 + 8 + imm * 4 ))
}
encode_b() {  # $1 = target VA decimal, $2 = site VA decimal, $3 = eb|ea
    imm=$(( ($1 - $2 - 8) / 4 ))
    if [ "$3" = eb ]; then base=0xeb000000; else base=0xea000000; fi
    printf '%x' $(( base | (imm & 0xffffff) ))
}
now_hex() { printf '%x' "$1"; }

CTRL=$(sym PLAT_PQ_Mpfw_CtrlTask)
SIG=$(sym PLAT_PQ_Mpfw_SignalHandler)
DELAY=$(sym PQ_OS_TaskDelayInMS)
WQINIT=$(sym PQ_OS_Waitqueue_init)
WQNOTIFY=$(sym PQ_OS_Waitqueue_Notify)
WQHEAD=$(sym AnnowaitQueueHead)
PREP=$(sym prepare_to_wait_event)
SCHED=$(sym schedule_timeout_interruptible)
FIN=$(sym finish_wait)
MSECS=$(sym __msecs_to_jiffies)
IWE=$(sym init_wait_entry)
PLTVA=$(cat "$MODDIR/sections/.plt")
INITVA=$(cat "$MODDIR/sections/.init.text")
for v in "$CTRL" "$SIG" "$DELAY" "$WQINIT" "$WQNOTIFY" "$WQHEAD" \
         "$PREP" "$SCHED" "$FIN" "$MSECS" "$IWE"; do
    [ -n "$v" ] || die "symbol missing in kallsyms (see --check output)"
done

TEXTBASE=$((0x$CTRL - CTRL_OFF))
[ $((0x$DELAY - TEXTBASE)) -eq $((DELAY_OFF)) ] \
    || die "DELAY offset mismatch (module layout changed?)"
[ $((0x$SIG - TEXTBASE)) -eq $((SIG_OFF)) ] \
    || die "SIG offset mismatch (module layout changed?)"

SITE=$((TEXTBASE + SITE_OFF))
SIGTAIL=$((0x$SIG + SIGTAIL_OFF - SIG_OFF))
CAVE=$((TEXTBASE + CAVE_OFF))
CAVENOTIFY=$((CAVE + CAVE_NOTIFY_OFF))
NEWSITE=$(encode_b "$CAVE" "$SITE" eb)
NEWSIG=$(encode_b "$CAVENOTIFY" "$SIGTAIL" ea)
echo "CtrlTask=$CTRL Signal=$SIG text=$TEXTBASE plt=$PLTVA"
echo "site=$(printf %x $SITE) cave=$(printf %x $CAVE) notify=$(printf %x $CAVENOTIFY) sigtail=$(printf %x $SIGTAIL)"
echo "wqhead=$WQHEAD init=$WQINIT prepare=$PREP sched=$SCHED finish=$FIN msecs=$MSECS notifyfn=$WQNOTIFY"
echo "new site insn=$NEWSITE new sigtail insn=$NEWSIG"

CURSITE=$(peek "$(now_hex "$SITE")")
CURTAIL=$(peek "$(now_hex "$SIGTAIL")")
echo "current site=$CURSITE sigtail=$CURTAIL"
[ $((0x$CURSITE >> 24)) -eq 235 ] || die "site insn $CURSITE is not a BL"
TGT=$(bl_target "$CURSITE" "$SITE")
echo "site BL target=$TGT (expect PQ_OS_TaskDelayInMS=$DELAY)"
if [ "$CURSITE" != "$NEWSITE" ]; then
    # In-module call: direct BL to the function itself (reloc-verified
    # site offset 0x253df0; the loader resolves it without a PLT stub).
    [ "$TGT" = "$(printf %x $((0x$DELAY)))" ] \
        || die "site target $TGT != PQ_OS_TaskDelayInMS $DELAY (unexpected)"
fi

case "${1:-check}" in
    --check)
        if [ "$CURTAIL" = "$SIGTAIL_ORIG" ]; then
            echo "check only: NOT applied (stock insns intact); would cave+patch"
        elif [ "$CURTAIL" = "$NEWSIG" ]; then
            echo "check only: already applied"
        else
            die "sigtail insn $CURTAIL is neither stock ($SIGTAIL_ORIG) nor patched ($NEWSIG)"
        fi
        ;;
    --apply)
        [ ! -e "$STATE" ] || die "$STATE exists (already applied? use --restore)"
        [ "$CURTAIL" = "$SIGTAIL_ORIG" ] \
            || die "sigtail insn $CURTAIL != stock $SIGTAIL_ORIG; refusing"
        # Save ALL originals first (sites + cave area), sync, then write.
        : > "$STATE.tmp"
        echo "$(now_hex "$SITE") $CURSITE" >> "$STATE.tmp"
        echo "$(now_hex "$SIGTAIL") $CURTAIL" >> "$STATE.tmp"
        a=$CAVE; left=$CAVE_WORDS
        while [ $left -gt 0 ]; do
            ws=$(peek4 "$(now_hex "$a")")
            set -- $ws
            for w in "$@"; do
                echo "$(now_hex "$a") $w" >> "$STATE.tmp"
                a=$((a + 4)); left=$((left - 1))
                [ $left -gt 0 ] || break
            done
        done
        mv "$STATE.tmp" "$STATE"; sync
        echo "saved $(wc -l < "$STATE") original words to $STATE"
        # Write cave (literals at word indexes 35..41 substituted).
        i=0; a=$CAVE
        for w in $CAVE_WORDS_STR; do
            case $i in
                39) w=$(printf %x $((0x$WQHEAD))) ;;
                40) w=$(printf %x $((0x$IWE))) ;;
                41) w=$(printf %x $((0x$PREP))) ;;
                42) w=$(printf %x $((0x$SCHED))) ;;
                43) w=$(printf %x $((0x$FIN))) ;;
                44) w=$(printf %x $((0x$MSECS))) ;;
                45) w=$(printf %x $((0x$WQNOTIFY))) ;;
            esac
            poke "$(now_hex "$a")" "$w"
            a=$((a + 4)); i=$((i + 1))
        done
        sync
        # Verify cave: first word + all literals read back.
        [ "$(peek "$(now_hex "$CAVE")")" = "e92d4070" ] || die "cave[0] readback mismatch (restore to recover)"
        [ "$(peek "$(now_hex $((CAVE + 0x9c)))")" = "$(printf %x $((0x$WQHEAD)))" ] || die "cave lit_wq readback mismatch (restore to recover)"
        [ "$(peek "$(now_hex $((CAVE + 0xb4)))")" = "$(printf %x $((0x$WQNOTIFY)))" ] || die "cave lit_notify readback mismatch (restore to recover)"
        [ "$(peek "$(now_hex $((CAVE + 0x24)))")" = "e24dd014" ] || die "cave sub-sp readback mismatch (restore to recover)"
        [ "$(peek "$(now_hex $((CAVE + 0x28)))")" = "e1a0600d" ] || die "cave mov-r6-sp readback mismatch (restore to recover)"
        # Activate: notify trampoline first, sleep site last.
        poke "$(now_hex "$SIGTAIL")" "$NEWSIG"
        [ "$(peek "$(now_hex "$SIGTAIL")")" = "$NEWSIG" ] || die "sigtail readback mismatch (restore to recover)"
        poke "$(now_hex "$SITE")" "$NEWSITE"
        [ "$(peek "$(now_hex "$SITE")")" = "$NEWSITE" ] || die "site readback mismatch (restore to recover)"
        sync
        echo "patched. PQ_MPFW_TASK ps state:"
        for d in /proc/[0-9]*; do
            [ "$(cat $d/comm 2>/dev/null)" = "PQ_MPFW_TASK" ] && \
                awk '{print "state="$3" wchan="$35" utime="$14" stime="$15}' $d/stat
        done
        echo "rollback: $0 --restore"
        ;;
    --restore)
        [ -f "$STATE" ] || die "no saved original ($STATE)"
        while read -r addr word; do
            poke "$addr" "$word"
        done < "$STATE"
        sync
        [ "$(peek "$(now_hex "$SITE")")" = "$CURSITE" ] \
            || echo "NOTE: site now differs from check-time original (state file used)"
        rm -f "$STATE"
        echo "restored from $STATE. loadavg: $(cat /proc/loadavg)"
        ;;
    *)
        die "usage: $0 --check|--apply|--restore"
        ;;
esac

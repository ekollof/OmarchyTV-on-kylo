#!/bin/sh
# Temporary CEC first-opener TX+RX monitor (prepared 2026-12-13, not installed).
#
# Runs from the boot hook before stock Aurora: opens the raw ntkcec device
# (first opener, acquire proven 2026-11-12), then captures raw RX frames for
# one fixed 60 s window starting immediately at acquire - no SSH-dependent
# armed wait (the boot-6 failure). The owner sleeps and resumes the Deck
# inside the window. Exits early once both an Active Source (82) and an
# Inactive Source (9d) or Standby (36) frame are seen. Never calls quit or
# wait; SIGKILLs the module after the window. A self-terminating MCU feeder
# and an independent reaper bound even a killed shell. The hook's hard
# timeout (100 s) bounds the whole branch; stock exec follows regardless.
#
#   run-cec-monitor6.sh --boot   # start the MCU feeder during the boot test
#   run-cec-monitor6.sh          # manual rehearsal (no feeder)
set -u
D=/buffer/oa-cec-first6
LOG="$D/cec.log"
CTL="$D/control"
BOOT=0
[ "${1:-}" = "--boot" ] && BOOT=1
WINDOW=120            # 60 s capture, polled per 0.5 s
FEED_BEATS=85         # 170 s at 2 s beats outlives the 150 s hook timeout
REAPER_DELAY=140

# One-shot guard: if this boot dies before cleanup the next boot must not
# rerun the monitor even if the hook branch was not restored.
if [ -x "$D/run-cec-monitor6.sh" ]; then
    mv -f "$D/run-cec-monitor6.sh" "$D/run-cec-monitor6.sh.done" 2>/dev/null || true
fi

: >"$LOG"
echo "== cec-monitor6 $(date) boot=$BOOT ==" >>"$LOG"
cd "$D" || exit 1
rm -f "$CTL" /tmp/ntkcec /tmp/oa-wdt-stop
mknod /tmp/ntkcec c 229 0 2>/dev/null || true

ctl() {
    timeout -t 2 -s KILL "$D/oa-client" "$CTL" "$*" 2>&1 || true
}

FEED=
if [ "$BOOT" = 1 ] && [ -x "$D/oa-wdtfeed" ]; then
    "$D/oa-wdtfeed" --node /proc/nvtstbcipc --interval 2 --timeout 10 \
        --beats "$FEED_BEATS" --log "$D/wdt.log" --foreground </dev/null >>"$LOG" 2>&1 &
    FEED=$!
fi

"$D/openaurora" --modules "$D/modules" --config "$D/cec.conf" \
    --sock "$CTL" --log 3 >>"$LOG" 2>&1 &
PID=$!

# Independent reaper: survives a SIGKILL of this shell and kills only our
# openaurora (exact cmdline), so stock Aurora can open the raw device.
(
    sleep "$REAPER_DELAY"
    CMD=$(cat "/proc/$PID/cmdline" 2>/dev/null || true)
    case "$CMD" in
        *oa-cec-first6/openaurora*) kill -9 "$PID" 2>/dev/null ;;
    esac
    touch /tmp/oa-wdt-stop 2>/dev/null || true
) </dev/null >/dev/null 2>&1 &
REAPER=$!

cleanup() {
    kill -9 "$PID" 2>/dev/null || true
    i=0
    while [ -e "/proc/$PID" ] && [ $i -lt 20 ]; do
        sleep 0.1
        i=$((i+1))
    done
    [ -n "$FEED" ] && kill "$FEED" 2>/dev/null || true
    [ -n "$REAPER" ] && kill "$REAPER" 2>/dev/null || true
    rm -f /tmp/ntkcec /tmp/oa-wdt-stop
}
trap 'cleanup; exit 0' INT TERM EXIT

i=0
while [ $i -lt 80 ]; do
    [ -S "$CTL" ] && break
    sleep 0.1
    i=$((i+1))
done
OPEN=0
i=0
while [ $i -lt 100 ]; do
    S=$(ctl cec-state)
    echo "$S" >>"$LOG"
    case "$S" in *"open 1"*) OPEN=1; break ;; esac
    sleep 0.1
    i=$((i+1))
done
if [ "$OPEN" != 1 ]; then
    echo "monitor6: acquire did not complete" >>"$LOG"
    sync
    cleanup
    trap - INT TERM EXIT
    exit 0
fi

echo "monitor6 capture start $(date)" >>"$LOG"

# On-panel cues for the owner (fbtest paints both frames and flips;
# pre-stock plane visibility is best-effort - timing fallback is the
# fixed schedule below regardless of whether the cue is seen).
cue() {
    "$D/fbtest" /dev/fb1 "$D/mono_font_index.txt" "$D/mono_font.bin" 12 \
        "cue:$1" >/dev/null 2>&1 &
}
# Deck stays awake/mirroring for this attempt (owner-confirmed protocol):
# the cue only marks scan start; the owner does nothing on cue.
cue "SCAN START"
sleep 2

# TX phase (boot5-proven sequence): announce the TV, then poll/query the
# peer that ACKed in 2026-11 (LA4). RX logging runs throughout.
send_wait() {
    frame=$1
    delay=$2
    echo "send $frame: $(ctl cec-send "$frame")" >>"$LOG"
    sleep "$delay"
    echo "state after $frame: $(ctl cec-state)" >>"$LOG"
}
send_wait 0f84000000 1
# LA scan: poll every logical address; ACK = tx counter increments
# without a following 512. Query only the peers that ACK (max 3),
# since the peer set varies between boots (2026-11 LA4 ACKed,
# 2026-12-13 LA4 NACKed).
field() { echo "$1" | awk -v k="$2" '{for(i=1;i<=NF;i++) if($i==k) print $(i+1)}'; }
ACKED=""
for la in 0 1 2 3 4 5 6 7 8 9 10 11 12 13 14 15; do
    hex=$(printf "%02x" "$la")
    before=$(ctl cec-state)
    btx=$(field "$before" tx)
    ctl cec-send "$hex" >/dev/null 2>&1 || true
    sleep 0.4
    after=$(ctl cec-state)
    atx=$(field "$after" tx)
    aerr=$(field "$after" error)
    echo "poll la$la ($hex): tx $btx->$atx err $aerr" >>"$LOG"
    # LA15 is the broadcast address: it always ACKs and is not a peer.
    if [ "$la" != "0" ] && [ "$la" != "15" ] && [ "$aerr" = "0" ] && [ "$atx" != "$btx" ]; then
        ACKED="$ACKED $la"
    fi
done
echo "monitor6: acked LAs:$ACKED" >>"$LOG"
n=0
for la in $ACKED; do
    [ $n -ge 3 ] && break
    n=$((n+1))
    hi=$(printf "%02x" "$la")
    # directed frames from initiator 0: header byte is (0<<4)|la = la
    send_wait "${hi}83" 2
    send_wait "${hi}46" 2
    send_wait "${hi}8f" 2
done
i=0
while [ $i -lt $WINDOW ]; do
    S=$(ctl cec-state)
    case "$S" in *"rx 0"*) ;; *) echo "state: $S" >>"$LOG" ;; esac
    if grep -q "cec rx .* op 82" "$LOG" 2>/dev/null &&
       { grep -q "cec rx .* op 9d" "$LOG" 2>/dev/null ||
         grep -q "cec rx .* op 36" "$LOG" 2>/dev/null; }; then
        echo "monitor6: sleep+resume frames captured" >>"$LOG"
        break
    fi
    sleep 0.5
    i=$((i+1))
done
echo "monitor6 stop $(date)" >>"$LOG"
echo "final state: $(ctl cec-state)" >>"$LOG"
RXLINES=$(grep -c "cec rx" "$LOG" 2>/dev/null || true)
echo "monitor6: rx frame lines=$RXLINES" >>"$LOG"
sync

cleanup
trap - INT TERM EXIT
exit 0

#!/bin/sh
# oa-service-restart.sh <nambroker|dial|keepalive|wdtfeed>
#
# Restart one takeover sidecar daemon in place: stop the current
# instance and relaunch with the same arguments takeover-full.sh
# uses at boot. The modular core keeps running; clients reconnect
# transparently (NPC/BWL retries once, audio netlink is
# connectionless, keepalive is stateless between passes). This is
# the supported way to pick up broker/keepalive updates without a
# reboot. Logs append (unlike the boot-time truncation).
set -u

cd "$(dirname "$0")" || exit 1

find_pid() {
    for d in /proc/[0-9]*; do
        pid=${d#/proc/}
        [ "$pid" = "$$" ] && continue
        [ -r "$d/cmdline" ] || continue
        cmd=$(tr '\0' ' ' < "$d/cmdline" 2>/dev/null) || continue
        case "$cmd" in
            *"$1"*) echo "$pid"; return 0 ;;
        esac
    done
    return 1
}

stop_one() {
    pid=$(find_pid "$1") || return 0
    kill "$pid" 2>/dev/null
    i=0
    while [ $i -lt 25 ] && kill -0 "$pid" 2>/dev/null; do
        sleep 0.2
        i=$((i + 1))
    done
    kill -9 "$pid" 2>/dev/null
    echo "$2 stopped (pid $pid)"
}

case "${1:-}" in
  nambroker)
    stop_one 'oa-nambroker' nambroker
    rm -f /tmp/.NPC.COM.NVT.PRIVSERVER /tmp/.NPC.COM.NVT.PRIVSERVER.CB 2>/dev/null
    # shellcheck disable=SC2086
    nohup ./oa-nambroker \
        --bwl-path /tmp/.NPC.COM.NVT.PRIVSERVER ${OA_BWL_ARGS:-} \
        >> /buffer/oa-nambroker.log 2>&1 &
    echo $! > /buffer/oa-nambroker.pid
    sleep 1
    echo "nambroker=$!"
    ;;
  dial)
    stop_one 'oa-dial' dial
    # shellcheck disable=SC2086
    nohup ./oa-dial --sock /tmp/openaurora.sock ${OA_DIAL_ARGS:-} \
        >> /buffer/oa-dial.log 2>&1 &
    echo $! > /buffer/oa-dial.pid
    echo "dial=$!"
    ;;
  keepalive)
    stop_one 'oa-keepalive.sh' keepalive
    sleep 1
    nohup sh ./oa-keepalive.sh >> /buffer/oa-keepalive.log 2>&1 &
    echo $! > /buffer/oa-keepalive.pid
    echo "keepalive=$!"
    ;;
  wdtfeed)
    stop_one 'oa-wdtfeed' wdtfeed
    if [ -e /proc/nvtstbcipc ]; then
        ./oa-wdtfeed --node /proc/nvtstbcipc --interval 3 --timeout 10 \
            --stop /conf/oa_wdt_stop --log /buffer/tvhack-boot.log --daemon
        echo "wdtfeed restarted"
    else
        echo "wdtfeed not started: /proc/nvtstbcipc missing" >&2
        exit 1
    fi
    ;;
  *)
    echo "usage: $0 <nambroker|dial|keepalive|wdtfeed>" >&2
    exit 2
    ;;
esac

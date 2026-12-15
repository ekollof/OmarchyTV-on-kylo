#!/bin/sh
# Run from a deployed full-replacement bundle directory.
# start:   temporary takeover (stock stopped, watchdog disabled) under
#          oa-supervise, so reload-suite works. Restore reboots into
#          stock: run.sh has no appmgr respawn loop (it waits in
#          do_wait on its memory monitor), so a killed appmgr only
#          returns via a fresh boot (verified on-TV 2026-12-14).
# status:  module table and recent log.
# restore: ask the supervisor to exit; it re-arms the watchdog and execs stock.
# This script is intentionally not run by the build or tests.
set -eu
here=$(CDPATH= cd -- "$(dirname -- "$0")" && pwd)
cd "$here"

# Full-set takeover: kill every vendor/stock process except the explicit
# access/network keep list (owner: keep networking/wifi and telnet/ssh).
STOCK_NAMES="aurora.elf omi_worker com.nvt.appmgr privserver com.nvt.dialserver keepalive.sh bsa_server cidclient cidclient.sh load_ta.sh nand_tps_daemon"
KEEP_NAMES="init dropbear telnetd udhcpc wpa_supplicant wpa_cli"
ok_name() {
    for k in $KEEP_NAMES; do [ "$1" = "$k" ] && return 0; done
    return 1
}
pid_alive() {
    [ -n "${1:-}" ] && kill -0 "$1" 2>/dev/null &&
        [ -s "/proc/$1/cmdline" ]
}
stock_list() {
    for n in $STOCK_NAMES; do
        ok_name "$n" && continue
        for p in $(pidof "$n" 2>/dev/null || true); do
            pid_alive "$p" && echo "$n:$p"
        done
    done
    for d in /proc/[0-9]*; do
        [ -r "$d/cmdline" ] || continue
        pid=${d#/proc/}
        [ "$pid" = "$$" ] && continue
        cmd=$(tr '\0' ' ' < "$d/cmdline" 2>/dev/null || true)
        case "$cmd" in
            *takeover-full.sh*|*oa-keepalive*) continue ;;
            *'/run.sh'*|*'./run.sh'*|*'run_aurora.sh'*|*'keepalive.sh'*|\
            *'cidclient.sh'*|*'load_ta.sh'*)
                pid_alive "$pid" && echo "cmdline:$pid"
                ;;
        esac
    done
}

case "${1:-}" in
start)
    sha256sum -c manifest.sha256 >/dev/null
    ./openaurora --check --modules ./modules
    # Ship bundle UI artwork into /buffer/oa-parity-ui only when the config
    # actually points there; the native bundle uses ./ui directly (copying
    # 56 MB of wallpapers would needlessly consume /buffer flash space).
    if grep -q '^ui.dir[[:space:]]*=[[:space:]]*/buffer/oa-parity-ui' \
            ./openaurora.conf 2>/dev/null; then
        mkdir -p /buffer/oa-parity-ui
        cp ui/*.rgba /buffer/oa-parity-ui/ 2>/dev/null || true
    fi
    # Editable Lua widget data (the script itself is in ./lua and may be
    # overridden by ui.lua.script in openaurora.conf).
    mkdir -p /buffer/openaurora/lua-data
    # Snapshot the optical/SPDIF controls while stock is still running.
    if [ -x ./oa-alsactl ] && [ -r /vendor/etc/alsa.conf ]; then
        mkdir -p /buffer/oa-audio-before
        if ALSA_CONFIG_PATH=/vendor/etc/alsa.conf ./oa-alsactl --card 0 \
                save /buffer/oa-audio-before/card0.txt; then
            grep -E '^(nvt opu hw volume|main out source select|main out source connect|spdif bypass|hw out mute)[[:space:]]' \
                /buffer/oa-audio-before/card0.txt \
                > /buffer/oa-audio-before/optical.txt || true
            echo "audio snapshot: $(wc -l < /buffer/oa-audio-before/optical.txt) optical controls"
        fi
    fi
    # Full-set takeover (offline-prepared): stop every vendor/stock
    # process except the access/network keep list (init, SSHD/dropbear,
    # telnetd, udhcpc, wpa_supplicant if any). Kernel threads are never
    # touched. Our own replacement brokers/services start below.
    kill_stock() {
        sig=$1
        for n in $STOCK_NAMES; do
            ok_name "$n" && continue
            for p in $(pidof "$n" 2>/dev/null || true); do
                [ "$p" = "$$" ] && continue
                kill -"$sig" "$p" 2>/dev/null || true
            done
        done
        for d in /proc/[0-9]*; do
            [ -r "$d/cmdline" ] || continue
            pid=${d#/proc/}
            [ "$pid" = "$$" ] && continue
            cmd=$(tr '\0' ' ' < "$d/cmdline" 2>/dev/null || true)
            case "$cmd" in
                *takeover-full.sh*|*oa-keepalive*) continue ;;
                *'/run.sh'*|*'./run.sh'*|*'run_aurora.sh'*|*'keepalive.sh'*|\
                *'cidclient.sh'*|*'load_ta.sh'*)
                    kill -"$sig" "$pid" 2>/dev/null || true
                    ;;
            esac
        done
    }
    # Stop stock UI/browser first (free plane/OSD/dmabuf), then the
    # app manager and launcher, then every remaining vendor daemon.
    # Watchdog ownership: use our feeder when the MCU IPC node exists,
    # otherwise disable the stock-fed watchdog as before. Stock fallback
    # is never executed (oa-supervise --no-fallback).
    feeder=0
    rm -f /tmp/oa_wdt_stop
    if [ -x ./oa-wdtfeed ] && [ -e /proc/nvtstbcipc ]; then
        if ./oa-wdtfeed --node /proc/nvtstbcipc --interval 3 --timeout 10 \
                --stop /tmp/oa_wdt_stop --log /buffer/oa-wdtfeed.log --daemon; then
            feeder=1
            echo "watchdog feeder=own"
        else
            echo "WARNING: own watchdog feeder failed; disabling MCU watchdog" >&2
        fi
    fi
    if [ "$feeder" = 0 ]; then
        "${WDTCTL:-/buffer/wdtctl}" disable
    fi
    for p in $(pidof aurora.elf 2>/dev/null || true); do
        kill -TERM "$p" 2>/dev/null || true
    done
    for p in $(pidof omi_worker 2>/dev/null || true); do
        kill -TERM "$p" 2>/dev/null || true
    done
    sleep 2
    for p in $(pidof omi_worker 2>/dev/null || true); do
        kill -KILL "$p" 2>/dev/null || true
    done
    for p in $(pidof com.nvt.appmgr 2>/dev/null || true); do
        kill -TERM "$p" 2>/dev/null || true
    done
    sleep 2
    for p in $(pidof com.nvt.appmgr 2>/dev/null || true); do
        kill -KILL "$p" 2>/dev/null || true
    done
    # Full stock kill remainder: run.sh/run_aurora.sh, privserver,
    # dialserver, keepalive.sh, bsa_server, cidclient tree, load_ta,
    # nand_tps_daemon. Keep only networking/access daemons.
    kill_stock TERM
    sleep 2
    kill_stock KILL
    sleep 1
    kill_stock KILL
    sleep 1
    survivors=$(stock_list | tr '\n' ' ')
    if [ -n "$survivors" ]; then
        echo "WARNING: stock survivors after full kill: $survivors" >&2
    else
        echo "stock processes: none (kept: init, dropbear, telnetd, udhcpc, wifi)"
    fi
    # Drop inherited /dev/dri/card0 fds in surviving boot daemons
    # (load_ta/nand_tps_daemon/udhcpc inherited the boot shell's DRM
    # fd; the file description is the boot-time master, so it stays
    # master-alive after privserver dies and plat's SET_MASTER fails
    # EINVAL -> NIPC-client hang). The daemons never use those fds.
    if [ -x ./oa-closefd ]; then
        for pass in 1 2; do
            for d in /proc/[0-9]*/fd/*; do
                [ -e "$d" ] || continue
                pid=${d#/proc/}; pid=${pid%%/*}
                [ "$pid" != "$$" ] || continue
                if [ "$(readlink "$d" 2>/dev/null)" = "/dev/dri/card0" ]; then
                    fd=${d##*/}
                    ./oa-closefd "$pid" "$fd" 2>/dev/null || echo "WARNING: closefd pid $pid fd $fd failed" >&2
                fi
            done
        done
        left=0
        for d in /proc/[0-9]*/fd/*; do
            [ -e "$d" ] || continue
            [ "$(readlink "$d" 2>/dev/null)" = "/dev/dri/card0" ] && left=$((left+1))
        done
        echo "card0 inherited fds dropped (remaining: $left)"
    fi
    # Kernel framebuffer wipe: erase stale stock planes (fb0's
    # omi-era DirectFB frame, both fb1 pages, fb2) before our stack
    # starts, so a later FR2IP DisplayInit re-enabling a plane
    # cannot resurrect stock pixels. Guarded: skipped when the
    # kernel modules were not built into the bundle.
    if [ -f ./oa-peekpoke.ko ] && [ -x ./fbphys ]; then
        for fb in fb0 fb1 fb2; do
            set -- $(./fbphys /dev/$fb 2>/dev/null)
            if [ -n "${1:-}" ] && [ -n "${2:-}" ]; then
                if insmod ./oa-peekpoke.ko mode=3 amode=0 addr=0x$1 \
                        count=$(($2 / 4)) value=0 2>/dev/null; then
                    rmmod oa-peekpoke 2>/dev/null || true
                    echo "fb wipe $fb: 0x$1 ($2 bytes)"
                else
                    echo "WARNING: fb wipe $fb failed" >&2
                fi
            fi
        done
    else
        echo "fb wipe skipped (oa-peekpoke.ko/fbphys not in bundle)"
    fi
    # Belt-and-braces no-op: the boot-held master is actually dropped
    # by the oa-closefd sweep above (drvdata+0x2c is not dev->master,
    # so this module's mode=1 cannot clear a live master). Kept for
    # old bundles; harmless. Without the sweep, SET_MASTER fails
    # EINVAL and Hal_Video_DrmInit blocks in its NIPC handshake.
    if [ -f ./oa-drmmaster.ko ]; then
        if insmod ./oa-drmmaster.ko mode=1 2>/dev/null; then
            rmmod oa-drmmaster 2>/dev/null || true
            echo "drm master cleared"
        else
            echo "WARNING: drm master clear failed" >&2
        fi
    else
        echo "drm master clear skipped (oa-drmmaster.ko not in bundle)"
    fi
    # Kernel-side owners: oa-viu exposes VIU/DP connect-info control and
    # oa-dummap maps dumb GEM physical buffers / resolves GEM phys.
    # Optional: offline qemu takeover has no kernel insmod; guarded.
    for km in oa-viu.ko oa-dummap.ko; do
        if [ -f "./$km" ]; then
            if insmod "./$km" 2>/dev/null; then
                echo "loaded $km"
            else
                echo "WARNING: insmod $km failed (optional; userspace fallback)" >&2
            fi
        fi
    done
    # Own infrastructure: NAM + PRIVSERVER/BWL broker (appmgr and
    # privserver are dead, so the socket paths are free). Restore stops
    # the broker and reboots into stock.
    rm -f /tmp/.NPC.COM.NOVATEK.COMP.NAM /tmp/.NPC.COM.NOVATEK.COMP.NAM[0-9]* \
          /tmp/.NPC.COM.NVT.PRIVSERVER /tmp/.NPC.COM.NVT.PRIVSERVER.CB \
          /tmp/.NPC.COM.NVT.NPC.PQMGR 2>/dev/null || true
    if [ -x ./oa-nambroker ]; then
        # shellcheck disable=SC2086
        nohup ./oa-nambroker \
            --bwl-path /tmp/.NPC.COM.NVT.PRIVSERVER ${OA_BWL_ARGS:-} \
            > /buffer/oa-nambroker.log 2>&1 &
        echo $! > /buffer/oa-nambroker.pid
        sleep 1
        echo "nambroker=$(cat /buffer/oa-nambroker.pid 2>/dev/null)"
    fi
    # Own DIAL server (replaces vendor dialserver) and own access/privacy
    # keepalive daemon (replaces keepalive.sh; keeps SSH/telnet/DHCP/wifi).
    rm -f /buffer/oa-dial.pid /buffer/oa-keepalive.pid
    if [ -x ./oa-dial ]; then
        # shellcheck disable=SC2086
        nohup ./oa-dial --sock /tmp/openaurora.sock ${OA_DIAL_ARGS:-} \
            > /buffer/oa-dial.log 2>&1 &
        echo $! > /buffer/oa-dial.pid
        echo "dial=$(cat /buffer/oa-dial.pid 2>/dev/null)"
    else
        echo "WARNING: oa-dial missing" >&2
    fi
    if [ -f ./oa-keepalive.sh ]; then
        nohup sh ./oa-keepalive.sh > /buffer/oa-keepalive.log 2>&1 &
        echo $! > /buffer/oa-keepalive.pid
        echo "keepalive=$(cat /buffer/oa-keepalive.pid 2>/dev/null)"
    else
        echo "WARNING: oa-keepalive.sh missing" >&2
    fi
    rm -f /tmp/openaurora.alive /tmp/openaurora.ready \
          /tmp/openaurora.sock /tmp/oa-full.log
    # /conf/oa_safe is the boot-time kill switch: oa-supervise falls back to
    # stock whenever it exists. A deliberate runtime takeover overrides the
    # path with a nonexistent file; a fresh boot still honours the real gate.
    [ ! -e /tmp/oa-no-safe ] || { echo "refusing: /tmp/oa-no-safe exists" >&2; exit 2; }
    # 30s heartbeat: wallpaper blits/paints on the TV Mali can take
    # seconds; the 5s default false-trips during heavy paints.
    # --no-fallback: a failed takeover never execs stock aurora; when the
    # own watchdog feeder is active it stays armed via --wdt-keep.
    if [ "$feeder" = 1 ]; then
        sup_extra="--wdt-keep"
    else
        sup_extra=""
    fi
    nohup ./oa-supervise \
        --timeout-ms 30000 \
        --heartbeat /tmp/openaurora.alive --ready /tmp/openaurora.ready \
        --wdt /buffer/wdtctl --wdt-stop /tmp/oa_wdt_stop \
        --fail /tmp/oa-full-fail --enable /tmp/oa-full-enable \
        --safe /tmp/oa-no-safe --no-fallback $sup_extra \
        -- ./openaurora --modules ./modules --config ./openaurora.conf \
           --sock /tmp/openaurora.sock --log 3 > /buffer/oa-full.log 2>&1 &
    echo "supervisor=$!"
    sleep 8
    # Snapshot the Settings columns this run may change. Restore them before
    # quit so the stock app re-reads them on restart. The DB copy is a manual
    # recovery aid; it is not restored automatically.
    mkdir -p /buffer/oa-settings-before
    : > /buffer/oa-settings-before/values.txt
    for key in m_volume m_current_source m_cec_enabled; do
        value=$(./oa-client /tmp/openaurora.sock settings-get "$key" 2>/dev/null || true)
        case "$value" in
            ''|*[!0-9-]*) ;;
            *) echo "$key $value" >> /buffer/oa-settings-before/values.txt ;;
        esac
    done
    cp -f /conf/sqlite_db/settingsDB.db \
        /buffer/oa-settings-before/settingsDB.db 2>/dev/null || true
    echo "settings snapshot: $(wc -l < /buffer/oa-settings-before/values.txt) columns"
    ./oa-client /tmp/openaurora.sock list
    ./oa-client /tmp/openaurora.sock display-info \
        "status plat" "status ui_vendor" "status audio" "status source" \
        "status tuner" "status cec" panel-state audio-state tuner-state cec-state
    ;;
status)
    ./oa-client /tmp/openaurora.sock list || true
    echo "--- own services ---"
    for f in /buffer/oa-nambroker.pid /buffer/oa-dial.pid /buffer/oa-keepalive.pid; do
        [ -f "$f" ] || continue
        pid=$(cat "$f" 2>/dev/null || true)
        [ -n "$pid" ] || continue
        if kill -0 "$pid" 2>/dev/null; then
            echo "$(basename "$f" .pid)=$pid alive"
        else
            echo "$(basename "$f" .pid)=$pid dead"
        fi
    done
    [ -S /tmp/.NPC.COM.NVT.PRIVSERVER ] && echo "bwl socket=present" || echo "bwl socket=missing"
    echo "--- stock survivors ---"
    survivors=$(stock_list | tr '\n' ' ')
    [ -n "$survivors" ] && echo "$survivors" || echo "none"
    echo "--- modules ---"
    grep '^oa_' /proc/modules 2>/dev/null || true
    echo "--- log ---"
    tail -40 /buffer/oa-full.log 2>/dev/null || true
    ;;
reload-suite)
    ./oa-client /tmp/openaurora.sock reload-suite
    sleep 5
    ./oa-client /tmp/openaurora.sock list
    ;;
restore)
    # Stop our replacement services first (they own the NAM/BWL socket
    # paths and access maintenance), then let stock restore/reboot.
    for _tool in oa-dial oa-keepalive.sh; do
        _pid=$(pidof "$_tool" 2>/dev/null || true)
        [ -n "$_pid" ] || {
            case "$_tool" in
                oa-dial) _pid=$(cat /buffer/oa-dial.pid 2>/dev/null || true) ;;
                *) _pid=$(cat /buffer/oa-keepalive.pid 2>/dev/null || true) ;;
            esac
        }
        if [ -n "$_pid" ]; then
            kill $_pid 2>/dev/null || true
            sleep 1
            kill -KILL $_pid 2>/dev/null || true
        fi
    done
    rm -f /buffer/oa-dial.pid /buffer/oa-keepalive.pid
    if [ -f /tmp/oa_wdt_stop ] || [ -e /proc/nvtstbcipc ]; then
        echo vendor > /tmp/oa_wdt_stop
    fi
    # Stop our broker first (it owns the NAM/BWL socket paths), then
    # SIGKILL the frozen appmgr so init respawns it onto the now
    # free paths. A plain thaw would leave appmgr's listener on
    # the old unlinked inode with no path to reach it.
    _broker=$(pidof oa-nambroker 2>/dev/null || true)
    [ -n "$_broker" ] || _broker=$(cat /buffer/oa-nambroker.pid 2>/dev/null || true)
    if [ -n "$_broker" ]; then
        kill $_broker 2>/dev/null || true
        sleep 1
        kill -KILL $_broker 2>/dev/null || true
        rm -f /buffer/oa-nambroker.pid
    fi
    _appmgr_before=$(pidof com.nvt.appmgr 2>/dev/null || true)
    for p in $_appmgr_before; do
        kill -KILL "$p" 2>/dev/null || true
    done
    sleep 2
    _appmgr_after=$(pidof com.nvt.appmgr 2>/dev/null || true)
    if [ -n "$_appmgr_after" ] && [ "$_appmgr_after" != "$_appmgr_before" ]; then
        echo "appmgr respawned: $_appmgr_before -> $_appmgr_after"
    else
        echo "WARNING: appmgr did not respawn (before=$_appmgr_before after=$_appmgr_after)" >&2
        for p in $(pidof com.nvt.appmgr 2>/dev/null || true); do
            kill -CONT "$p" 2>/dev/null || true
        done
    fi
    if [ -s /buffer/oa-settings-before/values.txt ]; then
        while read -r key value; do
            if ./oa-client /tmp/openaurora.sock settings-set "$key" "$value"; then
                echo "settings restore $key=$value -> ok"
            else
                echo "settings restore $key=$value -> failed" >&2
            fi
        done < /buffer/oa-settings-before/values.txt
    fi
    ./oa-client /tmp/openaurora.sock quit
    sleep 5
    if [ -x ./oa-alsactl ] && [ -s /buffer/oa-audio-before/optical.txt ] &&
       [ -r /vendor/etc/alsa.conf ]; then
        if ALSA_CONFIG_PATH=/vendor/etc/alsa.conf ./oa-alsactl --card 0 \
                restore /buffer/oa-audio-before/optical.txt; then
            echo "optical control restore -> ok"
        else
            echo "optical control restore -> failed" >&2
        fi
        # Any nonzero OPU hardware attenuation (observed 0 12000 12000)
        # silences the optical soundbar. Healthy playback uses 0 0 0.
        if ALSA_CONFIG_PATH=/vendor/etc/alsa.conf ./oa-alsactl --card 0 \
                setv "nvt opu hw volume" 0 0 0; then
            echo "opu volume restore -> ok"
        else
            echo "opu volume restore -> failed" >&2
        fi
        ALSA_CONFIG_PATH=/vendor/etc/alsa.conf ./oa-alsactl --card 0 \
            get "nvt opu hw volume" || true
    fi
    echo "verify stock:"
    ps -eo pid,ppid,args | grep -E '[a]urora.elf|[o]penaurora|[o]a-supervise' || true
    # appmgr does not respawn (run.sh waits in do_wait; no respawn
    # loop), and stock aurora feeding the MCU watchdog defeats a
    # wdtctl arm — reboot -f is the deterministic clean-stock path.
    echo "rebooting into stock..."
    sync
    reboot -f || echo "WARNING: reboot -f failed (offline/qemu env?)" >&2
    ;;
*)
    echo "usage: $0 start|status|reload-suite|restore" >&2
    exit 2
    ;;
esac

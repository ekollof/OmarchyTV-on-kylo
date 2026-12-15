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

case "${1:-}" in
start)
    sha256sum -c manifest.sha256 >/dev/null
    ./openaurora --check --modules ./modules
    # Ship bundle UI artwork (wallpapers/icons) into the engine asset dir.
    mkdir -p /buffer/oa-parity-ui
    cp ui/*.rgba /buffer/oa-parity-ui/ 2>/dev/null || true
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
    "${WDTCTL:-/buffer/wdtctl}" disable
    for p in $(pidof aurora.elf 2>/dev/null || true); do
        kill -TERM "$p" 2>/dev/null || true
    done
    # The vendor browser (omi_worker) composites prototype frames
    # into the shared display dmabuf and occludes our video plane;
    # kill it, then kill appmgr outright (not freeze): appmgr's
    # kernel-side source/FR2IP registrations (incl. omi's stale
    # FR2IP sub-input) only release when its fds close, and a
    # frozen appmgr keeps CloseFr2ip gated off. run.sh is killed
    # too so nothing respawns appmgr (it has no respawn loop; it
    # waits in do_wait). Restore reboots into stock regardless.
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
    for d in /proc/[0-9]*; do
        [ -r "$d/cmdline" ] || continue
        [ "${d#/proc/}" != "$$" ] || continue
        cmd=$(tr '\0' ' ' < "$d/cmdline" 2>/dev/null)
        case "$cmd" in
            *'./run.sh'*)
                kill -TERM "${d#/proc/}" 2>/dev/null || true
                ;;
        esac
    done
    sleep 1
    for d in /proc/[0-9]*; do
        [ -r "$d/cmdline" ] || continue
        [ "${d#/proc/}" != "$$" ] || continue
        cmd=$(tr '\0' ' ' < "$d/cmdline" 2>/dev/null)
        case "$cmd" in
            *'./run.sh'*)
                kill -KILL "${d#/proc/}" 2>/dev/null || true
                ;;
        esac
    done
    # Full-kill remainder: privserver (appmgr child; usually dies
    # with it, kill anyway), dialserver, keepalive and
    # run_aurora.sh are stock daemons whose kernel registrations
    # (source/FR2IP tables) gate our FR2IP close/reopen cycle and
    # ghost the previous owner's sub frame into DP clips. With
    # them dead the ghost clears (verified on-TV 2026-12-14).
    for p in $(pidof privserver 2>/dev/null || true) \
             $(pidof com.nvt.dialserver 2>/dev/null || true) \
             $(pidof keepalive.sh 2>/dev/null || true); do
        kill -TERM "$p" 2>/dev/null || true
    done
    sleep 1
    for p in $(pidof privserver 2>/dev/null || true) \
             $(pidof com.nvt.dialserver 2>/dev/null || true) \
             $(pidof keepalive.sh 2>/dev/null || true); do
        kill -KILL "$p" 2>/dev/null || true
    done
    for d in /proc/[0-9]*; do
        [ -r "$d/cmdline" ] || continue
        [ "${d#/proc/}" != "$$" ] || continue
        cmd=$(tr '\0' ' ' < "$d/cmdline" 2>/dev/null)
        case "$cmd" in
            *'run_aurora.sh'*)
                kill -TERM "${d#/proc/}" 2>/dev/null || true
                ;;
        esac
    done
    sleep 1
    for d in /proc/[0-9]*; do
        [ -r "$d/cmdline" ] || continue
        [ "${d#/proc/}" != "$$" ] || continue
        cmd=$(tr '\0' ' ' < "$d/cmdline" 2>/dev/null)
        case "$cmd" in
            *'run_aurora.sh'*)
                kill -KILL "${d#/proc/}" 2>/dev/null || true
                ;;
        esac
    done
    # Remaining stock daemons go too (owner: only us; libraries
    # may stay): telnetd (dropbear ssh is our access), the samba
    # cidclient helper tree, and Broadcom's bsa_server (BT dies
    # with it until a native BSA stack replaces libbsa's daemon;
    # BT was cold-start-only already). Still left alive on
    # purpose: init, udhcpc (busybox system DHCP), load_ta /
    # nand_tps_daemon (TA boundary, ~kernel), kernel threads.
    for p in $(pidof telnetd 2>/dev/null || true) \
             $(pidof bsa_server 2>/dev/null || true) \
             $(pidof cidclient 2>/dev/null || true) \
             $(pidof cidclient.sh 2>/dev/null || true); do
        kill -TERM "$p" 2>/dev/null || true
    done
    sleep 1
    for p in $(pidof telnetd 2>/dev/null || true) \
             $(pidof bsa_server 2>/dev/null || true) \
             $(pidof cidclient 2>/dev/null || true) \
             $(pidof cidclient.sh 2>/dev/null || true); do
        kill -KILL "$p" 2>/dev/null || true
    done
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
    # Take over appmgr's NAM sockets with our broker (appmgr is
    # dead, so the paths are free; unlinked path is rebound by
    # oa-nambroker). Restore kills the broker and reboots.
    rm -f /tmp/.NPC.COM.NOVATEK.COMP.NAM /tmp/.NPC.COM.NOVATEK.COMP.NAM[0-9]* 2>/dev/null || true
    if [ -x ./oa-nambroker ]; then
        nohup ./oa-nambroker > /buffer/oa-nambroker.log 2>&1 &
        echo $! > /buffer/oa-nambroker.pid
        sleep 1
        echo "nambroker=$(cat /buffer/oa-nambroker.pid 2>/dev/null)"
    fi
    rm -f /tmp/openaurora.alive /tmp/openaurora.ready \
          /tmp/openaurora.sock /tmp/oa-full.log
    # /conf/oa_safe is the boot-time kill switch: oa-supervise falls back to
    # stock whenever it exists. A deliberate runtime takeover overrides the
    # path with a nonexistent file; a fresh boot still honours the real gate.
    [ ! -e /tmp/oa-no-safe ] || { echo "refusing: /tmp/oa-no-safe exists" >&2; exit 2; }
    # 30s heartbeat: wallpaper blits/paints on the TV Mali can take
    # seconds; the 5s default false-trips during heavy paints.
    nohup ./oa-supervise \
        --timeout-ms 30000 \
        --heartbeat /tmp/openaurora.alive --ready /tmp/openaurora.ready \
        --wdt /buffer/wdtctl \
        --fallback /vendor/com.nvt.idtv/aurora.elf \
        --safe /tmp/oa-no-safe \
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
    ./oa-client /tmp/openaurora.sock list
    tail -40 /buffer/oa-full.log
    ;;
reload-suite)
    ./oa-client /tmp/openaurora.sock reload-suite
    sleep 5
    ./oa-client /tmp/openaurora.sock list
    ;;
restore)
    # Stop our broker first (it owns the NAM socket paths), then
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

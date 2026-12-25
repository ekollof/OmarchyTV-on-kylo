#!/bin/sh
# Run from a deployed full-replacement bundle directory.
# start:   temporary runtime takeover (stock stopped, own watchdog feeder
#          when the IPC node exists, /tmp gate files) under oa-supervise.
# boot:    cold-boot entry after run-aurora.sh prepared the gate and started
#          the own watchdog feeder; kills stock, starts own services and execs
#          oa-supervise --no-fallback --wdt-keep --gate GATE.
# status:  module table and recent log.
# restore: restart vendor-UI stock path (runtime: stops own services and
#          asks supervisor to exit; boot gate: touch oa_safe, reboot).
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
# Pids whose cmdline matches a stock-daemon pattern, via one grep
# over /proc/*/cmdline instead of a tr fork per pid (measured
# 0.89s -> 0.02s; the per-pid scan dominated the takeover kill
# sequence on every boot). Excludes this script and oa-keepalive
# (whose cmdline contains keepalive.sh). Deliberately no pid_alive
# gate: /proc/PID/cmdline reports size 0, so pid_alive's -s test
# never passes — stock_list's cmdline section has always been
# empty, while kill_stock (ungated) does the real cmdline kills.
cmdline_pids() {
    for _f in $(grep -l -e '/run.sh' -e 'run_aurora.sh' -e 'keepalive.sh' \
            -e 'cidclient.sh' -e 'load_ta.sh' \
            /proc/[0-9]*/cmdline 2>/dev/null); do
        _pid=${_f#/proc/}; _pid=${_pid%%/*}
        [ "$_pid" = "$$" ] && continue
        [ -r "$_f" ] || continue
        _cmd=$(tr '\0' ' ' < "$_f" 2>/dev/null || true)
        case "$_cmd" in
            *takeover-full.sh*|*oa-keepalive*) continue ;;
            "") continue ;;
            *) echo "$_pid" ;;
        esac
    done
}
stock_list() {
    for n in $STOCK_NAMES; do
        ok_name "$n" && continue
        for p in $(pidof "$n" 2>/dev/null || true); do
            pid_alive "$p" && echo "$n:$p"
        done
    done
    for pid in $(cmdline_pids || true); do
        pid_alive "$pid" && echo "cmdline:$pid"
    done
}

# Boot phase timing (monotonic /proc/uptime seconds) for the
# black-screen budget: kernel->first-paint was ~25s measured
# 2026-12-19, dominated by fixed sleeps below.
tlog() { echo "t=$(cut -d' ' -f1 /proc/uptime 2>/dev/null) $*"; }

# Poll until none of the named processes exist (max $1 deciseconds).
# Replaces fixed grace sleeps: on a cold boot there is often no
# stock process at all, and the old sleep 2+2+2+1+1 burned 8s of
# guaranteed black screen. TERM grace is still fully honored
# whenever a process is actually alive.
wait_pids_gone() {
    _max=$1; shift; _i=0
    while [ $_i -lt $_max ]; do
        _any=0
        for _n in "$@"; do
            pidof "$_n" >/dev/null 2>&1 && _any=1
        done
        [ "$_any" = 0 ] && return 0
        sleep 0.1; _i=$((_i + 1))
    done
}

# Poll until the stock survivor set is empty or stops changing
# (survivors ignoring TERM proceed straight to KILL). Max $1
# deciseconds.
wait_stock_quiet() {
    _max=$1; _prev=""; _i=0
    while [ $_i -lt $_max ]; do
        _cur=$(stock_list || true)
        if [ -z "$_cur" ] || [ "$_cur" = "$_prev" ]; then
            return 0
        fi
        _prev=$_cur
        sleep 0.1; _i=$((_i + 1))
    done
}

case "${1:-}" in
start|boot)
    boot_mode=0
    gate=/conf
    if [ "${1:-}" = boot ]; then
        boot_mode=1
        gate=${2:-/conf}
        trap 'echo reset > "$gate/oa_wdt_stop" 2>/dev/null || true' EXIT
    fi
    tlog "takeover: entry mode=${1:-} boot=$boot_mode"
    # Bundle integrity is verified at deploy time, not on start.
    # Boot mode: never let the preflight abort the takeover. Its
    # loader child can hang/crash on vendor-lib constructors at cold
    # boot (no privserver yet), which used to kill every boot before
    # the supervisor started; the supervisor + boot gate remain the
    # protection if a module is genuinely unloadable. Runtime start
    # stays strict (operator present).
    if [ "$boot_mode" = 1 ]; then
        timeout -t 120 ./openaurora --check --modules ./modules || \
            echo "WARNING: runtime preflight failed; continuing boot takeover" >&2
    else
        ./openaurora --check --modules ./modules
    fi
    tlog "takeover: preflight done"
    # Cover the panel while the replacement starts: the kernel keeps
    # scanning the last HDMI source on plane 55 after stock dies, and
    # the OSD layers stay transparent until our core paints fb1
    # (seconds of kill/wipe/load delays). Mute plane 55 now so the
    # panel is black instead of showing the source; mod_source
    # unhides it on HDMI lock, and the fb1 home covers it at EOS.
    # Exception: when the hook's oa-splash is alive it already
    # covers the panel on the main OSD plane, so the mute is
    # skipped (and the closefd sweep below must not drop its DRM
    # fd). ui_omarchy stops it at first paint.
    splash_pid=""
    if [ -r /tmp/oa-splash.pid ]; then
        _sp=$(cat /tmp/oa-splash.pid 2>/dev/null)
        case "$_sp" in
            ''|*[!0-9]*) _sp="" ;;
        esac
        if [ -n "$_sp" ] && kill -0 "$_sp" 2>/dev/null; then
            _sc=$(tr '\0' ' ' < "/proc/$_sp/cmdline" 2>/dev/null || true)
            case "$_sc" in
                *oa-splash*) splash_pid=$_sp ;;
            esac
        fi
    fi
    if [ -n "$splash_pid" ]; then
        tlog "takeover: splash pid=$splash_pid alive; plane mute skipped"
    elif [ -x ./oa-planemute ]; then
        ./oa-planemute 1 || echo "WARNING: early plane mute failed" >&2
    fi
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
        for pid in $(cmdline_pids || true); do
            kill -"$sig" "$pid" 2>/dev/null || true
        done
    }
    # Stop stock UI/browser first (free plane/OSD/dmabuf), then the
    # app manager and launcher, then every remaining vendor daemon.
    # Watchdog ownership: use our feeder when the MCU IPC node exists,
    # otherwise disable the stock-fed watchdog as before. Stock fallback
    # is never executed (oa-supervise --no-fallback).
    feeder=0
    if [ "$boot_mode" = 1 ]; then
        # run-aurora.sh already started the own feeder with --stop
        # "$gate/oa_wdt_stop"; never run a second feeder or disable the MCU
        # watchdog here.
        feeder=1
        echo "watchdog feeder=own (boot entry)"
    else
        rm -f /tmp/oa_wdt_stop
        if [ -x ./oa-wdtfeed ] && [ -e /proc/nvtstbcipc ]; then
            if ./oa-wdtfeed --node /proc/nvtstbcipc --interval 3 --timeout 30 \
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
    fi
    for p in $(pidof aurora.elf 2>/dev/null || true); do
        kill -TERM "$p" 2>/dev/null || true
    done
    for p in $(pidof omi_worker 2>/dev/null || true); do
        kill -TERM "$p" 2>/dev/null || true
    done
    wait_pids_gone 20 aurora.elf omi_worker
    for p in $(pidof omi_worker 2>/dev/null || true); do
        kill -KILL "$p" 2>/dev/null || true
    done
    for p in $(pidof com.nvt.appmgr 2>/dev/null || true); do
        kill -TERM "$p" 2>/dev/null || true
    done
    wait_pids_gone 20 com.nvt.appmgr
    for p in $(pidof com.nvt.appmgr 2>/dev/null || true); do
        kill -KILL "$p" 2>/dev/null || true
    done
    # Full stock kill remainder: run.sh/run_aurora.sh, privserver,
    # dialserver, keepalive.sh, bsa_server, cidclient tree, load_ta,
    # nand_tps_daemon. Keep only networking/access daemons.
    kill_stock TERM
    wait_stock_quiet 20
    kill_stock KILL
    wait_stock_quiet 10
    kill_stock KILL
    wait_stock_quiet 10
    survivors=$(stock_list | tr '\n' ' ')
    if [ -n "$survivors" ]; then
        echo "WARNING: stock survivors after full kill: $survivors" >&2
    else
        echo "stock processes: none (kept: init, dropbear, telnetd, udhcpc, wifi)"
    fi
    tlog "takeover: stock kill done"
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
                [ -n "$splash_pid" ] && [ "$pid" = "$splash_pid" ] && continue
                if [ "$(readlink "$d" 2>/dev/null)" = "/dev/dri/card0" ]; then
                    _sc=$(tr '\0' ' ' < "/proc/$pid/cmdline" 2>/dev/null || true)
                    case "$_sc" in *oa-splash*) continue ;; esac
                    fd=${d##*/}
                    ./oa-closefd "$pid" "$fd" 2>/dev/null || echo "WARNING: closefd pid $pid fd $fd failed" >&2
                fi
            done
        done
        left=0
        for d in /proc/[0-9]*/fd/*; do
            [ -e "$d" ] || continue
            pid=${d#/proc/}; pid=${pid%%/*}
            [ -n "$splash_pid" ] && [ "$pid" = "$splash_pid" ] && continue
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
    # Kernel poller state conversion (runtime-only by design; see
    # artifacts/reports/PQ-MPFW-WAITQUEUE-2026-12-19.md): retarget
    # vendor msleep pollers to interruptible sleep so loadavg
    # reflects runnable load. Non-fatal: any failure logs WARNING
    # and boot continues with stock sleep states.
    if [ -f ./oa-peekpoke.ko ]; then
        for s in pq-msleep-runtime-patch.sh pq-msleep-multi-patch.sh \
                 pq-msleep-batch2.sh pq-waitqueue-runtime-patch.sh \
                 stbc-drain-bound-patch.sh; do
            if [ -x "./$s" ]; then
                # Log to a persistent file too: takeover stdout is
                # discarded on the boot path, which hid a failed
                # STBC drain-patch apply on 2026-12-25.
                timeout -t 60 sh "./$s" --apply >>/buffer/patch-boot.log 2>&1 \
                    || echo "WARNING: $s failed (non-fatal)" >>/buffer/patch-boot.log 2>&1
            else
                echo "WARNING: $s missing (non-fatal)" >&2
            fi
        done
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
    # Kernel-side owners: oa-viu exposes VIU/DP connect-info control.
    # oa-dummap is deliberately NOT auto-loaded: loaded after the
    # fb-wipe probes above it wedged in MODULE_STATE_LOADING (oops in
    # oa_dummap_init -> kallsyms_lookup_name, rmmod then EBUSY until
    # reboot). It is optional (mod_display falls back to fbdev);
    # insmod it manually for dumb-GEM experiments.
    # Optional: offline qemu takeover has no kernel insmod; guarded.
    for km in oa-viu.ko; do
        if [ -f "./$km" ]; then
            if insmod "./$km" 2>/dev/null; then
                echo "loaded $km"
            else
                echo "WARNING: insmod $km failed (optional; userspace fallback)" >&2
            fi
        fi
    done
    # Wake the never-started _NerveMTask_ (its creator never wakes
    # it in native mode) so it settles into its interruptible wait
    # instead of the startup uninterruptible sleep. Non-fatal.
    if [ -x ./oa-viuctl ] && [ -e /dev/oa-viu ]; then
        for d in /proc/[0-9]*; do
            if [ "$(cat $d/comm 2>/dev/null)" = "_NerveMTask_" ]; then
                ./oa-viuctl call 20 "${d#/proc/}" 0 >/dev/null 2>&1 \
                    && echo "Nerve task woken (pid ${d#/proc/})" \
                    || echo "WARNING: Nerve wake failed (non-fatal)" >&2
                break
            fi
        done
    fi
    tlog "takeover: wipe+insmod done"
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
        # Poll for the broker socket instead of a fixed sleep 1
        # (bounded 2s; proceed regardless, later steps do not depend
        # on the broker being up yet).
        _i=0
        while [ ! -e /tmp/.NPC.COM.NVT.PRIVSERVER ] && [ $_i -lt 20 ]; do
            sleep 0.1; _i=$((_i + 1))
        done
        echo "nambroker=$(cat /buffer/oa-nambroker.pid 2>/dev/null)"
    fi
    # Own on-TV YouTube resolver (oa-yt serve): lists @dhh37 and
    # remuxes muxed MP4 to TS on localhost:8780 so Cinemarchy/dhh
    # playback needs no other host. Optional (bundle may omit it);
    # cache lives under /buffer/openaurora/yt-cache.
    rm -f /buffer/oa-yt.pid
    if [ -x ./oa-yt ]; then
        # Stock never brings lo up; oa-yt binds 127.0.0.1 only.
        ip link set lo up 2>/dev/null || true
        ip addr add 127.0.0.1/8 dev lo 2>/dev/null || true
        mkdir -p /buffer/openaurora/yt-cache
        OA_YT_CACHE=/buffer/openaurora/yt-cache nohup ./oa-yt serve \
            127.0.0.1:8780 > /buffer/oa-yt.log 2>&1 &
        echo $! > /buffer/oa-yt.pid
        echo "oa-yt=$(cat /buffer/oa-yt.pid 2>/dev/null)"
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
        # The boot hook may already have started our keepalive before this
        # script; reuse it instead of leaving a pidfile for a lock-rejected
        # second instance.
        # One grep over cmdline files instead of a tr fork per pid
        # (same class of scan as cmdline_pids; [h] avoids self-match).
        ka_pid=""
        for _f in $(grep -l 'oa-keepalive.s[h]' /proc/[0-9]*/cmdline 2>/dev/null); do
            pid=${_f#/proc/}; pid=${pid%%/*}
            [ "$pid" = "$$" ] && continue
            ka_pid=$pid; break
        done
        if [ -z "$ka_pid" ]; then
            nohup sh ./oa-keepalive.sh > /buffer/oa-keepalive.log 2>&1 &
            ka_pid=$!
        fi
        echo "$ka_pid" > /buffer/oa-keepalive.pid
        echo "keepalive=$ka_pid"
    else
        echo "WARNING: oa-keepalive.sh missing" >&2
    fi
    # On-TV MCP daemon (HTTP :8741, tools run locally on the set).
    if [ -x ./oa-mcpd ] && ! pidof oa-mcpd >/dev/null 2>&1; then
        ./oa-mcpd >/dev/null 2>&1 || echo "WARNING: oa-mcpd start failed" >&2
    fi
    rm -f /tmp/openaurora.alive /tmp/openaurora.ready \
          /tmp/openaurora.sock /tmp/oa-full.log
    # Append across boots (separator line below): the lost log carried
    # the only evidence of failed select attempts in earlier boots.
    # Bounded by the hook's tvhack-boot.log-style rotation: keep the
    # last ~4MB in oa-full.log, older boots in oa-full.prev.log.
    if [ -f /buffer/oa-full.log ] && [ "$(wc -c < /buffer/oa-full.log 2>/dev/null)" -gt 4000000 ]; then
        mv -f /buffer/oa-full.log /buffer/oa-full.prev.log 2>/dev/null || true
    fi
    echo "=== takeover-full ${1:-} $(date) ===" >> /buffer/oa-full.log 2>/dev/null || true
    if [ "$boot_mode" = 1 ]; then
        # Cold boot: the boot gate owns the attempt token and oa_safe remains
        # the kill switch for the next boot. A failed child stops the feeder
        # (oa_wdt_stop) and returns without ever exec'ing vendor stock.
        [ -e "$gate/oa_safe" ] && {
            echo "refusing: $gate/oa_safe is present at full-fleet boot" >&2
            exit 1
        }
        [ "$feeder" = 1 ] || {
            echo "refusing: full-fleet boot without watchdog feeder" >&2
            exit 1
        }
        # Cold boot uses the coldfull profile (plat.drm_init=1: nobody
        # else initializes DRM on a true cold boot); runtime keeps
        # openaurora.conf (vendor-initialized DRM preserved).
        boot_cfg=./openaurora.conf
        [ -r ./openaurora-coldfull.conf ] && boot_cfg=./openaurora-coldfull.conf
        # The boot splash intentionally stays alive through core
        # load; ui_omarchy stops it at first paint (splash_stop),
        # and the tool self-expires after 50s regardless.
        tlog "takeover: exec supervisor cfg=$boot_cfg"
        echo "supervisor=exec boot gate=$gate cfg=$boot_cfg"
        exec ./oa-supervise \
            --startup-ms 120000 --timeout-ms 30000 --stable-ms 30000 \
            --heartbeat /tmp/openaurora.alive --ready /tmp/openaurora.ready \
            --wdt /buffer/wdtctl --wdt-stop "$gate/oa_wdt_stop" \
            --gate "$gate" --fail /conf/oa_fail --enable /conf/oa_boot \
            --safe /conf/oa_safe --no-fallback --wdt-keep \
            -- ./openaurora --modules ./modules --config $boot_cfg \
               --sock /tmp/openaurora.sock --log 3 \
               >> /buffer/oa-full.log 2>&1
        exit 1
    fi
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
           --sock /tmp/openaurora.sock --log 3 >> /buffer/oa-full.log 2>&1 &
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
    for f in /buffer/oa-nambroker.pid /buffer/oa-dial.pid /buffer/oa-keepalive.pid /buffer/oa-yt.pid; do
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
    if [ -f /tmp/oa_wdt_stop ] || [ -f /conf/oa_wdt_stop ] || [ -e /proc/nvtstbcipc ]; then
        echo vendor > /tmp/oa_wdt_stop
        echo vendor > /conf/oa_wdt_stop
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
    _yt=$(pidof oa-yt 2>/dev/null || true)
    [ -n "$_yt" ] || _yt=$(cat /buffer/oa-yt.pid 2>/dev/null || true)
    if [ -n "$_yt" ]; then
        kill $_yt 2>/dev/null || true
        sleep 1
        kill -KILL $_yt 2>/dev/null || true
        rm -f /buffer/oa-yt.pid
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
    echo "usage: $0 start|boot [GATE]|status|reload-suite|restore" >&2
    exit 2
    ;;
esac

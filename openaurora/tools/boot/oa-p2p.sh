#!/bin/sh
# oa-p2p.sh start|stop — Wi-Fi P2P autonomous Group Owner for
# Miracast discovery (GNOME Network Displays and other P2P
# sources find sinks only via P2P, never via LAN/mDNS).
#
# Vendor stack, mirroring stock flow (p2p_supplicant.conf,
# p2papp_connected.sh "standalone_go"/"ap" roles):
#   /vendor/wpa_supplicant (2.6) on wlan0 + p2p0 secondary iface,
#   use_p2p_group_interface=1 -> p2p-wlan0-0 group interface,
#   autonomous GO (persistent, ch11) at 192.168.42.1,
#   /usr/sbin/udhcpd serving 192.168.42.20-254 to the source.
# WFD Device Information subelement is set via the vendor
# ctrl extension WFD_SUBELEM_SET (stored verbatim into the IE):
#   0006 | 0011 | 1c44 | 0032  (supplicant prepends subelem id;
#   sending the id too shifts the IE by one byte and breaks
#   strict parsers — verified via supplicant hexdump 2026-12-18)
#   len6, Primary Sink + session-available, port 7236,
#   max throughput 50 Mbit/s (Miracast spec Table 28/29).
#
# A background watcher records the first DHCP/ARP peer address
# to /tmp/oa-p2p.peer; oa-miracast's P2P client mode polls it.
set -u

ACTION=${1:-start}
WPA=/vendor/wpa_supplicant
CLI=/vendor/wpa_cli
CONF=/tmp/oa-p2p-supplicant.conf
UDHCPD_CONF=/tmp/oa-p2p-udhcpd.conf
LOG=/tmp/oa-p2p.log
READY=/tmp/oa-p2p.ready
PEER=/tmp/oa-p2p.peer
IFACEF=/tmp/oa-p2p.iface

log()
{
    echo "[oa-p2p] $*" >>"$LOG"
}

find_group_if()
{
    ip link 2>/dev/null | sed -n 's/^[0-9]*: \(p2p-[^:]*\):.*/\1/p' | head -1
}

do_start()
{
    # Clear any stale instance (previous session or manual test).
    # SIGKILL: a supplicant left from manual testing ignored our
    # earlier SIGTERM (2026-12-18) and squatted the ctrl socket.
    pkill -9 -f wpa_supplicant 2>/dev/null
    if [ -f /tmp/udhcpd-p2p.pid ]; then
        kill -9 "$(cat /tmp/udhcpd-p2p.pid)" 2>/dev/null
    fi
    pkill -9 -f udhcpd 2>/dev/null
    sleep 1
    rm -f "$READY" "$PEER" "$IFACEF"
    mkdir -p /var/run/wpa_supplicant
    ifconfig wlan0 up 2>/dev/null
    cat >"$CONF" <<'EOF'
ctrl_interface=/var/run/wpa_supplicant
update_config=0
device_name=TELEFUNKEN-TV
device_type=7-0050F204-1
config_methods=virtual_push_button physical_display keypad
p2p_listen_reg_class=81
p2p_listen_channel=11
p2p_oper_reg_class=81
p2p_oper_channel=11
p2p_go_intent=7
persistent_reconnect=1
EOF
    # NOTE: no wifi_display=1 conf key — this supplicant build
    # rejects it as unknown and exits; enable via ctrl SET below.
    setsid "$WPA" -i wlan0 -Dnl80211 -c "$CONF" \
        -N -ip2p0 -Dnl80211 -c "$CONF" \
        -puse_p2p_group_interface=1 >>"$LOG" 2>&1 &
    i=0
    while [ $i -lt 20 ]; do
        "$CLI" -i wlan0 ping >/dev/null 2>&1 && break
        i=$((i + 1))
        sleep 0.5
    done
    "$CLI" -i wlan0 set wifi_display 1 >/dev/null 2>&1
    # Full Device Information TLV (supplicant stores verbatim).
    "$CLI" -i wlan0 wfd_subelem_set 0 000600111c440032 >/dev/null 2>&1
    "$CLI" -i p2p0 wfd_subelem_set 0 000600111c440032 >/dev/null 2>&1
    # Autonomous GO. NOTE: freq= arg made group_add FAIL on this
    # driver (2026-12-18); the oper channel comes from the conf.
    "$CLI" -i wlan0 p2p_group_add persistent >/dev/null 2>&1
    GIF=""
    i=0
    while [ $i -lt 30 ]; do
        GIF=$(find_group_if)
        [ -n "$GIF" ] && break
        i=$((i + 1))
        sleep 0.5
    done
    if [ -z "$GIF" ]; then
        log "FAIL: group interface did not appear"
        return 1
    fi
    # A stale group iface from a previous supplicant must not
    # masquerade as success: the ctrl interface must answer.
    if ! "$CLI" -i wlan0 ping >/dev/null 2>&1; then
        log "FAIL: supplicant ctrl interface dead (group iface stale?)"
        return 1
    fi
    # Re-set after group formation so the update propagates to
    # the group BSS beacons regardless of enable ordering.
    "$CLI" -i "$GIF" set wifi_display 1 >/dev/null 2>&1
    "$CLI" -i "$GIF" wfd_subelem_set 0 000600111c440032 >/dev/null 2>&1
    ifconfig "$GIF" 192.168.42.1 up
    printf 'start 192.168.42.20\nend 192.168.42.254\ninterface %s\nlease_file /tmp/udhcpd-p2p.leases\npidfile /tmp/udhcpd-p2p.pid\noption subnet 255.255.255.0\noption lease 864000\n' "$GIF" >"$UDHCPD_CONF"
    : > /tmp/udhcpd-p2p.leases
    setsid /usr/sbin/udhcpd "$UDHCPD_CONF" >>"$LOG" 2>&1 &
    echo "$GIF" >"$IFACEF"
    : >"$READY"
    log "GO up iface=$GIF ip=192.168.42.1 ssid=DIRECT-* freq=2462"
    # Peer watcher: first DHCP lease (or ARP entry) on the group
    # interface is the connected source; oa-miracast polls PEER.
    (
        while [ -f "$READY" ]; do
            peer=$(awk 'NR>1 && $2 ~ /^192\.168\.42\./ {print $2; exit}' \
                /tmp/udhcpd-p2p.leases 2>/dev/null)
            if [ -z "$peer" ]; then
                peer=$(ip neigh show dev "$GIF" 2>/dev/null | awk 'NR==1 {print $1}')
            fi
            if [ -n "$peer" ] && [ "$peer" != "$(cat "$PEER" 2>/dev/null)" ]; then
                echo "$peer" >"$PEER"
                log "peer=$peer"
            fi
            sleep 2
        done
    ) &
}

do_stop()
{
    rm -f "$READY" "$PEER"
    # busybox pkill -x does not reliably match udhcpd here
    # (survived two stops, 2026-12-18): kill via its pidfile.
    if [ -f /tmp/udhcpd-p2p.pid ]; then
        kill -9 "$(cat /tmp/udhcpd-p2p.pid)" 2>/dev/null
    fi
    pkill -9 -f udhcpd 2>/dev/null
    sleep 1
    pkill -9 -f wpa_supplicant 2>/dev/null
    log "stopped"
}

case "$ACTION" in
start) do_start ;;
stop) do_stop ;;
*)
    echo "usage: oa-p2p.sh start|stop" >&2
    exit 2
    ;;
esac

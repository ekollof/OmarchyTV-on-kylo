#!/bin/sh
# oa-p2p.sh start|stop — Wi-Fi P2P discovery + group formation
# for Miracast sources (GNOME Network Displays and other P2P
# sources find sinks only via P2P, never via LAN/mDNS).
#
# Vendor stack, mirroring stock flow (p2p_supplicant.conf,
# libp2p): /vendor/wpa_supplicant (2.6) on the p2p0 device
# interface ONLY (dual wlan0+p2p0 mode drops negotiation
# frames addressed to the device MAC as "foreign address" on
# this MT76x2 driver build, 2026-12-18), use_p2p_group_interface,
# device listens/finds on ch11 with the WFD Device Information
# subelement set via the vendor ctrl extension WFD_SUBELEM_SET:
#   0006 | 0011 | 1c44 | 0032  (supplicant prepends subelem id;
#   sending the id too shifts the IE by one byte — verified
#   via supplicant hexdump 2026-12-18)
#   len6, Primary Sink + session-available, port 7236,
#   max throughput 50 Mbit/s (Miracast spec Table 28/29).
#
# Group formation is negotiation-based (autonomous GO with a
# random PSK strands joiners): a monitor loop answers
# P2P-GO-NEG-REQUEST / P2P-PROV-DISC-PBC-REQ events with
# `p2p_connect <addr> pbc`, which authorizes the peer's WPS
# method (without it the supplicant replies "Not ready for
# GO negotiation"). Intent 15 makes us GO when the peer's
# intent is lower (GND uses 7); if the peer wins GO we join
# as client instead. Either way a group watcher then wires
# IP addresses: GO side gets 192.168.42.1 + udhcpd, client
# side runs udhcpc; the peer address lands in /tmp/oa-p2p.peer
# for oa-miracast's P2P client mode.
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
MONPID=/tmp/oa-p2p-monitor.pid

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
    # Fresh log per supplicant instance: the acceptor polls it
    # for negotiation requests, and stale lines from a previous
    # instance would consume its dedup slot.
    : >"$LOG"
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
p2p_go_intent=15
persistent_reconnect=1
EOF
    # NOTE: no wifi_display=1 conf key — this supplicant build
    # rejects it as unknown and exits; enable via ctrl SET below.
    # p2p0-primary single-interface launch (see header).
    setsid "$WPA" -i p2p0 -Dnl80211 -c "$CONF" \
        -puse_p2p_group_interface=1 >>"$LOG" 2>&1 &
    i=0
    while [ $i -lt 20 ]; do
        "$CLI" -i p2p0 ping >/dev/null 2>&1 && break
        i=$((i + 1))
        sleep 0.5
    done
    "$CLI" -i p2p0 set wifi_display 1 >/dev/null 2>&1
    # Device Information subelement payload (len+body; the
    # supplicant prepends the subelement ID when encapsulating).
    "$CLI" -i p2p0 wfd_subelem_set 0 000600111c440032 >/dev/null 2>&1
    # Extended Capability (id 7): empty capability bitmap
    # (no UIBC/HDCP claims) — completeness for strict sources
    # that expect the subelement present in beacons/probes.
    "$CLI" -i p2p0 wfd_subelem_set 7 00020000 >/dev/null 2>&1
    # Find = listen bursts + active scans; GO negotiation is
    # only accepted while find is running on this interface.
    "$CLI" -i p2p0 p2p_find >/dev/null 2>&1
    : >"$READY"
    log "listening (find) on p2p0 device addr from ctrl status"

    # Group watcher: (a) polls the supplicant log for
    # GO-NEGOTIATION / PROV-DISC requests and answers them with
    # `p2p_connect <addr> pbc` — without that authorization
    # the supplicant replies "Not ready for GO negotiation"
    # (wps_method == WPS_NOT_READY). A `wpa_cli monitor`
    # process proved unreliable here (died silently), while
    # the events are already in our stdout log. (b) once a
    # group forms, wires IP addresses for the role negotiation
    # gave us, then records the peer.
    (
        GIF=""
        role=""
        last_acc=""
        empty_sta=0
        while [ -f "$READY" ]; do
            # Authorize the peer's WPS method once per address
            # per supplicant instance. (Re-issuing p2p_connect
            # for every retry makes the supplicant spawn doomed
            # parallel group creations: "Failed to create
            # interface p2p-p2p0-N" spam, 2026-12-18.)
            req=$(grep -a 'P2P-GO-NEG-REQUEST\|P2P-PROV-DISC-PBC-REQ' "$LOG" 2>/dev/null | tail -1)
            addr=$(echo "$req" | awk '{print $2}')
            case "$addr" in
            [0-9a-f][0-9a-f]:*:[0-9a-f][0-9a-f])
                if [ "$addr" != "$last_acc" ]; then
                    last_acc=$addr
                    log "accepting $addr: $req"
                    "$CLI" -i p2p0 p2p_connect "$addr" pbc >/dev/null 2>&1
                fi
                ;;
            esac
            if [ -z "$GIF" ]; then
                GIF=$(find_group_if)
            fi
            if [ -n "$GIF" ] && [ -z "$role" ]; then
                st=$("$CLI" -i "$GIF" status 2>/dev/null)
                case "$st" in
                *wpa_state=COMPLETED*|*wpa_state=ASSOCIATED*)
                    if echo "$st" | grep -q "mode=P2P GO"; then
                        role=go
                        ifconfig "$GIF" 192.168.42.1 up
                        printf 'start 192.168.42.20\nend 192.168.42.254\ninterface %s\nlease_file /tmp/udhcpd-p2p.leases\npidfile /tmp/udhcpd-p2p.pid\noption subnet 255.255.255.0\noption lease 864000\n' "$GIF" >"$UDHCPD_CONF"
                        : > /tmp/udhcpd-p2p.leases
                        setsid /usr/sbin/udhcpd "$UDHCPD_CONF" >>"$LOG" 2>&1 &
                        log "group GO iface=$GIF ip=192.168.42.1"
                    else
                        role=client
                        ifconfig "$GIF" up
                        setsid udhcpc -i "$GIF" -s /tmp/oa-p2p-udhcpc.sh \
                            >>"$LOG" 2>&1 &
                        log "group CLIENT iface=$GIF (udhcpc started)"
                    fi
                    echo "$GIF" >"$IFACEF"
                    ;;
                esac
            fi
            # Idle-group cleanup: a persistent GO group left
            # behind after the client disconnects blocks the
            # next GO negotiation ("Failed to create interface"
            # / failure responses). Remove it and re-arm the
            # acceptor (authorization is per-instance state).
            if [ -n "$GIF" ] && [ -n "$role" ]; then
                sta=$("$CLI" -i "$GIF" all_sta 2>/dev/null)
                if [ -z "$sta" ]; then
                    empty_sta=$((empty_sta + 1))
                else
                    empty_sta=0
                fi
                if [ "$empty_sta" -ge 3 ]; then
                    log "group $GIF idle, removing"
                    "$CLI" -i p2p0 p2p_group_remove "$GIF" >/dev/null 2>&1
                    GIF=""
                    role=""
                    last_acc=""
                    empty_sta=0
                    rm -f "$PEER"
                    # Back to find/listen for the next source:
                    # group removal leaves the supplicant IDLE
                    # (radio off-channel), invisible to GND.
                    "$CLI" -i p2p0 p2p_find >/dev/null 2>&1
                fi
            fi
            if [ -n "$role" ]; then
                peer=""
                if [ "$role" = go ]; then
                    # udhcpd leases file is BINARY (ipv4 bytes at a
                    # fixed offset in each lease record): scan the
                    # hex stream for the c0 a8 2a (192.168.42.)
                    # prefix instead of parsing text fields.
                    hex=$(od -An -tx1 /tmp/udhcpd-p2p.leases 2>/dev/null | tr -d ' \n')
                    case "$hex" in
                    *c0a82a*)
                        rest=${hex#*c0a82a}
                        hi=$(printf '%.2s' "$rest")
                        case "$hi" in
                        [0-9a-f][0-9a-f])
                            peer="192.168.42.$((0x$hi))"
                            ;;
                        esac
                        ;;
                    esac
                    [ -z "$peer" ] && peer=$(ip neigh show dev "$GIF" 2>/dev/null | awk 'NR==1 {print $1}')
                fi
                # client role: /tmp/oa-p2p-udhcpc.sh writes PEER.
                if [ -n "$peer" ] && [ "$peer" != "$(cat "$PEER" 2>/dev/null)" ]; then
                    echo "$peer" >"$PEER"
                    log "peer=$peer"
                fi
            fi
            sleep 2
        done
    ) &
}

# udhcpc script for the client role: take the lease and record
# the DHCP server (the GO, i.e. the RTSP source) as peer.
cat > /tmp/oa-p2p-udhcpc.sh <<'EOS'
#!/bin/sh
[ -n "$ip" ] && ifconfig "$interface" "$ip" netmask "$subnet" up
if [ -n "$serverid" ]; then
    echo "$serverid" > /tmp/oa-p2p.peer
    echo "[oa-p2p] client lease ip=$ip peer=$serverid" >> /tmp/oa-p2p.log
fi
EOS
chmod +x /tmp/oa-p2p-udhcpc.sh

do_stop()
{
    rm -f "$READY" "$PEER" "$MONPID"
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

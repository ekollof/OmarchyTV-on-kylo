#!/bin/sh
# oa-udhcpc.sh — our replacement for the stock busybox sample
# /usr/share/udhcpc/default.script, passed via udhcpc -s by
# oa-keepalive. Replicates the eth0 behaviour the stock script
# performed (address/netmask/broadcast via ifconfig, default route
# via $router, multicast route, /etc/resolv.conf, the
# /var/run/udhcpc-$interface.info record and the /nvtpipe/linkstat
# notifications the stock network setup consumes) so the cold-boot
# process list contains no stock scripts. The p2p/WiFi-Direct
# special cases of the stock script are dropped: oa-keepalive only
# runs udhcpc on eth0 and never reconfigures WiFi.

[ -z "$1" ] && echo "Error: should be called from udhcpc" && exit 1

RESOLV_CONF="/etc/resolv.conf"
RESOLV_CONF_V6="/var/run/resolv.conf.v6"
INFO_FILE="/var/run/udhcpc-$interface.info"

linkstat() {
    # Backgrounded like the stock script: the fifo may have no reader
    # (in native mode nobody reads it, and an unguarded echo blocks
    # in open() forever, orphaning one shell per bound/renew —
    # observed live 2026-12-23). Bound the write to 1s instead.
    if command -v timeout >/dev/null 2>&1; then
        timeout -t 1 sh -c 'echo "$1" > /nvtpipe/linkstat' _ "$1" >/dev/null 2>&1 &
    else
        { echo "$1" > /nvtpipe/linkstat & } >/dev/null 2>&1 &
    fi
}

case "$1" in
  renew|bound)
    [ -n "$broadcast" ] && BROADCAST="broadcast $broadcast"
    [ -n "$subnet" ] && NETMASK="netmask $subnet"
    /sbin/ifconfig $interface $ip $BROADCAST $NETMASK

    if [ -n "$router" ]; then
      while route del default gw 0.0.0.0 dev $interface 2>/dev/null; do
        :
      done
      for i in $router; do
        route add default gw $i dev $interface
      done
    fi

    route add -net 224.0.0.0 netmask 224.0.0.0 eth0 2>/dev/null

    echo -n > $RESOLV_CONF
    [ -n "$domain" ] && echo search $domain >> $RESOLV_CONF
    for i in $dns; do
      echo nameserver $i >> $RESOLV_CONF
    done
    if [ -f $RESOLV_CONF_V6 ]; then
      cat $RESOLV_CONF_V6 >> $RESOLV_CONF
    fi

    echo -n > $INFO_FILE
    [ -n "$ip" ] && echo IPADDR=$ip >> $INFO_FILE
    [ -n "$subnet" ] && echo NETMASK=$subnet >> $INFO_FILE
    [ -n "$broadcast" ] && echo BROADCAST=$broadcast >> $INFO_FILE
    [ -n "$router" ] && echo GATEWAY=$router >> $INFO_FILE
    [ -n "$serverid" ] && echo DHCPSID=$serverid >> $INFO_FILE
    [ -n "$domain" ] && echo DOMAIN="'$domain'" >> $INFO_FILE
    [ -n "$nisdomain" ] && echo NISDOMAIN="'$nisdomain'" >> $INFO_FILE
    if [ -n "$dns" ]; then
      printf 'DNS=' >> $INFO_FILE
      for i in $dns; do
        printf '%s,' "$i" >> $INFO_FILE
      done
      printf '\b \n' >> $INFO_FILE
    fi

    # Record lease expiry for oa-keepalive's renewal check:
    # busybox udhcpc -n exits after acquiring, so nothing renews
    # the lease afterwards unless keepalive re-requests it before
    # expiry (the kernel would keep the address, but the router
    # may reclaim the lease). Format: "<expiry-epoch> <lease-sec>".
    case "${lease:-}" in ''|*[!0-9]*) lease=86400 ;; esac
    now=$(date +%s 2>/dev/null || echo 0)
    [ "$now" -gt 0 ] && echo "$((now + lease)) $lease" \
        > "/var/run/udhcpc-$interface.expiry" 2>/dev/null

    if [ "$interface" = "eth0" ]; then
      linkstat 2
    fi
    ;;

  leasefail)
    if [ "$interface" = "eth0" ]; then
      linkstat 3
    fi
    ;;

  deconfig)
    # Stock script has this disabled; keep the no-op.
    ;;
esac

exit 0

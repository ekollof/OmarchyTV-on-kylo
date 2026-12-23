#!/bin/sh
# oa-keepalive — own access, network and privacy maintenance daemon.
#
# Replaces /conf/remotelf/keepalive.sh in the full takeover bundle. Keeps
# SSH (dropbear :22) and telnet (:2323) access, Ethernet/DHCP, the privacy
# hosts/iptables blocks and privacy settings; it never unloads or reconfigures
# the WiFi kernel driver/interface so an existing association and the BWL
# service in oa-nambroker stay usable. No vendor aurora/appmgr UI calls.
set -u

S=${OA_KEYS:-/conf/remotelf}
DB=${OA_DB:-/conf/sqlite_db/settingsDB.db}
LOCK=${OA_LOCK:-/tmp/tvh-keepalive.lock}
R=${OA_ROOT:-}
IFACE=${OA_NET_IFACE:-eth0}
SQLITE=${OA_SQLITE:-$R/conf/sqlite3}
[ -x "$SQLITE" ] || SQLITE=${OA_SQLITE_FALLBACK:-$R/buffer/sqlite3}
IPTABLES=${OA_IPTABLES:-$R/vendor/iptables}
BUSYBOX=${OA_BUSYBOX:-busybox}
DHCPCLIENT=${OA_DHCPCLIENT:-$R/buffer/openaurora/oa-dhcp}
NTPD=${OA_NTPD:-ntpd}
HWCLOCK=${OA_HWCLOCK:-hwclock}
DATE=${OA_DATE:-date}
IFCONFIG=${OA_IFCONFIG:-ifconfig}
ROUTE=${OA_ROUTE:-route}
INSMOD=${OA_INSMOD:-insmod}
ETHMOD=${OA_ETHMOD:-$R/vendor/modules/ntkethmac.ko}
WIFIPRE=${OA_WIFIPRE:-$R/vendor/modules/mtprealloc.ko}
WIFIMOD=${OA_WIFIMOD:-$R/vendor/modules/mt7662u_sta.ko}
ETHMAC=${OA_ETHMAC:-70:54:B4:FE:70:C6}
# Our self-built dropbear 2024.86 (static ARM; source in
# artifacts/workbench/dropbear-2024.86, hash-pinned in the bundle
# Makefile) lives in the bundle; /conf/remotelf holds only the
# hostkeys (same key material, fingerprint unchanged) and the
# fallback binary path for a bundle built before the move.
DROPBEAR=${OA_DROPBEAR:-$R/buffer/openaurora/dropbear}
[ -x "$DROPBEAR" ] || DROPBEAR=$S/dropbear
HK_RSA=$S/hostkey_rsa
HK_ED=$S/hostkey_ed25519
[ -r "$R/buffer/openaurora/hostkey_rsa" ] && HK_RSA=$R/buffer/openaurora/hostkey_rsa
[ -r "$R/buffer/openaurora/hostkey_ed25519" ] && HK_ED=$R/buffer/openaurora/hostkey_ed25519
TELNETD=${OA_TELNETD:-$R/buffer/openaurora/oa-telnetd}
OA_IDLE=${OA_IDLE:-$R/buffer/openaurora/oa-idle}
UDHCPC_SCRIPT=${OA_UDHCPC_SCRIPT:-$R/buffer/openaurora/oa-udhcpc.sh}
PIDOF=${OA_PIDOF:-pidof}
MOUNT=${OA_MOUNT:-mount}
PROC=${OA_PROC:-$R/proc}
SYS=${OA_SYS:-$R/sys}
ETC=${OA_ETC:-$R/etc}
TMP=${OA_TMP:-$R/tmp}
LOG=${OA_LOG_PREFIX:-oa-keepalive}

log() { echo "$LOG: $*"; }

listening() {
  # $1 = lowercase hex port (e.g. 0016/0913); check established TCP listeners.
  awk -v port=":$1" 'NR > 1 && $2 ~ (port "$") && $4 == "0A" { found=1 }
       END { exit !found }' "$PROC/net/tcp" "$PROC/net/tcp6" 2>/dev/null
}

# True only for a real oa-dhcp client process, not for a script
# mentioning udhcpc: the stock bound script shell lingers since
# boot (blocked on the linkstat fifo) with "udhcpc" in its
# cmdline, and a substring match would suppress lease
# requests/renewals forever.
dhcp_running() {
  for d in "$PROC"/[0-9]*; do
    [ -r "$d/cmdline" ] || continue
    cmd=$(tr '\000' ' ' < "$d/cmdline" 2>/dev/null)
    case "$cmd" in
      oa-dhcp\ *|oa-dhcp|*/oa-dhcp\ *|*/oa-dhcp) return 0 ;;
    esac
  done
  return 1
}

access_services() {
  umask 077
  mkdir -p "$TMP/tvh_root/.ssh" "$TMP/tvh_etc" "$R/dev/pts"
  chmod 700 "$TMP/tvh_root" "$TMP/tvh_root/.ssh" 2>/dev/null
  if [ -s "$S/authorized_keys" ]; then
    cmp -s "$S/authorized_keys" "$TMP/tvh_root/.ssh/authorized_keys" ||
      cp -f "$S/authorized_keys" "$TMP/tvh_root/.ssh/authorized_keys"
    chmod 600 "$TMP/tvh_root/.ssh/authorized_keys" 2>/dev/null
  fi
  if [ -r "$ETC/passwd" ] && ! grep -q '^root:.*:/tmp/tvh_root:' "$ETC/passwd"; then
    sed 's|^root:x:0:0:[^:]*:/bin:|root:x:0:0:Linux User,,,:/tmp/tvh_root:|' \
      "$ETC/passwd" > "$TMP/tvh_etc/passwd.new" &&
      mv "$TMP/tvh_etc/passwd.new" "$TMP/tvh_etc/passwd" &&
      "$MOUNT" --bind "$TMP/tvh_etc/passwd" "$ETC/passwd" &&
      log 'root home bind repaired'
  fi
  grep -q ' /dev/pts devpts ' "$PROC/mounts" 2>/dev/null ||
    "$MOUNT" -t devpts devpts "$R/dev/pts" 2>/dev/null
  if ! listening 0016; then
    "$DROPBEAR" -p 22 -P "$TMP/dropbear.pid" \
      -r "$HK_RSA" -r "$HK_ED" >/dev/null 2>&1 &
    log 'SSH listener restarted'
  fi
  # Replace any foreign telnetd (stock /vendor/run.sh launch) with
  # ours so the cold-boot process list has no stock daemons. The
  # stock binary is reached only when our bundle binary is missing.
  for p in $("$PIDOF" telnetd 2>/dev/null); do
    cmd=$(tr '\000' ' ' < "$PROC/$p/cmdline" 2>/dev/null)
    case "$cmd" in
      *oa-telnetd*) ;;
      *) kill "$p" 2>/dev/null; log "foreign telnetd $p stopped" ;;
    esac
  done
  if ! listening 0913; then
    td=$TELNETD
    [ -x "$td" ] || td=telnetd
    "$td" -l /bin/sh -p 2323 >/dev/null 2>&1 &
    log 'telnet listener restarted'
  fi
  getty_neutralize
}

# Stock busybox init respawns `cttyhack /bin/login` on the serial
# console. Both are busybox symlinks, so bind-mounting over either
# would cover /bin/busybox itself. Instead populate a copy of /bin
# (preserving the symlink farm), replace cttyhack with oa-idle, and
# bind-mount the copy over /bin atomically. Init then respawns our
# idle process; network access is unaffected. Runtime-only: a stock
# boot has no such mount and a normal getty.
getty_neutralize() {
  local stamp="$TMP/.oa-getty-bound" work="$TMP/oa-bin"
  [ -e "$stamp" ] && return 0
  grep -q " $R/bin " "$PROC/mounts" 2>/dev/null && { : > "$stamp"; return 0; }
  [ -x "$OA_IDLE" ] || return 0
  mkdir -p "$work" || return 0
  cp -a "$R/bin/." "$work/" 2>/dev/null || return 0
  rm -f "$work/cttyhack" || return 0
  cp "$OA_IDLE" "$work/cttyhack" || return 0
  chmod 755 "$work/cttyhack" || return 0
  if "$MOUNT" --bind "$work" "$R/bin" 2>/dev/null; then
    : > "$stamp"
    log 'console getty neutralized (oa-idle over /bin/cttyhack)'
  fi
}

privacy_blocks() {
  if [ -s "$S/hosts" ] && ! cmp -s "$S/hosts" "$ETC/hosts"; then
    "$MOUNT" --bind "$S/hosts" "$ETC/hosts" && log 'hosts block repaired'
  fi
  # Independent of no_force_net: the Samba TV ACR/CID block stays enforced.
  if [ -x "$IPTABLES" ]; then
    "$IPTABLES" -C OUTPUT -d 216.183.117.0/24 -j REJECT 2>/dev/null ||
      { "$IPTABLES" -I OUTPUT -d 216.183.117.0/24 -j REJECT && \
        log 'Samba block repaired'; }
  fi
}

privacy_settings() {
  [ -x "$SQLITE" ] && [ -f "$DB" ] || return 0
  values='m_privacy_advertising_enabled=0,m_privacy_personalized_advertisi=0,m_privacy_marketing_and_profilin=0,m_privacy_3p_data_share_for_adv_=0,m_privacy_marketing_rules_enable=0,m_samba_acr_enabled=0,m_do_not_track_enabled=1,m_logging_enabled=0,m_wake_on_settings=1'
  differs='m_privacy_advertising_enabled IS NOT 0 OR m_privacy_personalized_advertisi IS NOT 0 OR m_privacy_marketing_and_profilin IS NOT 0 OR m_privacy_3p_data_share_for_adv_ IS NOT 0 OR m_privacy_marketing_rules_enable IS NOT 0 OR m_samba_acr_enabled IS NOT 0 OR m_do_not_track_enabled IS NOT 1 OR m_logging_enabled IS NOT 0 OR m_wake_on_settings IS NOT 1'
  if [ ! -f "$R/conf/no_force_net" ]; then
    values="$values,m_privacy_internet_connection_en=1"
    differs="$differs OR m_privacy_internet_connection_en IS NOT 1"
  fi
  changed=$("$BUSYBOX" timeout -t 5 -s KILL "$SQLITE" -cmd '.timeout 1500' "$DB" \
    "UPDATE Settings SET $values WHERE $differs; SELECT changes();" 2>/dev/null)
  rc=$?
  if [ "$rc" != 0 ]; then
    log "privacy settings check failed ($rc); will retry"
  elif [ "$changed" != 0 ]; then
    log 'privacy/network/WoL settings repaired'
  fi
}

wifi_modules() {
  # Stock aurora insmods the MTK7662 WiFi driver pair (mtprealloc
  # exports RTMPQMemAddr for mt7662u_sta); the native cold boot never
  # runs that path and wlan0 never appears. Load both when the USB
  # dongle is present but the driver is not.
  [ -d "$SYS/class/net/wlan0" ] && return 0
  grep -q '^mt7662u_sta ' "$PROC/modules" 2>/dev/null && return 0
  if [ -f "$WIFIPRE" ] && [ -f "$WIFIMOD" ]; then
    grep -q '^mtprealloc ' "$PROC/modules" 2>/dev/null ||
      "$INSMOD" "$WIFIPRE" >/dev/null 2>&1
    log "loading wifi module $WIFIMOD"
    if "$INSMOD" "$WIFIMOD"; then
      log 'wifi module loaded'
    else
      log 'wifi module load failed'
    fi
  fi
}

network() {
  [ ! -f "$R/conf/no_force_net" ] || return 0
  wifi_modules
  if [ ! -d "$SYS/class/net/$IFACE" ]; then
    # Stock aurora loads ntkethmac via /vendor/script_network.sh; the full
    # native cold boot never runs that path, so eth0 may never appear.
    if grep -q '^ntkethmac ' "$PROC/modules" 2>/dev/null; then
      return 0
    fi
    if [ -f "$ETHMOD" ]; then
      log "loading ethernet module $ETHMOD"
      if "$INSMOD" "$ETHMOD"; then
        log 'ethernet module loaded'
      else
        log 'ethernet module load failed'
      fi
    fi
    return 0
  fi
  # Repair an invalid probed MAC (all-zero/all-ff when the MAC source was
  # not ready at probe time): DHCP will not lease to a broadcast MAC.
  mac=$(cat "$SYS/class/net/$IFACE/address" 2>/dev/null)
  case "$mac" in
    ""|ff:ff:ff:ff:ff:ff|00:00:00:00:00:00)
      log "$IFACE invalid MAC '$mac'; setting real MAC $ETHMAC"
      "$IFCONFIG" "$IFACE" down 2>/dev/null
      "$IFCONFIG" "$IFACE" hw ether "$ETHMAC" 2>/dev/null &&
        log "$IFACE MAC set to $ETHMAC"
      ;;
  esac
  flags=$(cat "$SYS/class/net/$IFACE/flags" 2>/dev/null)
  case "$flags" in
    ''|*[!0-9a-fA-Fx]*) ;;
    *)
      if [ "$((flags & 1))" = 0 ]; then
        "$IFCONFIG" "$IFACE" up && log "$IFACE brought up"
      fi
      ;;
  esac
  # Renew before expiry: oa-dhcp (invoked below) exits after
  # acquiring, and the kernel keeps the address past expiry, but
  # the router may reclaim the lease. Renew inside the last eighth
  # of the lease (min 5 min margin), or once when no expiry is
  # recorded yet (stock boot lease) so the lease becomes ours.
  expf="$R/var/run/udhcpc-$IFACE.expiry"
  exp=$(cut -d' ' -f1 "$expf" 2>/dev/null)
  lsec=$(cut -d' ' -f2 "$expf" 2>/dev/null)
  case "$lsec" in ''|*[!0-9]*) lsec=86400 ;; esac
  renew=0
  case "$exp" in
    ''|*[!0-9]*) renew=1 ;;
    *)
      now=$("$DATE" +%s 2>/dev/null || echo 0)
      margin=$((lsec / 8))
      [ "$margin" -lt 300 ] && margin=300
      case "$now" in ''|*[!0-9]*) now=0 ;; esac
      [ "$now" -gt 0 ] && [ "$now" -ge $((exp - margin)) ] && renew=1
      ;;
  esac
  # Wrong-address lease (cold-boot race: the stock udhcpc bound a
  # different address before our MAC repair): force re-request of
  # our address via oa-dhcp's init-reboot path.
  curip=$("$IFCONFIG" "$IFACE" 2>/dev/null | awk '/inet addr:/{sub(/.*inet addr:/,""); sub(/ .*/,""); print; exit}')
  [ "$curip" != "192.168.178.87" ] && renew=1
  if ! "$IFCONFIG" "$IFACE" 2>/dev/null | grep -q 'inet addr:' ||
     ! "$ROUTE" -n 2>/dev/null | awk '$1 == "0.0.0.0" && $8 == "'"$IFACE"'" { found=1 } END { exit !found }' ||
     [ "$renew" = 1 ]; then
    if ! dhcp_running; then
      [ "$renew" = 1 ] && log 'renewing DHCP lease before expiry'
      log 'requesting DHCP lease'
      script_arg=""
      [ -x "$UDHCPC_SCRIPT" ] && script_arg="-s $UDHCPC_SCRIPT"
      # shellcheck disable=SC2086 # script_arg is an optional -s FILE pair
      "$DHCPCLIENT" -i "$IFACE" -r 192.168.178.87 $script_arg
    fi
  fi
}

# Cold boot leaves the system clock at the RTC epoch (Thu 01 Jan
# 1970) because nothing loads the RTC or queries NTP in the native
# takeover. Once per boot: load RTC first (valid when the RTC kept
# time across a warm reboot), then busybox ntpd -q against the pool
# and the LAN router, then write the result back to the RTC.
#
# NTP runs unconditionally (not only for pre-2020 years): an RTC
# written under the other wall-clock convention (UTC vs local)
# loads as an epoch biased by exactly the zone offset, which the
# old year-only shortcut cemented via hwclock -w every boot
# (observed stable +1h under Europe/Amsterdam, 2026-12-19). The
# stamp is set only on NTP success, so the background loop retries
# while offline; the default-route check keeps the hook's --once
# pass from stalling on the ntpd timeout before the feeder starts.
time_sync() {
  local stamp="$TMP/.oa-timesynced"
  [ -e "$stamp" ] && return 0
  local y
  y=$("$DATE" +%Y 2>/dev/null) || return 0
  case "$y" in
    ''|*[!0-9]*) return 0 ;;
  esac
  if [ "$y" -lt 2020 ]; then
    "$HWCLOCK" -s >/dev/null 2>&1 || true
    y=$("$DATE" +%Y 2>/dev/null) || return 0
    case "$y" in
      ''|*[!0-9]*) return 0 ;;
    esac
  fi
  local ok=0
  if awk '$2 == "00000000" { found = 1 } END { exit !found }' \
       /proc/net/route 2>/dev/null; then
    "$BUSYBOX" timeout -t 25 -s KILL "$NTPD" -n -q \
      -p pool.ntp.org -p 0.pool.ntp.org -p 1.pool.ntp.org \
      -p fritz.box >/dev/null 2>&1 && ok=1
  fi
  y=$("$DATE" +%Y 2>/dev/null) || return 0
  case "$y" in
    ''|*[!0-9]*) return 0 ;;
  esac
  if [ "$y" -ge 2020 ]; then
    "$HWCLOCK" -w >/dev/null 2>&1 || true
    if [ "$ok" = 1 ]; then
      : > "$stamp"
      log 'system clock synchronized'
    fi
  fi
}

one_pass() {
  access_services
  privacy_blocks
  privacy_settings
  network
  time_sync
}

if [ "${1:-}" = --once ]; then
  one_pass
  exit 0
fi

# One maintenance loop even if the boot hook/UI restarts in the same boot.
if ! mkdir "$LOCK" 2>/dev/null; then
  sleep 1
  old=$(cat "$LOCK/pid" 2>/dev/null)
  case "$old" in ''|*[!0-9]*) old=0 ;; esac
  if [ "$old" -gt 1 ] && kill -0 "$old" 2>/dev/null &&
     tr '\000' ' ' < "$PROC/$old/cmdline" 2>/dev/null | grep -q 'oa-keepalive'; then
    exit 0
  fi
  rm -f "$LOCK/pid"
  rmdir "$LOCK" 2>/dev/null
  mkdir "$LOCK" 2>/dev/null || exit 0
fi
echo "$$" > "$LOCK/pid"
trap 'rm -f "$LOCK/pid"; rmdir "$LOCK" 2>/dev/null' EXIT
trap 'exit 0' INT TERM
log "started pid=$$"
n=0
while :; do
  access_services
  privacy_blocks
  [ "$n" = 0 ] && privacy_settings
  network
  time_sync
  n=$(((n + 1) % 12))
  sleep 5
done

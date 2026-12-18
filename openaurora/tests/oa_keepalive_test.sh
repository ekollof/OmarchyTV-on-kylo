#!/bin/sh
# Host-only sandbox test for oa-keepalive.sh (no real /proc, mount or network).
set -eu
script=${1:?usage: oa_keepalive_test.sh PATH/oa-keepalive.sh}
tmp=$(mktemp -d "${TMPDIR:-/tmp}/oa-keepalive-test.XXXXXX")
trap 'rm -rf "$tmp"' EXIT HUP INT TERM
root=$tmp/root
keys=$root/conf/remotelf
bin=$root/bin
mkdir -p "$root/conf" "$keys" "$root/etc" "$root/tmp" "$root/proc/net" \
         "$root/sys/class/net/eth0" "$root/dev/pts" "$root/vendor/modules" "$bin"
logf=$tmp/calls.log
: > "$logf"
printf 'root:x:0:0:root:/bin:/bin/sh\nuser:x:1:1:u:/home/user:/bin/sh\n' \
    > "$root/etc/passwd"
printf '127.0.0.1 localhost\n' > "$root/etc/hosts"
printf '127.0.0.1 localhost\n0.0.0.0 tracker.example\n' > "$keys/hosts"
printf 'ssh-ed25519 KEY\n' > "$keys/authorized_keys"
: > "$keys/hostkey_rsa"
: > "$keys/hostkey_ed25519"
: > "$root/conf/sqlite_db_marker"
mkdir -p "$root/conf/sqlite_db"
printf 'db' > "$root/conf/sqlite_db/settingsDB.db"
echo 2 > "$root/sys/class/net/eth0/flags"  # IFF_UP off (bit 0 clear)
printf '70:54:b4:fe:70:c6\n' > "$root/sys/class/net/eth0/address"
: > "$root/vendor/modules/ntkethmac.ko"
: > "$root/proc/mounts"

cat > "$bin/mount" <<EOF
#!/bin/sh
echo "mount \$*" >> "$logf"
exit 0
EOF
cat > "$bin/ifconfig" <<EOF
#!/bin/sh
echo "ifconfig \$*" >> "$logf"
if [ "\${1:-}" = eth0 ] && [ "\${2:-}" = "" ]; then
  if [ -f "$tmp/up" ]; then echo "eth0      Link encap:Ethernet  inet addr:192.168.178.87"; fi
fi
exit 0
EOF
cat > "$bin/route" <<EOF
#!/bin/sh
echo "route \$*" >> "$logf"
if [ -f "$tmp/up" ]; then
  echo "Kernel IP routing table"
  echo "Destination Gateway Genmask Flags Metric Ref Use Iface"
  echo "0.0.0.0 192.168.178.1 0.0.0.0 UG 0 0 0 eth0"
fi
EOF
cat > "$bin/busybox" <<EOF
#!/bin/sh
echo "busybox \$*" >> "$logf"
shift 5
exec "\$@"
EOF
cat > "$bin/sqlite3" <<EOF
#!/bin/sh
echo "sqlite \$*" >> "$logf"
echo 1
EOF
cat > "$bin/udhcpc" <<EOF
#!/bin/sh
echo "udhcpc \$*" >> "$logf"
touch "$tmp/up"
mkdir -p "$root/var/run"
echo "\$(( \$(date +%s) + 86400 )) 86400" > "$root/var/run/udhcpc-eth0.expiry"
EOF
cat > "$bin/iptables" <<EOF
#!/bin/sh
echo "iptables \$*" >> "$logf"
case "\${1:-}" in -C) exit 1 ;; *) exit 0 ;; esac
EOF
cat > "$keys/dropbear" <<EOF
#!/bin/sh
echo "dropbear \$*" >> "$logf"
EOF
cat > "$bin/telnetd" <<EOF
#!/bin/sh
echo "telnetd \$*" >> "$logf"
EOF
cat > "$bin/insmod" <<EOF
#!/bin/sh
echo "insmod \$*" >> "$logf"
mkdir -p "$root/sys/class/net/eth0"
echo 3 > "$root/sys/class/net/eth0/flags"
exit 0
EOF
chmod +x "$bin"/* "$keys/dropbear"

env OA_ROOT="$root" OA_KEYS="$keys" OA_DB="$root/conf/sqlite_db/settingsDB.db" \
    OA_SQLITE="$bin/sqlite3" OA_IPTABLES="$bin/iptables" \
    OA_BUSYBOX="$bin/busybox" OA_UDHCPC="$bin/udhcpc" \
    OA_IFCONFIG="$bin/ifconfig" OA_ROUTE="$bin/route" \
    OA_DROPBEAR="$keys/dropbear" OA_TELNETD="$bin/telnetd" \
    OA_MOUNT="$bin/mount" OA_PROC="$root/proc" OA_SYS="$root/sys" \
    OA_ETC="$root/etc" OA_TMP="$root/tmp" OA_LOCK="$tmp/lock" \
    OA_LOG_PREFIX=oa-keepalive \
    sh "$script" --once > "$tmp/pass1.log" 2>&1

grep -q "root home bind repaired" "$tmp/pass1.log"
test -f "$root/tmp/tvh_etc/passwd"
grep -q "^root:x:0:0:Linux User,,,:/tmp/tvh_root:" "$root/tmp/tvh_etc/passwd"
grep -q 'mount --bind' "$logf"
grep -q 'hosts block repaired' "$tmp/pass1.log"
grep -q 'Samba block repaired' "$tmp/pass1.log"
grep -q 'iptables -I OUTPUT -d 216.183.117.0/24 -j REJECT' "$logf"
grep -q 'sqlite.*m_samba_acr_enabled=0' "$logf"
grep -q 'privacy/network/WoL settings repaired' "$tmp/pass1.log"
grep -q 'ifconfig eth0 up' "$logf"
grep -q 'eth0 brought up' "$tmp/pass1.log"
grep -Eq 'busybox timeout -t 18 -s KILL .*udhcpc' "$logf"
grep -q 'requesting DHCP lease' "$tmp/pass1.log"
grep -q 'dropbear -p 22' "$logf"
grep -q 'telnetd -l /bin/sh -p 2323' "$logf"
grep -q 'SSH listener restarted' "$tmp/pass1.log"
grep -q 'telnet listener restarted' "$tmp/pass1.log"
# authorized_keys copied with 600 mode.
cmp -s "$keys/authorized_keys" "$root/tmp/tvh_root/.ssh/authorized_keys"
[ "$(stat -c %a "$root/tmp/tvh_root/.ssh/authorized_keys")" = 600 ]

# Second pass with listeners present and DHCP lease active: no respawn/DHCP.
cat > "$root/proc/net/tcp" <<'EOF'
  sl  local_address rem_address   st tx_queue rx_queue tr tm->when retrnsmt   uid  timeout inode
   0: 00000000:0016 00000000:0000 0A 00000000:00000000 00:00000000 00000000     0        0 1
   1: 00000000:0913 00000000:0000 0A 00000000:00000000 00:00000000 00000000     0        0 1
EOF
: > "$root/proc/net/tcp6"
: > "$logf"
env OA_ROOT="$root" OA_KEYS="$keys" OA_DB="$root/conf/sqlite_db/settingsDB.db" \
    OA_SQLITE="$bin/sqlite3" OA_IPTABLES="$bin/iptables" \
    OA_BUSYBOX="$bin/busybox" OA_UDHCPC="$bin/udhcpc" \
    OA_IFCONFIG="$bin/ifconfig" OA_ROUTE="$bin/route" \
    OA_DROPBEAR="$keys/dropbear" OA_TELNETD="$bin/telnetd" \
    OA_MOUNT="$bin/mount" OA_PROC="$root/proc" OA_SYS="$root/sys" \
    OA_ETC="$root/etc" OA_TMP="$root/tmp" OA_LOCK="$tmp/lock" \
    OA_LOG_PREFIX=oa-keepalive \
    sh "$script" --once > "$tmp/pass2.log" 2>&1
if grep -q 'dropbear\|telnetd' "$logf"; then
    echo "FAIL: listener respawned while ports 22/2323 were listening" >&2
    cat "$logf" >&2
    exit 1
fi
if grep -q 'udhcpc' "$logf"; then
    echo "FAIL: DHCP client started while lease/default route was active" >&2
    cat "$logf" >&2
    exit 1
fi
# Hosts block still differs because sandbox bind is a no-op; that's expected.

# Third pass with eth0 absent: load the stock ethernet module missing from
# the full native cold boot, then return for the next pass to use eth0.
rm -rf "$root/sys/class/net/eth0"
: > "$root/proc/modules"
: > "$logf"
env OA_ROOT="$root" OA_KEYS="$keys" OA_DB="$root/conf/sqlite_db/settingsDB.db" \
    OA_SQLITE="$bin/sqlite3" OA_IPTABLES="$bin/iptables" \
    OA_BUSYBOX="$bin/busybox" OA_UDHCPC="$bin/udhcpc" \
    OA_IFCONFIG="$bin/ifconfig" OA_ROUTE="$bin/route" \
    OA_INSMOD="$bin/insmod" OA_ETHMOD="$root/vendor/modules/ntkethmac.ko" \
    OA_DROPBEAR="$keys/dropbear" OA_TELNETD="$bin/telnetd" \
    OA_MOUNT="$bin/mount" OA_PROC="$root/proc" OA_SYS="$root/sys" \
    OA_ETC="$root/etc" OA_TMP="$root/tmp" OA_LOCK="$tmp/lock" \
    OA_LOG_PREFIX=oa-keepalive \
    sh "$script" --once > "$tmp/pass3.log" 2>&1
grep -q "insmod $root/vendor/modules/ntkethmac.ko" "$logf"
grep -q 'loading ethernet module' "$tmp/pass3.log"
grep -q 'ethernet module loaded' "$tmp/pass3.log"

# Fourth pass with eth0 still absent but ntkethmac already loaded: no insmod.
rm -rf "$root/sys/class/net/eth0"
printf 'ntkethmac 62518 0 - Live 0x7e9e5000\n' > "$root/proc/modules"
: > "$logf"
env OA_ROOT="$root" OA_KEYS="$keys" OA_DB="$root/conf/sqlite_db/settingsDB.db" \
    OA_SQLITE="$bin/sqlite3" OA_IPTABLES="$bin/iptables" \
    OA_BUSYBOX="$bin/busybox" OA_UDHCPC="$bin/udhcpc" \
    OA_IFCONFIG="$bin/ifconfig" OA_ROUTE="$bin/route" \
    OA_INSMOD="$bin/insmod" OA_ETHMOD="$root/vendor/modules/ntkethmac.ko" \
    OA_DROPBEAR="$keys/dropbear" OA_TELNETD="$bin/telnetd" \
    OA_MOUNT="$bin/mount" OA_PROC="$root/proc" OA_SYS="$root/sys" \
    OA_ETC="$root/etc" OA_TMP="$root/tmp" OA_LOCK="$tmp/lock" \
    OA_LOG_PREFIX=oa-keepalive \
    sh "$script" --once > "$tmp/pass4.log" 2>&1
if grep -q '^insmod ' "$logf"; then
    echo "FAIL: ethernet module insmod while ntkethmac already loaded" >&2
    cat "$logf" >&2
    exit 1
fi
# Fifth pass with an invalid probed MAC: repair to the real MAC.
mkdir -p "$root/sys/class/net/eth0"
echo 3 > "$root/sys/class/net/eth0/flags"
printf 'ff:ff:ff:ff:ff:ff\n' > "$root/sys/class/net/eth0/address"
: > "$logf"
env OA_ROOT="$root" OA_KEYS="$keys" OA_DB="$root/conf/sqlite_db/settingsDB.db" \
    OA_SQLITE="$bin/sqlite3" OA_IPTABLES="$bin/iptables" \
    OA_BUSYBOX="$bin/busybox" OA_UDHCPC="$bin/udhcpc" \
    OA_IFCONFIG="$bin/ifconfig" OA_ROUTE="$bin/route" \
    OA_INSMOD="$bin/insmod" OA_ETHMOD="$root/vendor/modules/ntkethmac.ko" \
    OA_DROPBEAR="$keys/dropbear" OA_TELNETD="$bin/telnetd" \
    OA_MOUNT="$bin/mount" OA_PROC="$root/proc" OA_SYS="$root/sys" \
    OA_ETC="$root/etc" OA_TMP="$root/tmp" OA_LOCK="$tmp/lock" \
    OA_LOG_PREFIX=oa-keepalive \
    sh "$script" --once > "$tmp/pass5.log" 2>&1
grep -q "invalid MAC 'ff:ff:ff:ff:ff:ff'" "$tmp/pass5.log"
grep -q 'ifconfig eth0 down' "$logf"
grep -q 'ifconfig eth0 hw ether 70:54:B4:FE:70:C6' "$logf"

# Sixth pass: foreign (stock) telnetd is stopped and the console getty
# respawn slot is neutralized with the oa-idle bind over a /bin copy.
cat > "$bin/oa-idle" <<EOF
#!/bin/sh
exit 0
EOF
cat > "$bin/pidof" <<EOF
#!/bin/sh
echo 4242
EOF
chmod +x "$bin/oa-idle" "$bin/pidof"
mkdir -p "$root/proc/4242"
printf 'telnetd\0-l\0/bin/sh\0-p\02323\0' > "$root/proc/4242/cmdline"
rm -f "$root/tmp/.oa-getty-bound"
: > "$logf"
env OA_ROOT="$root" OA_KEYS="$keys" OA_DB="$root/conf/sqlite_db/settingsDB.db" \
    OA_SQLITE="$bin/sqlite3" OA_IPTABLES="$bin/iptables" \
    OA_BUSYBOX="$bin/busybox" OA_UDHCPC="$bin/udhcpc" \
    OA_IFCONFIG="$bin/ifconfig" OA_ROUTE="$bin/route" \
    OA_DROPBEAR="$keys/dropbear" OA_TELNETD="$bin/telnetd" \
    OA_MOUNT="$bin/mount" OA_PROC="$root/proc" OA_SYS="$root/sys" \
    OA_ETC="$root/etc" OA_TMP="$root/tmp" OA_LOCK="$tmp/lock" \
    OA_IDLE="$bin/oa-idle" OA_PIDOF="$bin/pidof" \
    OA_LOG_PREFIX=oa-keepalive \
    sh "$script" --once > "$tmp/pass6.log" 2>&1
grep -q 'foreign telnetd 4242 stopped' "$tmp/pass6.log"
grep -q 'console getty neutralized' "$tmp/pass6.log"
grep -q "mount --bind $root/tmp/oa-bin $root/bin" "$logf"
test -f "$root/tmp/oa-bin/cttyhack"

# Seventh pass: recorded lease expiry in the past (address/route
# still configured) must trigger a renewal request, even though a
# lingering stock udhcpc script shell (blocked since boot) has
# "udhcpc" in its cmdline.
echo "1000000000 86400" > "$root/var/run/udhcpc-eth0.expiry"
mkdir -p "$root/proc/2742"
printf '/bin/sh\0/usr/share/udhcpc/default.script\0bound\0' > "$root/proc/2742/cmdline"
: > "$logf"
env OA_ROOT="$root" OA_KEYS="$keys" OA_DB="$root/conf/sqlite_db/settingsDB.db" \
    OA_SQLITE="$bin/sqlite3" OA_IPTABLES="$bin/iptables" \
    OA_BUSYBOX="$bin/busybox" OA_UDHCPC="$bin/udhcpc" \
    OA_IFCONFIG="$bin/ifconfig" OA_ROUTE="$bin/route" \
    OA_INSMOD="$bin/insmod" OA_ETHMOD="$root/vendor/modules/ntkethmac.ko" \
    OA_DROPBEAR="$keys/dropbear" OA_TELNETD="$bin/telnetd" \
    OA_MOUNT="$bin/mount" OA_PROC="$root/proc" OA_SYS="$root/sys" \
    OA_ETC="$root/etc" OA_TMP="$root/tmp" OA_LOCK="$tmp/lock" \
    OA_LOG_PREFIX=oa-keepalive \
    sh "$script" --once > "$tmp/pass7.log" 2>&1
grep -q 'renewing DHCP lease before expiry' "$tmp/pass7.log"
grep -q 'requesting DHCP lease' "$tmp/pass7.log"
grep -Eq 'udhcpc .* -i eth0|udhcpc \$' "$logf" || grep -q 'udhcpc' "$logf"

# Eighth pass: the stub refreshed expiry into the future, so no
# further renewal while the lease is comfortably valid.
: > "$logf"
env OA_ROOT="$root" OA_KEYS="$keys" OA_DB="$root/conf/sqlite_db/settingsDB.db" \
    OA_SQLITE="$bin/sqlite3" OA_IPTABLES="$bin/iptables" \
    OA_BUSYBOX="$bin/busybox" OA_UDHCPC="$bin/udhcpc" \
    OA_IFCONFIG="$bin/ifconfig" OA_ROUTE="$bin/route" \
    OA_INSMOD="$bin/insmod" OA_ETHMOD="$root/vendor/modules/ntkethmac.ko" \
    OA_DROPBEAR="$keys/dropbear" OA_TELNETD="$bin/telnetd" \
    OA_MOUNT="$bin/mount" OA_PROC="$root/proc" OA_SYS="$root/sys" \
    OA_ETC="$root/etc" OA_TMP="$root/tmp" OA_LOCK="$tmp/lock" \
    OA_LOG_PREFIX=oa-keepalive \
    sh "$script" --once > "$tmp/pass8.log" 2>&1
if grep -q 'udhcpc' "$logf"; then
    echo "FAIL: DHCP renewed while refreshed lease was still valid" >&2
    cat "$logf" >&2
    exit 1
fi
echo "ok oa-keepalive: access/network/privacy pass, listener/DHCP no-op, ethernet module load/no-op, invalid-MAC repair, stock telnetd/getty replacement, DHCP expiry renewal"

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
         "$root/sys/class/net/eth0" "$root/dev/pts" "$bin"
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
echo "ok oa-keepalive: access/network/privacy pass and listener/DHCP no-op"

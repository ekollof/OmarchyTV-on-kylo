# On-TV command-line tools: options (investigation only)

Status: current
Last verified: 2026-12-17
Evidence class: on-TV read-only queries + host toolchain probe.
No TV state changed.

Question (owner): can we get better CLI tools on the set, or
stick with the busybox defaults? Recommendation: keep
busybox for vendor scripting (never replace the vendor
binary) and add a small static-musl **toolbox** under
`/buffer/openaurora/toolbox` for the few debug tools that
are actually missing (strace, sqlite3, curl). Details:

## What the set has now

- Vendor `/bin/busybox` v1.29.3 (2019-02-22), **343
  applets**. Confirmed present: awk, sed, find, xargs,
  tar, unzip, gzip, md5sum/sha256sum/sha512sum, base64,
  cut/tr/sort/uniq, diff, od/**hexdump**, strings, less,
  vi, ed, ps, top, uptime, free, lsof, fuser, stat, time,
  timeout, watch, flock, nohup, setsid, mdev, syslogd,
  logread, hwclock, devmem, **gdbserver**, ip/ipaddr/
  iproute, ifconfig, route, netstat, arp, brctl, vconfig,
  udhcpc, arping, ether-wake, telnet, telnetd, nc, ping,
  traceroute, nslookup, ftpget, **wget** (help has no
  TLS/certificate options — treat as http-only), httpd,
  dnsd, tftpd.
- `/bin` is a 36 MB tmpfs bind-copy we already own:
  `oa-keepalive.sh getty_neutralize()` copies the vendor
  `/bin` (symlink farm) into `/tmp/oa-bin`, replaces
  `cttyhack` with `oa-idle`, and bind-mounts it over
  `/bin`. Currently 3.9 MB used / 32 MB free; rebuilt on
  each boot, volatile.
- PATH `/usr/sbin:/usr/bin:/sbin:/bin`; vendor `/usr/bin`
  is on the read-only rootfs.
- Free space: `/buffer` 65 MB, `/conf` 1.8 MB (useless for
  binaries), `/tmp` tmpfs 32 MB free.
- Our bundle (`/buffer/openaurora`, ~86 MB) holds
  glibc-ARM `oa-*` helpers (`oa-client`, `oa-mcpd`,
  `oa-mcpd` itself re-implements HTTP/JSON-RPC, etc.).
- Debugging primitives: `sys_ptrace` present in kallsyms,
  no Yama (`/proc/sys/kernel/yama` absent) → ptrace works
  as root; `gdbserver` applet present for attach;
  `/etc/ssl/ca-certificates.crt` exists.

### Missing (checked `command -v`)

curl, sqlite3, strace, tcpdump, jq, python3/python, perl,
git, vim, nano, tmux, screen, ssh/scp client, xxd,
unshare/nsenter, ss, getconf.

## Toolchain

`artifacts/workbench/arm-linux-musleabihf-cross` (GCC
11.2.1, 32-bit ARM hard-float musl). Host probe:
`-static -Os` builds a static-PIE ARM binary cleanly
(14 KB hello). Static musl means **zero libc coupling**
(no glibc 2.23 floor concerns, no `.so` deployment).
Indicative sizes: busybox 1.36 full ~1–1.5 MB; strace
~0.5–1 MB; sqlite3 CLI ~1.8 MB; curl sans TLS ~0.8 MB
(with TLS ~3 MB); jq ~0.4 MB; tcpdump (needs libpcap)
~1.5 MB; a static Python 3 is 30 MB+ — not worth it on a
set with 65 MB free.

## Options

1. **Keep vendor busybox as-is (recommended).** 343 applets
   already cover POSIX scripting, paging/editing (less,
   vi), hashing, hex dumps, process/network inspection,
   and gdbserver. Vendor init/run.sh scripts call
   `/bin/busybox` by path (and `/bin/ash` symlinks); never
   replace it. Also keep the `/bin` bind copy's symlink
   farm intact (getty respawn relies on `cttyhack`).
2. **Add a compact toolbox (recommended).** Put
   static-musl binaries in `/buffer/openaurora/toolbox/`
   (persistent, no vendor coupling, ~4–6 MB total) and
   expose by absolute path or PATH prepend in our hook /
   `oa-*` scripts (and optionally in `tv_exec`). Highest
   value for the debugging we keep hitting:
   - **strace** — the missing tool for HAL/V4L2/ALSA
     blocking questions (ptrace OK, no Yama). Could have
     cut many earlier on-TV bisects short.
   - **sqlite3 CLI** — inspect/edit settingsDB, launcher.db,
     EPG/PVR DBs on-device without copy-out/copy-in.
   - **curl** — previously missed when calling
     `oa-mcpd` `:8741` JSON-RPC from the TV itself; a
     no-TLS static curl is enough for localhost HTTP
     (also covers http-only gap if TLS build is added).
   - optional: **jq** (menu JSON), **tcpdump** (eth0
     captures; needs libpcap built first).
3. **Optional busybox upgrade as a separate binary**
   (`toolbox/busybox`, 1.36.1 static musl, never at
   `/bin/busybox`): newer awk, unshare/nsenter/setpriv,
   ssl_client, etc. Nice-to-have, not required for parity.
4. **Not worth it:** python3/perl (size), vim/nano (vi
   exists), git (no repo target on-TV), ssh client (we
   use the host's), tmux/screen, xxd (hexdump/od), ss
   (netstat+ip exist), unshare/nsenter (not needed).

## Placement notes

- Don't put tools in `/conf` (1.8 MB free) or vendor
  read-only dirs.
- `/bin` bind-copy additions survive until reboot only and
  would need a keepalive change; `/buffer/openaurora/
  toolbox` + explicit PATH is simpler and stock-boot-safe.
- If the bundle grows, refresh both manifests/install dirs
  as usual (existing deploy discipline).
- Investigation only: nothing was built, fetched or
  deployed; sizes are indicative and should be confirmed
  at build time with the musl 11.2.1 toolchain.

#!/bin/sh
# Copy files to/from the TV using the static ARM dropbear scp server installed
# at /buffer/bin/scp. Normal scp arguments are accepted.
#
#   tools/tvscp.sh local-file root@192.168.178.87:/tmp/
#   tools/tvscp.sh -r local-dir root@192.168.178.87:/buffer/stage/
#   tools/tvscp.sh root@192.168.178.87:/tmp/log ./log
#
# The TV rootfs is read-only and has no scp/sftp-server. A matching static ARM
# dropbear scp is local-only at artifacts/workbench/dropbear-2024.86/scp; see
# tools/README.md. The remote path is injected because /buffer/bin is not in
# the login PATH.
set -eu
ROOT=$(CDPATH= cd -- "$(dirname -- "$0")/.." && pwd)
TV_HOST=${TV_HOST:-192.168.178.87}
TV_KEY=${TV_KEY:-$HOME/.ssh/id_ed25519}

"$ROOT/tools/tvssh.sh" 'test -x /buffer/bin/scp' >/dev/null 2>&1 || {
    echo "tvscp: /buffer/bin/scp is missing on $TV_HOST" >&2
    echo "Upload the verified ARM dropbear scp there first; see tools/README.md." >&2
    exit 2
}

wrapper=$(mktemp "${TMPDIR:-/tmp}/oa-tvscp-ssh.XXXXXX")
trap 'rm -f "$wrapper"' EXIT HUP INT TERM
cat >"$wrapper" <<'EOF'
#!/bin/bash
set -e
args=("$@")
n=${#args[@]}
if [ "$n" -eq 0 ]; then
    exec /usr/bin/ssh -F /dev/null
fi
cmd=${args[$((n - 1))]}
args[$((n - 1))]="PATH=/buffer/bin:\$PATH; $cmd"
exec /usr/bin/ssh -F /dev/null "${args[@]}"
EOF
chmod 700 "$wrapper"

exec /usr/bin/scp -O -S "$wrapper" -i "$TV_KEY" \
    -o IdentitiesOnly=yes -o StrictHostKeyChecking=no \
    -o UserKnownHostsFile=/dev/null "$@"

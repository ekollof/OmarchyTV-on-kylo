#!/bin/sh
# deploy-netmode.sh — host-side delta deployment for the staged
# network-mode/suspend-contract update (see artifacts/reports/
# NETWORK-MODE-DESIGN-2026-12-23.md and the stage STAGE-README).
#
# Safety model:
#   * DRY RUN by default: prints every remote/local command, touches
#     nothing. --execute is required for any TV contact.
#   * Execute order: verify local stage manifest -> record TV hashes
#     (read-only) -> BACK UP the current TV files to this host
#     ($BACKUP_ROOT/<timestamp>/) and verify the backup against the
#     TV-reported hashes -> upload stage to a TV /tmp dir and verify
#     there in a SEPARATE connection -> install into /buffer/openaurora
#     -> update the TV manifest lines for replaced files -> full
#     sha256sum -c on the TV. No backgrounding anywhere (AGENTS rule:
#     never combine a stdin-streamed upload with asynchronous work).
#   * Core binary takes effect only at reboot; this script never
#     reboots unless --reboot is given. oa-mcpd restart only with
#     --restart-mcpd. mod_plat is file-replaced, never hot-reloaded.
#   * Rollback: --rollback DIR (a backup dir this script made)
#     re-installs those exact files the same verified way.
#
# Usage:
#   deploy-netmode.sh [--execute] [--stage DIR] [--reboot]
#                     [--restart-mcpd] [--backup-root DIR]
#   deploy-netmode.sh --rollback DIR [--execute] [--reboot]
#                     [--restart-mcpd]
# Env: TV_HOST (default 192.168.178.87), TV_KEY (~/.ssh/id_ed25519)
set -eu

TV_HOST=${TV_HOST:-192.168.178.87}
TV_KEY=${TV_KEY:-$HOME/.ssh/id_ed25519}
STAGE_DIR=${STAGE_DIR:-/tmp/opencode/netmode-stage}
BACKUP_ROOT=${BACKUP_ROOT:-$HOME/tv-backups}
REMOTE_DIR=/buffer/openaurora
EXECUTE=0
DO_REBOOT=0
RESTART_MCPD=0
ROLLBACK_DIR=

FILES="openaurora oa-mcpd modules/mod_power.so modules/mod_panel.so modules/mod_ui_omarchy.so modules/mod_app_launch.so modules/mod_plat.so"

usage() {
    echo "usage: $0 [--execute] [--stage DIR] [--rollback DIR] [--reboot] [--restart-mcpd] [--backup-root DIR]" >&2
    exit 2
}

while [ $# -gt 0 ]; do
    case "$1" in
        --execute) EXECUTE=1 ;;
        --reboot) DO_REBOOT=1 ;;
        --restart-mcpd) RESTART_MCPD=1 ;;
        --stage) shift; [ $# -gt 0 ] || usage; STAGE_DIR=$1 ;;
        --rollback) shift; [ $# -gt 0 ] || usage; ROLLBACK_DIR=$1 ;;
        --backup-root) shift; [ $# -gt 0 ] || usage; BACKUP_ROOT=$1 ;;
        -h|--help) usage ;;
        *) echo "unknown arg: $1" >&2; usage ;;
    esac
    shift
done

SRC_DIR=$STAGE_DIR
[ -n "$ROLLBACK_DIR" ] && SRC_DIR=$ROLLBACK_DIR
TS=$(date +%Y%m%d-%H%M%S)
BACKUP_DIR=$BACKUP_ROOT/netmode-$TS
TV_STAGE=/tmp/netmode-stage-$TS

SSH_OPTS="-F /dev/null -T -i $TV_KEY -o IdentitiesOnly=yes -o StrictHostKeyChecking=no -o UserKnownHostsFile=/dev/null -o ConnectTimeout=15 -o ControlMaster=no -o ControlPath=none"

note() { printf '%s\n' "$*"; }
run() {
    if [ "$EXECUTE" = 1 ]; then
        note "+ $*"
        "$@"
    else
        note "DRYRUN: $*"
    fi
}
ssh_tv() {
    # $1 = remote command string (single-quoted at call sites)
    if [ "$EXECUTE" = 1 ]; then
        note "+ ssh tv: $1"
        # Intentional word splitting of SSH_OPTS (fixed option set);
        # $1 is expanded client-side by design (all values constants).
        # shellcheck disable=SC2086,SC2029
        /usr/bin/ssh $SSH_OPTS "root@$TV_HOST" "$1"
    else
        note "DRYRUN: ssh tv: $1"
    fi
}
scp_to_tv() { # $1 local file, $2 remote path
    if [ "$EXECUTE" = 1 ]; then
        note "+ scp $1 -> tv:$2"
        # shellcheck disable=SC2086
        /usr/bin/scp -F /dev/null -i "$TV_KEY" -o IdentitiesOnly=yes \
            -o StrictHostKeyChecking=no -o UserKnownHostsFile=/dev/null \
            -o ConnectTimeout=15 -o ControlMaster=no -o ControlPath=none \
            "$1" "root@$TV_HOST:$2"
    else
        note "DRYRUN: scp $1 -> tv:$2"
    fi
}
scp_from_tv() { # $1 remote path, $2 local file
    if [ "$EXECUTE" = 1 ]; then
        mkdir -p "$(dirname "$2")"
        note "+ scp tv:$1 -> $2"
        # shellcheck disable=SC2086
        /usr/bin/scp -F /dev/null -i "$TV_KEY" -o IdentitiesOnly=yes \
            -o StrictHostKeyChecking=no -o UserKnownHostsFile=/dev/null \
            -o ConnectTimeout=15 -o ControlMaster=no -o ControlPath=none \
            "root@$TV_HOST:$1" "$2"
    else
        note "DRYRUN: scp tv:$1 -> $2"
    fi
}

# TV baseline hashes observed read-only 2026-12-23 (STAGE-README).
# A mismatch aborts before install unless the files were already
# replaced by an earlier run of this script (then backup hashes apply).
baseline_hash() {
    case "$1" in
        openaurora) echo b1eda5fad4a3f7c291c72be0e9a52ef51196fc5344a0000ded447e2b03e98c99 ;;
        oa-mcpd) echo d1fdfe195d7f45254a4ed9210210f14dadb86ac14d6d84b2635e755ce711ceba ;;
        modules/mod_power.so) echo b05b8a8ee163d259500934476602c8310b97e7d9d507663c62cd2bfc94a653a9 ;;
        modules/mod_panel.so) echo 237fecce0dc39f7d78db4a546ccc7f8a30c5565ef568f33772b1721911cd5371 ;;
        modules/mod_ui_omarchy.so) echo a9f1fe14ce8ad486e44dff1920b62fa72ed4287903b126674dcd372df804585c ;;
        modules/mod_app_launch.so) echo 82e95dbf8f6d3a75332380ed58c84d2a358ce7123a2beb6c6bba6c4e760f1d14 ;;
        modules/mod_plat.so) echo 5c46f897292360e29bfc41e1b71099ee9f26a69c6d0a250a561efcc148d1671d ;;
        *) echo "" ;;
    esac
}

verify_local_manifest() {
    note "== verify source manifest in $SRC_DIR"
    [ -f "$SRC_DIR/manifest.sha256" ] || { echo "missing $SRC_DIR/manifest.sha256" >&2; exit 1; }
    (cd "$SRC_DIR" && sha256sum -c manifest.sha256)
}

make_backup() {
    note "== backup current TV files to $BACKUP_DIR (deployment host)"
    [ "$EXECUTE" = 1 ] && mkdir -p "$BACKUP_DIR/modules"
    # Record TV-reported hashes first; the backup is verified against them.
    if [ "$EXECUTE" = 1 ]; then
        # Intentional splitting of $SSH_OPTS/$FILES (constants above).
        # shellcheck disable=SC2086,SC2029
        /usr/bin/ssh $SSH_OPTS "root@$TV_HOST" \
            "cd $REMOTE_DIR && sha256sum $FILES" > "$BACKUP_DIR/tv-hashes.txt"
    else
        note "DRYRUN: ssh tv: cd $REMOTE_DIR && sha256sum $FILES > $BACKUP_DIR/tv-hashes.txt"
    fi
    for f in $FILES; do
        scp_from_tv "$REMOTE_DIR/$f" "$BACKUP_DIR/$f"
    done
    scp_from_tv "$REMOTE_DIR/manifest.sha256" "$BACKUP_DIR/manifest.sha256.tv" || true
    scp_from_tv "$REMOTE_DIR/openaurora-coldfull.conf" "$BACKUP_DIR/openaurora-coldfull.conf.tv" || true
    if [ "$EXECUTE" = 1 ]; then
        # Intentional splitting of $FILES (fixed list above).
        # shellcheck disable=SC2086
        (cd "$BACKUP_DIR" && sha256sum $FILES > manifest.sha256)
        note "== verify backup against TV-reported hashes"
        (cd "$BACKUP_DIR" && sha256sum -c tv-hashes.txt)
        note "backup verified: $BACKUP_DIR"
    fi
}

check_baseline() {
    [ -n "$ROLLBACK_DIR" ] && return 0
    note "== check TV still matches the recorded baseline"
    if [ "$EXECUTE" = 1 ]; then
        for f in $FILES; do
            want=$(baseline_hash "$f")
            # shellcheck disable=SC2086,SC2029
            got=$(/usr/bin/ssh $SSH_OPTS "root@$TV_HOST" "sha256sum $REMOTE_DIR/$f" | cut -d' ' -f1)
            staged=$(cd "$SRC_DIR" && sha256sum "$f" | cut -d' ' -f1)
            if [ "$got" = "$want" ]; then
                note "ok baseline $f"
            elif [ "$got" = "$staged" ]; then
                note "ok already-staged $f (previous run)"
            else
                echo "ABORT: $f on TV is $got, neither baseline nor staged" >&2
                exit 1
            fi
        done
    else
        note "DRYRUN: per-file baseline hash comparison over ssh"
    fi
}

upload_and_install() {
    note "== upload $SRC_DIR to tv:$TV_STAGE and verify there (separate connection)"
    ssh_tv "mkdir -p $TV_STAGE/modules"
    for f in $FILES; do
        scp_to_tv "$SRC_DIR/$f" "$TV_STAGE/$f"
    done
    scp_to_tv "$SRC_DIR/manifest.sha256" "$TV_STAGE/manifest.sha256"
    ssh_tv "cd $TV_STAGE && sha256sum -c manifest.sha256"

    note "== install into $REMOTE_DIR (file replace only; no hot reload)"
    for f in $FILES; do
        ssh_tv "cp $TV_STAGE/$f $REMOTE_DIR/$f"
    done
    note "== update TV manifest lines for replaced files"
    for f in $FILES; do
        ssh_tv "cd $REMOTE_DIR && h=\$(sha256sum $f | cut -d' ' -f1) && awk -v f=$f -v h=\$h '\$2==f{print h\"  \"f;next}{print}' manifest.sha256 > manifest.new && mv manifest.new manifest.sha256"
    done
    note "== verify installed files on TV (full manifest)"
    ssh_tv "cd $REMOTE_DIR && sha256sum -c manifest.sha256"
    ssh_tv "rm -rf $TV_STAGE"
}

finish() {
    if [ "$RESTART_MCPD" = 1 ]; then
        note "== restart oa-mcpd from installed path"
        ssh_tv "kill \$(cat /buffer/oa-mcpd.pid 2>/dev/null) 2>/dev/null; sleep 1; $REMOTE_DIR/oa-mcpd >/dev/null 2>&1; echo restarted"
    fi
    if [ "$DO_REBOOT" = 1 ]; then
        note "== rebooting TV (--reboot); core change takes effect now"
        ssh_tv "reboot" || true
    else
        note "done. Core/module changes take effect at next reboot (cold boot proves them)."
        note "Then: verify gate=0 + native UI, set power.network_mode=1 in the TV-local conf, run the NETWORK-MODE-DESIGN test plan."
    fi
}

main() {
    if [ "$EXECUTE" = 1 ]; then
        note "EXECUTE mode — host $TV_HOST, source $SRC_DIR"
    else
        note "DRY RUN (default) — pass --execute to touch the TV. Source: $SRC_DIR"
    fi
    verify_local_manifest
    if [ -z "$ROLLBACK_DIR" ]; then
        check_baseline
        make_backup
    else
        note "== rollback requested: $ROLLBACK_DIR (no new backup taken)"
    fi
    upload_and_install
    finish
    if [ -z "$ROLLBACK_DIR" ]; then
        note "Rollback if needed: $0 --rollback $BACKUP_DIR --execute"
    fi
}

main

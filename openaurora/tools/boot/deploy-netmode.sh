#!/bin/sh
# deploy-netmode.sh — host-side DELTA deployment for the staged
# network-mode/suspend-contract update (see artifacts/reports/
# NETWORK-MODE-DESIGN-2026-12-23.md and the stage STAGE-README).
#
# Changed-only behaviour:
#   * Each candidate file's hash is compared against the TV. Only
#     files that DIFFER are backed up, uploaded, installed, and
#     manifest-updated — in both deploy and rollback directions.
#     Identical files are skipped and reported. If nothing differs,
#     the script exits 0 without touching the TV further.
#   * The backup therefore contains exactly the files this run
#     replaced (plus the TV manifest/conf copies for reference),
#     which is precisely what --rollback needs.
#
# Reboot policy: NEVER reboots unless --reboot is forced. Default
# end state is "installed on disk, effective at next reboot".
# --restart-oa relaunches the core via the supervise reload-suite
# path instead of a TV reboot; --restart-mcpd restarts oa-mcpd
# (skipped automatically when oa-mcpd did not change).
#
# Safety model:
#   * DRY RUN by default: prints every remote/local command, touches
#     nothing (TV hashes are then simulated from the embedded
#     baseline/staged constants below). --execute is required for
#     any TV contact.
#   * Execute order: verify local source manifest -> per-file
#     hash diff vs TV -> baseline sanity (deploy mode aborts on
#     unexpected drift) -> BACK UP the to-be-replaced TV files to
#     this host ($BACKUP_ROOT/<timestamp>/), verified against
#     TV-reported hashes -> upload changed files to a TV /tmp dir
#     with a subset manifest, verified there in a SEPARATE
#     connection -> install -> TV manifest line update for replaced
#     files -> full TV-side sha256sum -c. No backgrounding anywhere.
#   * mod_plat is file-replaced, never hot-reloaded.
#
# Usage:
#   deploy-netmode.sh [--execute] [--stage DIR] [--backup-root DIR]
#                     [--restart-oa] [--restart-mcpd] [--reboot]
#   deploy-netmode.sh --rollback DIR [--execute]
#                     [--restart-oa] [--restart-mcpd] [--reboot]
# Env: TV_HOST (default 192.168.178.87), TV_KEY (~/.ssh/id_ed25519)
set -eu

TV_HOST=${TV_HOST:-192.168.178.87}
TV_KEY=${TV_KEY:-$HOME/.ssh/id_ed25519}
STAGE_DIR=${STAGE_DIR:-/tmp/opencode/netmode-stage}
BACKUP_ROOT=${BACKUP_ROOT:-$HOME/tv-backups}
REMOTE_DIR=/buffer/openaurora
EXECUTE=0
DO_REBOOT=0
RESTART_OA=0
RESTART_MCPD=0
ROLLBACK_DIR=

FILES="openaurora oa-mcpd modules/mod_power.so modules/mod_panel.so modules/mod_ui_omarchy.so modules/mod_app_launch.so modules/mod_plat.so"

usage() {
    echo "usage: $0 [--execute] [--stage DIR] [--rollback DIR] [--backup-root DIR] [--restart-oa] [--restart-mcpd] [--reboot]" >&2
    exit 2
}

while [ $# -gt 0 ]; do
    case "$1" in
        --execute) EXECUTE=1 ;;
        --reboot) DO_REBOOT=1 ;;
        --restart-oa) RESTART_OA=1 ;;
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
MODE=deploy
if [ -n "$ROLLBACK_DIR" ]; then
    SRC_DIR=$ROLLBACK_DIR
    MODE=rollback
fi
TS=$(date +%Y%m%d-%H%M%S)
BACKUP_DIR=$BACKUP_ROOT/netmode-$TS
TV_STAGE=/tmp/netmode-stage-$TS
CHANGED=""

SSH_OPTS="-F /dev/null -T -i $TV_KEY -o IdentitiesOnly=yes -o StrictHostKeyChecking=no -o UserKnownHostsFile=/dev/null -o ConnectTimeout=15 -o ControlMaster=no -o ControlPath=none"

note() { printf '%s\n' "$*"; }

ssh_tv() { # $1 = remote command string (constants only, expanded client-side)
    if [ "$EXECUTE" = 1 ]; then
        note "+ ssh tv: $1"
        # shellcheck disable=SC2086,SC2029
        /usr/bin/ssh $SSH_OPTS "root@$TV_HOST" "$1"
    else
        note "DRYRUN: ssh tv: $1"
    fi
}
ssh_tv_capture() { # $1 = remote command; stdout captured (execute only)
    # shellcheck disable=SC2086,SC2029
    /usr/bin/ssh $SSH_OPTS "root@$TV_HOST" "$1"
}
# Transfers use ssh stdin/stdout streams: the TV's dropbear has no
# sftp-server and no scp binary. Each transfer is its own sequential
# connection (never backgrounded, never AND-chained with async work),
# and every hop is hash-verified afterwards in a separate connection.
scp_to_tv() { # $1 local file, $2 remote path
    if [ "$EXECUTE" = 1 ]; then
        note "+ ssh-stream $1 -> tv:$2"
        # shellcheck disable=SC2086,SC2029
        /usr/bin/ssh $SSH_OPTS "root@$TV_HOST" "cat > $2" < "$1"
    else
        note "DRYRUN: ssh-stream $1 -> tv:$2"
    fi
}
scp_from_tv() { # $1 remote path, $2 local file
    if [ "$EXECUTE" = 1 ]; then
        mkdir -p "$(dirname "$2")"
        note "+ ssh-stream tv:$1 -> $2"
        # shellcheck disable=SC2086,SC2029
        /usr/bin/ssh $SSH_OPTS "root@$TV_HOST" "cat $1" > "$2"
    else
        note "DRYRUN: ssh-stream tv:$1 -> $2"
    fi
}
in_list() { # $1 needle, $2 space list
    case " $2 " in *" $1 "*) return 0 ;; *) return 1 ;; esac
}

# Hash constants: TV baseline (observed read-only 2026-12-23) and the
# staged set. Used for the deploy baseline check and to simulate the
# diff in dry-run mode.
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
staged_hash() {
    case "$1" in
        openaurora) echo 8fbc6ec63e4af1da7086607397a1290238ea215bb6117809cdb4240f9a26ae56 ;;
        oa-mcpd) echo 93583bcded2dd1ea559835d5202bb23328344ab5d89169eb90b294084f26a283 ;;
        modules/mod_power.so) echo e512a1002705b9b5b2d1c52b705bf37ff692ab7fee6ff5086122f6bae766a3ab ;;
        modules/mod_panel.so) echo 1ffde38f6552928361a46dc877fefad7cf50396f6b2d32ff6893e9b35f8ee8c6 ;;
        modules/mod_ui_omarchy.so) echo 099151303e3fda8df8ec731e8b762425459f383e52f385f5ff899fff0f001e14 ;;
        modules/mod_app_launch.so) echo 73a5a00b3bc5615846384a231d436f01857f3ced673b37dbe6bc49b6854e7e82 ;;
        modules/mod_plat.so) echo 6e3fc0a46e77712f615906e10c62d2f4aa822c5bc57fe14e6fbbdf3054c8fa35 ;;
        *) echo "" ;;
    esac
}

verify_local_manifest() {
    note "== verify source manifest in $SRC_DIR"
    [ -f "$SRC_DIR/manifest.sha256" ] || { echo "missing $SRC_DIR/manifest.sha256" >&2; exit 1; }
    (cd "$SRC_DIR" && sha256sum -c manifest.sha256 >/dev/null && echo "manifest ok")
}

# Populate CHANGED with the files whose source hash differs from the TV.
compute_changed() {
    note "== diff source ($MODE: $SRC_DIR) against TV"
    CHANGED=""
    tv_hashes=
    if [ "$EXECUTE" = 1 ]; then
        # One connection for all hashes (dropbear throttles rapid connects).
        # shellcheck disable=SC2086,SC2029
        tv_hashes=$(/usr/bin/ssh $SSH_OPTS "root@$TV_HOST" "cd $REMOTE_DIR && sha256sum $FILES" 2>/dev/null)
    fi
    for f in $FILES; do
        [ -f "$SRC_DIR/$f" ] || continue
        src_hash=$(cd "$SRC_DIR" && sha256sum "$f" | cut -d' ' -f1)
        if [ "$EXECUTE" = 1 ]; then
            tv_hash=$(printf '%s\n' "$tv_hashes" | awk -v f="$f" '$2==f{print $1}')
            [ -n "$tv_hash" ] || { echo "ABORT: no TV hash for $f (connection failed?)" >&2; exit 1; }
        elif [ "$MODE" = deploy ]; then
            tv_hash=$(baseline_hash "$f")
        else
            tv_hash=$(staged_hash "$f")
        fi
        if [ "$tv_hash" = "$src_hash" ]; then
            note "skip (identical) $f"
            continue
        fi
        if [ "$MODE" = deploy ] && [ "$EXECUTE" = 1 ]; then
            want=$(baseline_hash "$f")
            # 646bf885… was the first staged mod_power (run4 install,
            # pre -pthread link fix) — a known intermediate, not drift.
            if [ "$tv_hash" != "$want" ] && \
               ! { [ "$f" = "modules/mod_power.so" ] && \
                   [ "$tv_hash" = "646bf885dbb57e6969403fdb30c3e570ba3d2dd8fed27103dafb62d65ad7575f" ]; }; then
                echo "ABORT: $f on TV is $tv_hash — neither baseline nor staged (drift?)" >&2
                exit 1
            fi
        fi
        note "deploy $f"
        CHANGED="$CHANGED $f"
    done
    # shellcheck disable=SC2086
    set -- $CHANGED
    CHANGED="$*"
    if [ -z "$CHANGED" ]; then
        note "nothing differs — no deployment needed, TV untouched"
        exit 0
    fi
    note "changed set: $CHANGED"
}

make_backup() {
    note "== backup to-be-replaced TV files to $BACKUP_DIR (deployment host)"
    [ "$EXECUTE" = 1 ] && mkdir -p "$BACKUP_DIR/modules"
    if [ "$EXECUTE" = 1 ]; then
        # shellcheck disable=SC2086,SC2029
        /usr/bin/ssh $SSH_OPTS "root@$TV_HOST" \
            "cd $REMOTE_DIR && sha256sum $CHANGED" > "$BACKUP_DIR/tv-hashes.txt"
    else
        note "DRYRUN: ssh tv: cd $REMOTE_DIR && sha256sum $CHANGED > $BACKUP_DIR/tv-hashes.txt"
    fi
    for f in $CHANGED; do
        scp_from_tv "$REMOTE_DIR/$f" "$BACKUP_DIR/$f"
    done
    scp_from_tv "$REMOTE_DIR/manifest.sha256" "$BACKUP_DIR/manifest.sha256.tv" || true
    scp_from_tv "$REMOTE_DIR/openaurora-coldfull.conf" "$BACKUP_DIR/openaurora-coldfull.conf.tv" || true
    if [ "$EXECUTE" = 1 ]; then
        # Intentional splitting of $CHANGED (computed above).
        # shellcheck disable=SC2086
        (cd "$BACKUP_DIR" && sha256sum $CHANGED > manifest.sha256)
        note "== verify backup against TV-reported hashes"
        (cd "$BACKUP_DIR" && sha256sum -c tv-hashes.txt >/dev/null && echo "backup verified: $BACKUP_DIR")
    fi
}

subset_manifest() {
    # Manifest in $SRC_DIR may list files not being deployed; the TV-side
    # stage gets a manifest filtered to $CHANGED only.
    mkdir -p "$BACKUP_ROOT"
    awk -v want=" $CHANGED " 'BEGIN{n=split(want,a," ");for(i in a)keep[a[i]]=1} ($2 in keep)' \
        "$SRC_DIR/manifest.sha256" > "$BACKUP_ROOT/.subset-manifest-$TS"
}

upload_and_install() {
    subset_manifest
    note "== upload changed files to tv:$TV_STAGE and verify there (separate connection)"
    ssh_tv "mkdir -p $TV_STAGE/modules"
    for f in $CHANGED; do
        scp_to_tv "$SRC_DIR/$f" "$TV_STAGE/$f"
    done
    scp_to_tv "$BACKUP_ROOT/.subset-manifest-$TS" "$TV_STAGE/manifest.sha256"
    ssh_tv "cd $TV_STAGE && sha256sum -c manifest.sha256"

    note "== install changed files into $REMOTE_DIR (file replace only)"
    for f in $CHANGED; do
        ssh_tv "cp $TV_STAGE/$f $REMOTE_DIR/$f"
    done
    # Streamed uploads land mode 600; executables must regain +x
    # (a 600 core fails exec with status 127 — seen live 2026-12-23).
    ssh_tv "chmod 755 $REMOTE_DIR/openaurora $REMOTE_DIR/oa-mcpd 2>/dev/null; chmod 644 $REMOTE_DIR/modules/mod_power.so $REMOTE_DIR/modules/mod_panel.so $REMOTE_DIR/modules/mod_ui_omarchy.so $REMOTE_DIR/modules/mod_app_launch.so $REMOTE_DIR/modules/mod_plat.so 2>/dev/null; true"
    note "== update TV manifest lines for replaced files"
    for f in $CHANGED; do
        ssh_tv "cd $REMOTE_DIR && h=\$(sha256sum $f | cut -d' ' -f1) && awk -v f=$f -v h=\$h '\$2==f{print h\"  \"f;next}{print}' manifest.sha256 > manifest.new && mv manifest.new manifest.sha256"
    done
    note "== verify installed files on TV (full manifest)"
    ssh_tv "cd $REMOTE_DIR && sha256sum -c manifest.sha256"
    ssh_tv "rm -rf $TV_STAGE"
    rm -f "$BACKUP_ROOT/.subset-manifest-$TS"
}

finish() {
    if [ "$RESTART_MCPD" = 1 ]; then
        if in_list "oa-mcpd" "$CHANGED"; then
            note "== restart oa-mcpd from installed path"
            ssh_tv "kill \$(cat /buffer/oa-mcpd.pid 2>/dev/null) 2>/dev/null; sleep 1; $REMOTE_DIR/oa-mcpd >/dev/null 2>&1; echo restarted"
        else
            note "skip oa-mcpd restart (file unchanged)"
        fi
    fi
    if [ "$RESTART_OA" = 1 ]; then
        note "== relaunch core via supervise reload-suite (no TV reboot)"
        ssh_tv "$REMOTE_DIR/oa-client /tmp/openaurora.sock 'reload-suite' || true"
    fi
    if [ "$DO_REBOOT" = 1 ]; then
        note "== rebooting TV (--reboot forced)"
        ssh_tv "reboot" || true
    else
        note "done. Changed files are installed on disk; the new core/modules take effect at next reboot unless --restart-oa was used."
        note "Then: verify gate=0 + native UI, set power.network_mode=1 in the TV-local conf, run the NETWORK-MODE-DESIGN test plan."
    fi
}

main() {
    if [ "$EXECUTE" = 1 ]; then
        note "EXECUTE mode — $MODE from $SRC_DIR to $TV_HOST"
    else
        note "DRY RUN (default) — pass --execute to touch the TV. $MODE source: $SRC_DIR"
    fi
    verify_local_manifest
    compute_changed
    if [ "$MODE" = deploy ]; then
        make_backup
    else
        note "rollback mode: no new backup taken"
    fi
    upload_and_install
    finish
    if [ "$MODE" = deploy ]; then
        note "Rollback if needed: $0 --rollback $BACKUP_DIR --execute"
    fi
}

main

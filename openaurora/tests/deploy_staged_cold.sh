#!/bin/sh
# Host-only tests for the staged cold-boot deployment script. OA_ROOT makes
# every /conf and /buffer access a temporary directory.
set -eu
root=$(CDPATH= cd -- "$(dirname -- "$0")/.." && pwd)
deploy=$root/tools/boot/deploy-staged-cold.sh
gen=$root/tools/boot/stage-profile.sh
hwgen=$root/tools/boot/stage-hw-profile.sh
tmp=$(mktemp -d "${TMPDIR:-/tmp}/oa-deploy.XXXXXX")
trap 'rm -rf "$tmp"' EXIT HUP INT TERM

setroot=$tmp/set
mkdir -p "$setroot/conf/remotelf" "$setroot/buffer/openaurora/modules"
: >"$setroot/conf/coredumpnoreset"
printf '#!/bin/sh\nexit 0\n' >"$setroot/conf/remotelf/aurora.elf"
chmod 700 "$setroot/conf/remotelf/aurora.elf"
printf '#!/bin/sh\nexit 0\n' >"$setroot/buffer/wdtctl"
chmod 755 "$setroot/buffer/wdtctl"
echo old >"$setroot/buffer/openaurora/old-marker"

bundle=$tmp/bundle
mkdir -p "$bundle/modules"
for f in openaurora oa-supervise oa-wdtfeed; do
    printf '#!/bin/sh\nexit 0\n' >"$bundle/$f"
    chmod 755 "$bundle/$f"
done
cp "$root/tools/boot/oa-boot-gate.sh" "$bundle/"
cp "$root/tools/boot/run-aurora.sh" "$bundle/"
cp "$root/tools/boot/aurora-boot-hook.sh" "$bundle/"
for s in 0 1 2 3 4 5; do
    sh "$gen" "$s" >"$bundle/openaurora-stage$s.conf"
done
for s in hw0 hw1 hw2 hw3 hw4; do
    sh "$hwgen" "$s" >"$bundle/openaurora-stage$s.conf"
done
: >"$bundle/modules/x"
(
    cd "$bundle"
    sha256sum openaurora oa-supervise oa-wdtfeed oa-boot-gate.sh run-aurora.sh \
        aurora-boot-hook.sh openaurora-stage*.conf modules/x >manifest.sha256
)
chmod 755 "$bundle/oa-boot-gate.sh" "$bundle/run-aurora.sh"

export OA_ROOT=$setroot

# Dry run prints the plan and changes nothing.
out=$(sh "$deploy" --bundle "$bundle" --stage 0)
printf '%s\n' "$out" | grep -q "would: cp -a"
test -f "$setroot/buffer/openaurora/old-marker"
test ! -e "$setroot/conf/oa_boot"
test ! -e "$setroot/conf/oa_stage"
echo "ok deploy: dry run changes nothing"

# Hardware-only stage is a valid bundle selection; dry run still changes nothing.
out=$(sh "$deploy" --bundle "$bundle" --stage hw2)
printf '%s\n' "$out" | grep -q "deploy: stage hw2"
test ! -e "$setroot/conf/oa_boot"
test ! -e "$setroot/conf/oa_stage"
echo "ok deploy: hardware-only stage dry run changes nothing"

# Full-fleet stage is valid and requires its own boot entry pieces.
cp -a "$bundle" "$tmp/full"
for f in takeover-full.sh oa-nambroker oa-dial oa-keepalive.sh; do
    printf '#!/bin/sh\nexit 0\n' >"$tmp/full/$f"
    chmod +x "$tmp/full/$f"
done
printf 'test=1\n' >"$tmp/full/openaurora.conf"
(
    cd "$tmp/full"
    sha256sum openaurora oa-supervise oa-wdtfeed oa-boot-gate.sh run-aurora.sh \
        aurora-boot-hook.sh openaurora-stage*.conf openaurora.conf modules/x \
        takeover-full.sh oa-nambroker oa-dial oa-keepalive.sh >manifest.sha256
)
out=$(sh "$deploy" --bundle "$tmp/full" --stage full)
printf '%s\n' "$out" | grep -q "deploy: stage full"
test ! -e "$setroot/conf/oa_boot"
rm -f "$tmp/full/takeover-full.sh"
(
    cd "$tmp/full"
    sha256sum openaurora oa-supervise oa-wdtfeed oa-boot-gate.sh run-aurora.sh \
        aurora-boot-hook.sh openaurora-stage*.conf openaurora.conf modules/x \
        oa-nambroker oa-dial oa-keepalive.sh >manifest.sha256
)
if sh "$deploy" --bundle "$tmp/full" --stage full --apply >/dev/null 2>&1; then
    echo "deployed full stage without takeover-full.sh" >&2
    exit 1
fi
echo "ok deploy: full-fleet stage validates takeover pieces"

# Apply installs the bundle, hook and stage flags with backups.
# Stale pinned counters from a previous failsafe must reset on arm.
printf '3\n' > "$setroot/conf/oa_bootfail"
printf '3\n' > "$setroot/conf/oa_fail"
sh "$deploy" --bundle "$bundle" --stage 0 --apply >"$tmp/apply.log"
test -f "$setroot/conf/oa_boot"
test ! -e "$setroot/conf/oa_safe"
grep -qx "0" "$setroot/conf/oa_stage"
grep -qx "0" "$setroot/conf/oa_bootfail"
grep -qx "0" "$setroot/conf/oa_fail"
test ! -e "$setroot/buffer/openaurora/old-marker"
test -f "$setroot/buffer/openaurora/aurora-boot-hook.sh"
cmp "$bundle/aurora-boot-hook.sh" "$setroot/conf/remotelf/aurora.elf"
test -x "$setroot/conf/remotelf/aurora.elf"
ls "$setroot/conf/remotelf/"aurora.elf.pre-staged-* >/dev/null
ls "$setroot/buffer/"openaurora.pre-staged-* >/dev/null
grep -q "Armed for stage 0" "$tmp/apply.log"
echo "ok deploy: apply installs bundle, hook and stage flags with backups"

# Restore forces stock and disables the native path.
sh "$deploy" --restore --apply >"$tmp/restore.log"
test -f "$setroot/conf/oa_safe"
test ! -e "$setroot/conf/oa_boot"
grep -q "Stock is selected" "$tmp/restore.log"
echo "ok deploy: restore forces stock and disables the gate"

# Missing recovery flag refuses the deployment.
rm -f "$setroot/conf/coredumpnoreset"
if sh "$deploy" --bundle "$bundle" --stage 0 --apply >/dev/null 2>&1; then
    echo "deployed without coredumpnoreset" >&2
    exit 1
fi
: >"$setroot/conf/coredumpnoreset"
echo "ok deploy: missing recovery flag is refused"

# A tampered manifest refuses the deployment.
cp -a "$bundle" "$tmp/bad"
echo tamper >>"$tmp/bad/openaurora"
if sh "$deploy" --bundle "$tmp/bad" --stage 0 --apply >/dev/null 2>&1; then
    echo "deployed with a bad manifest" >&2
    exit 1
fi
echo "ok deploy: manifest mismatch is refused"

# A missing stage config refuses the deployment.
cp -a "$bundle" "$tmp/nostage"
rm -f "$tmp/nostage/openaurora-stage3.conf"
if sh "$deploy" --bundle "$tmp/nostage" --stage 3 --apply >/dev/null 2>&1; then
    echo "deployed without the selected stage config" >&2
    exit 1
fi
echo "ok deploy: missing stage config is refused"

# Invalid stage is rejected.
if sh "$deploy" --bundle "$bundle" --stage 9 --apply >/dev/null 2>&1; then
    echo "accepted stage 9" >&2
    exit 1
fi
echo "ok deploy: invalid stage is rejected"

echo "all staged cold-boot deploy tests passed"

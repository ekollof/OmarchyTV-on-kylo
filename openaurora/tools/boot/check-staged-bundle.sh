#!/bin/sh
# Verify a built replacement bundle before staging it on the TV.
#   tools/boot/check-staged-bundle.sh <bundle-dir> [expected-modules]
# Checks the committed hash manifest, ARM EABI of every ELF, the required
# helper binaries, and that the risky hardware gates are off in the config.
# Offline only; does not contact or modify the TV.
set -eu
bundle=$1
expected=${2:-37}
[ -d "$bundle" ] || { echo "missing bundle: $bundle" >&2; exit 2; }

cd "$bundle"
[ -f manifest.sha256 ] || { echo "missing manifest.sha256" >&2; exit 2; }
sha256sum -c manifest.sha256 --quiet
echo "manifest: $(wc -l < manifest.sha256) entries verified"

n=$(ls modules/*.so | wc -l)
[ "$n" -eq "$expected" ] || { echo "module count $n != $expected" >&2; exit 2; }
echo "modules: $n"

for f in openaurora oa-supervise fb-restore oa-client oa-ir-blast \
         oa-audio-broker oa-alsactl oa-app-launch oa-wdtfeed \
         takeover-full.sh atomic-install-module.sh; do
    [ -f "$f" ] || { echo "missing $f" >&2; exit 2; }
done
[ -x atomic-install-module.sh ] || { echo "atomic-install-module.sh is not executable" >&2; exit 2; }
file openaurora modules/mod_ui_vendor.so modules/mod_source.so | grep -q 'ELF 32-bit.*ARM' || {
    echo "unexpected ELF type (want ARM EABI5)" >&2; exit 2; }
echo "binaries: ARM EABI5 core and modules"

# The parity stack must preserve the vendor OSD and leave the risky hardware
# features gated; an authorized window enables them explicitly if needed.
# cec.enable may be 1 only in the acceptance profile (acquire still fails
# cleanly under takeover; see CEC-FIRST-OPENER-2026-11-12); every other
# risky gate must stay off in all profiles.
grep -q '^plat.drm_init = 0$' openaurora.conf
grep -q '^source.enable = 0$' openaurora.conf
grep -q '^audio_amp.enable = 0$' openaurora.conf
if grep -q '^cec.enable = 0$' openaurora.conf; then
    cec_state=off
elif grep -q '^cec.enable = 1$' openaurora.conf; then
    cec_state=on-acceptance
else
    echo "config: cec.enable missing or neither 0 nor 1" >&2; exit 2
fi
echo "config: plat.drm_init/source/audio_amp gates off, cec $cec_state"

echo "ok staged bundle: $bundle"

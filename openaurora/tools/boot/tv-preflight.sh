#!/bin/sh
# On-TV preflight for a staged openaurora bundle.
#
# Evidence-only: reads sysfs/proc/files and hashes the bundle.
# Starts nothing, opens no device, draws nothing — safe while the
# set is in normal use. Run: tv-preflight.sh BUNDLE_DIR
# Exit 0 = all checks pass (GO for a takeover test), 1 otherwise.
set -u

fail=0
ok() { echo "PASS $1"; }
no() { echo "FAIL $1"; fail=1; }

BUNDLE=${1:?usage: tv-preflight.sh BUNDLE_DIR}

# Bundle present and manifest intact (staged-file integrity).
if [ -f "$BUNDLE/manifest.sha256" ] && (cd "$BUNDLE" && sha256sum -c manifest.sha256 >/dev/null 2>&1); then
    ok bundle-manifest
else
    no bundle-manifest
fi

# fb1 matches the EGL probe profile (1920x1080, virtual 1920x2160, 32bpp).
vs=$(cat /sys/class/graphics/fb1/virtual_size 2>/dev/null)
bpp=$(cat /sys/class/graphics/fb1/bits_per_pixel 2>/dev/null)
if [ "$vs" = "1920,2160" ] && [ "$bpp" = "32" ] && [ -e /dev/fb1 ]; then
    ok fb1-profile
else
    no "fb1-profile (virtual=$vs bpp=$bpp)"
fi

# Firmware libraries the bundle needs are on the set.
for lib in libmali.so libNDAL3.so libNDAL_EX.so libasound.so.2 \
           libv4l2.so.0 libv4lconvert.so.0 libnteec.so libmhash.so.2 \
           libc.so.6 libm.so.6 libpthread.so.0 libdl.so.2 librt.so.1; do
    found=0
    for d in /vendor/lib /vendor/lib/libs /lib /usr/lib; do
        [ -e "$d/$lib" ] && found=1
    done
    if [ "$found" = 1 ]; then ok "lib $lib"; else no "lib $lib"; fi
done

# Mali device node exists (existence only; not opened).
if [ -e /dev/mali0 ] || [ -e /dev/mali ]; then
    ok mali-device
else
    # Some kernels expose it under a different name; report, don't fail hard.
    echo "WARN mali-device (no /dev/mali0; EGL open will prove it)"
fi

# Nothing of ours is running (a takeover test must start clean).
if [ -z "$(pidof openaurora 2>/dev/null)" ]; then
    ok no-own-process
else
    no "own-process running ($(pidof openaurora))"
fi

# Stock is up (the state a takeover test starts from / restores to).
if [ -n "$(pidof aurora.elf 2>/dev/null)" ]; then
    ok stock-running
else
    echo "WARN stock-not-running"
fi

# /buffer room: if the bundle is already staged, only headroom for
# logs/state is needed; a fresh stage needs ~150 MB.
free_kb=$(df -k /buffer 2>/dev/null | tail -1 | awk '{print $4}')
need_kb=153600
[ -f "$BUNDLE/manifest.sha256" ] && need_kb=20480
case "$free_kb" in
    ''|*[!0-9]*) echo "WARN buffer-space (unparsed)" ;;
    *)
        if [ "$free_kb" -ge "$need_kb" ]; then
            ok buffer-space
        else
            no "buffer-space (${free_kb}K free, need ${need_kb}K)"
        fi
        ;;
esac

echo "preflight: $([ $fail = 0 ] && echo GO || echo NO-GO)"
exit $fail

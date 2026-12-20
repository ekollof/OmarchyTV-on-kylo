#!/bin/sh
# oa-cobalt.sh <url>: launch the stock Cobalt browser (the vendor
# YouTube app's browser) on a player page. Mirrors the env setup
# in /buffer/com.nvt.cobalt/run.sh, which is appmgr-driven and so
# not usable standalone. ui_omarchy yields fb1 presents while this
# runs and kills us on Back (stream_stop).
unset LD_PRELOAD # run.sh: "Dirty things BYE!" (the fork preloaded librt/libnpc for oa-stream; Cobalt must not inherit it)
COBALT=/buffer/com.nvt.cobalt
export LD_LIBRARY_PATH=$COBALT/lib:$COBALT/lib32:$LD_LIBRARY_PATH
export HOME=/mtd_rwarea
# Cobalt's Mali EGL window surface lives on fb1 (the MAU display
# fb; FRAMEBUFFER_2 is what the 658gles platform reads for its
# window): stock aurora mutes its OSD plane first, then starts
# Cobalt on the freed fb1. fb2 (appmgr layer 1, 1280x720) is
# aurora's own app surface, not Cobalt's window.
export FRAMEBUFFER=/dev/fb1
export FRAMEBUFFER_2=/dev/fb1
cd "$COBALT" || exit 1
. ./cobalt_env.sh
. ./lang_env.sh
. ./systemproperty_env.sh
. ./cache_env.sh
. ./brand_name_env.sh
FB_WIDTH=$(fbset -fb $FRAMEBUFFER | grep geometry | awk '{print $2}')
FB_HEIGHT=$(fbset -fb $FRAMEBUFFER | grep geometry | awk '{print $3}')
# Our fb1 Mali EGL window needed MAU switch mask 0,0,0,0,0 to
# flip to scanout (EGL-WINDOW-2026-11-01); the core env carries
# MALI_MAU_SWITCH=0, which likely leaves Cobalt's window unflipped.
export MALI_MAU_SWITCH=0,0,0,0,0
exec ./cobalt --viewport=${FB_WIDTH}x${FB_HEIGHT} --enable-logging=stderr --v=1 --url="$1"

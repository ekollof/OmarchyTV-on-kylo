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
# The Cobalt app layer (appmgr layer_id=1, 1280x720) is fb2, not
# our UI's fb1: appmgr sets FRAMEBUFFER=/dev/fb2 for it in stock
# mode (run.sh derives the viewport from it with fbset).
export FRAMEBUFFER=/dev/fb2
export FRAMEBUFFER_2=/dev/fb2
cd "$COBALT" || exit 1
. ./cobalt_env.sh
. ./lang_env.sh
. ./systemproperty_env.sh
. ./cache_env.sh
. ./brand_name_env.sh
FB_WIDTH=$(fbset -fb $FRAMEBUFFER | grep geometry | awk '{print $2}')
FB_HEIGHT=$(fbset -fb $FRAMEBUFFER | grep geometry | awk '{print $3}')
exec ./cobalt --viewport=${FB_WIDTH}x${FB_HEIGHT} --url="$1"

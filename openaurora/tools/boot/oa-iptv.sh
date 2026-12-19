#!/bin/sh
# IPTV drawer launcher: plays the stream configured in
# /buffer/openaurora/iptv.url (first non-comment, non-empty line:
# an http(s) TS/HLS stream URL or a local TS path).
URL=$(grep -v '^#' /buffer/openaurora/iptv.url 2>/dev/null | grep -v '^[[:space:]]*$' | head -n 1)
[ -n "$URL" ] && LD_PRELOAD=/lib/librt.so.1:/vendor/lib/nlib/libnpc.so \
  ALSA_CONFIG_PATH=/vendor/etc/alsa.conf exec /buffer/openaurora/oa-stream "$URL"
exit 0

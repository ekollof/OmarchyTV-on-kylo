#!/bin/sh
# IPTV drawer launcher: hand the configured stream to ui_omarchy via
# the /tmp/oa-stream trigger so playback goes through stream_play
# (source-switch to WiDi, prev-source restore on Back/EOS) instead of
# spawning oa-stream directly (hidden under the OSD). First
# non-comment line of /buffer/openaurora/iptv.url: an http(s) TS/HLS
# stream URL or local TS path; a plain .m3u playlist is resolved to
# its first stream entry. No URL -> open the IPTV widget to browse.
URL=$(grep -v '^#' /buffer/openaurora/iptv.url 2>/dev/null | grep -v '^[[:space:]]*$' | head -n 1 | tr -d '\r')
OUT=$URL
case "$URL" in
*.m3u)
    STREAM=$(wget -qO- "$URL" 2>/dev/null | grep -v '^#' | grep -v '^[[:space:]]*$' | head -n 1 | tr -d '\r')
    [ -n "$STREAM" ] && OUT=$STREAM
    ;;
esac
[ -n "$OUT" ] || OUT="widget:iptv"
printf '%s\n' "$OUT" >"/tmp/oa-stream.tmp.$$" && mv "/tmp/oa-stream.tmp.$$" /tmp/oa-stream

#!/bin/sh
# Offline ARM/framebuffer check for the stock channel scrollbar window.
# Runs the real ARM ui_vendor over sim_display, ingests a 67-row runtime list,
# repaints with a Down key and asserts the #811924 track reaches y1019 and the
# white grip is 135 px. No TV or fbdev access.
set -eu
ROOT=$(CDPATH= cd -- "$(dirname -- "$0")/../.." && pwd)
ARM=${ARM:-$ROOT/artifacts/workbench/gcc-arm-10.2-2020.11-x86_64-arm-none-linux-gnueabihf/bin/arm-none-linux-gnueabihf-gcc}
ROOTFS=${OA_QEMU_ROOTFS:-$ROOT/artifacts/workbench/rootfs/root}
FONT=$ROOT/artifacts/workbench/rootfs/vendor2/dynamic_ui/telefunken18_font_byte_data
BUILD=$ROOT/openaurora/build-tv-v3
STAGE=${OA_QEMU_STAGE:-/tmp/oa-qemu-channel-scrollbar}
UI=$ROOT/openaurora/build/tests/channel-stock.ui

for f in "$FONT.txt" "$FONT.bin" "$UI/channel_small.rgba"; do
    test -f "$f" || { echo "missing $f (run make check-ui-channels-stock-capture first)" >&2; exit 2; }
done

make -C "$ROOT/openaurora" -j"${JOBS:-4}" TARGET=tv BUILD=build-tv-v3 CC="$ARM" \
    build-tv-v3/openaurora \
    build-tv-v3/tests/mod_sim_display.so \
    build-tv-v3/modules/mod_ui_engine.so \
    build-tv-v3/modules/mod_ticker.so \
    build-tv-v3/modules/mod_ui_clock.so \
    build-tv-v3/modules/mod_ui_anim.so \
    build-tv-v3/modules/mod_ir.so \
    build-tv-v3/modules/mod_channels.so \
    build-tv-v3/modules/mod_ui_vendor.so \
    build-tv-v3/tests/mod_plat_stub.so >/dev/null

rm -rf "$STAGE"
mkdir -p "$STAGE/modules" "$STAGE/ui"
cp "$BUILD/tests/mod_sim_display.so" "$BUILD/modules/mod_ui_engine.so" \
   "$BUILD/modules/mod_ticker.so" "$BUILD/modules/mod_ui_clock.so" \
   "$BUILD/modules/mod_ui_anim.so" "$BUILD/modules/mod_ir.so" \
   "$BUILD/modules/mod_channels.so" "$BUILD/modules/mod_ui_vendor.so" \
   "$STAGE/modules/"
cp "$BUILD/tests/mod_plat_stub.so" "$STAGE/modules/mod_plat.so"
cp "$UI/channel_small.rgba" "$STAGE/ui/"

cat >"$STAGE/config" <<EOF
autoload=
ui.dir=$STAGE/ui
ui.screen=channels
ui.paint=1
ui.text=1
ui.fps=0
ui.anim_enable=0
ui.focus=2
ui.channels_stock=1
plat.enable=1
ir.blast=0
ir.device=
ui.font_index=$FONT.txt
ui.font_pack=$FONT.bin
ui.font_id=7
ui.font_num_id=16
ui.font_title_id=18
ui.channel_tab_font_id=12
ui.channel_marker_font_id=1
EOF

HEX=$(python3 - <<'PY'
xml = ["<active_list network='x' count='67' total_size='67'>"]
for i in range(1, 68):
    xml.append("<service rsn='%d' name='C%d' handle='%d' onid='1' "
               "tsid='1' sid='%d' type='255'/>" % (i, i, i, i))
xml.append("</active_list>")
print("".join(xml).encode().hex())
PY
)

OA_QEMU_MODULES="sim_display ui_engine ticker ui_clock ui_anim plat ir channels ui_vendor" \
OA_QEMU_INGEST_HEX="$HEX" OA_QEMU_KEYS=20 OA_QEMU_HOLD_MS=500 \
    "$ROOT/openaurora/tools/qemu-ui-layout.sh" "$STAGE" >/dev/null

python3 - "$STAGE" <<'PY'
import glob
import os
import struct
import sys
from PIL import Image

stage = sys.argv[1]
frames = sorted(glob.glob(stage + "/frame.*"), key=lambda p: int(p.rsplit(".", 1)[1]))
if not frames:
    raise SystemExit("no captured frame")
raw = open(frames[-1], "rb").read()
if len(raw) != 1920 * 1080 * 4:
    raise SystemExit(f"{frames[-1]}: expected 1920x1080 RGBA, got {len(raw)} bytes")
im = Image.frombytes("RGBA", (1920, 1080), raw)
px = im.load()

def check(x, y, rgb, what):
    got = px[x, y][:3]
    if got != rgb:
        raise SystemExit(f"{what} at {x},{y}: {got}, expected {rgb}")

TRACK = (129, 25, 36)
PANEL = (190, 30, 45)
WHITE = (255, 255, 255)

# The 4 px track starts at y195 and ends before the panel at y1020.
check(768, 500, TRACK, "track left")
check(770, 500, TRACK, "track right")
check(771, 500, TRACK, "track 4th column")
check(767, 500, PANEL, "panel left of track")
check(772, 500, PANEL, "panel right of track")
check(770, 1018, TRACK, "track near bottom")
check(770, 1019, TRACK, "track last pixel")
check(770, 1020, PANEL, "panel below track")
check(770, 194, PANEL, "panel above track")

# total 67, visible 11, window 825 -> bar 135 at first row.
check(769, 195, WHITE, "grip top")
check(769, 329, WHITE, "grip bottom")
check(769, 330, TRACK, "track below grip")
white = 0
for y in range(195, 1020):
    if px[769, y][:3] == WHITE:
        white += 1
if white != 135:
    raise SystemExit(f"grip height {white}, expected 135")
print(f"ok channel scrollbar framebuffer: track 768..771 y195..1019, grip {white}px")
PY

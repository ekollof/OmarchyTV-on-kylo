#!/bin/sh
# Offline stock channel-list capture check: render the gated stock mode with
# the vendor fonts and the p0/04 analog channel rows, then compare the panel
# regions with the BGRA-corrected stock capture. Recorder/CPU only, not scanout.
set -eu
ROOT=$(CDPATH= cd -- "$(dirname -- "$0")/../.." && pwd)
BUILD=${BUILD:-$ROOT/openaurora/build}
MODULES=$BUILD/tests/ui-channels/modules
FONT_INDEX=$ROOT/artifacts/workbench/rootfs/vendor2/dynamic_ui/telefunken18_font_byte_data.txt
FONT_PACK=$ROOT/artifacts/workbench/rootfs/vendor2/dynamic_ui/telefunken18_font_byte_data.bin
REF=$ROOT/artifacts/analysis/channel-list-geometry-2026-11-17/p0-04-channel-list-corrected.png
REGIONS=$ROOT/artifacts/analysis/channel-list-geometry-2026-11-17/regions.json
FILTER_REF=$ROOT/artifacts/analysis/stock-ui-captures-2026-11-19/channel-filter-popup.png
SELECTOR_REGIONS=$ROOT/artifacts/analysis/filter-selector-2026-11-30/selector-regions.json
FILTER_REGIONS=$ROOT/artifacts/analysis/parity-takeover-2026-11-29/filter-regions.json
OUT=$BUILD/tests/channel-stock

for f in "$FONT_INDEX" "$FONT_PACK" "$REF" "$REGIONS" "$FILTER_REF" "$SELECTOR_REGIONS" "$FILTER_REGIONS"; do
    [ -f "$f" ] || { echo "skip channel stock capture: missing $f"; exit 0; }
done

make -C "$ROOT/openaurora" -j"${JOBS:-4}" "$BUILD/tests/ui_channels_stock" \
    "$BUILD/tests/ui-channels/modules" >/dev/null

rm -rf "$OUT.ui"
mkdir -p "$OUT.ui"
python3 - "$ROOT/artifacts/ui-assets" "$OUT.ui" <<'PY'
import pathlib, struct, sys
from PIL import Image
source, output = map(pathlib.Path, sys.argv[1:])
for name in ('channel_small', 'select_left', 'select_right'):
    im = Image.open(source / f'{name}.png').convert('RGBA')
    with (output / f'{name}.rgba').open('wb') as f:
        f.write(b'OAI1')
        f.write(struct.pack('<II', im.width, im.height))
        f.write(im.tobytes())
PY

OA_CHANNELS_FONT_INDEX="$FONT_INDEX" OA_CHANNELS_FONT_PACK="$FONT_PACK" \
OA_CHANNELS_UI_DIR="$OUT.ui" OA_CHANNELS_STOCK_CAPTURE="$OUT.raw" \
OA_CHANNELS_FILTER_CAPTURE="$OUT-filter.raw" \
OA_CHANNELS_EDIT_CAPTURE="$OUT-edit.raw" \
OA_CHANNELS_GOTO_CAPTURE="$OUT-goto.raw" \
OA_CHANNELS_I18N_PROFILE="$ROOT/artifacts/workbench/rootfs/vendor2/mb230_langprofile.bin" \
OA_CHANNELS_I18N_LANG=dut \
    "$BUILD/tests/ui_channels_stock" "$MODULES"

python3 "$ROOT/openaurora/tools/rawrgba-to-png.py" "$OUT.raw" 1920 1080 "$OUT.png"
python3 "$ROOT/openaurora/tools/rawrgba-to-png.py" \
    "$OUT-filter.raw" 1920 1080 "$OUT-filter.png"
python3 "$ROOT/openaurora/tools/rawrgba-to-png.py" \
    "$OUT-edit.raw" 1920 1080 "$OUT-edit.png"
python3 "$ROOT/openaurora/tools/rawrgba-to-png.py" \
    "$OUT-goto.raw" 1920 1080 "$OUT-goto.png"
rm -f "$OUT-filter.raw" "$OUT-edit.raw" "$OUT-goto.raw"
python3 "$ROOT/openaurora/tools/capture_compare.py" --reference "$REF" \
    --candidate "$OUT.png" --manifest "$REGIONS" | tee "$OUT.compare.txt"

python3 - "$OUT.compare.txt" <<'PY'
import re, sys
text = open(sys.argv[1]).read()
limits = {'panel': 3.5, 'focus_row': 2.0, 'row2': 3.5}
found = {}
for line in text.splitlines():
    m = re.match(r'region (\w+): .*MAE8=([0-9.]+)', line)
    if m:
        found[m.group(1)] = float(m.group(2))
for name, limit in limits.items():
    if name not in found:
        raise SystemExit(f'missing region {name}')
    if found[name] > limit:
        raise SystemExit(f'{name} MAE8 {found[name]} > {limit}')
print('ok channel stock capture:', ', '.join(f'{k} MAE8={found[k]}' for k in limits))
PY

python3 "$ROOT/openaurora/tools/capture_compare.py" --reference "$FILTER_REF" \
    --candidate "$OUT-filter.png" --manifest "$SELECTOR_REGIONS" | tee "$OUT-filter-selector.compare.txt"

python3 - "$OUT-filter-selector.compare.txt" <<'PY'
import re, sys
text = open(sys.argv[1]).read()
found = {}
for line in text.splitlines():
    m = re.match(r'region (\w+): .*MAE8=([0-9.]+) .*max=([0-9.]+)', line)
    if m:
        found[m.group(1)] = (float(m.group(2)), float(m.group(3)))
for name in ('left_arrow', 'right_arrow'):
    if name not in found:
        raise SystemExit(f'missing selector region {name}')
    mae, maximum = found[name]
    if mae > 0.5 or maximum > 8:
        raise SystemExit(f'{name} selector mismatch: MAE8={mae}, max={maximum}')
print('ok filter selector capture:', ', '.join(
    f'{k} MAE8={found[k][0]} max={found[k][1]}' for k in ('left_arrow', 'right_arrow')))
PY

python3 "$ROOT/openaurora/tools/capture_compare.py" --reference "$FILTER_REF" \
    --candidate "$OUT-filter.png" --manifest "$FILTER_REGIONS" | tee "$OUT-filter.compare.txt"

python3 - "$OUT-filter.compare.txt" <<'PY'
import re, sys
text = open(sys.argv[1]).read()
limits = {'panel': 7.5, 'focus_bar': 4.5, 'rows': 9.5}
found = {}
for line in text.splitlines():
    m = re.match(r'region (\w+): .*MAE8=([0-9.]+)', line)
    if m:
        found[m.group(1)] = float(m.group(2))
for name, limit in limits.items():
    if name not in found:
        raise SystemExit(f'missing filter region {name}')
    if found[name] > limit:
        raise SystemExit(f'filter {name} MAE8 {found[name]} > {limit}')
print('ok filter text capture:', ', '.join(f'{k} MAE8={found[k]}' for k in limits))
PY

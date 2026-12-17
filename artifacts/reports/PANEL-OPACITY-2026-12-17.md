# Panel opacity (configurable transparency)

Status: current
Last verified: 2026-12-17
Evidence class: code + on-TV captures (80% vs 100%)

Owner request: UI panel backgrounds semi-transparent so the
wallpaper shows through; default 80% opacity; configurable
in Settings.

## Implementation

- New optional service `display.blend` v1
  (`oa_display_blend_iface.fill_rgba`, source-over) in
  mod_display: blends into the CPU scene buffer via
  `oa_canvas_over` per pixel (same buffer both present
  paths use, so CPU and EGL present identical results).
  Alpha 255 delegates to opaque fill, 0 is a no-op.
- `ui.engine` v3 appends `fill_rgba` forwarding to the
  blend service (looked up lazily with display.alpha;
  -1 when absent). Appended-method ABI + min-version
  lookup keeps older consumers working.
- `ui_omarchy panel_fill()` helper replaces direct
  `t->panel`/`t->panel2` fills (bar, tiles, panes, rows,
  dialogs, quick pane, settings/picture rows): uses
  fill_rgba at the configured opacity, falls back to
  opaque fill. Borders/frames/accents/text stay opaque.
- Setting: Settings row 15 "Panel opacity", Left/Right/OK
  step 10%, clamped 20–100%, persisted as
  `m_omarchy_panel_opacity` (column auto-added by
  mod_settings). Default 80% when unset/invalid.
  Resolved at m_start like theme/language.

## Verification

- Host: check-ui-skin, check-display,
  check-ui-engine-quiesce pass (fake engines without
  fill_rgba fall back to opaque fills).
- On-TV: home at 80% shows liftoff wallpaper through
  tiles/panes/bar (capture); Settings row reads 80%;
  step to 100% renders fully opaque (capture compared);
  back to 80% persisted (settings-get reads 80).

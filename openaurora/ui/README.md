# Native UI assets (`ui.dir`)

The native OmarchyTV skin (`mod_ui_omarchy`) reads OAI1 assets from this
directory. The engine's `ui.dir` is `./ui` in the native bundle.

OAI1 is deliberately simple: the 12-byte header `OAI1`, little-endian
`uint32 width`, little-endian `uint32 height`, then top-down straight RGBA
(`width * height * 4` bytes). `oa_ui_icon` holds the decoded buffer.

## Wallpaper

No wallpaper artwork is committed here. The OmarchyTV reference
(https://gitlab.com/piermark/omarchytv) ships wallpapers under their own
attribution and permission terms; import one you are allowed to use:

```sh
python3 tools/ui/mk-wallpaper.py \
    /path/to/omarchytv/launcher/app/src/main/assets/wallpapers/last-horizon/01-eyes-wide.webp \
    ui/wallpaper.rgba --width 960 --height 540
```

`openaurora.conf` sets `ui.omarchy.wallpaper = wallpaper`; if the file is
missing, the skin falls back to the theme gradient. The reference's current
default is the `last-horizon` palette with Erik Johansson's "Eyes Wide"
artwork (used with the author's permission in OmarchyTV; not MIT).

## Screensaver plates

`saver0.rgba` … `saver6.rgba` are theme backdrops for `mod_saver`
(last-horizon, tokyo-night, catppuccin, gruvbox, nord, everforest,
cumulus). The module Ken-Burns the matching plate and draws the
theme’s procedural layer on top. A missing file leaves the shapes
alone.

## Wallpaper intro

The bundled animated wallpaper source is kept in
`launcher/omarchy/wallpapers/last-horizon/01-eyes-wide.mp4` (upstream
OmarchyTV 2.24.0, same permission terms as the WebP). The firmware's
GStreamer pipeline used by `oa-introplay` is
`filesrc ! h264parse ! omx_nvt_video_dec`; normal plugin loading has no
MP4 demuxer, and `libgstlibav`'s `avdemux_mov_*` only loads with
`LD_PRELOAD=/lib/librt.so.1` and fails standalone (`plistSupportCodec
is NULL`, not-linked; no software decoder). `tools/re/make_wallpapers.py`
therefore converts the MP4 offline to the raw Annex-B H.264 asset
`ui/wp0intro.h264`: 1920x1080@30, High@L4.0, yuv420p, all-intra/no
B-frames, 165 frames (5.5 s). The conversion command is encoded in that
script; the generated clip is committed because the source artwork is
not redistributed in the build tree.

## Fonts

The skin uses the TV's EF41 bitmap font pack through `ui.font_index` /
`ui.font_pack`; the reference's JetBrains Mono TTF is not converted yet.

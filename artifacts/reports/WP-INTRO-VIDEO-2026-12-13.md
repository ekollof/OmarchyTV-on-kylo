# Wallpaper intro clip (wp_intro) + 1s clock + boot robustness — 2026-12-13

Status: current (player + skin plumbing implemented and watchdog-bound;
clip visibility on the panel NOT achieved — vendor sink blocks under
takeover, see below. Still-wallpaper fallback is the shipped behavior
whenever the player wedges or EOSes.)
Last verified: 2026-12-13
Evidence class: on-TV (acc24 staged takeovers, standalone gst-launch
probes, owner panel reports) + host (build, check-wp-intro,
check-boot-screen; full host suite run recorded in MEMORY entry).

## What shipped in this slice

- `common/wp_intro` (`oa_wp_intro_start/playing/done/stop`): Annex-B
  H.264 elementary-stream player as a `gst-launch-1.0` subprocess
  (firmware GStreamer 1.4.5, `filesrc ! h264parse ! omx_nvt_video_dec !
  nvtvideosink`, vendor env incl. `LD_PRELOAD=/vendor/lib/nlib/libnpc.so`,
  registry at `/buffer/openaurora-gstreg.bin`). Subprocess because every
  in-process route stalls on this firmware (appsink never prerolls;
  filesink/fdsink stall on dmabuf-backed OMX buffers — probed earlier).
  25 s watchdog kills a wedged child and reports done, so the skin
  repaints the still instead of holding a transparent canvas forever.
- `ui_omarchy`: intro starts on theme-load/boot-finish for assets with a
  `<asset>intro.h264` sibling (`wp0` at 1920x1080@30 ships in
  `ui/wp0intro.h264`); while playing, `paint_frame` clears with alpha 0
  and `background()` skips the still, so the hardware video plane shows
  through around the opaque panes. 250 ms done-watch timer repaints the
  still at EOS. Opt out with `ui.omarchy.intro=off`.
- Top-bar clock tick 30000 ms -> 1000 ms (upstream bar clock shows
  seconds).
- Boot robustness bundled here: net probe moved to a detached cached
  thread (sync HAL transact starved the loop/heartbeat in acc23);
  boot-tick signature-skip (no repaint when nothing visible changed);
  slow-tick threshold 40 -> 120 ms.
- `takeover-full.sh`: run log now `/buffer/oa-full.log` (survives the
  reboot that supervisor fallback triggers; `/tmp` logs were lost).

## On-TV evidence (acc24 staging, manifest-verified, preflight GO)

1. Takeover (EGL present): boot completes, supervisor stable, clock
   tick fires every 1 s (`present: egl` 1/s at ~21 ms), intro child
   forks (`wp_intro: decoder running`, skin logs `intro: playing`).
2. The child then blocks forever: single thread, ~0.2 s CPU,
   `wchan=unix_stream_read_generic`, log stops at NDAL3
   `render_drm_init ... NDAL3.0 Open DRM:[/dev/dri/card0]`. Owner
   panel report: background missing, HDMI1 source visible — the video
   plane composites under fb1 and shows through the transparent
   canvas, but carries the live source, not clip frames. Killing the
   child (SIGTERM) -> `player done` -> still wallpaper repaints
   (screenshot-verified, Eyes Wide poster + home UI intact).
3. Standalone reproductions under takeover (EGL and CPU present
   alike): identical block. Rejected hypothesis: our EGL/DRM-master
   holding card0 (CPU-present takeover blocks the same way).
4. Standalone under stock Aurora: same pipeline reaches PLAYING
   (8 threads, PQ set) and EOSes cleanly in ~14 s. Owner saw no video
   on the panel, but stock OSD is opaque full-screen, so visibility
   is inconclusive there; PLAYING/EOS is the firm datapoint. The
   difference is stock-Aurora process state NDAL3 DRM init needs
   (in-process NDAL3 server/registration that appmgr brokers;
   CAM/NAM sockets are owned by `com.nvt.appmgr`, still running under
   takeover, so the missing piece is the Aurora-side registration).
5. Codec inventory (owner-suggested check): firmware GStreamer has
   `omx_nvt_video_dec` + `h264parse`; `libgstlibav.so` loads only with
   `LD_PRELOAD=/lib/librt.so.1` (mq_send) and then registers **zero**
   `avdec_*` elements (35 `avdemux_*` only) — no software decoder
   element exists. Registry caches a plugin-load failure permanently,
   so a registry built without the preload poisons libav until deleted.
6. OMX decode itself works under takeover: standalone
   `omx_nvt_video_dec ! fakesink` reaches clean EOS (~14 s).

## Conclusion / next steps

Clip-on-video-plane playback is blocked under takeover at NDAL3 DRM
init, independent of present mode. Do not re-attempt blind retries.
Remaining routes, in order: (a) replicate Aurora's NDAL3/appmgr
registration from our process (RE libnpc client handshake; the sink
plugin itself needs `NPCClientInterface` from libnpc), (b) subprocess
appsink helper writing decoded frames over a pipe (dmabuf CPU-map
behavior unproven — probe before integrating), (c) accept stills.
Until one lands, the 25 s watchdog + still repaint bound the failure;
`ui.omarchy.intro=off` disables the attempt entirely.

## State after this evidence

- TV restored to stock and reboot-verified (Aurora PIDs present, no
  openaurora/supervisor, `/conf/oa_safe` present, `/conf/oa_boot`
  absent).
- `/buffer/oa-acc24/acceptance-replacement` staging left in place,
  manifest-verified, conf restored to `display.renderer=egl` with no
  intro override. Its `mod_ui_omarchy.so` (sha256 `a9e9357d…`) predates
  the watchdog/clock-log cleanup in source — re-stage the current
  module before the next takeover.
- Host ARM module built from current source; host `check-wp-intro`
  passes (ENODEV-class path on this host: child failure surfaces as
  done, stop clean).

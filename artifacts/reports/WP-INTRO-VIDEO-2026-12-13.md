# Wallpaper intro clip (wp_intro) + 1s clock + boot robustness — 2026-12-13

Status: current (visible intro playback achieved 2026-12-15 via
KER state 9 + paced submit worker + kernel fb wipe; panel-verified
with color test clip and skin-flow boot intro 381/381 submits.
Later 2026-12-15: generated wordmark placeholder superseded by the
real upstream last-horizon Eyes Wide clip converted to Annex-B
H.264 and verified in the offline jail-env Omarchy UI;
on-TV panel check of the real clip pending. Supersedes the
panel-black analysis below.)
Last verified: 2026-12-15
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
plugin itself needs `NPCClientInterface` from libnpc), (b) GstOMXMemory
RE for a subprocess appsink helper (public-API route probed exhausted:
32-byte dmabuf descriptors, ring wedge — see probe section below),
(c) accept stills.
Until one lands, the 25 s watchdog + still repaint bound the failure;
`ui.omarchy.intro=off` disables the attempt entirely.

## Appsink-helper probes (standalone, no UI restart)

`artifacts/analysis/intro-helper/introprobe.c` (dlopen-based ARM
helper) iterated three ways under the same takeover without
restarting the UI:

1. Pull mode: blocks in the first `gst_app_sink_pull_sample`
   after exactly one chained frame (1.4.5 preroll semantics;
   all pipeline threads parked in futex/poll at stall).
2. Pull-preroll + pull: preroll returns and maps, but
   `gst_buffer_get_size` is 32 and `gst_buffer_extract` copies
   32 descriptor bytes (`b0 37 c5 01…`); the next pull wedges.
   This build's GstMapInfo is data@8/size@12 (not 16/24) — and
   the size there is still the descriptor length.
3. Callback mode (`gst_app_sink_set_callbacks`, streaming-thread
   pulls): ~6 frames delivered, every GstBuffer size=32, nmem=1,
   first word cycling like a dmabuf ring (`80 cc c2 01` repeats
   at frame 5); then the pipeline wedges (output ring exhausted).
   A direct `/dev/fb1` blit mode never had pixels to show.

Conclusion: vendor OMX GstBuffers carry dmabuf descriptors;
pixels require GstOMXMemory internals (RE the libgstomx memory
layout to find the dmabuf fd, then mmap). The public-API appsink
route is exhausted. Remaining routes: GstOMXMemory RE for the
helper, or NDAL3 registration for nvtvideosink. BT mode-20
verification from the same window is recorded in
TAKEOVER-STAGED (acc24/25 section). First RE pass: cross-objdump
disassembly of `libgstomx.so` preserved at
`artifacts/workbench/gstomx.dis` (90181 lines; output-buffer
creation sites via `gst_buffer_new_allocate@plt` calls); plugin
exports no memory/dmabuf accessors, so layout recovery needs
Ghidra analysis of the video-dec output path.

## Descriptor recovery + tiled plane layout (acc25/26 probes)

Ghidra projects created: `ghidra_gstomx` (libgstomx.so, MD5
`64888748…`) and `ghidra_nvtsink` (libgstnvtsink.so, MD5
`24252f74…`). Firmware contracts recovered from instructions:

- The dec loop (`gst_omx_video_dec_loop` @0x21ad8) allocates only a
  32/140-byte metadata buffer (`gst_buffer_new_allocate`, size
  0x20 when no RPU) and stores it at `frame+0x38` before
  `gst_video_decoder_finish_frame`. Payload word0 =
  `*(omx_buf+0x1c)` — a pointer to a per-buffer descriptor struct.
- `gst_omx_port_acquire_buffer` returns `GstOMXBuffer*`
  (`buffer@+0`, `omx_buf@+4`); `copy_frame` is image-decoder only.
- The sink render (`FUN_4cc7c840`) maps the buffer and
  `memcpy`s 420 bytes from the mapped data into a global
  frameinfo struct, then `render_drm_fill` DRM-ioctls plane
  descriptors (type 0xe) — the sink and decoder share a process,
  so the word0 pointer is dereferenceable in-process.

The standalone helper (callback-mode appsink, iterated without UI
restarts) dereferences word0 in-process and finds: width/height
1920x1080 at +12/+16, plane VAs at +56 (luma-like bytes) and +60
(chroma-like; neutral 0x80 in flat areas, `80 81` alternation at
+518400 suggesting semi-planar or planar-mid), +64 is **not** a
valid VA in-process (faults; guarded probes confirm), strides
+76/+80 = 2048. An on-panel fb1 blit from these VAs produced
moving false-color artifacts (owner-confirmed) — data flows but
the layout interpretation is wrong: offline dumps score
rowdiff ~52-62 at stride 2048 (vs ~5-15 for a coherent raster),
best lag 2044, and simple tile de-swizzles (32x32/64x32/128x32 at
strides 1920/2048) produce checkerboards. Range cache-invalidate
(`NDALex_GPU_Cache_Invalidate(va,size)`, kernel ioctl
0x40044723) was inconclusive (run variance ≥ effect).

Remaining: MFC tiled-layout recovery (DRM plane format enum in
the fill struct names the kernel tile mode; then de-swizzle), or
NDAL3 registration for nvtvideosink. The descriptor VA recovery
itself is proven and reusable either way.

## Layout resolved by gradient dumps; CPU reads race MFC reuse

Position-encoded gradient clips (Y=x//8, Y=y//8, all-intra,
High@L5.0 — x264 ultrafast/Hi444 is EOS-rejected by the vendor
decoder) decoded via the helper prove the plane layout is plain
raster, stride 2048: GX dump matches raster-2048 x-mapping at
93.75% (rest codec ±1), rows reset every 2048 bytes. The earlier
diagonal shear is not layout: frames mix macroblocks across
decode passes because the MFC reuses the same plane VA in-place
every frame (desc[14] constant 0x721e4000) and skipped MBs retain
older content (a validated frame-0 snapshot still showed the
previous allocation's stock-UI tiles row at the bottom).
Double-read validation finds stable windows, but stable content
is MB-mixed across frames, so CPU reads cannot yield coherent
frames. Forcing `memory:SystemMemory` caps also dead-ends (still
32-byte descriptors; no conversion element exists). CP15 cache
maintenance from EL0 traps (SIGILL); direct
`/dev/ntkgpu` ioctl 0x40044722 blocks in-kernel;
`NDALex_GPU_Cache_Invalidate(va,size)` (ioctl 0x40044722,
{va,size,1}) is inconclusive in-process.

Reimplementation route (next): skip CPU reads entirely and
reimplement the sink's DRM programming ourselves — issue the
`render_drm_fill` ioctl (0xc0546480, 84-byte struct) on
`/dev/dri/card0` with descriptor plane addresses (desc[16] is
not a valid VA but may be the physical/dma address the kernel
expects), bypassing NDAL init. First recover the fill-struct
field semantics from `render_drm_fill` + slot-table population
(`FUN_4cc78b94`). The decoder itself stays vendor; what we
reimplement is the system around it (buffer contract, plane
programming, lifetime).

## Pad-probe replay + EGL plane-commit fault (acc26/27)

Consumption via decoder src-pad probe (no appsink pull — pull in
callback self-deadlocks the queue after the port's 6 buffers;
pull mode wedges at frame 1) flows continuously (standalone
360+ frames; through the skin 380 frames, clean EOS exit
`status=0`). An LD_PRELOAD ioctl interposer under stock captured
the sink's exact per-frame sequence: `0xc1a46451` with the
420-byte frameinfo (byte-identical to the word0 descriptor,
including tail magics at +408/+416; sink writes plane id 0x37
at +4) followed by one constant 48-byte `0xc03064b7` struct.
The production helper (`oa-introplay`) replays exactly that.

On-panel (CPU present): gradient test frame visible through
transparent fb1 — plane programming works. Under
`display.renderer=egl` the 0xb7 ioctl faults EFAULT after every
successful 0x51 (rc51=0), persistently and across retries, even
after the skin drops EGL presents via the new display v3
`set_renderer` toggle (EGL resumes cleanly after). Standalone
plane-id scan accepts 55 (and 25/40/54/56/59-62) when no 0x51
has succeeded in the session, so EFAULT is sequence/state
dependent (successful 0x51 poisons subsequent 0xb7 from the
non-master session), not plane existence. Owner direction:
prototype UI is reference only (never a test target/fallback);
on-panel intro tests paused pending kernel-handler RE for the
0xb7 EFAULT condition in ntkndpdrm.

## FR2IP sub-input ghost + first-submit mode reset (2026-12-14, offline)

On-TV A/B (acc27, owner-watched + panel photos): with the conf fixed
(intro actually starts), the clip played but the previous owner's
(omi_worker, killed at takeover start) startup frame ghosted through
every clip, tinted purple/blue. CPU dmabuf dumps during playback are
bit-exact clean (Y and NV12 UV, MAE 0.0 vs host decode), and no fbdev
page (fb0/1/2, all pages) contains omi content — the ghost is
kernel-side compositing state, not decoder output.

Mechanism (ntkdriver_nondovi.ko MD5 fded7005…, instructions checked):
`KER_FR2IP_DRM_SET_DP_SOURCE` (0015b338) runs DisplayInit once per
boot (flag54), which zeroes main+sub frame copies
(`FR2IP_SYS_DisplayInitX` 001530fc: memzero ctx+0x290/+0x888, sub
flags from inputtype) and thereafter only Dolby-mode submits
(desc[0x67] in 5..9, via the devctx callback at +0x64-ish
piVar6[7]) refresh the sub copy (ctx+0x888).
`FR2IP_SYS_FillMpeg2beParam` (00152bf8) blends the sub whenever
ctx+0xa0/+0x1b88 say so. Omi's era submits left that sub copy (its
startup frame) blended under every later clip; process death does
not clear it (SYS ctx persists; Close drops the table entry but
reopen early-returns while _inputport mode is unchanged, so
DisplayInit never re-runs).

Ruled out empirically on-panel: prime submit/skip/matched-SPS,
B7 alpha-field overrides (kernel writeback, 255 rejected),
subnext tagging (×1/×6/every), PRE14 ChangeInput on planes
55/54/56, word0=9/10 first/all submits, word0=0 DTV path on all
frames ≥1.

Fix attempt (superseded same day): first submitted frame with
desc word0=0 forcing ChangeInput→CloseFr2ip→OpenFr2ip→DRM_Open.
On-panel results: word0=0-first standalone still ghosted; the
full combo (PRE14 + word0=0-first + subnext×6 + warm-up) produced
green/static garble (scaler geometry latched wrong from the DTV
init). Root gate identified but not yet cleared:
`_Extsrc_CloseFr2ip` only calls KER_FR2IP_DRM_Close when
`VPL_FR2IP_IsAvailable(devid)` returns 0 (devid present in the
16-byte SRC table at 0x11eb54); with stock registrations released
by the full-kill takeover the close still does not happen
(SYS_Open early-return keeps flag54=1, DisplayInit never re-runs,
sub copy never zeroed). Prime is likewise poison in every
variant (submit/skip/matched-SPS all purple/black on-panel).

Interim shipping decision (2026-12-15): intro OFF by default
(`ui.omarchy.intro=off` in acceptance+native confs; still
wallpaper boot). Helper defaults reverted to the known-visible
configuration (no prime, MFC-native word0=1 submits; env hooks
retained). Under the freeze takeover that shows animation +
ghost; under full-kill the skin's first session shows static
over HDMI (DP not latched main — VIU main-input selection is
`PLAT_VIU_ChangeInput`-side state, separate from DP_SOURCE).
Verified offline: check-wp-intro rc=0, qemu harness 11/11 PASS.
Remaining levers, in order: (1) correct-VA decompiles of
IsAvailable/DecideDevID/RemapPath2DevId (objdump asm) to find
the devid/table semantics that gate Close; (2) root /dev/mem
page-table walk to zero the SYS ctx sub copy (stFr2ipSysCtrlCtx
kallsyms 7f5bba08 at last boot; STRICT_DEVMEM blocks plain reads);
(3) debugfs `cmd` table (kosd/sclr drivers expose _dbgFun*
handlers incl. AlphaBlend/DualOutput — dispatch numbering
unrecovered). Full-kill takeover itself verified: ghost clears
in standalone after killing appmgr+run.sh+privserver+dialserver+
keepalive+run_aurora.sh (stock registrations released).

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

## Resolution 2026-12-15: state-9 submits + paced worker + kernel takeover

Root causes of panel-black (in order found):
1. word0: helper default submitted MFC-native 0xffffffff;
   KER_FR2IP_DRM_SET_DP_SOURCE (nondovi 0015b338) display-branches
   only states 1/10 (bufinfo, pts-deduped) and 9 (SwDec); other
   states return -22. Every submit EINVAL'd; SYS copies/MPEG2BE
   regs stayed zero (kernel probes oa-peekpoke/oa-trace).
   NDP_ExtSrc_CheckDPSource (00160dd34) has no dedupe except
   desc[0xc]==-1 (ctrc; ours is 1). State 9: FillFrameDataSwDec
   builds frameinfo from the descriptor (phys desc[0x1c..]) and
   Display runs per submit (gate desc[0x1b]=0) — no dedupe.
   Helper default g_w0all=9.
2. Pacing: decoder free-runs (~200fps bursts; no PTS sync into
   fakesink). In-probe schedule dropping submitted only 46/381
   frames (schedule-runaway bug, then burst drops). Fix: probe
   enqueues (desc copy + ref'd GstBuffer), worker thread submits
   at pacing rate; ring-full backpressure waits instead of
   dropping (throttles decode like a queue element), SCHED_FIFO
   worker. Result: submit=381 drop=0 at 30/1 (oa-full.log counters).
3. Planes: fb0 held the omi-era DirectFB frame; skin presents
   fb1 page1 (page0 stale). SYS sub copy is zero + blend flags
   clear after DisplayInit (kernel-probe evidence) — the
   freeze-era ghost was stale sub blend masked by (1). Takeover
   start now kernel-wipes fb0/fb1/fb2 via oa-peekpoke
   (tools/boot/kernel/) before the stack starts.

Kernel module loading: the vendor loader reads __this_module
init@+0xe8/exit@+0x1e8; generic 4.9.118 builds emit +0xdc/+0x1c4
(load_module NULL-deref + module_mutex wedge, 3x recovered by
reboot). patch_this_module.py rewrites the two relocs; vermagic
exact. oa-trace kprobes on MPEG2IP_SetFBAddr /
KER_FR2IP_DRM_SET_DP_SOURCE proved the single-submit freeze
before (2) (hits=1 per run pre-fix, 381 post-fix).

Panel evidence: owner saw red/green/blue/white test clip
full-screen in sequence (video plane = decoded clip); skin-flow
boot intro 381/381 submits drop=0 (oa-full.log counters, EOS
clean, player done status=0). "Omi animation" reports during
intro were the clip itself (screen recording of the Omarchy home
UI; blink then static tail) — no hidden plane found (carveout/
gap/RAM density scans; fb0/fb2 zeroed, fb1 = skin). Quadrant
marker clip submitted 141/141; owner webcam photo confirmed
full-frame quadrants + border (no crop). The old screen-recording
placeholder was replaced first by a generated OMARCHY wordmark
animation (8s/240f) and then, later on 2026-12-15, by the real
upstream Eyes Wide intro (see next section). Harness 11/11 PASS
(takeover stage updated to full-kill semantics: appmgr/omi dead
after dwell, respawn on restore) at that point.

## Update 2026-12-15: real upstream Eyes Wide intro + offline jail UI

The upstream reference's default wallpaper intro is
`wallpapers/last-horizon/01-eyes-wide.mp4` (1280x720@24, 132
frames, 5.5 s, source sha256
`38f32843783205876ce303c23419d306a51c25c0ad42ec601e9ca77db587aa82`,
now kept at `launcher/omarchy/wallpapers/last-horizon/01-eyes-wide.mp4`).
Trying to feed the MP4 directly to the vendor GStreamer stack is not
viable: normal plugin loading has no `qtdemux`/isomp4; `libgstlibav`
loads only with `LD_PRELOAD=/lib/librt.so.1` (its `mq_send`
dependency) and then exposes `avdemux_mov_mp4_m4a_3gp_3g2_mj2`, but
standalone `filesrc ! avdemux_mov_... ! h264parse` fails with
`plistSupportCodec is NULL` / `streaming stopped, reason not-linked`
(and has no `avdec_*` software decoder). The helper pipeline remains
`filesrc ! h264parse ! omx_nvt_video_dec` and needs Annex-B H.264.

`openaurora/tools/re/make_wallpapers.py` now converts the source MP4
to `openaurora/ui/wp0intro.h264` (output kept if newer than source):
`1920x1080@30`, High@L4.0, yuv420p, all-intra/no B-frames, x264 CRF
28 (`-g 1 -keyint_min 1 -bf 0 -refs 1 -x264-params weightp=0`),
165 frames, 5.5 s, sha256
`4bd73a9a2568ec08b7f7606c827d4dc77c2a026c6659969f3c38a4ead05c360c`.
This replaces the generated 8 s/240f wordmark placeholder; all-intra
matches the previously TV-verified geometry and avoids MFC skipped-MB
ghost artifacts.

Offline verification in the jail sysroot:
`qemu-omarchy-drive.py` stages `oa-introplay` and runs `oa-mockdev`
under `--root /tmp/opencode/tvroot-jail` with `QEMU_LD_PREFIX` for the
nested helper; `sim_display` now publishes `display` v2 so the
ui_engine warning is gone. `--expect-intro` / `--expect-intro-done`
checks the real UI flow: boot screen skip -> `intro: playing` with
`wp0intro.h264` -> 165 `DP_SOURCE` submits on mock card0 -> captured
frames with transparent alpha-0 canvas around opaque UI panes -> EOS
`done frames=165`, `player done status=0 quit=0` -> opaque still
wallpaper repaint (`last.png`). The jail-env stage result:
`omarchy UI intro (jail env) PASS`, 24 frames, 165 DP_SOURCE,
`transparent_ui=True`, `last_opaque=True`, `done_frames=165`,
`player_ok=True`. Full `qemu-firmware-harness.py` is **12/12 PASS**
(including the new stage) on 2026-12-15; host `check-wp-intro` and
`check-boot-screen` pass. No TV contact in this slice.

## Resolution 2026-12-16: fb0 conversion bypass (FR2IP scan garbles full-kill)

On-TV screencaps (`oa-vidcap screen`) during standalone and boot
intro playback showed the FR2IP desc-scan path (state-9 submits)
garbling under full-kill takeover: solid green top half, static
bottom with the HDMI source ghosting through, then grey banding
after PRE14/WARM variants. Dec-15 “solved” panel evidence was
under freeze-takeover (stock registrations/fb63 alive); the Dec-16
helper skipped SETPLANE when plane 55 had no fb, leaving window
geometry to stale kernel FR2IP ctx. Firmware contracts rechecked
(read-only Ghidra, nondovi MD5 fded7005…): `_Extsrc_CloseFr2ip`
@0x61d238 gates `KER_FR2IP_DRM_Close` on `VPL_FR2IP_IsAvailable`
@0x640a2c returning 0 (devid present in the 16-byte SRC table,
`gstSrcInputSetting` .bss @0x11eb54, type field 8 == 5); with stock
registrations released the entries stay zeroed, so PRE14 close
never closes (lever (1) from the ghost section — still open, and
the kgrep/kallsyms path to it oopses in `mod_find_symname` with
loaded modules, leaving probed modules in Loading state).

Key measurements: MFC NV12 output in memory is *perfect* (frame-0
VA dump and frame-90 dump compared to ffmpeg reference: Y MAD 0.0
at stride 2048, chroma NV12 interleaved MAD 0.0) — but by frame
~90 the VA contents are deterministic garbage (MAD ~68 vs every
reference frame; chroma mean collapses to ~24 vs ~128 valid).
Format tag (cColor 4→hw 0x1202 vs remapped 2→0x1110), PRE14,
WARM, SUBNEXT, CSC mode and ring depth all still garble in
different patterns; the scan config, not the desc, is wrong.

Fix in `oa-introplay`: default scanout is now a CPU conversion
bypass (`OA_INTROPLAY_NOFB0=1` restores the FR2IP path):

- Probe copies the NV12 planes synchronously into per-slot staging
  (ring depth 3→2 usable; buffer still valid at delivery — later
  converts from the desc VA race MFC reuse and tear/garble).
- `gst_buffer_map` around the copy (dmabuf DMA_BUF_IOCTL_SYNC);
  `NDALex_GPU_Cache_Invalidate` when resolvable, else the
  cacheflush syscall. A sample re-read detects copies torn by an
  in-flight rewrite and recopies once.
- Validation in the probe: whole-frame and per-half chroma means
  must stay in [72,184], Y mean ≥ 6, and sampled horizontal HF
  must stay ≤ 6 (valid ≈1.0, garbage ≈38–57). Garbage frames are
  dropped (last good frame held; 55–62 drops per play, mostly the
  deterministic garbage tail from ~frame 85). A post-conversion
  green-dominance check (G − (R+B)/2 > 45) holds the previous page
  instead of panning to a garbage page.
- Worker converts NV12→XR24 (BT709 limited, NEON Q6 fixed point
  with scalar fallback) into alternating `/dev/fb0` pages
  (1920×1080, line 7680, 3 pages) and pans with
  `FBIOPAN_DISPLAY`; `msync` before pan. EOS clears fb0 to
  transparent and pans page 0 (skin fb1 home covers cleanly).
- Prime black-frame decode is on in fb0 mode (decode-only; the
  primed frame is skipped, conditioning MFC buffers).

Verified on-TV: standalone screencaps coherent at every sample
(garbage frames dropped, animation smooth — owner-confirmed),
then boot intro via takeover start (skin-spawned): owner-confirmed
“smooth, no green” on the panel; log shows the expected garbage
drops in the tail. `ui.omarchy.intro=on` restored in native +
acceptance confs (bundle stage confs regenerate from templates;
the deployed bundle’s stage confs still carry `off` until the next
bundle rebuild). Host `check-wp-intro` passes; ARM helper
sha256 `67cf5a7b…` (pan-log build deployed and owner-verified;
further local builds differ only in logging).

Operational note: `reload-suite` intermittently wedges in the
display-cleanup stop retry loop; the supervisor then misses
heartbeat, the watchdog resets the set, and it boots stock
(`/conf/oa_safe`). Recover with `takeover-full.sh start`. Root
cause of the wedge is not yet established; prefer full
start/restore cycles over reload-suite for now.

Startup cover: `takeover-full.sh start` now runs the new
`oa-planemute 1` (DRM mute ioctl 0xc00c6455 {55,1,1}) right after
manifest/binary verification, before the kill/wipe/load phases,
so the panel is black instead of showing the last HDMI source
while the replacement loads (~10–20 s). `mod_source` unhides
plane 55 on HDMI lock; the fb1 home covers it after intro EOS.

## Addendum 2026-12-17: cache-invalidate resolution failure root-caused

Runtime-takeover replays log `cache invalidate unavailable` at helper
startup and drop ~110 garbage frames/play (head cluster frames
~3–34 plus tail ~115–125; owner-observed skips, fade normal once
runtime EGL enabled). A dlopen probe on-TV (plain and wp_intro-spawn
env) shows why: `dlopen(libNDAL_EX.so, RTLD_NOW|RTLD_GLOBAL)` fails
with `libNDAL3.so: undefined symbol: snd_ctl_elem_value_set_integer`
— eager binding needs libasound, absent in the standalone helper's
scope. `RTLD_LAZY` loads and `dlsym` finds
`NDALex_GPU_Cache_Invalidate` (0x4db5c3ed); NDAL3-preload then EX/NOW
also works, which is why the worker retry usually recovered and the
syscall(0xf0002) fallback covered the rest.

Fix: both resolution sites in `oa-introplay.c` now use `RTLD_LAZY`
(main fb0_init path + worker retry). Post-fix replay: unavailable
count 0 (was 1/play), drops 103 vs 113/112/111 pre-fix — within the
known run variance. Conclusion: the unavailable log was the
RTLD_NOW binding failure, but frame drops are the established
MFC in-place-reuse race (validation drops; Dec-13 cold plays dropped
55–62 mostly tail), aggravated at runtime by inherited stock
decoder buffers. Invalidate resolution alone does not cure drops.

## Addendum 2026-12-17 (2): drop-band forensics; stock MSE chain

Instrumented validation (per-stage counters + dropwhy logs):
drops are HF-dominated (79/113) with sane means; the top-64KB
stability sample never fires (stab=0). Staging dumps prove the
layout is correct raster-2048 and written regions are bit-exact
vs host decode (MAD 0.00), while unwritten bands (sharp
MB-aligned boundaries, position varies per frame/encode) contain
never-written DRAM noise. A physical read via oa-mem (amode0
ioremap) of the same frame is byte-identical to the VA read
(MAD 0.0): bands are unwritten at push, not cache/alias artifacts.
Descriptor phys (dw28/29) rotates per frame (pool), VA constant;
gst buffers are 32-byte descriptors, planes are side allocations.

Ruled out on-TV (drops unchanged): full double-copy coherence,
5ms settle-gap retries ×8, chunked (256KB) invalidate,
fakesink sync=true, realtime pipe-feeder pacing (worse: 66),
multi-prime ×16 pool wash, queue(10MB)+enable-task-rr=1.
Worker late-copy via appsink pull halved intra drops in one run
(23 by f46) but the vendor allocator unmaps the desc VA under a
held GstBuffer ref (SIGSEGV verified; thread-local guard added),
and phys reads are either too slow (amode0 ioremap chunks,
watchdog) or unreachable (amode1 direct-map delta wraps for the
carveout phys range). All-intra encode drops less (45 vs ~105
GOP60) but still bands.

Stock reference (ICE_MsePlayerSetStreamConfig @0x769a64,
aurora.elf MD5 64c25234...): appsrc(name=video_src,
stream-type=0, format=3, block=1, max-bytes=20MB) → queue
(name=video_queue, max-size-bytes=10MB) → omx_nvt_video_dec
(enable-task-rr=1) → nvtvideosink (name=video_playsink). Queue
and rr alone do not cure our path; the untested remainder is
appsrc PTS-paced pushes plus the vendor sink's late consumption
(it reads desc VA at FR2IP submit time). Helper restored to the
probe-copy architecture (counters kept); drops at shipping
baseline (GOP60 ~105/play). One runtime takeover watchdog-reset
also observed during a reload-suite in this session (previously
noted wedge; prefer reload ui_omarchy / full cycles).

## Addendum 2026-12-17 (3): stock-chain replication + fps ruled out

Replicated the stock input chain in the helper (appsrc
frame-aligned AU pushes with block=true, queue 10MB,
enable-task-rr=1, fakesink): drops unchanged (114 vs 113 GOP60
baseline). Also tested: worker late-copy via appsink pull
(halved intra drops in one run, then VA-unmap SIGSEGVs; guarded
with thread-local fault traps), 100ms pre-copy drain delay
(no effect), and SPS VUI fixed_frame_rate_flag: our encodes
signal time_scale=60/tick=1 but flag=0 (filter timebase
1/1200000); a bit-patched SPS with flag=1 plays identically
(113 drops) — fps signaling is not the cause. Helper restored
to probe-copy + fakesink (appsrc/feeder/phys paths removed;
per-stage counters and chunked invalidate kept). Remaining
untested stock element: nvtvideosink's own late consumption
(it wedges in NDAL3 DRM init under takeover, so it cannot be
the production display path here).

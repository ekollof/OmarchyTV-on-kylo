# GL/EGL present path in mod_display — 2026-12-13

Status: current (implemented behind config, default CPU; host+Mesa
verified offline, on-TV pending takeover reopening)
Last verified: 2026-12-13
Evidence class: host (build/link, Mesa scene probe) + qemu (CPU
fallback regression). No TV contact (takeovers halted).

## Why

Animations (boot fade, scene transforms types 1–8, theme transitions)
were sampled per-pixel on CPU in `warp_scene`/`slide_scene`
(~35–60 ms/frame at 1080p, worse with text). The vendor does this in
a GL texture shader; EGL-WINDOW-2026-11-01 proved the same quad on
this set's Mali at 50 Hz with a cached texture and no per-frame fb
copy. Present is now offloadable to the GPU.

## Design (modular, opt-in)

`display.renderer=egl` (default `cpu`, unchanged behavior):

- A worker thread inside `mod_display` owns the `oa_scene_gles`
  context (Mali native window on fb1; probe profile enforced:
  /dev/fb1, 1920×1080, virtual 1920×2160, 32bpp, mirror/verify off —
  otherwise log + CPU fallback). Environment for the winsys is set
  process-locally by the worker: `FRAMEBUFFER_2=/dev/fb1`,
  `MALI_MAU_SWITCH=0,0,0,0,0` (existing primary two buffers).
- `present()` posts one job {type, progress, upload mode, dirty
  rect} and waits for its completion ticket — the committed-frame
  promise of the existing API is preserved (EGL-WINDOW gate). The
  loop thread blocks in present() while the worker reads the scene
  canvas, so no canvas lock is needed (all draws are loop-thread).
  Coalescing is inherent: one job in flight, next present waits.
- Upload modes: full render-with-input (first frame / full dirty /
  transform with changed scene), partial `oa_scene_gles_upload` of
  the dirty rect + cached-texture render (identity frames), or
  cached-texture render only (transform progress steps — the GPU
  animation case, zero upload).
- Any submit/open failure disables EGL, stops the worker, and
  present() falls back to the CPU path for that frame.
- Lifecycle: worker created in m_start after the layer opens,
  stopped (joined, EGL closed on the worker thread) in suspend,
  quiesce cleanup (before snapshot restore/fb close), stop, and
  recreated on resume. ABI3 quiesce stays nonblocking: joining
  happens on the existing cleanup worker thread.
- `mod_display_fb` (OA_DISPLAY_NO_PLAT) and direct-compile unit
  tests exclude EGL by guard; CPU path is byte-identical.

## Verification

- Host: `mod_display.so` links EGL (Mesa headers/libs present);
  `scene-gles-mesa` probe still passes (types 7/8 renders ~21 ms on
  llvmpipe — host numbers only).
- Full host suite rc=0 (CPU path byte-identical regression).
- On-TV (acc22 + `display.renderer=egl`, `display.profile=1`):
  `egl: Mali window present worker ready (1920x1080)`; first full
  upload present 53 ms, then partial-upload presents 16–21 ms
  (CPU path was ~35 ms scene + mirror/sync/pan); boot animation and
  home render correctly through GL (evidence:
  `analysis/qemu-omarchy-2026-12-13/gl-tv-*.png`); vendor fallback
  skin presents also go through EGL after a skin switch. Control
  responsive throughout; supervisor stable (no fallback). CPU
  97.6% idle at rest (loadavg ~15 is this kernel's baseline under
  our stack in both present modes, cause not pursued).
  Transform-type (1–8) presents were not exercised by the switch
  test (no type>0 presents logged); that path rests on the Mesa +
  window-probe evidence. Stock restored + reboot-verified
  (2149/1783), staging removed.

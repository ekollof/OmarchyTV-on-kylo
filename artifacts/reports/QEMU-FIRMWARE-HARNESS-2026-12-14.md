# Mockable qemu firmware harness (oa-mockdev + oa-nambroker)

Status: current
Last verified: 2026-12-14
Evidence class: firmware (Ghidra: ntkndpcodec.ko, libomxnvtvideodec.so,
libgstreamer-1.0.so.0, ntkndpdrm.ko, ntkdriver_nondovi.ko, libgstomx.so,
libnam/libnpc) + qemu (ARM binaries on TV userland) + host.

## What it is

`openaurora/tools/qemu-firmware-harness.py` runs the vendor firmware
stack offline under qemu-arm-static against mocks implemented from
recovered kernel/driver contracts (firmware-first; no guessing):

- `oa-mockdev` (LD_PRELOAD): `/dev/video10` MFC queue + descriptor
  fill, `/dev/dri/card0` plane ioctls, `/dev/fb0/1/2` memfd
  framebuffers. Contracts from `ntkndpcodec.ko` (`vidioc_dqbuf`,
  `ndp_mfc_fill_v4l2_drm`, `ndp_mfc_update_control_cb.part.5`,
  `vidioc_subscribe_event`) and `libomxnvtvideodec.so` `vdec_v4l2_*`
  wrappers (new Ghidra projects `ghidra_codec`, `ghidra_omxdec`,
  `ghidra_gstcore`, `ghidra_appmgrbin` in artifacts/workbench).
- `oa-nambroker`: NAM manager wire server (see NAM-REPLACEMENT).

## Stage results (2026-12-14 run, harness rc=0)

| stage | result |
|---|---|
| mockdev probe (host + ARM/qemu) | PASS |
| nambroker fake wire client (host + ARM) | PASS |
| vendor libnam client vs broker (join/sendCommand/exit rc=0) | PASS |
| gst-omx decode to EOS under mockdev (420 frames, desc seq 419) | PASS |
| sim_display stack (existing qemu-omarchy-drive) | PASS |
| oa-introplay pad-probe replay under mock | XFAIL (below) |
| nvtvideosink under mock | XFAIL (below) |
| aurora.elf boot probe | XFAIL (below) |

Logs: `artifacts/analysis/qemu-firmware-harness/2026-12-14/`.

## MFC mock semantics (recovered)

- Queue model (`vidioc_dqbuf`): type2 = ES reclaim (`dq-es`, only
  after the frame was produced), type1 = frame dequeue (`dq-fb`,
  sequence = dev counter, buffer recycled); empty frame queue at
  input-EOS returns success with `flags |= 0x80000000` and index
  untouched (-1), subsequent calls -EIO. Component checks
  `index == -1` for this EOF buffer.
- Events (subscribe handler): type1 VIDEO_INFO (first: w/h at
  event+8/+12 → BufferFlag), type6 CAPTURE_DONE (frame ready;
  produced at DQEVENT delivery in the mock), type7 NOT_SUPPORT
  (seq byte 2..5 → vendor EventError codes 0x90000011..14 in
  gstomx — not used for frames). Poll must raise POLLPRI only
  while events are pending, else the component reprocesses a
  stale event in a spin loop.
- Descriptor (420B, `ndp_mfc_fill_v4l2_drm`): w/h at [3..6]/[0x11/12],
  strides [0x13/14], phys [0x1c..1e] (mock: memfd offsets
  0x70000000+idx*16MB), counter [0xc], cookie [0x66], tail magic
  0x1234abcd [0x68]; fetched via G_EXT_CTRLS 0xa40014 after DQBUF.
- Ctrl 0xa4001f queue entry: [0]=4, [2]=status (byte checked
  2..5), [7]@+28 = payload size (gstomx gates fill on it).
- Buffers are mmap-able on the video10 fd at desc phys offsets
  (component `mmap64(fd, phys&~0xfff)`), backed by a sparse memfd.

## XFAIL analyses

### gstomx drops all frames before srcpad push

Under mock, the component dequeues all 421 frames (desc fetches,
DQBUF type1 counts) and gstomx logs `Finished frame: ok` ×421, yet
`gst_video_decoder_drop_frame` drops every frame (videodecoder
debug: dropping frame 0.000, 0.033, …) and filesink receives
0 bytes. Localized further: the output port allocates only
**1 buffer of size 4096** (`Allocating 1 buffers of size 4096 for
mfc0 port 1` in gst debug), so after the loop acquires it the
port queue head is NULL and the `*(port+0x1c) == 0` branch in
`gst_omx_video_dec_loop` drops the frame — every frame. The
pool itself is created (`Trying to use pool …` → populate OK);
the port-definition buffer count/size (`nBufferCountActual=1`,
`nBufferSize=4096` from the base-component def via
`gst_omx_port_update_port_definition` → GetParameter
0x2000001) never gets raised to frame-sized/multi-buffer under
mock, although the same gstomx/component binaries push frames
on TV. Consequence: `oa-introplay`'s pad probe sees no buffers
under mock (frames=0, no DP_SOURCE ioctls), although the same
binary counted ~380 on TV. Next step (not done): trace who
should raise the output port def count/size at reconfigure
(component Constructor defaults vs SetParameter(0x2000001)
base-component handling vs gstomx core's constructed def) and
what mock S_FMT/parseinfo state it depends on.

### nvtvideosink NDAL3 init

Sink opens card0, issues DRM ioctls 0x641e and 0xc04064a0 (×2,
acked by mock with zeroed structs), prints default panel
1920x1080, then SIGSEGVs in NDAL3 init. Needs the NDAL3
privserver protocol + plane-info struct semantics recovered
(firmware-first) before the sink can proceed offline.

### aurora.elf boot

Prints `sdkVersion: 1.10.0` then hangs with no device activity:
waits on privserver/NDAL/Mali services that do not exist offline.
Full boot needs those mocks (multi-week RE); the harness records
the probe result each run.

## introplay fixes landed with the harness

- GstState enum is standard (jump table in
  `gst_element_state_get_name`): 3=PAUSED, 4=PLAYING. Helper now
  requests PLAYING (4); PAUSED flowed on TV only accidentally
  (preroll-only decode under qemu clock behaviour differs).
  Re-verify on TV at next reopened window.
- Pad-probe discrimination by probe-type bit (BUFFER=0x10 per
  `gst_pad_probe_info_get_buffer`) instead of GstBuffer GType
  compare (fragile across libgstreamer instances).
- Descriptor acquisition handles both native mode (word0 =
  descriptor pointer) and copy mode (word0 = small enum,
  descriptor at buffer start).
- Main context is iterated in the wait loop (pipeline clock /
  async state completion); libgstreamer dlopened by soname.

## Repro

`python3 openaurora/tools/qemu-firmware-harness.py` (~4 min).
Requires artifacts/workbench/rootfs extract + cross toolchain +
qemu-arm-static. TV is not touched.

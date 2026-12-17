/* Wallpaper intro player: Annex-B H.264 elementary stream decoded
 * by the oa-introplay helper subprocess (firmware GStreamer 1.4.5
 * + OMX hardware decoder; helper replays the vendor sink's DRM
 * plane ioctls per frame — see tools/boot/oa-introplay.c) and
 * presented on the hardware video plane; the skin keeps its
 * canvas transparent around the panes while playing so the plane
 * shows through. Subprocess (not in-process) because every
 * CPU-readback route stalls or races on this firmware (appsink
 * preroll deadlock, dmabuf-descriptor buffers, MFC in-place VA
 * reuse) — probed on-TV. ES files are demuxer-free: the firmware
 * GStreamer lacks a usable MP4 demuxer (libgstlibav's avdemux_mov
 * needs LD_PRELOAD librt and fails standalone without NVT callback
 * state; no software decoder). No oa-introplay helper is a clean
 * ENODEV at start. */
#ifndef OPENAURORA_WP_INTRO_H
#define OPENAURORA_WP_INTRO_H

typedef struct oa_wp_intro oa_wp_intro;

/* w/h/fps describe the elementary stream (known for our assets).
 * Returns 0 and *out set on success; ENODEV when no gst-launch
 * binary exists, EINVAL/ENOENT/EIO otherwise. */
int oa_wp_intro_start(oa_wp_intro **out, const char *es_path,
                      int w, int h, int fps_num, int fps_den);
/* Nonzero while the clip is playing on the hardware video plane
 * (the caller keeps its own canvas transparent for the wallpaper
 * region so the plane shows through under the UI). */
int oa_wp_intro_playing(const oa_wp_intro *f);
/* Nonzero once EOS or a fatal decode error was reached. */
int oa_wp_intro_done(const oa_wp_intro *f);
/* Nonzero once the helper has presented its first frame (ready byte
 * on its stdout pipe). The skin holds a transparent cover until then
 * so no home frame can flash between boot fade-out and intro. */
int oa_wp_intro_ready(const oa_wp_intro *f);
/* Stops the thread, terminates the child, frees everything. */
void oa_wp_intro_stop(oa_wp_intro *f);

#endif

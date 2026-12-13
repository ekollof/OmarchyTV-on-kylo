/* Wallpaper intro player: Annex-B H.264 elementary stream decoded
 * by a gst-launch-1.0 subprocess (firmware GStreamer 1.4.5 + OMX
 * hardware decoder -> nvtvideosink) presenting on the hardware
 * video plane; the skin keeps its canvas transparent around the
 * panes while playing so the plane shows through. Subprocess (not
 * in-process) because every CPU-readback route stalls on this
 * firmware: in-process appsink never prerolls and filesink/fdsink
 * stall on dmabuf mapping — probed on-TV. ES files are
 * demuxer-free: the firmware ships no MP4 demuxer. No gst-launch
 * binary is a clean ENODEV at start. */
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
/* Stops the thread, terminates the child, frees everything. */
void oa_wp_intro_stop(oa_wp_intro *f);

#endif

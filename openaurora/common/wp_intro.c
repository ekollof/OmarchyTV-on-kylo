/* Wallpaper intro player; see wp_intro.h. Subprocess design: the
 * vendor gst-launch-1.0 + omx_nvt_video_dec + nvtvideosink presents
 * decoded frames on the hardware video plane (no CPU mapping of
 * dmabuf frames — every CPU-readback route stalls on this firmware:
 * in-process appsink never prerolls, filesink/fdsink stall after
 * one page). The skin keeps fb1 transparent during playback so the
 * video plane shows through under the UI panels, like upstream's
 * wallpaper video layer. Requires libnpc preloaded for nvtsink. */
#ifndef _GNU_SOURCE
#define _GNU_SOURCE
#endif
#include "openaurora/wp_intro.h"

#include <errno.h>
#include <fcntl.h>
#include <pthread.h>
#include <signal.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/types.h>
#include <sys/wait.h>
#include <time.h>
#include <unistd.h>

struct oa_wp_intro {
    pthread_t thread;
    int thread_started;
    volatile int quit;
    int done;
    int start_rc;

    char *path;
    pid_t child;
};

static int     gst_launch_exists(void)
{
    static const char *const paths[] = {
        "/vendor/lib/gstreamer/bin/gst-launch-1.0", NULL
    };
    for (int i = 0; paths[i]; i++)
        if (access(paths[i], X_OK) == 0)
            return 1;
    return 0;
}

static void set_vendor_env(void)
{
    if (access("/vendor/lib/gstreamer", F_OK) == 0) {
        setenv("LD_LIBRARY_PATH", "/vendor/lib:/vendor/lib/gstreamer", 0);
        setenv("GST_PLUGIN_PATH",
               "/vendor/lib/gstreamer/gstreamer-1.0:/vendor/lib/gstreamer/gstreamer-1.0_ext", 0);
        setenv("GST_OMX_CONFIG_DIR", "/vendor", 0);
        if (access("/vendor/lib/nlib/libnpc.so", F_OK) == 0)
            setenv("LD_PRELOAD", "/vendor/lib/nlib/libnpc.so", 0);
    }
    if (access("/buffer", F_OK) == 0)
        setenv("GST_REGISTRY", "/buffer/openaurora-gstreg.bin", 0);
}

static void player_main(struct oa_wp_intro *f)
{
    char loc[640];
    snprintf(loc, sizeof loc, "location=%s", f->path);
    const char *bin = "/vendor/lib/gstreamer/bin/gst-launch-1.0";
    pid_t pid = fork();
    if (pid == 0) {
        int devnull = open("/dev/null", O_WRONLY);
        if (devnull >= 0) {
            dup2(devnull, STDOUT_FILENO);
            close(devnull);
        }
        execl(bin, "gst-launch-1.0",
              "filesrc", loc, "!",
              "h264parse", "!", "omx_nvt_video_dec", "!",
              "nvtvideosink", (char *)NULL);
        execlp("gst-launch-1.0", "gst-launch-1.0",
               "filesrc", loc, "!",
               "h264parse", "!", "omx_nvt_video_dec", "!",
               "nvtvideosink", (char *)NULL);
        _exit(127);
    }
    if (pid < 0) {
        f->start_rc = EIO;
        f->done = 1;
        return;
    }
    f->child = pid;
    f->start_rc = 0;
    fprintf(stderr, "wp_intro: decoder running (pid %d)\n", (int)pid);
    int status = 0;
    /* Watchdog: under our takeover the vendor sink can wedge inside
     * NDAL3 DRM init (single thread blocked on a unix-socket read,
     * probed on-TV) — the child then never EOSes and done never
     * fires. Kill it after 25 s (clip 14 s + startup grace) so the
     * caller repaints the still instead of holding a transparent
     * canvas over the live source plane forever. */
    int waited_ms = 0;
    while (!f->quit) {
        pid_t r = waitpid(pid, &status, WNOHANG);
        if (r == pid)
            break;
        struct timespec ts = { 0, 50000000 };
        nanosleep(&ts, NULL);
        waited_ms += 50;
        if (waited_ms >= 25000) {
            fprintf(stderr, "wp_intro: watchdog kill after 25s\n");
            f->quit = 1;
            break;
        }
    }
    if (f->quit) {
        kill(pid, SIGTERM);
        for (int i = 0; i < 40; i++) {
            if (waitpid(pid, &status, WNOHANG) == pid)
                break;
            struct timespec ts = { 0, 50000000 };
            nanosleep(&ts, NULL);
        }
        kill(pid, SIGKILL);
        (void)waitpid(pid, &status, 0);
    }
    fprintf(stderr, "wp_intro: player done status=%d quit=%d\n",
            WIFEXITED(status) ? WEXITSTATUS(status) : -1, f->quit);
    f->child = -1;
    f->done = 1;
}

static void *player_thread(void *v)
{
    player_main(v);
    return NULL;
}

int oa_wp_intro_start(oa_wp_intro **out, const char *es_path,
                      int w, int h, int fps_num, int fps_den)
{
    (void)w; (void)h; (void)fps_num; (void)fps_den; /* sink-paced */
    if (!out || !es_path || !es_path[0])
        return EINVAL;
    *out = NULL;
    if (!gst_launch_exists() && access("/usr/bin/gst-launch-1.0", X_OK) != 0
        && access("/usr/bin/gst-launch-1.1", X_OK) != 0)
        return ENODEV;
    struct oa_wp_intro *f = calloc(1, sizeof *f);
    if (!f)
        return ENOMEM;
    f->child = -1;
    f->path = strdup(es_path);
    if (!f->path) {
        free(f);
        return ENOMEM;
    }
    set_vendor_env();
    if (pthread_create(&f->thread, NULL, player_thread, f) != 0) {
        free(f->path);
        free(f);
        return EIO;
    }
    f->thread_started = 1;
    /* Brief verdict wait in case the pipeline dies instantly. */
    for (int i = 0; i < 25 && !f->start_rc && !f->done; i++) {
        struct timespec ts = { 0, 20000000 };
        nanosleep(&ts, NULL);
    }
    if (f->done && f->start_rc) {
        int rc = f->start_rc;
        oa_wp_intro_stop(f);
        return rc;
    }
    *out = f;
    return 0;
}

int oa_wp_intro_playing(const oa_wp_intro *f)
{
    return f && f->thread_started && !f->done;
}

int oa_wp_intro_done(const oa_wp_intro *f)
{
    return !f || f->done;
}

void oa_wp_intro_stop(oa_wp_intro *f)
{
    if (!f)
        return;
    f->quit = 1;
    if (f->thread_started) {
        /* Bounded join: the thread polls waitpid at 50ms and kills
         * the child on quit, so this is normally prompt. Never stall
         * the caller's loop (supervisor heartbeat) on a wedged child:
         * on timeout leak the player (documented retention). */
        struct timespec ts;
        clock_gettime(CLOCK_REALTIME, &ts);
        ts.tv_sec += 3;
        if (pthread_timedjoin_np(f->thread, NULL, &ts) == 0) {
            f->thread_started = 0;
        } else {
            if (f->child > 0)
                kill(f->child, SIGKILL);
            ts.tv_sec += 2;
            clock_gettime(CLOCK_REALTIME, &ts);
            ts.tv_sec += 2;
            if (pthread_timedjoin_np(f->thread, NULL, &ts) == 0) {
                f->thread_started = 0;
            } else {
                pthread_detach(f->thread);
                return; /* leak f deliberately; never touch again */
            }
        }
    }
    free(f->path);
    free(f);
}

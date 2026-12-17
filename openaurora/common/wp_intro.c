/* Wallpaper intro player; see wp_intro.h. Subprocess design: the
 * oa-introplay helper decodes with the vendor OMX decoder and
 * replays the sink's DRM plane ioctls itself (nvtvideosink blocks
 * in NDAL3 DRM init under takeover; CPU-reading the planes races
 * the MFC's in-place VA reuse). The skin keeps fb1 transparent
 * during playback so the video plane shows through under the UI
 * panels, like upstream's wallpaper video layer. */
#ifndef _GNU_SOURCE
#define _GNU_SOURCE
#endif
#include "openaurora/wp_intro.h"

#include <errno.h>
#include <fcntl.h>
#include <poll.h>
#include <pthread.h>
#include <sched.h>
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
    volatile int ready;
    int start_rc;

    char *path;
    pid_t child;
    int fps_num, fps_den;
};

static const char *helper_path(void)
{
    static const char *const paths[] = {
        "/buffer/oa-introplay", "./oa-introplay", NULL
    };
    const char *env = getenv("OA_INTROPLAY");
    if (env && env[0] && access(env, X_OK) == 0)
        return env;
    for (int i = 0; paths[i]; i++)
        if (access(paths[i], X_OK) == 0)
            return paths[i];
    return NULL;
}

static void set_vendor_env(void)
{
    /* Force-set (overwrite): at cold boot the inherited stock env has
     * GST_PLUGIN_PATH_1_0/GST_PLUGIN_SCANNER set with stock-relative
     * paths and no GST_PLUGIN_PATH/GST_OMX_CONFIG_DIR, which leaves
     * the registry empty (no elements, pad probe fails) even though
     * the same helper works from a shell env. */
    if (access("/vendor/lib/gstreamer", F_OK) == 0) {
        setenv("LD_LIBRARY_PATH", "/vendor/lib:/vendor/lib/gstreamer", 1);
        setenv("GST_PLUGIN_PATH",
               "/vendor/lib/gstreamer/gstreamer-1.0:/vendor/lib/gstreamer/gstreamer-1.0_ext", 1);
        setenv("GST_PLUGIN_PATH_1_0",
               "/vendor/lib/gstreamer/gstreamer-1.0:/vendor/lib/gstreamer/gstreamer-1.0_ext", 1);
        setenv("GST_PLUGIN_SCANNER",
               "/vendor/lib/gstreamer/libexec/gstreamer-1.0/gst-plugin-scanner", 1);
        setenv("GST_OMX_CONFIG_DIR", "/vendor", 1);
        {
            /* Preload librt (mq_send for libnvttps via libgstlibav)
             * and libnpc (NPCClientInterface for libgstnvtsink),
             * preserving any inherited preloads. */
            const char *orig = getenv("LD_PRELOAD");
            char merged[512] = "";
            if (access("/lib/librt.so.1", F_OK) == 0)
                snprintf(merged, sizeof merged, "/lib/librt.so.1");
            if (orig && *orig && !strstr(orig, "librt.so") &&
                !strstr(orig, "libnpc.so")) {
                size_t used = strlen(merged);
                snprintf(merged + used, sizeof merged - used, "%s%s",
                         used ? ":" : "", orig);
            }
            if (access("/vendor/lib/nlib/libnpc.so", F_OK) == 0 &&
                !strstr(merged, "libnpc.so")) {
                size_t used = strlen(merged);
                snprintf(merged + used, sizeof merged - used, "%s%s",
                         used ? ":" : "", "/vendor/lib/nlib/libnpc.so");
            }
            if (merged[0])
                setenv("LD_PRELOAD", merged, 1);
        }
    }
    if (access("/buffer", F_OK) == 0) {
        /* GST_REGISTRY_1_0 (stock env: /tmp/gst-registry.bin) shadows
         * GST_REGISTRY when present; force both to the bundle registry
         * so the child uses the populated one instead of a fresh scan
         * that misses elements at cold boot. */
        setenv("GST_REGISTRY", "/buffer/openaurora-gstreg.bin", 1);
        setenv("GST_REGISTRY_1_0", "/buffer/openaurora-gstreg.bin", 1);
    }
}

static void player_main(struct oa_wp_intro *f)
{
    char fps[32];
    snprintf(fps, sizeof fps, "%d/%d", f->fps_num > 0 ? f->fps_num : 30,
             f->fps_den > 0 ? f->fps_den : 1);
    const char *bin = helper_path();
    /* Ready pipe: helper writes one byte to stdout after its first
     * presented frame; parent sets f->ready. Falls back to /dev/null
     * when the pipe cannot be created (ready then never fires and
     * the caller's startup timeout takes over). */
    int ready_pipe[2] = { -1, -1 };
    if (pipe(ready_pipe) != 0)
        ready_pipe[0] = ready_pipe[1] = -1;
    pid_t pid = fork();
    if (pid == 0) {
        if (ready_pipe[1] >= 0) {
            dup2(ready_pipe[1], STDOUT_FILENO);
        } else {
            int devnull = open("/dev/null", O_WRONLY);
            if (devnull >= 0) {
                dup2(devnull, STDOUT_FILENO);
                close(devnull);
            }
        }
        /* Close inherited parent fds (fb1/mali0/HAL devices):
         * the helper must start with a clean fd table — with the
         * full openaurora set inherited, its plane-commit ioctl
         * faults EFAULT (probed on-TV; standalone shell spawn
         * with a minimal table succeeds). */
        for (int fd = 3; fd < 256; fd++)
            close(fd);
        setsid(); /* own session, like a shell-spawned process */
        /* The player thread inherits host-loop scheduler state and
         * Mali env leaked by the EGL worker (FRAMEBUFFER_2 /
         * MALI_MAU_SWITCH setenv in-process). A shell-spawned
         * helper succeeds where the skin-spawned one faults its
         * plane-commit ioctl; reset both to shell-spawn state. */
        unsetenv("MALI_MAU_SWITCH");
        unsetenv("FRAMEBUFFER_2");
        {
            struct sched_param sp;
            memset(&sp, 0, sizeof sp);
            sched_setscheduler(0, SCHED_OTHER, &sp);
            cpu_set_t set;
            CPU_ZERO(&set);
            for (int i = 0; i < CPU_SETSIZE; i++)
                CPU_SET(i, &set);
            sched_setaffinity(0, sizeof set, &set);
        }
        if (bin)
            execl(bin, "oa-introplay", f->path, fps, (char *)NULL);
        execlp("oa-introplay", "oa-introplay", f->path, fps, (char *)NULL);
        _exit(127);
    }
    if (pid < 0) {
        if (ready_pipe[0] >= 0) close(ready_pipe[0]);
        if (ready_pipe[1] >= 0) close(ready_pipe[1]);
        f->start_rc = EIO;
        f->done = 1;
        return;
    }
    f->child = pid;
    f->start_rc = 0;
    if (ready_pipe[1] >= 0)
        close(ready_pipe[1]);
    fprintf(stderr, "wp_intro: decoder running (pid %d)\n", (int)pid);
    int status = 0;
    /* Watchdog: under our takeover the vendor sink can wedge inside
     * NDAL3 DRM init (single thread blocked on a unix-socket read,
     * probed on-TV) — the child then never EOSes and done never
     * fires. Kill it after 25 s (clip 14 s + startup grace) so the
     * caller repaints the still instead of holding a transparent
     * canvas over the live source plane forever. */
    int waited_ms = 0;
    int rfd = ready_pipe[0];
    while (!f->quit) {
        pid_t r = waitpid(pid, &status, WNOHANG);
        if (r == pid)
            break;
        if (rfd >= 0) {
            struct pollfd pfd = { rfd, POLLIN, 0 };
            int pr = poll(&pfd, 1, 50);
            if (pr > 0 && (pfd.revents & POLLIN)) {
                char b;
                if (read(rfd, &b, 1) == 1)
                    f->ready = 1;
                close(rfd);
                rfd = -1;
            } else if (pr > 0 && (pfd.revents & (POLLHUP | POLLERR))) {
                close(rfd);
                rfd = -1;
            }
        } else {
            struct timespec ts = { 0, 50000000 };
            nanosleep(&ts, NULL);
        }
        waited_ms += 50;
        if (waited_ms >= 25000) {
            fprintf(stderr, "wp_intro: watchdog kill after 25s\n");
            f->quit = 1;
            break;
        }
    }
    if (rfd >= 0)
        close(rfd);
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
    (void)w; (void)h; /* geometry comes from the stream/descriptor */
    if (!out || !es_path || !es_path[0])
        return EINVAL;
    *out = NULL;
    if (!helper_path())
        return ENODEV;
    struct oa_wp_intro *f = calloc(1, sizeof *f);
    if (!f)
        return ENOMEM;
    f->child = -1;
    f->fps_num = fps_num;
    f->fps_den = fps_den;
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

int oa_wp_intro_ready(const oa_wp_intro *f)
{
    return f && f->ready;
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

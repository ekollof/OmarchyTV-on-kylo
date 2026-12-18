/* oa-miracast — Wireless Display (Miracast/WFD) sink helper.
 *
 * RTSP server on port 7236 speaking the WFD handshake
 * (OPTIONS / GET_PARAMETER / SET_PARAMETER / SETUP / PLAY /
 * TEARDOWN), then RTP/MPEG-TS ingest on the negotiated ports.
 * A minimal TS demuxer (PAT/PMT/PES) extracts the H.264 video
 * ES and feeds it via FIFO to oa-introplay (MFC decode + fb0
 * present, unchanged machinery). Audio is counted only (no
 * audio path yet). OA_MIRACAST_NO_DECODE=1 writes demuxed ES
 * to the output file instead (host tests).
 * Stock reference: NovoWirelessDisplayHelper + RtspServerWrapper
 * in aurora.elf (WFD state machine EN_WFD_*; TS parser stop/start
 * around the session). Launched by ui_omarchy when the Wireless
 * Display source is selected; killed on leaving it.
 *
 * Usage: oa-miracast [-p rtsp-port] [-o outfile]
 *        [-v video-rtp-port] [-a audio-rtp-port]
 * Logs to stderr. Exits on SIGTERM/SIGINT (after TEARDOWN-less
 * shutdown) or when the RTSP client closes after PLAY.
 */
#ifndef _GNU_SOURCE
#define _GNU_SOURCE
#endif
#include <arpa/inet.h>
#include <ifaddrs.h>
#include <net/if.h>
#include <netinet/in.h>
#include <errno.h>
#include <pthread.h>
#include <dlfcn.h>
#include <execinfo.h>
#include <fcntl.h>
#include <poll.h>
#include <signal.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/ioctl.h>
#include <sys/socket.h>
#include <sys/stat.h>
#include <sys/wait.h>
#include <unistd.h>

static volatile sig_atomic_t g_stop;
static void on_signal(int sig) { (void)sig; g_stop = 1; }

struct session {
    int rtsp_port;
    int video_port, audio_port;
    int client_video_port, client_audio_port;
    char client_ip[48];
    char session_id[24];
    FILE *out;
    FILE *fifo;
    pid_t intro_pid;
    volatile int playing;
    volatile long video_pkts, video_bytes, audio_pkts, audio_bytes;
    int video_fd, audio_fd;
    /* TS demux state (video ES extracted for the decoder) */
    int pmt_pid, video_pid, video_type;
    int pes_hdr_skip;
    long pes_left; /* -1 unbounded */
    unsigned char tsbuf[376];
    int tslen;
    /* Audio leg: demuxed ES -> in-process gst pipeline
     * (appsrc -> parser -> omx_nvt_audio_dec -> audioconvert
     * -> fdsink) -> pipe -> ALSA thread. Handles are opaque
     * Gst*; PCM travels over audio_rd_fd/audio_wr_fd. */
    int audio_pid, audio_type;
    int a_pes_hdr_skip;
    long a_pes_left;
    void *audio_pipe;
    void *audio_src;
    int audio_rd_fd;
    int audio_wr_fd;
    void *alsa_thread;
    volatile int audio_stop;
    unsigned audio_rate;     /* from ADTS sniff, 0 = unknown */
    unsigned audio_channels; /* from ADTS sniff, 0 = unknown */
    int audio_dead;          /* decode/ALSA failed; drop audio */
};

static int udp_bind(int port)
{
    int fd = socket(AF_INET, SOCK_DGRAM, 0);
    if (fd < 0)
        return -1;
    int one = 1;
    setsockopt(fd, SOL_SOCKET, SO_REUSEADDR, &one, sizeof one);
    struct sockaddr_in a;
    memset(&a, 0, sizeof a);
    a.sin_family = AF_INET;
    a.sin_addr.s_addr = htonl(INADDR_ANY);
    a.sin_port = htons((uint16_t)port);
    if (bind(fd, (struct sockaddr *)&a, sizeof a) < 0) {
        close(fd);
        return -1;
    }
    return fd;
}

/* Vendor GStreamer env for the oa-introplay child (mirrors
 * wp_intro.c set_vendor_env: stock env leaves the registry empty
 * at cold boot even though the same helper works from a shell). */
static void set_vendor_env(void)
{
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
        setenv("GST_REGISTRY", "/buffer/openaurora-gstreg.bin", 1);
        setenv("GST_REGISTRY_1_0", "/buffer/openaurora-gstreg.bin", 1);
    }
}

static const char *introplay_path(void)
{
    static const char *const paths[] = {
        "/buffer/openaurora/oa-introplay", "./oa-introplay", NULL
    };
    const char *env = getenv("OA_INTROPLAY");
    if (env && env[0] && access(env, X_OK) == 0)
        return env;
    for (int i = 0; paths[i]; i++)
        if (access(paths[i], X_OK) == 0)
            return paths[i];
    return NULL;
}

#define MIRACAST_FIFO "/tmp/oa-miracast.fifo"

/* Spawn oa-introplay on the FIFO (its decode/fb0 machinery is
 * unchanged; the demuxer below feeds it Annex-B ES). Returns 1
 * on success (s->fifo open for writing). */
static int miracast_start_decode(struct session *s)
{
    const char *bin = introplay_path();
    if (!bin) {
        fprintf(stderr, "oa-miracast: oa-introplay not found\n");
        return 0;
    }
    unlink(MIRACAST_FIFO);
    if (mkfifo(MIRACAST_FIFO, 0600) != 0) {
        fprintf(stderr, "oa-miracast: mkfifo: %s\n", strerror(errno));
        return 0;
    }
    pid_t pid = fork();
    if (pid == 0) {
        /* Same child hygiene as wp_intro's player: clean fd
         * table + no leaked Mali env, or the helper's DRM/GPU
         * ioctls fault EBADF and frames never reach the panel
         * (observed in cast sessions 2026-12-18). */
        for (int fd = 3; fd < 256; fd++)
            close(fd);
        (void)setsid();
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
        set_vendor_env();
        execl(bin, "oa-introplay", MIRACAST_FIFO, "30/1", (char *)NULL);
        _exit(127);
    }
    if (pid < 0) {
        fprintf(stderr, "oa-miracast: introplay fork failed\n");
        unlink(MIRACAST_FIFO);
        return 0;
    }
    s->fifo = fopen(MIRACAST_FIFO, "wb"); /* rendezvous with filesrc */
    if (!s->fifo) {
        fprintf(stderr, "oa-miracast: fifo open: %s\n", strerror(errno));
        kill(pid, SIGKILL);
        int st;
        while (waitpid(pid, &st, 0) < 0 && errno == EINTR) {}
        unlink(MIRACAST_FIFO);
        return 0;
    }
    s->intro_pid = pid;
    fprintf(stderr, "oa-miracast: decode helper pid=%d\n", (int)pid);
    return 1;
}

static void audio_stop_all(struct session *s);

static void miracast_stop_decode(struct session *s)
{
    audio_stop_all(s);
    if (s->fifo) {
        fclose(s->fifo); /* introplay sees EOF and exits cleanly */
        s->fifo = NULL;
    }
    if (s->intro_pid > 0) {
        int done = 0;
        for (int i = 0; i < 60 && !done; i++) {
            int st;
            pid_t r = waitpid(s->intro_pid, &st, WNOHANG);
            if (r == s->intro_pid || (r < 0 && errno != EINTR))
                done = 1;
            else
                usleep(50000);
        }
        if (!done) {
            kill(s->intro_pid, SIGTERM);
            for (int i = 0; i < 40 && !done; i++) {
                int st;
                pid_t r = waitpid(s->intro_pid, &st, WNOHANG);
                if (r == s->intro_pid || (r < 0 && errno != EINTR))
                    done = 1;
                else
                    usleep(50000);
            }
        }
        if (!done) {
            kill(s->intro_pid, SIGKILL);
            int st;
            while (waitpid(s->intro_pid, &st, 0) < 0 && errno == EINTR) {}
        }
        s->intro_pid = 0;
    }
    unlink(MIRACAST_FIFO);
    unlink("/tmp/oa-miracast.playing");
}

/* Minimal MPEG-TS demux for the single-programme Miracast stream:
 * PAT -> PMT -> video PES -> Annex-B ES to the emit FILE.
 * Audio PIDs are counted by the caller only (no audio path yet). */
static void ts_emit(struct session *s, const unsigned char *p, size_t n)
{
    FILE *dst = s->fifo ? s->fifo : s->out;
    if (dst && n) {
        fwrite(p, 1, n, dst);
        fflush(dst);
    }
}

/* ---- audio leg -------------------------------------------------------
 * Demuxed audio ES (AAC/MP1-2) -> in-process gst pipeline
 * (appsrc -> parser -> omx_nvt_audio_dec -> audioconvert S16LE
 * -> fdsink) -> pipe -> ALSA thread (dlopened libasound).
 * The vendor gst has no alsasink plugin and no avdec elements;
 * the OMX NVT audio decoder is the only decoder available,
 * and ALSA plays alongside our NDALex audio stack (verified
 * with a tone probe). Three stacked bugs caused the earlier
 * silence, all harness-verified on-TV: the spawn guard
 * dropped every chunk after the first; gst_buffer_map fails
 * on fresh buffers in this gst build (fill works); appsink
 * pull_sample's timeout hangs (fdsink+poll works). */
typedef void *(*gst_parse_launch_fn)(const char *, void **);
typedef int (*gst_set_state_fn)(void *, int);
typedef void *(*gst_bin_get_by_name_fn)(void *, const char *);
typedef void *(*gst_buffer_new_allocate_fn)(void *, size_t, void *);
typedef size_t (*gst_buffer_fill_fn)(void *, size_t, const void *, size_t);
typedef void (*gst_buffer_unref_fn)(void *);
typedef int (*gst_app_src_push_buffer_fn)(void *, void *);
typedef void (*gst_object_unref_fn)(void *);

static gst_parse_launch_fn g_gst_parse_launch;
static gst_set_state_fn g_gst_set_state;
static gst_bin_get_by_name_fn g_gst_bin_get_by_name;
static gst_buffer_new_allocate_fn g_gst_buffer_new_allocate;
static gst_buffer_fill_fn g_gst_buffer_fill;
static gst_buffer_unref_fn g_gst_buffer_unref;
static gst_app_src_push_buffer_fn g_gst_app_src_push_buffer;
static gst_object_unref_fn g_gst_object_unref;
static int (*g_gst_get_state)(void *, int *, int *, unsigned long long);
static int g_gst_loaded = -1; /* -1 unknown, 0 failed, 1 ok */

static int audio_gst_load(void)
{
    if (g_gst_loaded >= 0)
        return g_gst_loaded;
    g_gst_loaded = 0;
    set_vendor_env();
    setenv("GST_PLUGIN_SYSTEM_PATH_1_0",
           "/vendor/lib/gstreamer/gstreamer-1.0:"
           "/vendor/lib/gstreamer/gstreamer-1.0_ext", 1);
    setenv("GST_OMX_CONFIG_DIR", "/vendor", 1);
    if (getenv("OA_AUDIO_DEBUG"))
        setenv("GST_DEBUG", getenv("OA_AUDIO_DEBUG"), 1);
    void *gst = dlopen("libgstreamer-1.0.so.0", RTLD_NOW | RTLD_GLOBAL);
    void *app = dlopen("libgstapp-1.0.so.0", RTLD_NOW | RTLD_GLOBAL);
    if (!gst || !app) {
        fprintf(stderr, "oa-miracast: audio gst dlopen: %s\n",
                dlerror() ? dlerror() : "?");
        return 0;
    }
    void (*gst_init_fn)(int *, char ***) = NULL;
    void *sy;
    sy = dlsym(gst, "gst_init");
    memcpy(&gst_init_fn, &sy, sizeof gst_init_fn);
    sy = dlsym(gst, "gst_parse_launch");
    memcpy(&g_gst_parse_launch, &sy, sizeof g_gst_parse_launch);
    sy = dlsym(gst, "gst_element_set_state");
    memcpy(&g_gst_set_state, &sy, sizeof g_gst_set_state);
    sy = dlsym(gst, "gst_bin_get_by_name");
    memcpy(&g_gst_bin_get_by_name, &sy, sizeof g_gst_bin_get_by_name);
    sy = dlsym(gst, "gst_buffer_new_allocate");
    memcpy(&g_gst_buffer_new_allocate, &sy,
           sizeof g_gst_buffer_new_allocate);
    sy = dlsym(gst, "gst_buffer_fill");
    memcpy(&g_gst_buffer_fill, &sy, sizeof g_gst_buffer_fill);
    /* gst_buffer_unref is a macro over gst_mini_object_unref
     * in this gst build (not exported). */
    sy = dlsym(gst, "gst_mini_object_unref");
    memcpy(&g_gst_buffer_unref, &sy, sizeof g_gst_buffer_unref);
    sy = dlsym(gst, "gst_object_unref");
    memcpy(&g_gst_object_unref, &sy, sizeof g_gst_object_unref);
    sy = dlsym(gst, "gst_element_get_state");
    memcpy(&g_gst_get_state, &sy, sizeof g_gst_get_state);
    sy = dlsym(app, "gst_app_src_push_buffer");
    memcpy(&g_gst_app_src_push_buffer, &sy, sizeof g_gst_app_src_push_buffer);
    if (!gst_init_fn || !g_gst_parse_launch || !g_gst_set_state ||
        !g_gst_bin_get_by_name || !g_gst_buffer_new_allocate ||
        !g_gst_buffer_fill || !g_gst_buffer_unref ||
        !g_gst_object_unref || !g_gst_app_src_push_buffer) {
        fprintf(stderr, "oa-miracast: audio gst symbols missing\n");
        return 0;
    }
    gst_init_fn(NULL, NULL);
    g_gst_loaded = 1;
    return 1;
}

typedef struct snd_pcm snd_pcm_t;
typedef int (*alsa_open_fn)(snd_pcm_t **, const char *, int, int);
typedef int (*alsa_set_params_fn)(snd_pcm_t *, int, int, unsigned, unsigned, int, unsigned);
typedef long (*alsa_writei_fn)(snd_pcm_t *, const void *, unsigned long);
typedef int (*alsa_prepare_fn)(snd_pcm_t *);
typedef int (*alsa_recover_fn)(snd_pcm_t *, int, int);
typedef int (*alsa_close_fn)(snd_pcm_t *);
typedef const char *(*alsa_strerror_fn)(int);

static void *audio_alsa_thread(void *v)
{
    struct session *s = v;
    void *lib = dlopen("/vendor/lib/libs/libasound.so.2",
                       RTLD_NOW | RTLD_GLOBAL);
    if (!lib) {
        fprintf(stderr, "oa-miracast: audio dlopen libasound: %s\n",
                dlerror());
        s->audio_dead = 1;
        return NULL;
    }
    /* memcpy form: direct casts are pedantic-errors. */
    alsa_open_fn pcm_open = NULL;
    alsa_set_params_fn set_params = NULL;
    alsa_writei_fn writei = NULL;
    alsa_prepare_fn prepare = NULL;
    alsa_recover_fn recover = NULL;
    alsa_close_fn pcm_close = NULL;
    alsa_strerror_fn pcm_strerror = NULL;
    {
        void *sy;
        sy = dlsym(lib, "snd_pcm_open");
        memcpy(&pcm_open, &sy, sizeof pcm_open);
        sy = dlsym(lib, "snd_pcm_set_params");
        memcpy(&set_params, &sy, sizeof set_params);
        sy = dlsym(lib, "snd_pcm_writei");
        memcpy(&writei, &sy, sizeof writei);
        sy = dlsym(lib, "snd_pcm_prepare");
        memcpy(&prepare, &sy, sizeof prepare);
        sy = dlsym(lib, "snd_pcm_recover");
        memcpy(&recover, &sy, sizeof recover);
        sy = dlsym(lib, "snd_pcm_close");
        memcpy(&pcm_close, &sy, sizeof pcm_close);
        sy = dlsym(lib, "snd_strerror");
        memcpy(&pcm_strerror, &sy, sizeof pcm_strerror);
    }
    if (!pcm_open || !set_params || !writei || !prepare || !pcm_close) {
        fprintf(stderr, "oa-miracast: audio alsa symbols missing\n");
        s->audio_dead = 1;
        return NULL;
    }
    /* Stock vendor ALSA config (defines the default device). */
    setenv("ALSA_CONFIG_PATH", "/vendor/etc/alsa.conf", 0);
    unsigned want_rate = s->audio_rate ? s->audio_rate : 48000;
    unsigned rates[3] = { want_rate, 48000, 44100 };
    snd_pcm_t *pcm = NULL;
    unsigned rate = 0;
    for (int i = 0; i < 3 && !pcm; i++) {
        if (i && rates[i] == rates[i - 1])
            continue;
        if (pcm_open(&pcm, "default", 0, 0) < 0) {
            pcm = NULL;
            continue;
        }
        /* S16_LE=2, RW_INTERLEAVED=3, stereo forced by pipeline */
        if (set_params(pcm, 2, 3, 2, rates[i], 1, 500000) >= 0)
            rate = rates[i];
        else {
            pcm_close(pcm);
            pcm = NULL;
        }
    }
    if (!pcm) {
        fprintf(stderr, "oa-miracast: audio ALSA open failed\n");
        s->audio_dead = 1;
        return NULL;
    }
    prepare(pcm);
    fprintf(stderr, "oa-miracast: audio ALSA playing rate=%u ch=2\n", rate);
    /* Diagnostics: OA_AUDIO_DUMP=<path> tees decoded PCM to a
     * file (host analysis of chop: garbled PCM vs ALSA pacing). */
    FILE *dump = NULL;
    const char *dump_path = getenv("OA_AUDIO_DUMP");
    if (dump_path && *dump_path) {
        dump = fopen(dump_path, "wb");
        if (dump)
            setvbuf(dump, NULL, _IOFBF, 1 << 16);
    }
    /* PCM arrives over the fdsink pipe (appsink pull_sample's
     * timeout hangs on this vendor gst — harness-verified;
     * fdsink+poll is proven). Reassemble whole frames
     * (4 bytes = 1 stereo frame) across reads via carry. */
    unsigned char carry[4];
    size_t carrylen = 0;
    unsigned char buf[16388];
    unsigned long read_count = 0, write_count = 0, err_count = 0;
    while (!s->audio_stop) {
        struct pollfd pfd;
        pfd.fd = s->audio_rd_fd;
        pfd.events = POLLIN;
        pfd.revents = 0;
        int pr = poll(&pfd, 1, 250);
        if (pr <= 0)
            continue; /* timeout: re-check stop flag */
        memcpy(buf, carry, carrylen);
        ssize_t n = read(s->audio_rd_fd, buf + carrylen,
                         sizeof buf - carrylen);
        if (n < 0) {
            if (errno == EINTR)
                continue;
            break;
        }
        if (!n)
            continue; /* writer still open, no data right now */
        size_t total = carrylen + (size_t)n;
        read_count++;
        size_t frames = total / 4;
        carrylen = total - frames * 4;
        memcpy(carry, buf + frames * 4, carrylen);
        if (dump)
            fwrite(buf, 4, frames, dump);
        size_t done = 0;
        while (done < frames && !s->audio_stop) {
            long w = writei(pcm, buf + done * 4,
                            (unsigned long)(frames - done));
            if (w < 0) {
                if (++err_count <= 3)
                    fprintf(stderr,
                            "oa-miracast: audio writei err %ld (%s)\n",
                            w, pcm_strerror ? pcm_strerror((int)w) : "?");
                if (recover && recover(pcm, (int)w, 0) < 0)
                    break;
                continue;
            }
            done += (size_t)w;
            write_count += (unsigned long)w;
        }
        if (read_count <= 2 || read_count % 250 == 0) {
            fprintf(stderr,
                    "oa-miracast: audio reads=%lu written=%lu errs=%lu last_frames=%zu\n",
                    read_count, write_count, err_count, frames);
            if (dump)
                fflush(dump);
        }
    }
    if (dump)
        fclose(dump);
    pcm_close(pcm);
    return NULL;
}

static int audio_spawn(struct session *s)
{
    /* Already running is SUCCESS: audio_emit() calls this on
     * every chunk and must proceed to push. (Returning -1 here
     * starved the pipeline after the first chunk — the actual
     * cause of both the gst-launch-child and appsrc stalls.) */
    if (s->audio_pipe)
        return 0;
    if (s->audio_dead)
        return -1;
    if (getenv("OA_MIRACAST_NO_DECODE") || getenv("OA_MIRACAST_NO_AUDIO")) {
        s->audio_dead = 1;
        return -1;
    }
    if (!audio_gst_load()) {
        s->audio_dead = 1;
        return -1;
    }
    const char *parser = (s->audio_type == 0x03 || s->audio_type == 0x04)
                             ? "mpegaudioparse"
                             : "aacparse";
    /* In-process pipeline (appsrc live, explicit pushes).
     * Earlier per-chunk starvation was the spawn guard above
     * returning -1 on an already-running pipeline, not any
     * preroll behavior of the child/appsrc variants. PCM
     * leaves via fdsink to a pipe: gst_buffer_map fails and
     * appsink pull_sample hangs on this vendor gst (both
     * harness-verified); gst_buffer_fill + fdsink work. */
    int pfd[2];
    if (pipe(pfd) < 0) {
        fprintf(stderr, "oa-miracast: audio pipe failed\n");
        s->audio_dead = 1;
        return -1;
    }
    s->audio_rd_fd = pfd[0];
    s->audio_wr_fd = pfd[1];
    char desc[512];
    snprintf(desc, sizeof desc,
             "appsrc name=asrc is-live=true format=bytes do-timestamp=true ! queue ! %s ! "
             "omx_nvt_audio_dec ! audioconvert ! "
             "audio/x-raw,format=S16LE,layout=interleaved,channels=2 ! "
             "fdsink fd=%d sync=false",
             parser, pfd[1]);
    void *err = NULL;
    void *pipe = g_gst_parse_launch(desc, &err);
    if (!pipe) {
        fprintf(stderr, "oa-miracast: audio pipeline parse failed\n");
        close(pfd[0]);
        close(pfd[1]);
        s->audio_rd_fd = s->audio_wr_fd = -1;
        s->audio_dead = 1;
        return -1;
    }
    s->audio_src = g_gst_bin_get_by_name(pipe, "asrc");
    if (!s->audio_src) {
        fprintf(stderr, "oa-miracast: audio pipeline elements missing\n");
        g_gst_object_unref(pipe);
        close(pfd[0]);
        close(pfd[1]);
        s->audio_rd_fd = s->audio_wr_fd = -1;
        s->audio_dead = 1;
        return -1;
    }
    s->audio_pipe = pipe;
    s->audio_stop = 0;
    {
        int sr = g_gst_set_state(pipe, 4); /* PLAYING */
        int st = -1, pend = -1;
        if (g_gst_get_state)
            g_gst_get_state(pipe, &st, &pend, 0);
        fprintf(stderr,
                "oa-miracast: audio pipeline set PLAYING rc=%d state=%d pending=%d\n",
                sr, st, pend);
    }
    pthread_t th;
    if (pthread_create(&th, NULL, audio_alsa_thread, s) == 0) {
        /* Not detached: audio_stop_all joins it. */
        s->alsa_thread = (void *)(uintptr_t)th;
    } else {
        s->audio_dead = 1;
    }
    fprintf(stderr, "oa-miracast: audio pipeline started (%s)\n", parser);
    return 0;
}

static void audio_stop_all(struct session *s)
{
    if (s->audio_pipe) {
        s->audio_stop = 1;
        if (s->alsa_thread) {
            pthread_join((pthread_t)(uintptr_t)s->alsa_thread, NULL);
            s->alsa_thread = NULL;
        }
        g_gst_set_state(s->audio_pipe, 1); /* NULL */
        g_gst_object_unref(s->audio_pipe);
        s->audio_pipe = NULL;
        s->audio_src = NULL;
        if (s->audio_rd_fd >= 0) {
            close(s->audio_rd_fd);
            s->audio_rd_fd = -1;
        }
        if (s->audio_wr_fd >= 0) {
            close(s->audio_wr_fd);
            s->audio_wr_fd = -1;
        }
    }
}

static void audio_emit(struct session *s, const unsigned char *p, size_t n)
{
    if (s->audio_dead || !n)
        return;
    /* Sniff ADTS header once for ALSA rate configuration. */
    if (!s->audio_rate && n >= 4 && p[0] == 0xff && (p[1] & 0xf0) == 0xf0) {
        static const unsigned rates[16] = {
            96000, 88200, 64000, 48000, 44100, 32000, 24000, 22050,
            16000, 12000, 11025, 8000, 7350, 0, 0, 0
        };
        unsigned sf = (p[2] >> 2) & 0xf;
        unsigned ch = ((unsigned)(p[2] & 1) << 2) | (p[3] >> 6);
        if (sf < 13)
            s->audio_rate = rates[sf];
        if (ch >= 1 && ch <= 2)
            s->audio_channels = ch;
    }
    if (audio_spawn(s) < 0)
        return;
    void *buf = g_gst_buffer_new_allocate(NULL, n, NULL);
    if (!buf) {
        s->audio_dead = 1;
        return;
    }
    /* gst_buffer_fill, not map: gst_buffer_map fails on
     * freshly allocated buffers in this vendor build
     * (harness-verified); fill is proven. */
    if (g_gst_buffer_fill(buf, 0, p, n) != n) {
        g_gst_buffer_unref(buf);
        s->audio_dead = 1;
        return;
    }
    /* push_buffer takes ownership (also on flow error). */
    if (g_gst_app_src_push_buffer(s->audio_src, buf) != 0) {
        static int push_errs;
        if (++push_errs <= 3)
            fprintf(stderr, "oa-miracast: audio push_buffer failed\n");
        s->audio_dead = 1;
    }
}

static void ts_packet(struct session *s, const unsigned char *p)
{
    if (p[0] != 0x47)
        return;
    int pusi = (p[1] & 0x40) != 0;
    int pid = ((p[1] & 0x1f) << 8) | p[2];
    int afc = (p[3] >> 4) & 3;
    if (!afc)
        return;
    size_t off = 4;
    if (afc & 2) {
        off += 1u + p[4];
        if (off > 188)
            return;
    }
    if (!(afc & 1))
        return;
    const unsigned char *pay = p + off;
    size_t paylen = 188 - off;

    if (pid == 0 && pusi) {
        if (paylen < 9)
            return;
        size_t sec_off = 1u + pay[0];
        if (sec_off + 12 > paylen)
            return;
        const unsigned char *sec = pay + sec_off;
        if (sec[0] != 0)
            return;
        unsigned seclen = ((sec[1] & 0x0f) << 8) | sec[2];
        size_t base = 8, end = 3u + seclen - 4;
        if (end > paylen)
            end = paylen;
        for (size_t i = base; i + 4 <= end; i += 4) {
            unsigned prog = ((unsigned)sec[i] << 8) | sec[i + 1];
            if (prog == 0)
                continue;
            s->pmt_pid = ((sec[i + 2] & 0x1f) << 8) | sec[i + 3];
        }
        return;
    }
    if (pid == s->pmt_pid && pusi && s->pmt_pid >= 0) {
        if (paylen < 12)
            return;
        size_t sec_off = 1u + pay[0];
        if (sec_off + 12 > paylen)
            return;
        const unsigned char *sec = pay + sec_off;
        if (sec[0] != 2)
            return;
        unsigned seclen = ((sec[1] & 0x0f) << 8) | sec[2];
        unsigned pilen = ((sec[10] & 0x0f) << 8) | sec[11];
        size_t i = 12u + pilen, end = 3u + seclen - 4;
        if (end > paylen)
            end = paylen;
        while (i + 5 <= end) {
            unsigned st = sec[i];
            int epid = ((sec[i + 1] & 0x1f) << 8) | sec[i + 2];
            unsigned eslen = ((sec[i + 3] & 0x0f) << 8) | sec[i + 4];
            if (st == 0x1b || st == 0x24) {
                if (epid != s->video_pid)
                    fprintf(stderr,
                            "oa-miracast: video pid=%d type=0x%02x\n",
                            epid, st);
                s->video_pid = epid;
                s->video_type = (int)st;
            } else if ((st == 0x0f || st == 0x11 || st == 0x03 ||
                        st == 0x04) && s->audio_pid < 0) {
                /* AAC (ADTS 0x0f / LATM 0x11) or MPEG audio */
                s->audio_pid = epid;
                s->audio_type = (int)st;
                fprintf(stderr, "oa-miracast: audio pid=%d type=0x%02x\n",
                        epid, st);
            }
            i += 5u + eslen;
        }
        return;
    }
    if (pid == s->audio_pid && s->audio_pid >= 0) {
        /* Audio PES: same header handling as video, separate
         * state, ES bytes to the decode child (parser resyncs). */
        if (pusi) {
            if (paylen < 9 || pay[0] != 0 || pay[1] != 0 || pay[2] != 1)
                return;
            unsigned peslen = ((unsigned)pay[4] << 8) | pay[5];
            unsigned hdrlen = pay[8];
            size_t skip = 9u + hdrlen;
            s->a_pes_left = peslen ? (long)(6u + peslen) - (long)skip : -1;
            if (skip >= paylen) {
                s->a_pes_hdr_skip = (int)(skip - paylen);
                return;
            }
            pay += skip;
            paylen -= skip;
            s->a_pes_hdr_skip = 0;
        } else if (s->a_pes_hdr_skip > 0) {
            size_t sk = (size_t)s->a_pes_hdr_skip < paylen
                            ? (size_t)s->a_pes_hdr_skip : paylen;
            s->a_pes_hdr_skip -= (int)sk;
            pay += sk;
            paylen -= sk;
            if (!paylen)
                return;
        }
        if (s->a_pes_left == 0)
            return;
        if (s->a_pes_left > 0 && (size_t)s->a_pes_left < paylen)
            paylen = (size_t)s->a_pes_left;
        if (s->a_pes_left > 0)
            s->a_pes_left -= (long)paylen;
        audio_emit(s, pay, paylen);
        return;
    }
    if (pid != s->video_pid || s->video_pid < 0)
        return;
    if (s->video_type != 0x1b) {
        /* HEVC/other: counted by caller, not decoded in stage 2. */
        return;
    }
    if (pusi) {
        if (paylen < 9 || pay[0] != 0 || pay[1] != 0 || pay[2] != 1)
            return;
        unsigned peslen = ((unsigned)pay[4] << 8) | pay[5];
        unsigned hdrlen = pay[8];
        size_t skip = 9u + hdrlen;
        s->pes_left = peslen ? (long)(6u + peslen) - (long)skip : -1;
        if (skip >= paylen) {
            s->pes_hdr_skip = (int)(skip - paylen);
            return;
        }
        pay += skip;
        paylen -= skip;
        s->pes_hdr_skip = 0;
    } else if (s->pes_hdr_skip > 0) {
        size_t sk = (size_t)s->pes_hdr_skip < paylen
                        ? (size_t)s->pes_hdr_skip : paylen;
        s->pes_hdr_skip -= (int)sk;
        pay += sk;
        paylen -= sk;
        if (!paylen)
            return;
    }
    if (s->pes_left == 0)
        return;
    if (s->pes_left > 0 && (size_t)s->pes_left < paylen)
        paylen = (size_t)s->pes_left;
    if (s->pes_left > 0)
        s->pes_left -= (long)paylen;
    ts_emit(s, pay, paylen);
}

static void ts_feed(struct session *s, const unsigned char *p, size_t n)
{
    while (n > 0) {
        if (s->tslen == 0 && p[0] != 0x47) {
            /* resync: scan to the next sync byte */
            size_t i = 0;
            while (i < n && p[i] != 0x47)
                i++;
            p += i;
            n -= i;
            if (!n)
                return;
        }
        size_t want = 188u - (size_t)s->tslen;
        size_t take = n < want ? n : want;
        memcpy(s->tsbuf + s->tslen, p, take);
        s->tslen += (int)take;
        p += take;
        n -= take;
        if (s->tslen == 188) {
            ts_packet(s, s->tsbuf);
            s->tslen = 0;
        }
    }
}

/* Strip the RTP header (RFC 3550 fixed header + CSRC list +
 * extension + padding); returns payload length or -1. */
static ssize_t rtp_payload(const unsigned char *p, ssize_t n)
{
    if (n < 12 || (p[0] >> 6) != 2)
        return -1;
    size_t hdr = 12 + (size_t)(p[0] & 0x0f) * 4;
    if (p[0] & 0x10) { /* extension */
        if (n < (ssize_t)hdr + 4)
            return -1;
        unsigned words = ((unsigned)p[hdr + 2] << 8) | p[hdr + 3];
        hdr += 4 + (size_t)words * 4;
    }
    if (n < (ssize_t)hdr)
        return -1;
    ssize_t len = n - (ssize_t)hdr;
    if (p[0] & 0x20) { /* padding */
        unsigned pad = p[n - 1];
        if (pad == 0 || pad > (unsigned)len)
            return -1;
        len -= pad;
    }
    return len;
}

/* ---- mDNS advertisement (LAN discovery for infrastructure-mode
 * senders; stock discovery is WiFi P2P, handled by oa-p2p.sh).
 * Announces _wfd._tcp / _miracast._tcp -> TELEFUNKEN-TV.local:7236
 * (legacy LAN streamers) and _display._tcp -> :7250 (MS-MICE
 * signalling, see mice_thread below; TXT carries p2pMAC= so
 * meta-providers can merge the LAN and P2P entries). Answers
 * PTR/SRV/TXT/A queries on 224.0.0.251:5353. ---- */
#define MDNS_HOST "TELEFUNKEN-TV"
#define MDNS_GROUP "224.0.0.251"
#define MICE_SIGNAL_PORT 7250

/* NOTE: no p2pMAC= TXT on _display._tcp. GND's meta-provider
 * merges LAN+P2P entries sharing that MAC and prefers the
 * MICE sink (priority 200), but GND's MICE start path crashes
 * upstream (observed 2026-12-18: sends Source Ready, then its
 * RTSP server never listens / process dies). Unmerged, GND
 * lists both entries and the working P2P one stays clickable. */

static uint32_t mdns_host_ip(void)
{
    struct ifaddrs *ifa = NULL;
    uint32_t ip = 0;
    if (getifaddrs(&ifa) != 0)
        return 0;
    for (struct ifaddrs *p = ifa; p; p = p->ifa_next) {
        if (!p->ifa_addr || p->ifa_addr->sa_family != AF_INET)
            continue;
        if (!(p->ifa_flags & IFF_UP))
            continue;
        if (!strncmp(p->ifa_name, "lo", 2))
            continue;
        struct sockaddr_in *sin = (struct sockaddr_in *)p->ifa_addr;
        if (sin->sin_addr.s_addr) {
            ip = ntohl(sin->sin_addr.s_addr);
            break;
        }
    }
    freeifaddrs(ifa);
    return ip;
}

static int dns_put_name(unsigned char *out, size_t cap, size_t *pos,
                        const char *name)
{
    const char *p = name;
    while (*p) {
        const char *dot = strchr(p, '.');
        size_t ll = dot ? (size_t)(dot - p) : strlen(p);
        if (ll == 0 || ll > 63 || *pos + 1 + ll + 1 > cap)
            return -1;
        out[(*pos)++] = (unsigned char)ll;
        memcpy(out + *pos, p, ll);
        *pos += ll;
        if (!dot)
            break;
        p = dot + 1;
    }
    if (*pos + 1 > cap)
        return -1;
    out[(*pos)++] = 0;
    return 0;
}

static void dns_put16(unsigned char *out, size_t *pos, unsigned v)
{
    out[(*pos)++] = (unsigned char)(v >> 8);
    out[(*pos)++] = (unsigned char)(v & 0xff);
}

static void dns_put32(unsigned char *out, size_t *pos, uint32_t v)
{
    out[(*pos)++] = (unsigned char)(v >> 24);
    out[(*pos)++] = (unsigned char)(v >> 16);
    out[(*pos)++] = (unsigned char)(v >> 8);
    out[(*pos)++] = (unsigned char)(v & 0xff);
}

static int mdns_rr(unsigned char *out, size_t cap, size_t *pos,
                   const char *name, unsigned type, uint32_t ip,
                   int rtsp_port)
{
    if (dns_put_name(out, cap, pos, name) != 0)
        return -1;
    dns_put16(out, pos, type);
    dns_put16(out, pos, 0x8001); /* cache-flush + IN */
    dns_put32(out, pos, 120);
    size_t rdlen_at = *pos;
    dns_put16(out, pos, 0);
    size_t rdstart = *pos;
    if (type == 12) { /* PTR */
        char inst[128];
        /* _display instance carries a " LAN" suffix so GND
         * lists it separately from the P2P entry (its MICE
         * start currently crashes upstream; keep the working
         * P2P entry unshadowed and distinguishable). */
        if (!strcmp(name, "_display._tcp.local"))
            snprintf(inst, sizeof inst, "%s LAN._display._tcp.local",
                     MDNS_HOST);
        else
            snprintf(inst, sizeof inst, "%s.%s", MDNS_HOST,
                     !strcmp(name, "_wfd._tcp.local") ? "_wfd._tcp.local"
                                                     : "_miracast._tcp.local");
        if (dns_put_name(out, cap, pos, inst) != 0)
            return -1;
    } else if (type == 33) { /* SRV */
        dns_put16(out, pos, 0);
        dns_put16(out, pos, 0);
        dns_put16(out, pos, (unsigned)rtsp_port);
        if (dns_put_name(out, cap, pos, MDNS_HOST ".local") != 0)
            return -1;
    } else if (type == 16) { /* TXT: one empty string. Without
         * any TXT answer, strict resolvers (avahi service
         * resolution, hence GNOME Network Displays) never
         * complete resolution and show no service at all. */
        if (*pos + 1 > cap)
            return -1;
        out[(*pos)++] = 0;
    } else if (type == 1) { /* A */
        dns_put32(out, pos, ip);
    } else {
        return -1;
    }
    size_t rdlen = *pos - rdstart;
    out[rdlen_at] = (unsigned char)(rdlen >> 8);
    out[rdlen_at + 1] = (unsigned char)(rdlen & 0xff);
    return 0;
}

/* One gratuitous announcement packet (all services + A). */
static void mdns_announce_once(int fd, struct session *s, uint32_t ip,
                               const struct sockaddr_in *mcast)
{
    unsigned char pkt[1024];
    /* Header at offset 0 (id, flags, qd, an, ns, ar); the
     * old pos=12 start wrote flags after a zero header, so
     * resolvers saw ancount=0 and nothing was ever
     * advertised (2026-12-18). */
    size_t pos = 0;
    dns_put16(pkt, &pos, 0);       /* id */
    dns_put16(pkt, &pos, 0x8400);  /* flags: response+authoritative */
    dns_put16(pkt, &pos, 0);       /* qdcount */
    size_t an_at = pos;
    dns_put16(pkt, &pos, 0);       /* ancount placeholder */
    dns_put16(pkt, &pos, 0);       /* nscount */
    dns_put16(pkt, &pos, 0);       /* arcount */
    int an = 0;
    char inst_wfd[128], inst_mira[128], inst_disp[128];
    snprintf(inst_wfd, sizeof inst_wfd, "%s._wfd._tcp.local", MDNS_HOST);
    snprintf(inst_mira, sizeof inst_mira, "%s._miracast._tcp.local",
             MDNS_HOST);
    snprintf(inst_disp, sizeof inst_disp, "%s LAN._display._tcp.local",
             MDNS_HOST);
    char host[128];
    snprintf(host, sizeof host, "%s.local", MDNS_HOST);
    const char *svc[2] = { "_wfd._tcp.local", "_miracast._tcp.local" };
    const char *inst[2] = { inst_wfd, inst_mira };
    for (int i = 0; i < 2; i++) {
        if (mdns_rr(pkt, sizeof pkt, &pos, svc[i], 12, ip,
                    s->rtsp_port) == 0)
            an++;
        if (mdns_rr(pkt, sizeof pkt, &pos, inst[i], 33, ip,
                    s->rtsp_port) == 0)
            an++;
        if (mdns_rr(pkt, sizeof pkt, &pos, inst[i], 16, ip,
                    s->rtsp_port) == 0)
            an++;
    }
    /* MS-MICE: _display._tcp -> signalling port 7250. */
    if (mdns_rr(pkt, sizeof pkt, &pos, "_display._tcp.local", 12, ip,
                MICE_SIGNAL_PORT) == 0)
        an++;
    if (mdns_rr(pkt, sizeof pkt, &pos, inst_disp, 33, ip,
                MICE_SIGNAL_PORT) == 0)
        an++;
    if (mdns_rr(pkt, sizeof pkt, &pos, inst_disp, 16, ip,
                MICE_SIGNAL_PORT) == 0)
        an++;
    if (mdns_rr(pkt, sizeof pkt, &pos, host, 1, ip, s->rtsp_port) == 0)
        an++;
    pkt[an_at] = (unsigned char)(an >> 8);
    pkt[an_at + 1] = (unsigned char)(an & 0xff);
    sendto(fd, pkt, pos, 0, (const struct sockaddr *)mcast, sizeof *mcast);
}

static void *mdns_thread(void *v)
{
    struct session *s = v;
    int fd = socket(AF_INET, SOCK_DGRAM, 0);
    if (fd < 0)
        return NULL;
    int one = 1;
    setsockopt(fd, SOL_SOCKET, SO_REUSEADDR, &one, sizeof one);
    struct sockaddr_in a;
    memset(&a, 0, sizeof a);
    a.sin_family = AF_INET;
    a.sin_addr.s_addr = htonl(INADDR_ANY);
    a.sin_port = htons(5353);
    /* RFC 6762: mDNS multicast MUST be sent with IP TTL 255, and
     * strict resolvers (avahi, systemd-resolved) discard
     * responses with TTL != 255. Linux default multicast TTL is
     * 1 — measured on-TV: avahi cached the service name from
     * announcements but SRV/A resolution never completed, so
     * GNOME Network Displays showed no sink. */
    {
        int mttl = 255;
        setsockopt(fd, IPPROTO_IP, IP_MULTICAST_TTL, &mttl, sizeof mttl);
    }
    if (bind(fd, (struct sockaddr *)&a, sizeof a) < 0) {
        fprintf(stderr, "oa-miracast: mdns bind: %s\n", strerror(errno));
        close(fd);
        return NULL;
    }
    struct in_addr grp;
    inet_pton(AF_INET, MDNS_GROUP, &grp);
    struct ifaddrs *ifa = NULL;
    if (getifaddrs(&ifa) == 0) {
        for (struct ifaddrs *p = ifa; p; p = p->ifa_next) {
            if (!p->ifa_addr || p->ifa_addr->sa_family != AF_INET)
                continue;
            if (!strncmp(p->ifa_name, "lo", 2))
                continue;
            struct ip_mreq mreq;
            mreq.imr_multiaddr = grp;
            mreq.imr_interface = ((struct sockaddr_in *)p->ifa_addr)->sin_addr;
            setsockopt(fd, IPPROTO_IP, IP_ADD_MEMBERSHIP, &mreq, sizeof mreq);
        }
        freeifaddrs(ifa);
    }
    uint32_t ip = mdns_host_ip();
    struct sockaddr_in mcast;
    memset(&mcast, 0, sizeof mcast);
    mcast.sin_family = AF_INET;
    inet_pton(AF_INET, MDNS_GROUP, &mcast.sin_addr);
    mcast.sin_port = htons(5353);
    /* Gratuitous announcement x3 at start, then periodic
     * re-announcement from the responder loop (TTL is 120 s;
     * caches expire and browse-only clients may never re-query
     * — observed entries vanishing while the responder itself
     * stayed healthy, 2026-12-18). */
    for (int rep = 0; rep < 3 && !g_stop; rep++) {
        mdns_announce_once(fd, s, ip, &mcast);
        usleep(250000);
    }
    /* Query responder. */
    unsigned char qbuf[2048];
    int since_announce = 0;
    while (!g_stop) {
        fd_set rf;
        FD_ZERO(&rf);
        FD_SET(fd, &rf);
        struct timeval tv = { 1, 0 };
        if (select(fd + 1, &rf, NULL, NULL, &tv) <= 0) {
            /* Periodic re-announcement (TTL 120 s): caches
             * expire and some browsers never re-query. */
            if (++since_announce >= 60) {
                mdns_announce_once(fd, s, mdns_host_ip(), &mcast);
                since_announce = 0;
            }
            continue;
        }
        since_announce = 0;
        struct sockaddr_in from;
        socklen_t flen = sizeof from;
        ssize_t r = recvfrom(fd, qbuf, sizeof qbuf, 0,
                             (struct sockaddr *)&from, &flen);
        if (r < 20)
            continue;
        /* Responses are not queries: our own announcements and
         * replies loop back via IP_MULTICAST_LOOP, and without
         * this check each looped-back response parses as a
         * fresh query (first answer name + type bytes), making
         * the thread answer itself forever — measured ~139s CPU
         * in seconds of wall time on-TV (2026-12-18). */
        if (qbuf[2] & 0x80)
            continue;
        if (!qbuf[4] && !qbuf[5])
            continue; /* qdcount == 0: nothing asked */
        /* Parse first question (no compression expected in query
         * names from resolvers, but tolerate pointers). */
        char qname[256];
        size_t qi = 12, qo = 0;
        int hops = 0;
        while (qi < (size_t)r && qbuf[qi] && hops++ < 8) {
            unsigned char ll = qbuf[qi];
            if ((ll & 0xc0) == 0xc0) {
                if (qi + 1 >= (size_t)r)
                    break;
                qi = ((ll & 0x3f) << 8) | qbuf[qi + 1];
                continue;
            }
            if (qi + 1 + ll > (size_t)r)
                break;
            if (qo && qo + 1 < sizeof qname)
                qname[qo++] = '.';
            memcpy(qname + qo, qbuf + qi + 1, ll);
            qo += ll;
            qi += 1u + ll;
        }
        qname[qo] = 0;
        /* The loop stops AT the root zero byte; qtype/qclass
         * follow it. Without this skip the copied question is
         * one byte short (qclass eats the first answer's name
         * length) and every query response is malformed —
         * avahi cached announcements (qd=0, unaffected) but
         * discarded all query responses, so SRV/A resolution
         * never completed in strict resolvers (2026-12-18). */
        if (qi < (size_t)r && qbuf[qi] == 0)
            qi++;
        if (qi + 4 > (size_t)r)
            continue;
        unsigned qtype = ((unsigned)qbuf[qi] << 8) | qbuf[qi + 1];
        char host[128], inst_wfd[128], inst_mira[128], inst_disp[128];
        snprintf(host, sizeof host, "%s.local", MDNS_HOST);
        snprintf(inst_wfd, sizeof inst_wfd, "%s._wfd._tcp.local", MDNS_HOST);
        snprintf(inst_mira, sizeof inst_mira, "%s._miracast._tcp.local",
                 MDNS_HOST);
        snprintf(inst_disp, sizeof inst_disp, "%s LAN._display._tcp.local",
                 MDNS_HOST);
        int is_ptr_wfd = !strcasecmp(qname, "_wfd._tcp.local");
        int is_ptr_mira = !strcasecmp(qname, "_miracast._tcp.local");
        int is_ptr_disp = !strcasecmp(qname, "_display._tcp.local");
        int is_inst = !strcasecmp(qname, inst_wfd) ||
                      !strcasecmp(qname, inst_mira);
        int is_inst_disp = !strcasecmp(qname, inst_disp);
        int is_host = !strcasecmp(qname, host);
        if (!is_ptr_wfd && !is_ptr_mira && !is_ptr_disp && !is_inst &&
            !is_inst_disp && !is_host)
            continue;
        unsigned char pkt[1024];
        size_t pos = 0;
        dns_put16(pkt, &pos, ((unsigned)qbuf[0] << 8) | qbuf[1]);
        dns_put16(pkt, &pos, 0x8400);  /* flags: response+authoritative */
        dns_put16(pkt, &pos, 1);       /* qdcount: question copied below */
        size_t an_at = pos;
        dns_put16(pkt, &pos, 0);       /* ancount placeholder */
        dns_put16(pkt, &pos, 0);       /* nscount */
        dns_put16(pkt, &pos, 0);       /* arcount */
        /* copy question verbatim */
        size_t qend = qi + 4;
        if (pos + (qend - 12) > sizeof pkt)
            continue;
        memcpy(pkt + pos, qbuf + 12, qend - 12);
        pos += qend - 12;
        int an = 0;
        uint32_t myip = mdns_host_ip();
        if ((is_ptr_wfd || qtype == 255) &&
            mdns_rr(pkt, sizeof pkt, &pos, "_wfd._tcp.local", 12, myip,
                    s->rtsp_port) == 0)
            an++;
        if ((is_ptr_mira || qtype == 255) &&
            mdns_rr(pkt, sizeof pkt, &pos, "_miracast._tcp.local", 12,
                    myip, s->rtsp_port) == 0)
            an++;
        if ((is_inst || is_ptr_wfd || qtype == 255) &&
            mdns_rr(pkt, sizeof pkt, &pos, inst_wfd, 33, myip,
                    s->rtsp_port) == 0)
            an++;
        if ((is_inst || is_ptr_mira || qtype == 255) &&
            mdns_rr(pkt, sizeof pkt, &pos, inst_mira, 33, myip,
                    s->rtsp_port) == 0)
            an++;
        if (is_inst && (qtype == 16 || qtype == 255)) {
            if (mdns_rr(pkt, sizeof pkt, &pos, inst_wfd, 16, myip,
                        s->rtsp_port) == 0)
                an++;
            if (mdns_rr(pkt, sizeof pkt, &pos, inst_mira, 16, myip,
                        s->rtsp_port) == 0)
                an++;
        }
        if ((is_ptr_disp || qtype == 255) &&
            mdns_rr(pkt, sizeof pkt, &pos, "_display._tcp.local", 12, myip,
                    MICE_SIGNAL_PORT) == 0)
            an++;
        if ((is_inst_disp || is_ptr_disp || qtype == 255) &&
            mdns_rr(pkt, sizeof pkt, &pos, inst_disp, 33, myip,
                    MICE_SIGNAL_PORT) == 0)
            an++;
        if (is_inst_disp && (qtype == 16 || qtype == 255) &&
            mdns_rr(pkt, sizeof pkt, &pos, inst_disp, 16, myip,
                    MICE_SIGNAL_PORT) == 0)
            an++;
        if ((is_host || qtype == 255) &&
            mdns_rr(pkt, sizeof pkt, &pos, host, 1, myip,
                    s->rtsp_port) == 0)
            an++;
        if (!an)
            continue;
        pkt[an_at] = (unsigned char)(an >> 8);
        pkt[an_at + 1] = (unsigned char)(an & 0xff);
        struct sockaddr_in dst = from;
        if (from.sin_port == htons(5353)) {
            dst = mcast; /* multicast query: multicast response */
        }
        sendto(fd, pkt, pos, 0, (struct sockaddr *)&dst, sizeof dst);
    }
    close(fd);
    return NULL;
}

static void *rtp_thread(void *v)
{
    struct session *s = v;
    unsigned char buf[2048];
    int is_video = 0;
    /* Two sockets share this loop via the video_fd/audio_fd pair:
     * poll both with a short timeout so PLAY-stop is prompt. */
    while (!g_stop && s->playing) {
        fd_set rf;
        FD_ZERO(&rf);
        int maxfd = 0;
        if (s->video_fd >= 0) {
            FD_SET(s->video_fd, &rf);
            if (s->video_fd > maxfd) maxfd = s->video_fd;
        }
        if (s->audio_fd >= 0) {
            FD_SET(s->audio_fd, &rf);
            if (s->audio_fd > maxfd) maxfd = s->audio_fd;
        }
        if (!maxfd)
            break;
        struct timeval tv = { 0, 200000 };
        if (select(maxfd + 1, &rf, NULL, NULL, &tv) <= 0)
            continue;
        for (int k = 0; k < 2; k++) {
            int fd = k == 0 ? s->video_fd : s->audio_fd;
            if (fd < 0 || !FD_ISSET(fd, &rf))
                continue;
            is_video = (k == 0);
            ssize_t r = recv(fd, buf, sizeof buf, 0);
            if (r <= 0)
                continue;
            ssize_t pay = rtp_payload(buf, r);
            if (pay <= 0)
                continue;
            if (is_video) {
                s->video_pkts++;
                s->video_bytes += pay;
                ts_feed(s, buf + (r - pay), (size_t)pay);
            } else {
                s->audio_pkts++;
                s->audio_bytes += pay;
            }
        }
    }
    return NULL;
}

static void send_resp(int fd, const char *cseq, const char *extra,
                      const char *body)
{
    char head[1024];
    int n = snprintf(head, sizeof head,
                     "RTSP/1.0 200 OK\r\nCSeq: %s\r\n", cseq ? cseq : "0");
    if (extra)
        n += snprintf(head + n, sizeof head - (size_t)n, "%s", extra);
    if (body)
        n += snprintf(head + n, sizeof head - (size_t)n,
                      "Content-Length: %zu\r\n", strlen(body));
    n += snprintf(head + n, sizeof head - (size_t)n, "\r\n");
    send(fd, head, (size_t)n, 0);
    if (body)
        send(fd, body, strlen(body), 0);
}

static void copy_header(const char *req, const char *name, char *out,
                        size_t cap)
{
    out[0] = 0;
    const char *p = strcasestr(req, name);
    if (!p)
        return;
    p += strlen(name);
    while (*p == ' ')
        p++;
    size_t i = 0;
    while (p[i] && p[i] != '\r' && p[i] != '\n' && i + 1 < cap) {
        out[i] = p[i];
        i++;
    }
    out[i] = 0;
}

struct rtsp_ctx {
    struct session *s;
    const char *outfile;
    pthread_t *rtp_th;
    int *rtp_started;
};

/* Start the media leg (bind RTP sockets, spawn the decode
 * helper, start the depay/demux thread). Shared by the
 * server-mode PLAY branch (phones connect to us) and the
 * P2P client mode below (we connect out to a GND-style
 * source, which is an RTSP server per the WFD spec). */
static void session_begin_media(struct session *s,
                                const char *outfile,
                                pthread_t *rtp_th, int *rtp_started)
{
    /* Bind media sockets first so early RTP queues in the
     * kernel while the decode helper starts (FIFO rendezvous
     * can take a couple of seconds). */
    s->video_fd = udp_bind(s->video_port);
    s->audio_fd = udp_bind(s->audio_port);
    if (!getenv("OA_MIRACAST_NO_DECODE") &&
        miracast_start_decode(s)) {
        /* Demuxed ES goes to the FIFO (s->fifo). Marker for
         * the skin: cast is live, drop the waiting dialog so
         * the decoded video plane shows through. Only written
         * when decode actually started — in sink-only mode
         * there is no picture to show. */
        FILE *mf = fopen("/tmp/oa-miracast.playing", "wb");
        if (mf)
            fclose(mf);
    } else {
        s->out = fopen(outfile, "wb");
    }
    s->playing = 1;
    if (!*rtp_started && s->video_fd >= 0 &&
        pthread_create(rtp_th, NULL, rtp_thread, s) == 0)
        *rtp_started = 1;
}

/* ---- P2P client mode -------------------------------------------------
 * In-spec WFD (and GNOME Network Displays as source) inverts
 * the phone flow: the SOURCE is the RTSP server on its
 * control port (7236) and the SINK connects out, drives
 * OPTIONS/GET_PARAMETER/SET_PARAMETER, waits for the
 * trigger, then SETUP+PLAY. Triggered by the peer address
 * oa-p2p.sh records in /tmp/oa-p2p.peer when a P2P client
 * joins our autonomous GO. */
#define P2P_PEER_FILE "/tmp/oa-p2p.peer"
#define P2P_RTSP_PORT 7236

struct rtsp_reader {
    int fd;
    unsigned char buf[8192];
    size_t len;
    int eof; /* peer closed: recv returned 0 (vs timeout -1) */
};

/* Read one RTSP message (status/request line + headers + body).
 * Returns 0 on success, -1 on EOF/error/timeout. On success
 * head[] holds headers (NUL-terminated), body[] the payload. */
static int rtsp_read_msg(struct rtsp_reader *r, char *head, size_t hcap,
                         char *body, size_t bcap, size_t *body_len)
{
    *body_len = 0;
    for (;;) {
        /* find header end */
        size_t hend = 0;
        int found = 0;
        for (size_t i = 0; i + 3 < r->len; i++) {
            if (!memcmp(r->buf + i, "\r\n\r\n", 4)) {
                hend = i + 4;
                found = 1;
                break;
            }
        }
        if (!found) {
            if (r->len >= sizeof r->buf)
                return -1;
            ssize_t n = recv(r->fd, r->buf + r->len,
                             sizeof r->buf - r->len, 0);
            if (n == 0)
                r->eof = 1;
            if (n <= 0)
                return -1;
            r->len += (size_t)n;
            continue;
        }
        size_t hl = hend - 4;
        if (hl + 1 > hcap)
            return -1;
        memcpy(head, r->buf, hl);
        head[hl] = 0;
        /* Content-Length */
        long clen = 0;
        const char *cl = strcasestr(head, "Content-Length:");
        if (cl)
            clen = strtol(cl + 15, NULL, 10);
        if (clen < 0 || (size_t)clen >= bcap)
            clen = 0;
        if (r->len < hend + (size_t)clen) {
            ssize_t n = recv(r->fd, r->buf + r->len,
                             sizeof r->buf - r->len, 0);
            if (n == 0)
                r->eof = 1;
            if (n <= 0)
                return -1;
            r->len += (size_t)n;
            continue;
        }
        memcpy(body, r->buf + hend, (size_t)clen);
        body[clen] = 0;
        *body_len = (size_t)clen;
        memmove(r->buf, r->buf + hend + (size_t)clen,
                r->len - hend - (size_t)clen);
        r->len -= hend + (size_t)clen;
        return 0;
    }
}

static int rtsp_send_req(struct rtsp_reader *r, const char *method,
                         const char *uri, int cseq,
                         const char *extra, const char *body)
{
    char head[2048];
    int n = snprintf(head, sizeof head,
                     "%s %s RTSP/1.0\r\nCSeq: %d\r\n", method, uri, cseq);
    if (extra)
        n += snprintf(head + (size_t)n, sizeof head - (size_t)n,
                      "%s", extra);
    if (body)
        n += snprintf(head + (size_t)n, sizeof head - (size_t)n,
                      "Content-Type: text/parameters\r\n"
                      "Content-Length: %zu\r\n", strlen(body));
    n += snprintf(head + (size_t)n, sizeof head - (size_t)n, "\r\n");
    if (send(r->fd, head, (size_t)n, 0) < 0)
        return -1;
    if (body && send(r->fd, body, strlen(body), 0) < 0)
        return -1;
    return 0;
}

static int rtsp_status_2xx(const char *head)
{
    /* "RTSP/1.0 200 OK" */
    const char *p = strchr(head, ' ');
    return p && p[1] >= '2' && p[1] <= '2' && p[2] != 0;
}

/* Answer one source-initiated request (keepalive etc.).
 * Returns 1 if it was TEARDOWN. */
static int p2p_answer_source_req(struct rtsp_reader *r, const char *head)
{
    char cseq[32] = "0";
    copy_header(head, "CSeq:", cseq, sizeof cseq);
    send_resp(r->fd, cseq, NULL, NULL);
    return strncmp(head, "TEARDOWN", 8) == 0;
}

/* One P2P client session against peer_ip. Returns 0 when a
 * session ran (media flowed or handshake completed), <0 on
 * failure. Media cleanup is the caller's job. */
static int p2p_client_session(struct session *s, const char *peer_ip,
                              int peer_port, const char *outfile,
                              pthread_t *rtp_th, int *rtp_started)
{
    char uri[128];
    snprintf(uri, sizeof uri, "rtsp://%s/wfd1.0", peer_ip);
    int fd = socket(AF_INET, SOCK_STREAM, 0);
    if (fd < 0)
        return -1;
    struct sockaddr_in dst;
    memset(&dst, 0, sizeof dst);
    dst.sin_family = AF_INET;
    dst.sin_port = htons((uint16_t)(peer_port > 0 ? peer_port
                                                  : P2P_RTSP_PORT));
    int conn_rc = -1;
    if (inet_pton(AF_INET, peer_ip, &dst.sin_addr) == 1) {
        /* Non-blocking connect + poll: SO_SNDTIMEO before a
         * blocking connect makes it return EINPROGRESS
         * spuriously (observed on-TV: every attempt "failed"
         * instantly with Operation now in progress). FIONBIO
         * via ioctl, not fcntl: this toolchain's headers bind
         * fcntl to GLIBC_2.28 which the TV's 2.23 lacks. */
        int one = 1;
        ioctl(fd, FIONBIO, &one);
        int cr = connect(fd, (struct sockaddr *)&dst, sizeof dst);
        if (cr == 0) {
            conn_rc = 0;
        } else if (errno == EINPROGRESS) {
            struct pollfd pfd = { fd, POLLOUT, 0 };
            if (poll(&pfd, 1, 5000) > 0 && (pfd.revents & POLLOUT)) {
                int soerr = 0;
                socklen_t sl = sizeof soerr;
                if (getsockopt(fd, SOL_SOCKET, SO_ERROR,
                               &soerr, &sl) == 0 && soerr == 0)
                    conn_rc = 0;
                else
                    errno = soerr ? soerr : errno;
            } else {
                errno = ETIMEDOUT;
            }
        }
        int zero = 0;
        ioctl(fd, FIONBIO, &zero);
    }
    if (conn_rc < 0) {
        fprintf(stderr, "oa-miracast: p2p connect %s:%d failed: %s\n",
                peer_ip, peer_port > 0 ? peer_port : P2P_RTSP_PORT,
                strerror(errno));
        close(fd);
        return -2; /* connect failed: caller retries soon */
    }
    {
        struct timeval tv = { 5, 0 };
        setsockopt(fd, SOL_SOCKET, SO_SNDTIMEO, &tv, sizeof tv);
    }
    {
        struct timeval tv = { 1, 0 };
        setsockopt(fd, SOL_SOCKET, SO_RCVTIMEO, &tv, sizeof tv);
    }
    fprintf(stderr, "oa-miracast: p2p client connected to %s\n", peer_ip);
    struct rtsp_reader rd = { fd, { 0 }, 0, 0 };
    char head[4096], body[8192];
    size_t blen;
    int cseq = 0;
    int rc = -1;

    /* --- spec handshake (WFD §6.1/6.2): the SOURCE drives.
     * M1: source OPTIONS (Require: org.wfa.wfd1.0) — read it
     * first (6 s), answer 200. M2: our OPTIONS. M3: source
     * GET_PARAMETER — answer with OUR caps. M4: source
     * SET_PARAMETER (chosen formats) — accept. M5: trigger.
     * M6/M7: our SETUP/PLAY. (Phone-style sink-initiated
     * negotiation drew 451 from GND's GStreamer server.) */
    {
        int ticks = 0;
        int got_m1 = 0;
        while (ticks <= 6 && !got_m1) {
            if (rtsp_read_msg(&rd, head, sizeof head, body,
                              sizeof body, &blen) == 0) {
                if (!strncmp(head, "OPTIONS", 7)) {
                    char cs[32] = "0";
                    copy_header(head, "CSeq:", cs, sizeof cs);
                    send_resp(fd, cs,
                              "Public: org.wfa.wfd1.0, OPTIONS, "
                              "GET_PARAMETER, SET_PARAMETER, SETUP, "
                              "PLAY, PAUSE, TEARDOWN\r\n", NULL);
                    got_m1 = 1;
                    break;
                }
                if (!strncmp(head, "RTSP/1.0", 8))
                    continue; /* stray response: ignore */
                if (p2p_answer_source_req(&rd, head))
                    goto out;
            } else {
                ticks++;
            }
            if (g_stop)
                goto out;
        }
        fprintf(stderr, "oa-miracast: p2p M1 %s\n",
                got_m1 ? "received" : "timeout (proceeding)");
    }
    if (rtsp_send_req(&rd, "OPTIONS", uri, ++cseq, NULL, NULL) < 0)
        goto out;
    {
        int ticks = 0;
        for (;;) {
            if (rtsp_read_msg(&rd, head, sizeof head, body,
                              sizeof body, &blen) == 0) {
                if (!strncmp(head, "RTSP/1.0", 8)) {
                    if (!rtsp_status_2xx(head)) {
                        fprintf(stderr, "oa-miracast: p2p OPTIONS(M2) refused: %.80s\n", head);
                        goto out;
                    }
                    break;
                }
                if (p2p_answer_source_req(&rd, head))
                    goto out;
            } else if (++ticks > 10) {
                goto out;
            }
            if (g_stop)
                goto out;
        }
    }
    /* M3: wait for the source's GET_PARAMETER query, answer
     * with OUR sink capabilities for the requested params.
     * Formats (WFD spec §6.1.5 desc layout, CEA bitmap):
     * native=0x38 (CEA idx7 = 1920x1080p30), one CBP level-4.0
     * descriptor advertising 640x480p60, 720x480p60,
     * 720x576p50, 1280x720p30, 1920x1080p30 (CEA bits 0,1,3,5,7
     * = 0xAB). Audio: AAC LC descriptor (packets counted and
     * dropped downstream; keeps GND's pipeline happy).
     * Ports: primary only, port1=0 (spec Table 89-90). */
    {
        int ticks = 0;
        int got_m3 = 0;
        while (ticks <= 15 && !got_m3) {
            if (rtsp_read_msg(&rd, head, sizeof head, body,
                              sizeof body, &blen) == 0) {
                if (!strncmp(head, "GET_PARAMETER", 13)) {
                    char cs[32] = "0";
                    char caps[1536];
                    size_t cn = 0;
                    int want_ports = !body[0] ||
                        strstr(body, "wfd_client_rtp_ports");
                    int want_video = !body[0] ||
                        strstr(body, "wfd_video_formats");
                    int want_audio = !body[0] ||
                        strstr(body, "wfd_audio_codecs");
                    copy_header(head, "CSeq:", cs, sizeof cs);
                    fprintf(stderr,
                            "oa-miracast: p2p M3 query body:\n%s\n", body);
                    if (want_ports)
                        cn += (size_t)snprintf(caps + cn, sizeof caps - cn,
                            "wfd_client_rtp_ports: RTP/AVP/UDP;unicast %d 0 mode=play\r\n",
                            s->video_port);
                    if (want_video)
                        cn += (size_t)snprintf(caps + cn, sizeof caps - cn,
                            "wfd_video_formats: 38 00 "
                            "01 02 000000ab 00000000 00000000 00 0000 0000 00 none none\r\n");
                    if (want_audio)
                        cn += (size_t)snprintf(caps + cn, sizeof caps - cn,
                            "wfd_audio_codecs: AAC 00000001 00\r\n");
                    send_resp(fd, cs,
                              "Content-Type: text/parameters\r\n",
                              cn ? caps : NULL);
                    got_m3 = 1;
                    break;
                }
                if (!strncmp(head, "RTSP/1.0", 8))
                    continue;
                if (p2p_answer_source_req(&rd, head))
                    goto out;
            } else {
                ticks++;
            }
            if (g_stop)
                goto out;
        }
        if (!got_m3) {
            fprintf(stderr, "oa-miracast: p2p M3 timeout\n");
            goto out;
        }
    }
    {
        /* M4 (source SET_PARAMETER with chosen formats/ports:
         * answered 200 by the generic responder below) then
         * M5 trigger. Log M4 body for diagnosis. */
        int ticks = 0;
        int triggered = 0;
        for (;;) {
            if (rtsp_read_msg(&rd, head, sizeof head, body,
                              sizeof body, &blen) == 0) {
                if (!strncmp(head, "RTSP/1.0", 8)) {
                    if (ticks == 0 && !rtsp_status_2xx(head)) {
                        fprintf(stderr,
                                "oa-miracast: p2p SET_PARAMETER refused: %.60s\n",
                                head);
                        goto out;
                    }
                    ticks = 0;
                    continue;
                }
                /* Trigger param rides in the BODY, not headers. */
                if ((strstr(head, "wfd_trigger_method") ||
                     strstr(body, "wfd_trigger_method")) &&
                    (strstr(head, "SETUP") || strstr(body, "SETUP")))
                    triggered = 1;
                if (blen && !triggered)
                    fprintf(stderr,
                            "oa-miracast: p2p source params:\n%s\n", body);
                if (p2p_answer_source_req(&rd, head))
                    goto out;
                if (triggered)
                    break;
            } else if (++ticks > 20) {
                fprintf(stderr, "oa-miracast: p2p trigger timeout\n");
                goto out;
            }
            if (g_stop)
                goto out;
        }
    }
    /* Media: bind + decode first (RTP may arrive before PLAY).
     * Audio bind follows the advertised client_port range. */
    s->audio_port = s->video_port + 1;
    session_begin_media(s, outfile, rtp_th, rtp_started);
    {
        char suri[160], extra[256];
        snprintf(suri, sizeof suri, "%s/streamid=0", uri);
        /* M6: single-stream primary sink -> client_port is
         * rtp-port0 only (spec Table 89-90). */
        snprintf(extra, sizeof extra,
                 "Transport: RTP/AVP/UDP;unicast;client_port=%d\r\n",
                 s->video_port);
        if (rtsp_send_req(&rd, "SETUP", suri, ++cseq, extra, NULL) < 0)
            goto out;
        int ticks = 0;
        for (;;) {
            if (rtsp_read_msg(&rd, head, sizeof head, body,
                              sizeof body, &blen) == 0) {
                if (!strncmp(head, "RTSP/1.0", 8)) {
                    if (!rtsp_status_2xx(head)) {
                        fprintf(stderr, "oa-miracast: p2p SETUP refused\n");
                        goto out;
                    }
                    char sid[64] = "";
                    copy_header(head, "Session:", sid, sizeof sid);
                    /* trim at ';' */
                    char *semi = strchr(sid, ';');
                    if (semi)
                        *semi = 0;
                    snprintf(s->session_id, sizeof s->session_id,
                             "%s", sid);
                    break;
                }
                if (p2p_answer_source_req(&rd, head))
                    goto out;
            } else if (++ticks > 10) {
                goto out;
            }
            if (g_stop)
                goto out;
        }
    }
    {
        char extra[128];
        snprintf(extra, sizeof extra, "Session: %s\r\n", s->session_id);
        if (rtsp_send_req(&rd, "PLAY", uri, ++cseq, extra, NULL) < 0)
            goto out;
    }
    fprintf(stderr, "oa-miracast: p2p PLAY sent (session %s)\n",
            s->session_id);
    rc = 0;
    /* Steady state: answer keepalives until EOF/TEARDOWN/stop.
     * EOF must break: read timeouts loop at 1 Hz forever
     * otherwise (observed after GND closed mid-cast). */
    while (!g_stop) {
        if (rtsp_read_msg(&rd, head, sizeof head, body,
                          sizeof body, &blen) == 0) {
            if (!strncmp(head, "RTSP/1.0", 8))
                continue;
            if (p2p_answer_source_req(&rd, head))
                break;
        } else if (rd.eof) {
            fprintf(stderr, "oa-miracast: p2p peer closed\n");
            break;
        }
    }
    if (!g_stop) {
        char extra[128];
        snprintf(extra, sizeof extra, "Session: %s\r\n", s->session_id);
        rtsp_send_req(&rd, "TEARDOWN", uri, ++cseq, extra, NULL);
    }
out:
    close(fd);
    return rc;
}

/* ---- MS-MICE signalling listener (TCP 7250) -------------------------
 * Infrastructure-mode sources (GND's MICE provider, Windows
 * wireless display) find us via _display._tcp, connect here,
 * and send a Source Ready message (MS-MICE): u16 total length,
 * version=1, cmd=1, then TLVs: 0=friendly name (UTF-16LE with
 * BOM), 2=RTSP port (BE16), 3=source ID (16 bytes). We record
 * the sender + RTSP port in the peer file; the P2P client
 * thread then connects out to the source's RTSP server and
 * runs the spec M1-M7 handshake exactly as for P2P sources.
 * The signalling socket stays open for the session (GND
 * closes it on stop); we never read a reply (none expected). */
static int g_mice_conn_fd = -1;

static void *mice_thread(void *v)
{
    (void)v;
    int ls = socket(AF_INET, SOCK_STREAM, 0);
    if (ls < 0)
        return NULL;
    int one = 1;
    setsockopt(ls, SOL_SOCKET, SO_REUSEADDR, &one, sizeof one);
    struct sockaddr_in a;
    memset(&a, 0, sizeof a);
    a.sin_family = AF_INET;
    a.sin_addr.s_addr = htonl(INADDR_ANY);
    a.sin_port = htons(MICE_SIGNAL_PORT);
    if (bind(ls, (struct sockaddr *)&a, sizeof a) < 0 || listen(ls, 4) < 0) {
        fprintf(stderr, "oa-miracast: mice listen %d failed: %s\n",
                MICE_SIGNAL_PORT, strerror(errno));
        close(ls);
        return NULL;
    }
    fprintf(stderr, "oa-miracast: mice signalling on port %d\n",
            MICE_SIGNAL_PORT);
    while (!g_stop) {
        fd_set rf;
        FD_ZERO(&rf);
        FD_SET(ls, &rf);
        struct timeval tv = { 1, 0 };
        if (select(ls + 1, &rf, NULL, NULL, &tv) <= 0)
            continue;
        struct sockaddr_in peer;
        socklen_t plen = sizeof peer;
        int fd = accept(ls, (struct sockaddr *)&peer, &plen);
        if (fd < 0)
            continue;
        struct timeval rto = { 5, 0 };
        setsockopt(fd, SOL_SOCKET, SO_RCVTIMEO, &rto, sizeof rto);
        unsigned char msg[4096];
        size_t got = 0, want = 0;
        while (got < sizeof msg) {
            ssize_t n = recv(fd, msg + got, sizeof msg - got, 0);
            if (n <= 0)
                break;
            got += (size_t)n;
            if (got >= 2) {
                want = ((size_t)msg[0] << 8) | msg[1];
                if (want >= 2 && got >= want)
                    break;
            }
        }
        if (got < 8 || msg[2] != 1 || msg[3] != 1) {
            fprintf(stderr, "oa-miracast: mice bad message (%zu bytes)\n", got);
            close(fd);
            continue;
        }
        /* Parse TLVs after the 4-byte header. */
        char name[128] = "";
        int rtsp_port = P2P_RTSP_PORT;
        char sid[40] = "";
        for (size_t off = 4; off + 3 <= got; ) {
            unsigned type = msg[off];
            size_t tlen = ((size_t)msg[off + 1] << 8) | msg[off + 2];
            off += 3;
            if (off + tlen > got)
                break;
            if (type == 0) {
                size_t o = 0;
                /* UTF-16LE, skip BOM unit FF FE */
                size_t i = off;
                if (tlen >= 2 && msg[i] == 0xff && msg[i + 1] == 0xfe)
                    i += 2;
                for (; i + 1 < off + tlen && o + 1 < sizeof name; i += 2) {
                    unsigned cu = msg[i] | ((unsigned)msg[i + 1] << 8);
                    name[o++] = (cu >= 32 && cu < 127) ? (char)cu : '?';
                }
                name[o] = 0;
            } else if (type == 2 && tlen >= 2) {
                rtsp_port = ((int)msg[off] << 8) | msg[off + 1];
            } else if (type == 3 && tlen >= 1) {
                size_t o = 0;
                for (size_t i = 0; i < tlen && o + 1 < sizeof sid; i++)
                    sid[o++] = (msg[off + i] >= 32 && msg[off + i] < 127)
                                   ? (char)msg[off + i] : '.';
                sid[o] = 0;
            }
            off += tlen;
        }
        char ip[48] = "";
        inet_ntop(AF_INET, &peer.sin_addr, ip, sizeof ip);
        fprintf(stderr,
                "oa-miracast: mice source ready from %s name='%s' "
                "rtsp_port=%d id='%s'\n", ip, name, rtsp_port, sid);
        {
            /* Separate file: the P2P watcher owns P2P_PEER_FILE
             * and must win when both paths are live. */
            FILE *f = fopen("/tmp/oa-mice.peer", "w");
            if (f) {
                fprintf(f, "%s %d\n", ip, rtsp_port);
                fclose(f);
            }
        }
        if (g_mice_conn_fd >= 0)
            close(g_mice_conn_fd);
        g_mice_conn_fd = fd; /* held open for the session */
    }
    close(ls);
    return NULL;
}

static void *p2p_client_thread(void *v)
{
    struct session *s = v;
    pthread_t rtp_th;
    int rtp_started = 0;
    char done_peer[64] = "";
    long done_until = 0; /* monotonic-ish: seconds since start */
    fprintf(stderr, "oa-miracast: p2p client watcher started\n");
    while (!g_stop) {
        if (s->playing) {
            usleep(500000);
            continue;
        }
        char ip[48] = "";
        int peer_port = 0;
        /* P2P peer file wins; MICE peer file is the fallback
         * (both may exist when a source is reachable either
         * way — P2P is the proven path). */
        const char *peer_files[2] = { P2P_PEER_FILE, "/tmp/oa-mice.peer" };
        for (int fi = 0; fi < 2 && !ip[0]; fi++) {
            FILE *f = fopen(peer_files[fi], "r");
            if (f) {
                char line[96] = "";
                if (fgets(line, sizeof line, f))
                    sscanf(line, "%47s %d", ip, &peer_port);
                fclose(f);
            }
        }
        char peer_key[64];
        snprintf(peer_key, sizeof peer_key, "%s:%d", ip,
                 peer_port > 0 ? peer_port : P2P_RTSP_PORT);
        long now_s = (long)(time(NULL) - 0);
        if (!ip[0] || (!strcmp(peer_key, done_peer) && now_s < done_until)) {
            usleep(1000000);
            continue;
        }
        fprintf(stderr, "oa-miracast: p2p peer %s:%d (session attempt)\n",
                ip, peer_port > 0 ? peer_port : P2P_RTSP_PORT);
        int src = p2p_client_session(s, ip, peer_port, "/tmp/miracast.ts",
                                     &rtp_th, &rtp_started);
        /* Session-end cleanup (mirrors the server-mode path). */
        s->playing = 0;
        if (rtp_started) {
            pthread_join(rtp_th, NULL);
            rtp_started = 0;
        }
        if (s->video_fd >= 0) { close(s->video_fd); s->video_fd = -1; }
        if (s->audio_fd >= 0) { close(s->audio_fd); s->audio_fd = -1; }
        miracast_stop_decode(s);
        if (s->out) {
            fclose(s->out);
            s->out = NULL;
        }
        s->pmt_pid = -1;
        s->video_pid = -1;
        s->video_type = 0;
        s->pes_hdr_skip = 0;
        s->pes_left = 0;
        s->tslen = 0;
        s->audio_pid = -1;
        s->audio_type = 0;
        s->a_pes_hdr_skip = 0;
        s->a_pes_left = 0;
        s->audio_rate = 0;
        s->audio_channels = 0;
        s->audio_dead = 0;
        s->audio_stop = 0;
        fprintf(stderr,
                "oa-miracast: p2p session end video pkts=%ld bytes=%ld\n",
                s->video_pkts, s->video_bytes);
        s->video_pkts = s->video_bytes = s->audio_pkts = s->audio_bytes = 0;
        snprintf(done_peer, sizeof done_peer, "%s", peer_key);
        /* Connect-refused is usually "source UI not started
         * yet" (peer appears at DHCP time, its RTSP server
         * later): retry in a few seconds. A played/aborted
         * session rests longer before the same peer retries. */
        done_until = now_s + (src == -2 ? 3 : 30);
    }
    return NULL;
}

/* Dispatch one complete RTSP request. Returns 1 on TEARDOWN. */
static int handle_request(struct rtsp_ctx *x, int fd, const char *req)
{
    struct session *s = x->s;
    char cseq[32];
    copy_header(req, "CSeq:", cseq, sizeof cseq);
    if (!cseq[0]) {
        const char *bad = "RTSP/1.0 400 Bad Request\r\n\r\n";
        send(fd, bad, strlen(bad), 0);
        return 0;
    }
    if (!strncmp(req, "OPTIONS", 7)) {
        send_resp(fd, cseq,
                  "Public: OPTIONS, GET_PARAMETER, SET_PARAMETER, "
                  "SETUP, PLAY, PAUSE, TEARDOWN\r\n", NULL);
    } else if (!strncmp(req, "GET_PARAMETER", 13)) {
        char resp[256];
        resp[0] = 0;
        if (strstr(req, "wfd_video_formats"))
            snprintf(resp, sizeof resp,
                     "wfd_video_formats: 00 00 02 01 81 02 04 01 "
                     "00 00 00 02 01 81 02 04 01 00 00 00\r\n");
        else if (strstr(req, "wfd_audio_codecs"))
            snprintf(resp, sizeof resp,
                     "wfd_audio_codecs: AAC 0000000000000001\r\n");
        send_resp(fd, cseq, NULL, resp[0] ? resp : NULL);
    } else if (!strncmp(req, "SET_PARAMETER", 13)) {
        const char *ports = strstr(req, "wfd_client_rtp_ports:");
        if (ports) {
            int v = 0, a = 0, d1 = 0, d2 = 0;
            if (sscanf(ports + 21, "%d %d %d %d", &v, &d1, &a, &d2) >= 1 && v) {
                s->client_video_port = v;
                if (a)
                    s->client_audio_port = a;
            } else if (sscanf(ports + 21, "%*[^0-9]%d %d", &v, &a) >= 1 && v) {
                /* Transport-style: "...;unicast 16384 16385 mode=play" */
                s->client_video_port = v;
                if (a)
                    s->client_audio_port = a;
            } else {
                const char *cp = strstr(ports, "client_port=");
                if (cp && sscanf(cp + 12, "%d-%d", &v, &d1) == 2) {
                    s->client_video_port = v;
                    s->client_audio_port = v + 2;
                }
            }
        }
        fprintf(stderr, "oa-miracast: client ports video=%d audio=%d\n",
                s->client_video_port, s->client_audio_port);
        send_resp(fd, cseq, NULL, NULL);
    } else if (!strncmp(req, "SETUP", 5)) {
        char trans[256];
        copy_header(req, "Transport:", trans, sizeof trans);
        int cp1 = 0, cp2 = 0;
        const char *hit = strstr(trans, "client_port=");
        if (hit)
            sscanf(hit + 12, "%d-%d", &cp1, &cp2);
        if (cp1)
            s->client_video_port = cp1;
        if (cp2)
            s->client_audio_port = cp2;
        snprintf(s->session_id, sizeof s->session_id, "%ld",
                 (long)getpid());
        char extra[256];
        snprintf(extra, sizeof extra,
                 "Transport: RTP/AVP;unicast;client_port=%d-%d;"
                 "server_port=%d-%d\r\nSession: %s;timeout=60\r\n",
                 s->client_video_port, s->client_audio_port,
                 s->video_port, s->video_port + 1, s->session_id);
        send_resp(fd, cseq, extra, NULL);
    } else if (!strncmp(req, "PLAY", 4)) {
        char extra[512];
        char sid[24];
        size_t sl = strlen(s->session_id);
        if (sl >= sizeof sid)
            sl = sizeof sid - 1;
        memcpy(sid, s->session_id, sl);
        sid[sl] = 0;
        snprintf(extra, sizeof extra,
                 "Range: npt=0.000-\r\nSession: %s\r\n", sid);
        send_resp(fd, cseq, extra, NULL);
        session_begin_media(s, x->outfile, x->rtp_th, x->rtp_started);
        fprintf(stderr, "oa-miracast: PLAY (video fd %d)\n", s->video_fd);
    } else if (!strncmp(req, "PAUSE", 5)) {
        send_resp(fd, cseq, NULL, NULL);
        s->playing = 0;
    } else if (!strncmp(req, "TEARDOWN", 8)) {
        send_resp(fd, cseq, NULL, NULL);
        s->playing = 0;
        return 1;
    } else {
        send_resp(fd, cseq, NULL, NULL);
    }
    return 0;
}

/* Crash diagnostics: the helper died silently mid-cast once
 * (2026-12-18); log a backtrace to stderr (-> oa-full.log). */
static void on_segv(int sig, siginfo_t *info, void *uctx)
{
    (void)uctx;
    void *frames[24];
    int n = backtrace(frames, 24);
    const char *hdr = "\noa-miracast: FATAL signal, backtrace:\n";
    (void)!write(STDERR_FILENO, hdr, strlen(hdr));
    backtrace_symbols_fd(frames, n, STDERR_FILENO);
    (void)sig;
    (void)info;
    _exit(128 + sig);
}

int main(int argc, char **argv)
{
    {
        struct sigaction sa;
        memset(&sa, 0, sizeof sa);
        sa.sa_sigaction = on_segv;
        sa.sa_flags = SA_SIGINFO;
        sigaction(SIGSEGV, &sa, NULL);
        sigaction(SIGABRT, &sa, NULL);
        sigaction(SIGBUS, &sa, NULL);
    }
    struct session s;
    memset(&s, 0, sizeof s);
    s.rtsp_port = 7236;
    s.video_port = 19000;
    s.audio_port = 19002;
    s.video_fd = s.audio_fd = -1;
    s.pmt_pid = -1;
    s.video_pid = -1;
    s.audio_pid = -1;
    const char *outfile = "/tmp/miracast.ts";
    int opt;
    while ((opt = getopt(argc, argv, "p:o:v:a:h")) != -1) {
        switch (opt) {
        case 'p': s.rtsp_port = atoi(optarg); break;
        case 'o': outfile = optarg; break;
        case 'v': s.video_port = atoi(optarg); break;
        case 'a': s.audio_port = atoi(optarg); break;
        default:
            fprintf(stderr,
                    "usage: %s [-p rtsp-port] [-o outfile] "
                    "[-v video-port] [-a audio-port]\n", argv[0]);
            return 2;
        }
    }
    /* No SA_RESTART: signal() semantics restart the blocking
     * RTSP recv, so a SIGTERM during an idle cast never reached
     * miracast_stop_decode and the UI SIGKILLed the helper,
     * orphaning the decode child (2026-12-18). */
    {
        struct sigaction sa;
        memset(&sa, 0, sizeof sa);
        sa.sa_handler = on_signal;
        sa.sa_flags = 0;
        sigaction(SIGINT, &sa, NULL);
        sigaction(SIGTERM, &sa, NULL);
        signal(SIGPIPE, SIG_IGN);
    }

    int ls = socket(AF_INET, SOCK_STREAM, 0);
    if (ls < 0) {
        perror("oa-miracast: socket");
        return 1;
    }
    int one = 1;
    setsockopt(ls, SOL_SOCKET, SO_REUSEADDR, &one, sizeof one);
    /* NOTE: no SO_RCVTIMEO on the listen socket — Linux inherits
     * it into accepted sockets, which would time out the RTSP
     * session 1 s after PLAY. Accept via select below instead. */
    struct sockaddr_in a;
    memset(&a, 0, sizeof a);
    a.sin_family = AF_INET;
    a.sin_addr.s_addr = htonl(INADDR_ANY);
    a.sin_port = htons((uint16_t)s.rtsp_port);
    if (bind(ls, (struct sockaddr *)&a, sizeof a) < 0 ||
        listen(ls, 1) < 0) {
        perror("oa-miracast: bind/listen");
        return 1;
    }
    fprintf(stderr, "oa-miracast: RTSP sink on port %d (out %s)\n",
            s.rtsp_port, outfile);
    fprintf(stdout, "READY\n");
    fflush(stdout);
    {
        pthread_t mt;
        if (pthread_create(&mt, NULL, mdns_thread, &s) == 0)
            pthread_detach(mt);
        if (!getenv("OA_MIRACAST_NO_P2P_CLIENT") &&
            pthread_create(&mt, NULL, p2p_client_thread, &s) == 0)
            pthread_detach(mt);
        if (!getenv("OA_MIRACAST_NO_MICE") &&
            pthread_create(&mt, NULL, mice_thread, &s) == 0)
            pthread_detach(mt);
    }

    pthread_t rtp_th;
    int rtp_started = 0;
    while (!g_stop) {
        fd_set rf;
        FD_ZERO(&rf);
        FD_SET(ls, &rf);
        struct timeval tv = { 1, 0 };
        if (select(ls + 1, &rf, NULL, NULL, &tv) <= 0)
            continue;
        struct sockaddr_in peer;
        socklen_t plen = sizeof peer;
        int fd = accept(ls, (struct sockaddr *)&peer, &plen);
        if (fd < 0) {
            if (g_stop)
                break;
            continue;
        }
        {
            /* Belt-and-braces wakeup: the RTSP recv loop must
             * re-check g_stop at least once a second. */
            struct timeval rcvto = { 1, 0 };
            setsockopt(fd, SOL_SOCKET, SO_RCVTIMEO, &rcvto, sizeof rcvto);
        }
        inet_ntop(AF_INET, &peer.sin_addr, s.client_ip, sizeof s.client_ip);
        fprintf(stderr, "oa-miracast: client %s connected\n", s.client_ip);
        /* Buffered dispatch: clients may pipeline requests in
         * one TCP segment (e.g. SET_PARAMETER + SETUP back to
         * back); process every complete request in the buffer
         * before reading more. */
        struct rtsp_ctx rx = { &s, outfile, &rtp_th, &rtp_started };
        char acc[16384];
        acc[0] = 0;
        int acc_len = 0, done = 0;
        while (!done && !g_stop) {
            char *hdr_end;
            while (!done && (hdr_end = strstr(acc, "\r\n\r\n")) != NULL) {
                int hlen = (int)(hdr_end - acc) + 4;
                char clbuf[32];
                int clen = 0;
                copy_header(acc, "Content-Length:", clbuf, sizeof clbuf);
                if (clbuf[0])
                    clen = atoi(clbuf);
                if (clen < 0 || clen > 8000)
                    clen = 0;
                if (acc_len < hlen + clen)
                    break; /* incomplete body: read more */
                char req[8192];
                int rlen = hlen + clen;
                if (rlen >= (int)sizeof req)
                    rlen = (int)sizeof req - 1;
                memcpy(req, acc, (size_t)rlen);
                req[rlen] = 0;
                fprintf(stderr, "oa-miracast: req %.64s\n", req);
                if (handle_request(&rx, fd, req))
                    done = 1;
                int consumed = hlen + clen;
                memmove(acc, acc + consumed, (size_t)(acc_len - consumed));
                acc_len -= consumed;
                acc[acc_len] = 0;
            }
            if (done)
                break;
            if (acc_len >= (int)sizeof acc - 1) {
                acc_len = 0;
                acc[0] = 0;
            }
            ssize_t r = recv(fd, acc + acc_len, sizeof acc - 1 - acc_len, 0);
            if (r < 0 && (errno == EAGAIN || errno == EWOULDBLOCK ||
                          errno == EINTR))
                continue; /* SO_RCVTIMEO tick / signal: re-check g_stop */
            if (r <= 0)
                break;
            acc_len += (int)r;
            acc[acc_len] = 0;
        }
        if (rtp_started) {
            s.playing = 0;
            pthread_join(rtp_th, NULL);
            rtp_started = 0;
        }
        if (s.video_fd >= 0) { close(s.video_fd); s.video_fd = -1; }
        if (s.audio_fd >= 0) { close(s.audio_fd); s.audio_fd = -1; }
        miracast_stop_decode(&s);
        if (s.out) {
            fclose(s.out);
            s.out = NULL;
        }
        s.pmt_pid = -1;
        s.video_pid = -1;
        s.video_type = 0;
        s.pes_hdr_skip = 0;
        s.pes_left = 0;
        s.tslen = 0;
        s.audio_pid = -1;
        s.audio_type = 0;
        s.a_pes_hdr_skip = 0;
        s.a_pes_left = 0;
        s.audio_rate = 0;
        s.audio_channels = 0;
        s.audio_dead = 0;
        s.audio_stop = 0;
        fprintf(stderr,
                "oa-miracast: session end video pkts=%ld bytes=%ld "
                "audio pkts=%ld bytes=%ld\n",
                s.video_pkts, s.video_bytes, s.audio_pkts, s.audio_bytes);
        s.video_pkts = s.video_bytes = s.audio_pkts = s.audio_bytes = 0;
        close(fd);
    }
    close(ls);
    fprintf(stderr, "oa-miracast: stopped\n");
    return 0;
}

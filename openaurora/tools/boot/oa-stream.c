/* oa-stream — generic TS/HLS stream player helper.
 *
 * Input (argv[1]): an http(s) URL, an .m3u8 HLS playlist URL, or a
 * local file path. TS input (direct or HLS segments) is demuxed
 * by the same minimal PAT/PMT/PES demuxer as oa-miracast: H.264
 * video ES feeds oa-introplay via FIFO (MFC decode + fb0 present,
 * unchanged machinery), AAC audio goes to the in-process
 * esplayer hosting (libesplyrclient, stock aurora model) with
 * PTS pacing from the shared sync anchor. Adapted from
 * oa-miracast.c (same tree); RTSP/RTP/MICE/P2P legs dropped.
 *
 * Launched by ui_omarchy for pane-line "play:" actions; killed
 * on stop (SIGTERM: FIFO close gives introplay EOF, esplayer
 * EOS). HTTP(S) fetching is via wget subprocesses (busybox TLS
 * is broken against modern servers; plain-http streams and
 * local files are the reliable inputs, https best-effort).
 */
#include <errno.h>
#include <fcntl.h>
#include <pthread.h>
#include <sched.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <sys/syscall.h>
#include <sys/wait.h>
#include <unistd.h>
#include <dlfcn.h>

#include "openaurora/oa_util.h"

static volatile sig_atomic_t g_stop;
static void on_signal(int sig) { (void)sig; g_stop = 1; }

struct session {
    FILE *fifo;
    pid_t intro_pid;
    /* TS demux state (video ES extracted for the decoder) */
    int pmt_pid, video_pid, video_type;
    int pes_hdr_skip;
    long pes_left; /* -1 unbounded */
    unsigned char tsbuf[376];
    int tslen;
    /* Audio leg: demuxed AAC frames -> esplayer in-process. */
    int audio_pid, audio_type;
    int a_pes_hdr_skip;
    long a_pes_left;
    unsigned char *a_buf; /* ADTS reassembly buffer */
    size_t a_len, a_cap;
    uint64_t a_pts;     /* synthetic fallback PTS (ns) */
    uint64_t a_pes_pts; /* current audio PES PTS (90kHz) */
    int a_pes_pts_valid;
    uint64_t a_frame_pts; /* next audio frame PTS (90kHz) */
    int a_frame_pts_valid;
    uint64_t v_pes_pts; /* current video PES PTS (90kHz) */
    int v_pes_pts_valid;
    int64_t sync_anchor_pts;   /* 90kHz anchor, -1 unset */
    uint64_t sync_anchor_mono; /* anchor arrival (monotonic ns) */
    uint64_t sync_lag_ns;      /* EMA of video pacing debt */
    unsigned long sync_reanchors;
    unsigned long sync_pusi_count;
    /* Frame ring between demux (audio_emit) and feeder thread. */
    unsigned char *ring_data[256];
    int ring_len[256];
    uint64_t ring_pts[256];
    int ring_head, ring_tail, ring_count;
    pthread_mutex_t ring_mu;
    pthread_cond_t ring_cv;
    int esp_started; /* esplayer session live */
    pthread_t esp_thread;
    int esp_thread_on;
    volatile int audio_stop;
    unsigned audio_rate;     /* from ADTS header, 0 = unknown */
    unsigned audio_channels; /* from ADTS header, 0 = unknown */
    int audio_dead;          /* esplayer failed; drop audio */
    /* Video leg: 0=undecided (accumulate PES), 1=esplayer, 2=fifo/helper */
    int v_mode;
    int esp_video_started;
    int esp_utils_done;
    int video_dead;
    unsigned char *v_pes; /* current PES ES accumulation buffer */
    size_t v_pes_len, v_pes_cap;
    uint64_t v_pes_pts90;
    int v_pes_overflow;
    unsigned long v_fed;
    /* Video ES queue: demux -> writer thread -> decode FIFO.
     * Decouples audio feeding from introplay decode pace: the
     * demux thread never blocks on the FIFO (drops whole PES
     * when full instead). */
    unsigned char *vq_buf;
    size_t vq_cap, vq_head, vq_tail, vq_len;
    pthread_mutex_t vq_mu;
    pthread_cond_t vq_cv_data, vq_cv_space;
    pthread_t vq_thread;
    int vq_thread_on;
    volatile int vq_stop;
    int v_dropping;
    unsigned long vq_drops;
};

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
    for (int i = 0; i < 2; i++)
        if (access(paths[i], X_OK) == 0)
            return paths[i];
    return NULL;
}

#define STREAM_FIFO "/tmp/oa-stream.fifo"

#define VQ_CAP_BYTES (4u * 1024u * 1024u)
#define VQ_DROP_MARGIN_BYTES (128u * 1024u)

static void *vq_writer(void *v)
{
    struct session *s = v;
    unsigned char chunk[65536];

    for (;;) {
        pthread_mutex_lock(&s->vq_mu);
        while (s->vq_len == 0 && !s->vq_stop && !g_stop)
            pthread_cond_wait(&s->vq_cv_data, &s->vq_mu);
        if (g_stop || (s->vq_stop && s->vq_len == 0)) {
            /* stop: discard; EOF (vq_stop, drained): close cleanly */
            pthread_mutex_unlock(&s->vq_mu);
            break;
        }
        size_t n = s->vq_cap - s->vq_tail;
        if (n > s->vq_len)
            n = s->vq_len;
        if (n > sizeof chunk)
            n = sizeof chunk;
        memcpy(chunk, s->vq_buf + s->vq_tail, n);
        s->vq_tail = (s->vq_tail + n) % s->vq_cap;
        s->vq_len -= n;
        pthread_cond_signal(&s->vq_cv_space);
        pthread_mutex_unlock(&s->vq_mu);
        /* Write-all with retry: a transient fwrite error (EINTR,
         * reader reopening its filesrc) must NOT close the FIFO:
         * closing sets s->fifo=NULL and the demux respawns a
         * second decode helper on the same stream, splitting ES
         * across helpers. Exit only on stop or reader death. */
        size_t done = 0;
        while (done < n && s->fifo) {
            size_t w = fwrite(chunk + done, 1, n - done, s->fifo);
            if (w > 0) {
                done += w;
                continue;
            }
            if (g_stop || s->vq_stop)
                break;
            if (s->intro_pid > 0 && kill(s->intro_pid, 0) != 0 &&
                errno == ESRCH)
                break; /* reader gone for good */
            usleep(50000);
        }
        if (done == n && s->fifo)
            fflush(s->fifo);
        if (done < n)
            break;
    }
    if (s->fifo) {
        fclose(s->fifo); /* introplay sees EOF and exits cleanly */
        s->fifo = NULL;
    }
    return NULL;
}

static size_t vq_level(struct session *s)
{
    pthread_mutex_lock(&s->vq_mu);
    size_t n = s->vq_len;
    pthread_mutex_unlock(&s->vq_mu);
    return n;
}

/* Spawn oa-introplay on the FIFO (its decode/fb0 machinery is
 * unchanged; the demuxer below feeds it Annex-B ES). Returns 1
 * on success (s->fifo open for writing). */
static int stream_start_decode(struct session *s)
{
    const char *bin = introplay_path();
    if (!bin) {
        fprintf(stderr, "oa-stream: oa-introplay not found\n");
        return 0;
    }
    if (s->intro_pid > 0)
        return 1; /* helper already spawned (retry guard) */
    unlink(STREAM_FIFO);
    if (mkfifo(STREAM_FIFO, 0600) != 0) {
        fprintf(stderr, "oa-stream: mkfifo: %s\n", strerror(errno));
        return 0;
    }
    pid_t pid = fork();
    if (pid == 0) {
        /* Same child hygiene as wp_intro's player: clean fd
         * table + no leaked Mali env, or the helper's DRM/GPU
         * ioctls fault EBADF and frames never reach the panel. */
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
        execl(bin, "oa-introplay", STREAM_FIFO, "30/1", (char *)NULL);
        _exit(127);
    }
    if (pid < 0) {
        fprintf(stderr, "oa-stream: introplay fork failed\n");
        unlink(STREAM_FIFO);
        return 0;
    }
    /* Rendezvous with filesrc, bounded: a helper that dies
     * before opening the FIFO would otherwise block fopen
     * forever (no reader ever arrives). */
    s->intro_pid = pid;
    int fd = -1;
    for (int i = 0; i < 500; i++) {
        fd = open(STREAM_FIFO, O_WRONLY | O_NONBLOCK);
        if (fd >= 0)
            break;
        if (errno != ENXIO)
            break;
        int st;
        if (waitpid(pid, &st, WNOHANG) == pid) {
            fprintf(stderr, "oa-stream: decode helper died before fifo open\n");
            s->intro_pid = 0;
            unlink(STREAM_FIFO);
            return 0;
        }
        usleep(10000);
    }
    if (fd >= 0) {
        /* syscall() not fcntl(): the cross-glibc's default fcntl
         * version is GLIBC_2.28, absent on the TV (2.23). */
        long fl = syscall(SYS_fcntl, fd, F_GETFL, 0);
        if (fl >= 0)
            (void)syscall(SYS_fcntl, fd, F_SETFL, (int)fl & ~O_NONBLOCK);
        s->fifo = fdopen(fd, "wb");
        if (!s->fifo)
            close(fd);
    }
    if (!s->fifo) {
        fprintf(stderr, "oa-stream: fifo open: %s\n", strerror(errno));
        kill(pid, SIGKILL);
        int st;
        while (waitpid(pid, &st, 0) < 0 && errno == EINTR) {}
        s->intro_pid = 0;
        unlink(STREAM_FIFO);
        return 0;
    }
    fprintf(stderr, "oa-stream: decode helper pid=%d\n", (int)pid);
    s->vq_buf = malloc(VQ_CAP_BYTES);
    if (s->vq_buf) {
        s->vq_cap = VQ_CAP_BYTES;
        pthread_mutex_init(&s->vq_mu, NULL);
        pthread_cond_init(&s->vq_cv_data, NULL);
        pthread_cond_init(&s->vq_cv_space, NULL);
        if (pthread_create(&s->vq_thread, NULL, vq_writer, s) == 0)
            s->vq_thread_on = 1;
        else {
            free(s->vq_buf);
            s->vq_buf = NULL;
            s->vq_cap = 0;
        }
    }
    return 1;
}

static void audio_stop_all(struct session *s);
static int ensure_decode(struct session *s, int *tries);
static int video_pes_flush(struct session *s);
static void esp_video_stop(struct session *s);

static void stream_stop_decode(struct session *s)
{
    (void)video_pes_flush(s);
    audio_stop_all(s);
    esp_video_stop(s);
    if (s->vq_thread_on) {
        pthread_mutex_lock(&s->vq_mu);
        s->vq_stop = 1;
        pthread_cond_broadcast(&s->vq_cv_data);
        pthread_mutex_unlock(&s->vq_mu);
        /* Bounded join: a writer blocked on a wedged reader's
         * FIFO must not hang stop (the caller escalates to
         * SIGKILL, orphaning introplay). On timeout, TERM the
         * reader so the writer unblocks with EPIPE. */
        struct timespec dl;
        clock_gettime(CLOCK_REALTIME, &dl);
        dl.tv_sec += g_stop ? 2 : 10;
        if (pthread_timedjoin_np(s->vq_thread, NULL, &dl) != 0 &&
            s->intro_pid > 0) {
            kill(s->intro_pid, SIGTERM);
            pthread_join(s->vq_thread, NULL);
        }
        s->vq_thread_on = 0; /* writer owns fifo close */
    }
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
    unlink(STREAM_FIFO);
}

/* Video ES sink: Annex-B bytes to the decode FIFO, via the
 * writer-thread queue when live (never blocks the demux thread;
 * a full queue drops the rest of the current PES). */
static void ts_emit(struct session *s, const unsigned char *p, size_t n)
{
    if (!n)
        return;
    if (s->v_mode != 2) {
        /* Accumulate the current PES until its end (next PUSI
         * flush): esplayer wants whole access units. */
        if (s->v_pes_len + n > (1u << 20)) {
            if (!s->v_pes_overflow)
                fprintf(stderr, "oa-stream: video PES overflow, dropping\n");
            s->v_pes_overflow = 1;
            s->v_pes_len = 0;
            return;
        }
        if (s->v_pes_len + n > s->v_pes_cap) {
            size_t ncap = s->v_pes_cap ? s->v_pes_cap * 2 : 65536;
            while (ncap < s->v_pes_len + n)
                ncap *= 2;
            unsigned char *nb = realloc(s->v_pes, ncap);
            if (!nb) {
                s->v_pes_overflow = 1;
                s->v_pes_len = 0;
                return;
            }
            s->v_pes = nb;
            s->v_pes_cap = ncap;
        }
        memcpy(s->v_pes + s->v_pes_len, p, n);
        s->v_pes_len += n;
        return;
    }
    if (!s->fifo || s->v_dropping)
        return;
    if (!s->vq_thread_on) {
        fwrite(p, 1, n, s->fifo);
        fflush(s->fifo);
        return;
    }
    pthread_mutex_lock(&s->vq_mu);
    while (n > 0) {
        if (s->vq_len >= s->vq_cap) {
            s->vq_drops++;
            if (s->vq_drops <= 3)
                fprintf(stderr, "oa-stream: video queue full, dropping (n=%lu)\n",
                        s->vq_drops);
            s->v_dropping = 1;
            break;
        }
        size_t room = s->vq_cap - s->vq_len;
        size_t tailroom = s->vq_cap - s->vq_tail;
        size_t take = n < room ? n : room;
        if (take > tailroom)
            take = tailroom;
        memcpy(s->vq_buf + s->vq_tail, p, take);
        s->vq_tail = (s->vq_tail + take) % s->vq_cap;
        s->vq_len += take;
        p += take;
        n -= take;
        pthread_cond_signal(&s->vq_cv_data);
    }
    pthread_mutex_unlock(&s->vq_mu);
}

/* ---- audio leg -------------------------------------------------------
 * Demuxed AAC -> in-process esplayer API (libesplyrclient.so,
 * the stock aurora hosting model): aurora calls
 * ESPLAYERSRV_Open(0) at PLAT init; per session a client would
 * drive Utils_Initial -> Audio_Initial -> Audio_SetStrmInfo ->
 * Audio_Start -> Utils_AddInputData. With
 * GST_TIZEN3_MM_TZ=yes the server builds appsrc -> queue ->
 * mmaudiodec -> mmaudiosink -> ALSA compress comprC2D5; the
 * decoded output reaches the amp/SPDIF only when our audio
 * stack routes the MM input (audio_source device 11, ain
 * 0x1200) — selected automatically for WiDi/AVShare types.
 * Signatures recovered by Ghidra (ghidra_esplyr project,
 * artifacts/analysis/widi-audio-2026-12-18/). */
typedef int (*esp_open_fn)(int);
typedef int (*esp_utils_initial_fn)(unsigned char *);
typedef int (*esp_audio_initial_fn)(unsigned char *);
typedef int (*esp_setstrm_fn)(unsigned char *);
typedef int (*esp_start_fn)(unsigned char *);
typedef int (*esp_addinput_fn)(unsigned char *);
typedef int (*esp_stop_fn)(unsigned char *);
typedef void *(*esp_getctx_fn)(int);
typedef int (*gst_set_state_fn)(void *, int);
typedef void (*gobj_set_fn)(void *, const char *, ...);

static esp_open_fn g_esp_open;
static esp_utils_initial_fn g_esp_utils_initial;
static esp_audio_initial_fn g_esp_audio_initial;
static esp_setstrm_fn g_esp_set_strm;
static esp_start_fn g_esp_audio_start;
static esp_addinput_fn g_esp_add_input;
static esp_stop_fn g_esp_audio_stop;
static esp_stop_fn g_esp_audio_terminal;
static esp_getctx_fn g_esp_utils_getctxobj;
static esp_getctx_fn g_esp_audio_getctxobj;
static esp_audio_initial_fn g_esp_video_initial;
static esp_setstrm_fn g_esp_video_set_strm;
static esp_setstrm_fn g_esp_video_set_window;
static esp_start_fn g_esp_video_start;
static esp_stop_fn g_esp_video_stop;
static esp_stop_fn g_esp_video_terminal;
static esp_getctx_fn g_esp_video_getctxobj;
static int g_esp_video_ok; /* video symbols present (optional group) */
static gst_set_state_fn g_gst_set_state;
static gobj_set_fn g_g_object_set;
static int g_esp_loaded = -1; /* -1 unknown, 0 failed, 1 ok */
static int g_esp_opened;      /* ESPLAYERSRV_Open done (once) */

/**
 * @brief Load esplayer/GStreamer symbols (once, cached).
 * @return 1 on success, 0 on failure (audio dropped by caller).
 */
static int esp_load(void)
{
    if (g_esp_loaded >= 0)
        return g_esp_loaded;
    g_esp_loaded = 0;
    set_vendor_env();
    setenv("GST_PLUGIN_SYSTEM_PATH_1_0",
           "/vendor/lib/gstreamer/gstreamer-1.0:"
           "/vendor/lib/gstreamer/gstreamer-1.0_ext", 1);
    setenv("GST_OMX_CONFIG_DIR", "/vendor", 1);
    /* Tizen MM branch in Audio_Initial (mmaudiodec path). */
    setenv("GST_TIZEN3_MM_TZ", "yes", 1);
    if (getenv("OA_AUDIO_DEBUG"))
        setenv("GST_DEBUG", getenv("OA_AUDIO_DEBUG"), 1);
    void *lib = dlopen("libesplyrclient.so", RTLD_NOW | RTLD_GLOBAL);
    void *gst = dlopen("libgstreamer-1.0.so.0", RTLD_NOW | RTLD_GLOBAL);
    void *gobj = dlopen("libgobject-2.0.so.0", RTLD_NOW | RTLD_GLOBAL);
    if (!lib || !gst || !gobj) {
        fprintf(stderr, "oa-stream: esplayer dlopen: %s\n", dlerror() ? dlerror() : "?");
        return 0;
    }
    void *sy;
    sy = dlsym(lib, "ESPLAYERSRV_Open");
    memcpy(&g_esp_open, &sy, sizeof g_esp_open);
    sy = dlsym(lib, "ESPLAYERSRV_Utils_Initial");
    memcpy(&g_esp_utils_initial, &sy, sizeof g_esp_utils_initial);
    sy = dlsym(lib, "ESPLAYERSRV_Audio_Initial");
    memcpy(&g_esp_audio_initial, &sy, sizeof g_esp_audio_initial);
    sy = dlsym(lib, "ESPLAYERSRV_Audio_SetStrmInfo");
    memcpy(&g_esp_set_strm, &sy, sizeof g_esp_set_strm);
    sy = dlsym(lib, "ESPLAYERSRV_Audio_Start");
    memcpy(&g_esp_audio_start, &sy, sizeof g_esp_audio_start);
    sy = dlsym(lib, "ESPLAYERSRV_Utils_AddInputData");
    memcpy(&g_esp_add_input, &sy, sizeof g_esp_add_input);
    sy = dlsym(lib, "ESPLAYERSRV_Audio_Stop");
    memcpy(&g_esp_audio_stop, &sy, sizeof g_esp_audio_stop);
    sy = dlsym(lib, "ESPLAYERSRV_Audio_Terminal");
    memcpy(&g_esp_audio_terminal, &sy, sizeof g_esp_audio_terminal);
    sy = dlsym(lib, "_esplayersrv_utils_getctxobj");
    memcpy(&g_esp_utils_getctxobj, &sy, sizeof g_esp_utils_getctxobj);
    sy = dlsym(lib, "_esplayersrv_audio_getctxobj");
    memcpy(&g_esp_audio_getctxobj, &sy, sizeof g_esp_audio_getctxobj);
    /* Video leg (optional; FIFO helper remains the fallback). */
    sy = dlsym(lib, "ESPLAYERSRV_Video_Initial");
    memcpy(&g_esp_video_initial, &sy, sizeof g_esp_video_initial);
    sy = dlsym(lib, "ESPLAYERSRV_Video_SetStrmInfo");
    memcpy(&g_esp_video_set_strm, &sy, sizeof g_esp_video_set_strm);
    sy = dlsym(lib, "ESPLAYERSRV_Video_SetWindow");
    memcpy(&g_esp_video_set_window, &sy, sizeof g_esp_video_set_window);
    sy = dlsym(lib, "ESPLAYERSRV_Video_Start");
    memcpy(&g_esp_video_start, &sy, sizeof g_esp_video_start);
    sy = dlsym(lib, "ESPLAYERSRV_Video_Stop");
    memcpy(&g_esp_video_stop, &sy, sizeof g_esp_video_stop);
    sy = dlsym(lib, "ESPLAYERSRV_Video_Terminal");
    memcpy(&g_esp_video_terminal, &sy, sizeof g_esp_video_terminal);
    sy = dlsym(lib, "_esplayersrv_video_getctxobj");
    memcpy(&g_esp_video_getctxobj, &sy, sizeof g_esp_video_getctxobj);
    g_esp_video_ok = g_esp_video_initial && g_esp_video_set_strm &&
                     g_esp_video_set_window && g_esp_video_start &&
                     g_esp_video_stop && g_esp_video_terminal &&
                     g_esp_video_getctxobj;
    sy = dlsym(gst, "gst_element_set_state");
    memcpy(&g_gst_set_state, &sy, sizeof g_gst_set_state);
    sy = dlsym(gobj, "g_object_set");
    memcpy(&g_g_object_set, &sy, sizeof g_g_object_set);
    if (!g_esp_open || !g_esp_utils_initial || !g_esp_audio_initial || !g_esp_set_strm ||
        !g_esp_audio_start || !g_esp_add_input || !g_esp_utils_getctxobj ||
        !g_esp_audio_getctxobj || !g_gst_set_state || !g_g_object_set) {
        fprintf(stderr, "oa-stream: esplayer symbols missing\n");
        return 0;
    }
    g_esp_loaded = 1;
    return 1;
}

static void esp_put32(unsigned char *b, size_t off, uint32_t v)
{
    memcpy(b + off, &v, 4);
}

static unsigned esp_sf_index(unsigned rate)
{
    static const unsigned rates[12] = {96000, 88200, 64000, 48000, 44100, 32000,
                                       24000, 22050, 16000, 12000, 11025, 8000};
    for (unsigned i = 0; i < 12; i++)
        if (rates[i] == rate)
            return i;
    return 3; /* 48000 */
}

/**
 * @brief Enqueue one raw AAC frame for the feeder thread.
 * @param s Session.
 * @param data Frame bytes (ownership passes; freed on drop).
 * @param len Frame length.
 * @param pts Anchor-relative presentation time (ns).
 */
static void esp_ring_push(struct session *s, unsigned char *data, int len, uint64_t pts)
{
    pthread_mutex_lock(&s->ring_mu);
    if (s->ring_count >= 256) {
        static int drops;
        if (++drops <= 3)
            fprintf(stderr, "oa-stream: audio ring full, dropping frame\n");
        pthread_mutex_unlock(&s->ring_mu);
        free(data);
        return;
    }
    s->ring_data[s->ring_tail] = data;
    s->ring_len[s->ring_tail] = len;
    s->ring_pts[s->ring_tail] = pts;
    s->ring_tail = (s->ring_tail + 1) & 255;
    s->ring_count++;
    pthread_cond_signal(&s->ring_cv);
    pthread_mutex_unlock(&s->ring_mu);
}

/**
 * @brief Feeder thread: pace queued frames by PTS and hand
 *        them to esplayer via Utils_AddInputData (kind 0).
 * @param v Session pointer.
 * @return Always NULL.
 */
static void *esp_feeder(void *v)
{
    struct session *s = v;
    uint64_t t0 = 0, pts0 = 0;
    int first = 1;
    /* A/V sync trim: video decode/present latency not covered
     * by PTS pacing (OA_STREAM_AUDIO_DELAY_MS overrides;
     * negative = feed audio early). */
    long delay_ms = 0;
    {
        const char *e = getenv("OA_STREAM_AUDIO_DELAY_MS");
        if (e && *e)
            delay_ms = strtol(e, NULL, 10);
        if (delay_ms < -1000)
            delay_ms = -1000;
        if (delay_ms > 10000)
            delay_ms = 10000;
    }
    unsigned long fed = 0, errs = 0;
    unsigned char desc[256];
    while (!s->audio_stop) {
        unsigned char *data = NULL;
        int len = 0;
        uint64_t pts = 0;
        pthread_mutex_lock(&s->ring_mu);
        while (!s->ring_count && !s->audio_stop) {
            struct timespec ts;
            clock_gettime(CLOCK_REALTIME, &ts);
            ts.tv_nsec += 250000000L;
            if (ts.tv_nsec >= 1000000000L) {
                ts.tv_sec++;
                ts.tv_nsec -= 1000000000L;
            }
            pthread_cond_timedwait(&s->ring_cv, &s->ring_mu, &ts);
        }
        if (s->ring_count) {
            data = s->ring_data[s->ring_head];
            len = s->ring_len[s->ring_head];
            pts = s->ring_pts[s->ring_head];
            s->ring_head = (s->ring_head + 1) & 255;
            s->ring_count--;
        }
        pthread_mutex_unlock(&s->ring_mu);
        if (!data)
            continue;
        int64_t delay_ns = (int64_t)delay_ms * 1000000LL;
        if (first) {
            pts0 = pts;
            t0 = oa_mono_ns();
            first = 0;
        }
        /* Anchor mode: ring pts is anchor-relative ns; due time
         * is anchor arrival + pts (+ trim + lag comp). Legacy
         * no-PTS mode: pace from first-frame arrival. */
        uint64_t target;
        if (s->sync_anchor_pts >= 0) {
            uint64_t lag = s->sync_lag_ns;
            if (lag > 1500000000ULL)
                lag = 1500000000ULL;
            target =
                (uint64_t)((int64_t)s->sync_anchor_mono + (int64_t)pts + delay_ns + (int64_t)lag);
        } else
            target = (uint64_t)((int64_t)t0 + (int64_t)(pts - pts0) + delay_ns);
        while (!s->audio_stop) {
            uint64_t now = oa_mono_ns();
            if (now >= target)
                break;
            uint64_t rem = target - now;
            usleep(rem > 5000000ULL ? 5000 : (unsigned)(rem / 1000));
        }
        if (s->audio_stop) {
            free(data);
            break;
        }
        memset(desc, 0, sizeof desc);
        desc[0] = 0;           /* player idx */
        desc[2] = 0;           /* not EOS */
        esp_put32(desc, 4, 1); /* audio */
        esp_put32(desc, 9, (uint32_t)(uintptr_t)data);
        esp_put32(desc, 0xd, (uint32_t)len);
        esp_put32(desc, 0x11, (uint32_t)(pts & 0xffffffffu));
        esp_put32(desc, 0x15, (uint32_t)(pts >> 32));
        esp_put32(desc, 0x25, 0); /* kind 0: plain ES buffer (avdemux-style) */
        int rc = g_esp_add_input(desc);
        free(data);
        if (rc != 0) {
            if (++errs <= 3)
                fprintf(stderr, "oa-stream: esplayer AddInputData rc=%d\n", rc);
            s->audio_dead = 1;
            break;
        }
        fed++;
        if (fed <= 2 || fed % 500 == 0)
            fprintf(stderr, "oa-stream: audio fed=%lu len=%d\n", fed, len);
    }
    pthread_mutex_lock(&s->ring_mu);
    while (s->ring_count) {
        free(s->ring_data[s->ring_head]);
        s->ring_head = (s->ring_head + 1) & 255;
        s->ring_count--;
    }
    pthread_mutex_unlock(&s->ring_mu);
    return NULL;
}

/**
 * @brief Open + Utils_Initial once per session (shared by the
 *        audio and video legs; stock aurora hosting sequence).
 * @return 0 when utils are live, -1 on failure.
 */
static int esp_ensure_utils(struct session *s)
{
    if (s->esp_utils_done)
        return 0;
    if (!g_esp_opened) {
        int rc = g_esp_open(0);
        if (rc != 0)
            fprintf(stderr, "oa-stream: ESPLAYERSRV_Open rc=%d (continuing)\n", rc);
        g_esp_opened = 1;
    }
    unsigned char uparam[16];
    memset(uparam, 0, sizeof uparam);
    esp_put32(uparam, 3, 0x49444957u); /* 'WIDI' session magic */
    int rc = g_esp_utils_initial(uparam);
    if (rc != 0) {
        fprintf(stderr, "oa-stream: Utils_Initial rc=%d\n", rc);
        return -1;
    }
    s->esp_utils_done = 1;
    return 0;
}

/**
 * @brief Start one esplayer audio session (stock aurora
 *        hosting sequence, harness-verified on-TV).
 * @param s Session (rate/channels sniffed from ADTS).
 * @return 0 when live, -1 on failure (audio_dead set).
 */
static int esp_start(struct session *s)
{
    if (s->esp_started)
        return 0;
    if (s->audio_dead)
        return -1;
    if (getenv("OA_STREAM_NO_AUDIO")) {
        s->audio_dead = 1;
        return -1;
    }
    if (s->audio_type != 0x0f) {
        fprintf(stderr, "oa-stream: audio type 0x%02x unsupported (AAC ADTS only)\n",
                s->audio_type);
        s->audio_dead = 1;
        return -1;
    }
    if (!esp_load()) {
        s->audio_dead = 1;
        return -1;
    }
    if (esp_ensure_utils(s) != 0) {
        s->audio_dead = 1;
        return -1;
    }
    int rc;
    unsigned char idxbuf[16];
    memset(idxbuf, 0, sizeof idxbuf);
    rc = g_esp_audio_initial(idxbuf);
    if (rc != 0) {
        fprintf(stderr, "oa-stream: Audio_Initial rc=%d\n", rc);
        s->audio_dead = 1;
        return -1;
    }
    /* appsrc is-live so the pipeline clock lets PLAYING complete
     * (harness-verified; without it the transition stalls async). */
    {
        void *actx = g_esp_audio_getctxobj(0);
        if (actx) {
            void *asrc = *(void **)((unsigned char *)actx + 0x80);
            if (asrc)
                g_g_object_set(asrc, "is-live", 1, NULL);
        }
    }
    unsigned rate = s->audio_rate ? s->audio_rate : 48000;
    unsigned chans = s->audio_channels ? s->audio_channels : 2;
    unsigned char *sinfo = calloc(1, 0xc20);
    if (!sinfo) {
        s->audio_dead = 1;
        return -1;
    }
    sinfo[0] = 0;                     /* player idx */
    sinfo[1] = 0;                     /* secureMode */
    esp_put32(sinfo, 2, 0x6134706du); /* 'mp4a' */
    esp_put32(sinfo, 6, rate);
    esp_put32(sinfo, 10, chans);
    esp_put32(sinfo, 0x12, 2); /* codec_data size */
    {
        uint16_t asc = (uint16_t)((2u << 11) | (esp_sf_index(rate) << 7) | (chans << 3));
        sinfo[0xc00] = (unsigned char)(asc >> 8);
        sinfo[0xc01] = (unsigned char)asc;
    }
    esp_put32(sinfo, 0x1a, 0); /* drmType */
    rc = g_esp_set_strm(sinfo);
    free(sinfo);
    if (rc != 0) {
        fprintf(stderr, "oa-stream: Audio_SetStrmInfo rc=%d\n", rc);
        s->audio_dead = 1;
        return -1;
    }
    unsigned char startp[32];
    memset(startp, 0, sizeof startp);
    rc = g_esp_audio_start(startp);
    if (rc != 0) {
        fprintf(stderr, "oa-stream: Audio_Start rc=%d\n", rc);
        s->audio_dead = 1;
        return -1;
    }
    {
        void *ctx = g_esp_utils_getctxobj(0);
        if (ctx) {
            void *pipe = *(void **)((unsigned char *)ctx + 0x30);
            if (pipe) {
                int sr = g_gst_set_state(pipe, 4); /* PLAYING */
                fprintf(stderr, "oa-stream: esplayer pipeline PLAYING rc=%d\n", sr);
            }
        }
    }
    s->audio_stop = 0;
    s->a_pts = 0;
    s->esp_started = 1;
    if (pthread_create(&s->esp_thread, NULL, esp_feeder, s) == 0) {
        s->esp_thread_on = 1;
    } else {
        s->audio_dead = 1;
        return -1;
    }
    fprintf(stderr, "oa-stream: esplayer audio started rate=%u ch=%u\n", rate, chans);
    return 0;
}

/**
 * @brief Stop feeder, send EOS, stop/terminal esplayer session.
 * @param s Session (no-op when no session was started).
 */
static void audio_stop_all(struct session *s)
{
    if (!s->esp_started && !s->esp_thread_on) {
        s->a_len = 0;
        return;
    }
    s->audio_stop = 1;
    pthread_cond_broadcast(&s->ring_cv);
    if (s->esp_thread_on) {
        pthread_join(s->esp_thread, NULL);
        s->esp_thread_on = 0;
    }
    if (s->esp_started) {
        unsigned char desc[64];
        unsigned char b[16];
        memset(desc, 0, sizeof desc);
        desc[0] = 0;
        desc[2] = 1; /* EOS */
        esp_put32(desc, 4, 1);
        esp_put32(desc, 0x25, 1);
        if (g_esp_add_input)
            (void)g_esp_add_input(desc);
        memset(b, 0, sizeof b);
        if (g_esp_audio_stop)
            (void)g_esp_audio_stop(b);
        if (g_esp_audio_terminal)
            (void)g_esp_audio_terminal(b);
        s->esp_started = 0;
    }
    s->a_len = 0;
}

static int64_t pts_diff90(uint64_t a, uint64_t b);

/* ---- esplayer video leg ----------------------------------------------
 * Hardware decode+present through the same libesplyrclient hosting
 * as audio (stock model): Video_Initial/SetStrmInfo/SetWindow/Start,
 * frames via Utils_AddInputData with desc type 0 (audio is 1).
 * Layouts recovered from libesplyrsrv.so (ghidra_espsrv project,
 * artifacts/analysis/cobalt-plane-2026-12-20/esplayer-video-api.txt):
 * sinfo byte offsets +3 w, +0xb h, +0x13 fpsNum, +0x1b fpsDen,
 * +0x23 codecTag ('avc1'=0x31637661), +0x2b extraSize, +0x3b zero,
 * extra data at +0xc00; window x@+2 y@+6 w@+10 h@+14 darN@+18 darD@+22.
 * On any failure the session falls back to the FIFO/introplay leg. */

typedef struct {
    const unsigned char *b;
    size_t len, pos;
    int err;
} bitrd_t;

static uint32_t br_bits(bitrd_t *r, int n)
{
    uint32_t v = 0;
    while (n-- > 0) {
        size_t byte = r->pos >> 3;
        if (byte >= r->len) {
            r->err = 1;
            return 0;
        }
        v = (v << 1) | (uint32_t)((r->b[byte] >> (7 - (r->pos & 7))) & 1u);
        r->pos++;
    }
    return v;
}

static uint32_t br_ue(bitrd_t *r)
{
    int z = 0;
    while (!br_bits(r, 1)) {
        if (++z > 31) {
            r->err = 1;
            return 0;
        }
    }
    return z ? ((1u << z) - 1u + br_bits(r, z)) : 0;
}

static int32_t br_se(bitrd_t *r)
{
    uint32_t k = br_ue(r);
    return (k & 1) ? -(int32_t)((k + 1) >> 1) : (int32_t)(k >> 1);
}

/**
 * @brief Parse dimensions/fps from an SPS NAL (header included).
 * @return 0 on success, -1 on unsupported/truncated SPS.
 */
static int sps_parse_dims(const unsigned char *nal, size_t len,
                          unsigned *w, unsigned *h, unsigned *fpsN, unsigned *fpsD)
{
    if (!nal || len < 4)
        return -1;
    unsigned char *rb = malloc(len + 1);
    if (!rb)
        return -1;
    size_t o = 0;
    for (size_t i = 0; i < len; i++) {
        if (i + 2 < len && nal[i] == 0 && nal[i + 1] == 0 && nal[i + 2] == 3) {
            rb[o++] = 0;
            rb[o++] = 0;
            i += 2;
        } else {
            rb[o++] = nal[i];
        }
    }
    bitrd_t r = {rb + 1, o - 1, 0, 0}; /* skip NAL header */
    unsigned profile = br_bits(&r, 8);
    br_bits(&r, 8);                    /* constraint flags */
    br_bits(&r, 8);                    /* level_idc */
    br_ue(&r);                         /* sps id */
    /* chroma_format_idc and the bit-depth/scaling fields are
     * present only for the listed profiles; otherwise chroma is
     * inferred 4:2:0 (reading them anyway desyncs the parse). */
    int has_chroma = profile == 100 || profile == 110 || profile == 122 ||
                     profile == 244 || profile == 44 || profile == 83 ||
                     profile == 86 || profile == 118 || profile == 128 ||
                     profile == 138 || profile == 139 || profile == 134 ||
                     profile == 135;
    unsigned chroma = 1;
    unsigned sub_w = 2, sub_h = 2, separate = 0;
    if (has_chroma) {
        chroma = br_ue(&r);
        if (chroma == 3) {
            separate = br_bits(&r, 1);
            sub_w = 1;
            sub_h = 1;
        } else if (chroma == 1) {
            sub_w = 2;
            sub_h = 2;
        } else if (chroma == 2) {
            sub_w = 2;
            sub_h = 1;
        } else if (chroma != 0) {
            free(rb);
            return -1;
        }
        br_ue(&r); /* bit_depth_luma_minus8 */
        br_ue(&r); /* bit_depth_chroma_minus8 */
        br_bits(&r, 1); /* qpprime_y_zero_transform_bypass */
        if (br_bits(&r, 1)) { /* seq_scaling_matrix_present: skip lists */
            unsigned nlists = chroma == 3 ? 12 : 8;
            for (unsigned li = 0; li < nlists && !r.err; li++) {
                if (!br_bits(&r, 1))
                    continue;
                unsigned size = li < 6 ? 16 : 64;
                int last = 8, next = 8;
                for (unsigned j = 0; j < size && !r.err; j++) {
                    if (next != 0) {
                        int d = (int)br_se(&r);
                        next = (last + d + 256) % 256;
                    }
                    int sc = next ? next : last;
                    last = sc;
                }
            }
            if (r.err) {
                free(rb);
                return -1;
            }
        }
    }
    br_ue(&r); /* log2_max_frame_num_minus4 */
    unsigned poc = br_ue(&r);
    if (poc == 0) {
        br_ue(&r);
    } else if (poc == 1) {
        br_bits(&r, 1);
        br_se(&r);
        br_se(&r);
        unsigned cyc = br_ue(&r);
        for (unsigned i = 0; i < cyc && !r.err; i++)
            br_se(&r);
    }
    br_ue(&r);      /* max_num_ref_frames */
    br_bits(&r, 1); /* gaps_in_frame_num */
    unsigned w_mb = br_ue(&r) + 1;
    unsigned h_map = br_ue(&r) + 1;
    unsigned frame_only = br_bits(&r, 1);
    if (!frame_only)
        br_bits(&r, 1); /* mb_adaptive_frame_field */
    br_bits(&r, 1);     /* direct_8x8_inference */
    unsigned cl = 0, cr = 0, ct = 0, cb = 0;
    if (br_bits(&r, 1)) {
        cl = br_ue(&r);
        cr = br_ue(&r);
        ct = br_ue(&r);
        cb = br_ue(&r);
    }
    unsigned crop_x = (chroma == 0 || separate) ? 1 : sub_w;
    unsigned crop_y = (2 - frame_only) * ((chroma == 0 || separate) ? 1 : sub_h);
    *w = w_mb * 16 - (cl + cr) * crop_x;
    *h = (2 - frame_only) * h_map * 16 - (ct + cb) * crop_y;
    *fpsN = 30;
    *fpsD = 1;
    if (!r.err && br_bits(&r, 1)) { /* vui_present */
        unsigned ar = br_bits(&r, 8);
        if (ar == 255) {
            br_ue(&r);
            br_ue(&r);
        }
        if (br_bits(&r, 1))
            br_bits(&r, 1); /* overscan */
        if (br_bits(&r, 1)) { /* video_signal_type */
            br_bits(&r, 3);
            br_bits(&r, 1);
            if (br_bits(&r, 1)) {
                br_ue(&r);
                br_ue(&r);
                br_ue(&r);
            }
        }
        if (br_bits(&r, 1)) { /* chroma_loc_info */
            br_ue(&r);
            br_ue(&r);
        }
        if (br_bits(&r, 1)) { /* timing_info */
            uint32_t num = br_bits(&r, 32);
            uint32_t scale = br_bits(&r, 32);
            unsigned fixed = br_bits(&r, 1);
            if (num && scale) {
                *fpsN = scale;
                *fpsD = fixed ? 2 * num : num;
            }
        }
    }
    free(rb);
    return (r.err || !*w || !*h) ? -1 : 0;
}

/* Find the first Annex-B NAL of a type in a PES payload. */
static const unsigned char *find_nal(const unsigned char *p, size_t len, int type,
                                     size_t *outLen)
{
    size_t i = 0;
    while (i + 4 <= len) {
        size_t sc = 0;
        if (p[i] == 0 && p[i + 1] == 0 && p[i + 2] == 1)
            sc = 3;
        else if (p[i] == 0 && p[i + 1] == 0 && p[i + 2] == 0 && p[i + 3] == 1)
            sc = 4;
        if (!sc) {
            i++;
            continue;
        }
        size_t start = i + sc;
        if (start >= len)
            break;
        if ((p[start] & 0x1f) == type) {
            size_t end = start + 1;
            while (end + 3 <= len) {
                if (p[end] == 0 && p[end + 1] == 0 &&
                    (p[end + 2] == 1 ||
                     (end + 3 < len && p[end + 2] == 0 && p[end + 3] == 1)))
                    break;
                end++;
            }
            *outLen = end - start;
            return p + start;
        }
        i = start;
    }
    return NULL;
}

static size_t build_avcc(unsigned char *out, size_t cap,
                         const unsigned char *sps, size_t spsLen,
                         const unsigned char *pps, size_t ppsLen)
{
    if (!sps || spsLen < 4)
        return 0;
    size_t need = 7 + spsLen + (pps ? 3 + ppsLen : 0);
    if (need > cap)
        return 0;
    size_t o = 0;
    out[o++] = 1;
    out[o++] = sps[1];
    out[o++] = sps[2];
    out[o++] = sps[3];
    out[o++] = 0xff;
    out[o++] = 0xe1;
    out[o++] = (unsigned char)(spsLen >> 8);
    out[o++] = (unsigned char)spsLen;
    memcpy(out + o, sps, spsLen);
    o += spsLen;
    if (pps && ppsLen) {
        out[o++] = 1;
        out[o++] = (unsigned char)(ppsLen >> 8);
        out[o++] = (unsigned char)ppsLen;
        memcpy(out + o, pps, ppsLen);
        o += ppsLen;
    }
    return o;
}

/**
 * @brief Start the esplayer video leg (mirror of esp_start audio
 *        sequence plus SetWindow). @return 0 when live.
 */
static int esp_start_video(struct session *s, unsigned w, unsigned h,
                           unsigned fpsN, unsigned fpsD,
                           const unsigned char *avcc, size_t avccLen)
{
    if (s->esp_video_started)
        return 0;
    if (s->video_dead || !esp_load() || !g_esp_video_ok)
        return -1;
    if (esp_ensure_utils(s) != 0)
        return -1;
    unsigned char idxbuf[16];
    memset(idxbuf, 0, sizeof idxbuf);
    int rc = g_esp_video_initial(idxbuf);
    if (rc != 0) {
        fprintf(stderr, "oa-stream: Video_Initial rc=%d\n", rc);
        return -1;
    }
    {
        void *vctx = g_esp_video_getctxobj(0);
        if (vctx) {
            void *asrc = *(void **)((unsigned char *)vctx + 0x94);
            if (asrc)
                g_g_object_set(asrc, "is-live", 1, NULL);
        }
    }
    unsigned char *sinfo = calloc(1, 0x2000);
    if (!sinfo)
        return -1;
    sinfo[0] = 0;
    sinfo[1] = 0;
    esp_put32(sinfo, 3, w);
    esp_put32(sinfo, 0xb, h);
    esp_put32(sinfo, 0x13, fpsN);
    esp_put32(sinfo, 0x1b, fpsD);
    esp_put32(sinfo, 0x23, 0x31637661u); /* 'avc1' */
    esp_put32(sinfo, 0x2b, 0); /* ColorFormat (print-only in srv) */
    esp_put32(sinfo, 0x3b, (uint32_t)avccLen); /* CodecExtraDataSize */
    if (avcc && avccLen) {
        size_t cp = avccLen < 0x1400 ? avccLen : 0x1400;
        memcpy(sinfo + 0xc00, avcc, cp);
    }
    rc = g_esp_video_set_strm(sinfo);
    free(sinfo);
    if (rc != 0) {
        fprintf(stderr, "oa-stream: Video_SetStrmInfo rc=%d\n", rc);
        return -1;
    }
    unsigned char win[64];
    memset(win, 0, sizeof win);
    win[0] = 0;
    esp_put32(win, 2, 0);
    esp_put32(win, 6, 0);
    esp_put32(win, 10, 1920);
    esp_put32(win, 14, 1080);
    esp_put32(win, 18, 1); /* DAR override 1/1: srv fallback math
                              * already includes stream aspect */
    esp_put32(win, 22, 1);
    rc = g_esp_video_set_window(win);
    if (rc != 0) {
        fprintf(stderr, "oa-stream: Video_SetWindow rc=%d\n", rc);
        return -1;
    }
    unsigned char startp[32];
    memset(startp, 0, sizeof startp);
    rc = g_esp_video_start(startp);
    if (rc != 0) {
        fprintf(stderr, "oa-stream: Video_Start rc=%d\n", rc);
        return -1;
    }
    {
        void *ctx = g_esp_utils_getctxobj(0);
        if (ctx) {
            void *pipe = *(void **)((unsigned char *)ctx + 0x30);
            if (pipe) {
                int sr = g_gst_set_state(pipe, 4); /* PLAYING */
                fprintf(stderr, "oa-stream: esplayer pipeline PLAYING (video) rc=%d\n", sr);
            }
        }
    }
    s->esp_video_started = 1;
    fprintf(stderr, "oa-stream: esplayer video started %ux%u@%u/%u\n", w, h, fpsN, fpsD);
    return 0;
}

/**
 * @brief Push one access unit to esplayer video (desc type 0).
 * @return 0 on success, -1 on failure (video_dead set).
 */
static int esp_video_push(struct session *s, const unsigned char *data, size_t len)
{
    if (!s->esp_video_started || s->video_dead || !len)
        return -1;
    /* Absolute monotonic PTS (like WFD's RTCP-clock feed):
     * anchor-relative pts (~0-based) makes the sink drop every
     * frame after the preroll frame as "late" vs the running
     * pipeline clock. */
    uint64_t pts_ns;
    if (s->sync_anchor_pts >= 0) {
        int64_t rel = pts_diff90(s->v_pes_pts90, (uint64_t)s->sync_anchor_pts);
        pts_ns = s->sync_anchor_mono + (uint64_t)((rel * 1000000000LL) / 90000);
    } else {
        pts_ns = oa_mono_ns() + (uint64_t)s->v_fed * 33333333ULL;
    }
    unsigned char desc[256];
    memset(desc, 0, sizeof desc);
    desc[0] = 0;
    desc[2] = 0;
    esp_put32(desc, 4, 0); /* video */
    esp_put32(desc, 9, (uint32_t)(uintptr_t)data);
    esp_put32(desc, 0xd, (uint32_t)len);
    esp_put32(desc, 0x11, (uint32_t)(pts_ns & 0xffffffffu));
    esp_put32(desc, 0x15, (uint32_t)(pts_ns >> 32));
    esp_put32(desc, 0x25, 0); /* kind 0: plain ES buffer */
    int rc = g_esp_add_input(desc);
    if (rc != 0) {
        fprintf(stderr, "oa-stream: esplayer video AddInputData rc=%d\n", rc);
        s->video_dead = 1;
        return -1;
    }
    s->v_fed++;
    if (s->v_fed <= 2 || s->v_fed % 500 == 0)
        fprintf(stderr, "oa-stream: video fed=%lu len=%zu\n", s->v_fed, len);
    return 0;
}

static void esp_video_stop(struct session *s)
{
    if (!s->esp_video_started)
        return;
    unsigned char desc[64];
    unsigned char b[16];
    memset(desc, 0, sizeof desc);
    desc[0] = 0;
    desc[2] = 1; /* EOS */
    esp_put32(desc, 4, 0); /* video */
    esp_put32(desc, 0x25, 1);
    if (g_esp_add_input)
        (void)g_esp_add_input(desc);
    memset(b, 0, sizeof b);
    if (g_esp_video_stop)
        (void)g_esp_video_stop(b);
    if (g_esp_video_terminal)
        (void)g_esp_video_terminal(b);
    s->esp_video_started = 0;
}

/**
 * @brief End the current video PES: decide the leg on first flush
 *        (esplayer if SPS parses and starts, else FIFO helper),
 *        then push/write the buffered access unit.
 */
static int video_pes_flush(struct session *s)
{
    if (!s->v_pes_len || s->v_pes_overflow) {
        s->v_pes_len = 0;
        s->v_pes_overflow = 0;
        return 0;
    }
    if (s->v_mode == 0) {
        unsigned w = 0, h = 0, fn = 30, fd = 1;
        unsigned char avcc[512];
        size_t avccLen = 0;
        int ok = 0;
        /* Esplayer video is opt-in (OA_STREAM_ESP_VIDEO=1): its
         * srv pipeline stalls after the preroll frame on this
         * firmware (omx output-port negotiate "Empty caps"; no
         * stock user of the path exists). FIFO leg is default. */
        const char *ewant = getenv("OA_STREAM_ESP_VIDEO");
        if (ewant && ewant[0] == '1') {
            size_t spsLen = 0, ppsLen = 0;
            const unsigned char *sps = find_nal(s->v_pes, s->v_pes_len, 7, &spsLen);
            const unsigned char *pps = find_nal(s->v_pes, s->v_pes_len, 8, &ppsLen);
            if (sps && sps_parse_dims(sps, spsLen, &w, &h, &fn, &fd) == 0) {
                avccLen = build_avcc(avcc, sizeof avcc, sps, spsLen, pps, ppsLen);
                ok = esp_start_video(s, w, h, fn, fd, avcc, avccLen) == 0;
            } else {
                fprintf(stderr, "oa-stream: SPS parse failed, fifo leg\n");
            }
        }
        s->v_mode = ok ? 1 : 2;
        fprintf(stderr, "oa-stream: video leg %s\n", ok ? "esplayer" : "fifo");
        if (!ok) {
            int tries = 0;
            (void)ensure_decode(s, &tries);
        }
    }
    int rc = 0;
    if (s->v_mode == 1) {
        rc = esp_video_push(s, s->v_pes, s->v_pes_len);
        if (rc != 0) {
            s->video_dead = 1;
            s->v_mode = 2;
            int tries = 0;
            (void)ensure_decode(s, &tries);
            s->v_dropping = 0;
            ts_emit(s, s->v_pes, s->v_pes_len);
            rc = 0;
        }
    } else {
        int tries = 0;
        (void)ensure_decode(s, &tries);
        s->v_dropping = 0;
        ts_emit(s, s->v_pes, s->v_pes_len);
    }
    s->v_pes_len = 0;
    return rc;
}

/**
 * @brief Demux-thread audio sink: reassemble ADTS frames from
 *        TS-payload chunks, strip headers (raw access units,
 *        like avdemux feeds mmaudiodec), enqueue for feeder.
 * @param s Session.
 * @param p Appended ES bytes.
 * @param n Byte count.
 */
static void audio_emit(struct session *s, const unsigned char *p, size_t n)
{
    if (s->audio_dead || !n)
        return;
    if (s->a_len + n > s->a_cap) {
        size_t ncap = s->a_cap ? s->a_cap * 2 : 8192;
        while (ncap < s->a_len + n)
            ncap *= 2;
        if (ncap > (1u << 18)) {
            fprintf(stderr, "oa-stream: audio reassembly overflow\n");
            s->audio_dead = 1;
            return;
        }
        unsigned char *nb = realloc(s->a_buf, ncap);
        if (!nb) {
            s->audio_dead = 1;
            return;
        }
        s->a_buf = nb;
        s->a_cap = ncap;
    }
    memcpy(s->a_buf + s->a_len, p, n);
    s->a_len += n;
    for (;;) {
        /* Resync to ADTS sync word. */
        size_t off = 0;
        while (off + 7 <= s->a_len &&
               !(s->a_buf[off] == 0xff && (s->a_buf[off + 1] & 0xf0) == 0xf0))
            off++;
        if (off) {
            memmove(s->a_buf, s->a_buf + off, s->a_len - off);
            s->a_len -= off;
        }
        if (s->a_len < 7)
            return;
        int framelen = ((s->a_buf[3] & 3) << 11) | (s->a_buf[4] << 3) | ((s->a_buf[5] >> 5) & 7);
        int hdr = (s->a_buf[1] & 1) ? 7 : 9; /* protection_absent */
        if (framelen < hdr || framelen > (1 << 17)) {
            memmove(s->a_buf, s->a_buf + 1, s->a_len - 1);
            s->a_len--;
            continue;
        }
        if (s->a_len < (size_t)framelen)
            return; /* incomplete frame: wait for more TS */
        if (!s->audio_rate) {
            static const unsigned rates[16] = {96000, 88200, 64000, 48000, 44100, 32000,
                                               24000, 22050, 16000, 12000, 11025, 8000,
                                               7350,  0,     0,     0};
            unsigned sf = (s->a_buf[2] >> 2) & 0xf;
            unsigned ch = ((unsigned)(s->a_buf[2] & 1) << 2) | (s->a_buf[3] >> 6);
            if (sf < 13)
                s->audio_rate = rates[sf];
            if (ch >= 1 && ch <= 2)
                s->audio_channels = ch;
        }
        if (esp_start(s) < 0) {
            s->a_len = 0;
            return;
        }
        unsigned char *raw = malloc((size_t)(framelen - hdr));
        if (!raw) {
            s->audio_dead = 1;
            s->a_len = 0;
            return;
        }
        memcpy(raw, s->a_buf + hdr, (size_t)(framelen - hdr));
        unsigned rate = s->audio_rate ? s->audio_rate : 48000;
        uint64_t frame_pts_ns;
        if (s->a_pes_pts_valid && s->sync_anchor_pts >= 0) {
            uint64_t f90 = s->a_frame_pts_valid ? s->a_frame_pts : s->a_pes_pts;
            int64_t rel = pts_diff90(f90, (uint64_t)s->sync_anchor_pts);
            frame_pts_ns = (uint64_t)((rel * 1000000000LL) / 90000);
            s->a_frame_pts = f90 + 1024ULL * 90000ULL / rate;
            s->a_frame_pts_valid = 1;
        } else {
            frame_pts_ns = s->a_pts;
            s->a_pts += 1024ULL * 1000000000ULL / rate;
        }
        esp_ring_push(s, raw, framelen - hdr, frame_pts_ns);
        memmove(s->a_buf, s->a_buf + framelen, s->a_len - (size_t)framelen);
        s->a_len -= (size_t)framelen;
    }
}

/* ---- A/V sync (TS PTS, one anchor) ------------------------------------
 * First PES PTS of either stream anchors (pts90 <-> monotonic
 * arrival). Audio frames carry anchor-relative PTS to the
 * feeder; video FIFO writes pace to the same anchor. Residual
 * decode-latency offset is trimmed via OA_STREAM_AUDIO_DELAY_MS. */
/**
 * @brief Decode a PES PTS field (33-bit, 90 kHz).
 * @param pay PES header bytes (PTS at offset 9).
 * @return PTS in 90 kHz units.
 */
static uint64_t pes_parse_pts(const unsigned char *pay)
{
    return ((uint64_t)((pay[9] >> 1) & 7) << 30) | ((uint64_t)pay[10] << 22) |
           ((uint64_t)((pay[11] >> 1) & 0x7f) << 15) | ((uint64_t)pay[12] << 7) |
           (uint64_t)((pay[13] >> 1) & 0x7f);
}

static int64_t pts_diff90(uint64_t a, uint64_t b)
{
    int64_t d = (int64_t)((a - b) & 0x1ffffffffULL);
    if (d >= (1LL << 32))
        d -= (1LL << 33);
    return d;
}

/**
 * @brief Set the sync anchor from the first PTS seen.
 * @param s Session.
 * @param pts90 First PES PTS (90 kHz).
 */
static void sync_anchor_set(struct session *s, uint64_t pts90)
{
    if (s->sync_anchor_pts < 0) {
        s->sync_anchor_pts = (int64_t)pts90;
        s->sync_anchor_mono = oa_mono_ns();
    }
}

/**
 * @brief Due monotonic time (ns) for a 90 kHz PTS on the anchor.
 * @param s Session with anchor set.
 * @param pts90 PTS in 90 kHz units.
 * @return Monotonic due time in ns.
 */
static uint64_t sync_due_ns(const struct session *s, uint64_t pts90)
{
    int64_t rel = pts_diff90(pts90, (uint64_t)s->sync_anchor_pts);
    return s->sync_anchor_mono + (uint64_t)(rel * 1000000000LL / 90000);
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
                            "oa-stream: video pid=%d type=0x%02x\n",
                            epid, st);
                s->video_pid = epid;
                s->video_type = (int)st;
            } else if ((st == 0x0f || st == 0x11 || st == 0x03 ||
                        st == 0x04) && s->audio_pid < 0) {
                /* AAC (ADTS 0x0f / LATM 0x11) or MPEG audio */
                s->audio_pid = epid;
                s->audio_type = (int)st;
                fprintf(stderr, "oa-stream: audio pid=%d type=0x%02x\n",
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
            if ((pay[7] & 0x80) && paylen >= 14) {
                s->a_pes_pts = pes_parse_pts(pay);
                s->a_pes_pts_valid = 1;
                s->a_frame_pts_valid = 0;
                sync_anchor_set(s, s->a_pes_pts);
            }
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
        /* End of the previous video PES: push it (esplayer/FIFO
         * decision made on first flush). */
        (void)video_pes_flush(s);
        /* Per-PES drop decision (FIFO leg only): stop feeding
         * this PES when the video queue is nearly full (decode
         * lagging); the next AUD resyncs the decoder. Audio is
         * never dropped here. */
        s->v_dropping = s->v_mode == 2 && s->vq_thread_on &&
                        vq_level(s) > s->vq_cap - VQ_DROP_MARGIN_BYTES;
        if (paylen < 9 || pay[0] != 0 || pay[1] != 0 || pay[2] != 1)
            return;
        if ((pay[7] & 0x80) && paylen >= 14) {
            s->v_pes_pts = pes_parse_pts(pay);
            s->v_pes_pts90 = s->v_pes_pts;
            s->v_pes_pts_valid = 1;
            sync_anchor_set(s, s->v_pes_pts);
            /* Pace FIFO writes to the anchor so decode presents
             * on the audio timeline (cap sleep 250 ms). Track
             * pacing debt: if decode falls behind, the debt
             * grows — re-anchor both timelines past 1.5 s and
             * let the audio feeder compensate the EMA lag. */
            if (s->sync_anchor_pts >= 0) {
                uint64_t due = sync_due_ns(s, s->v_pes_pts);
                uint64_t now = oa_mono_ns();
                int64_t debt = (int64_t)now - (int64_t)due;
                if (debt > 1500000000LL) {
                    s->sync_anchor_mono += (uint64_t)debt;
                    s->sync_reanchors++;
                    debt = 0;
                    due = sync_due_ns(s, s->v_pes_pts);
                    now = oa_mono_ns();
                }
                uint64_t inst = debt > 0 ? (uint64_t)debt : 0;
                s->sync_lag_ns = s->sync_lag_ns * 3 / 4 + inst / 4;
                if (++s->sync_pusi_count % 300 == 0)
                    fprintf(stderr, "oa-stream: sync lag=%llu ms debt=%lld ms reanchors=%lu\n",
                            (unsigned long long)(s->sync_lag_ns / 1000000ULL),
                            (long long)(debt / 1000000LL), s->sync_reanchors);
                if (due > now) {
                    uint64_t wait = due - now;
                    if (wait > 250000000ULL)
                        wait = 250000000ULL;
                    usleep((unsigned)(wait / 1000));
                }
            }
        }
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

/* ---- input ------------------------------------------------------------ */

static int is_url(const char *s)
{
    return !strncmp(s, "http://", 7) || !strncmp(s, "https://", 8);
}

static void shell_quote(const char *in, char *out, size_t cap)
{
    size_t o = 0;
    if (o + 1 < cap)
        out[o++] = '\'';
    for (size_t i = 0; in[i] && o + 5 < cap; i++) {
        if (in[i] == '\'') {
            memcpy(out + o, "'\\''", 4);
            o += 4;
        } else {
            out[o++] = in[i];
        }
    }
    if (o + 1 < cap)
        out[o++] = '\'';
    out[o] = '\0';
}

/* Open a TS byte source: local file or wget subprocess for URLs.
 * Returns a readable FILE* or NULL (caller logs). */
static FILE *open_input(const char *url)
{
    if (is_url(url)) {
        char q[1200];
        char cmd[1300];
        shell_quote(url, q, sizeof q);
        snprintf(cmd, sizeof cmd, "wget -qO- -T 30 %s", q);
        FILE *f = popen(cmd, "r");
        if (!f)
            fprintf(stderr, "oa-stream: popen wget: %s\n", strerror(errno));
        return f;
    }
    FILE *f = fopen(url, "rb");
    if (!f)
        fprintf(stderr, "oa-stream: open %s: %s\n", url, strerror(errno));
    return f;
}

static int ensure_decode(struct session *s, int *tries)
{
    if (s->fifo)
        return 1;
    if (getenv("OA_STREAM_NO_DECODE") || *tries >= 5)
        return 0;
    (*tries)++;
    return stream_start_decode(s);
}

/* Feed one TS byte stream to EOF (or g_stop). Returns 0 on EOF. */
static int feed_ts(FILE *in, struct session *s)
{
    unsigned char buf[65536];
    int tries = 0;
    size_t n;
    int64_t bytes = 0;
    while (!g_stop && (n = fread(buf, 1, sizeof buf, in)) > 0) {
        /* FIFO helper only once the leg decision chose it
         * (video_pes_flush ensures on first FIFO frame). */
        if (s->v_mode == 2)
            ensure_decode(s, &tries);
        ts_feed(s, buf, n);
        bytes += (int64_t)n;
    }
    fprintf(stderr, "oa-stream: input EOF bytes=%lld stop=%d\n",
            (long long)bytes, (int)g_stop);
    return g_stop ? -1 : 0;
}

static char *xstrdup(const char *s)
{
    size_t n = strlen(s) + 1;
    char *p = malloc(n);
    if (p)
        memcpy(p, s, n);
    return p;
}

static char *resolve_url(const char *base, const char *rel)
{
    const char *slash;
    size_t blen;
    char *out;
    if (is_url(rel) || rel[0] == '/')
        return xstrdup(rel);
    slash = strrchr(base, '/');
    blen = slash ? (size_t)(slash - base + 1) : 0;
    out = malloc(blen + strlen(rel) + 1);
    if (!out)
        return NULL;
    memcpy(out, base, blen);
    memcpy(out + blen, rel, strlen(rel) + 1);
    return out;
}

/* Fetch a whole playlist/input into memory (cap 256 KiB).
 * Returns length or -1. */
static int fetch_all(const char *url, char *buf, size_t cap, size_t *len_out)
{
    FILE *in = open_input(url);
    size_t len = 0;
    if (!in)
        return -1;
    while (len < cap - 1) {
        size_t n = fread(buf + len, 1, cap - 1 - len, in);
        if (!n)
            break;
        len += n;
    }
    fclose(in);
    buf[len] = '\0';
    *len_out = len;
    return 0;
}

static void sleep_stop_check(unsigned ms)
{
    unsigned done = 0;
    while (!g_stop && done < ms) {
        usleep(100000);
        done += 100;
    }
}

/* HLS: repeatedly fetch the playlist, feed new TS segments in
 * order. VOD (ENDLIST) ends playback; live refreshes every
 * target duration. Segment identity is tracked by URL string. */
static int stream_hls(const char *url, struct session *s)
{
    char *pl = malloc(262144);
    char *last_seg = NULL;
    int rc = -1;
    if (!pl)
        return -1;
    while (!g_stop) {
        size_t len = 0;
        unsigned target = 6;
        int endlist = 0, fed_any = 0;
        char **segs = NULL;
        size_t nseg = 0, segcap = 0;
        if (fetch_all(url, pl, 262144, &len) != 0) {
            fprintf(stderr, "oa-stream: playlist fetch failed: %s\n", url);
            break;
        }
        char *save = NULL;
        for (char *line = strtok_r(pl, "\r\n", &save); line;
             line = strtok_r(NULL, "\r\n", &save)) {
            if (!strncmp(line, "#EXT-X-TARGETDURATION:", 22))
                target = (unsigned)atoi(line + 22);
            else if (!strcmp(line, "#EXT-X-ENDLIST"))
                endlist = 1;
            else if (line[0] && line[0] != '#') {
                char *abs = resolve_url(url, line);
                if (!abs)
                    continue;
                if (nseg == segcap) {
                    segcap = segcap ? segcap * 2 : 16;
                    char **ns = realloc(segs, segcap * sizeof *ns);
                    if (!ns) {
                        free(abs);
                        break;
                    }
                    segs = ns;
                }
                segs[nseg++] = abs;
            }
        }
        for (size_t i = 0; i < nseg; i++) {
            if (g_stop)
                break;
            if (last_seg && !strcmp(segs[i], last_seg))
                continue;
            FILE *in = open_input(segs[i]);
            if (!in) {
                fprintf(stderr, "oa-stream: segment open failed: %s\n", segs[i]);
                continue;
            }
            free(last_seg);
            last_seg = xstrdup(segs[i]);
            feed_ts(in, s);
            fclose(in);
            fed_any = 1;
            if (g_stop)
                break;
        }
        for (size_t i = 0; i < nseg; i++)
            free(segs[i]);
        free(segs);
        if (g_stop)
            break;
        if (endlist) {
            rc = 0;
            break;
        }
        if (!fed_any) {
            /* Playlist fetched but no new segments (live edge):
             * wait one target duration and refresh. */
            sleep_stop_check(target * 1000u);
        } else {
            sleep_stop_check(200);
        }
    }
    free(last_seg);
    free(pl);
    return rc;
}

int main(int argc, char **argv)
{
    struct session s;
    const char *url;
    int rc = 1;
    {
        struct sigaction sa;
        memset(&sa, 0, sizeof sa);
        sa.sa_handler = on_signal;
        sa.sa_flags = 0; /* no SA_RESTART: blocked reads must wake */
        sigaction(SIGINT, &sa, NULL);
        sigaction(SIGTERM, &sa, NULL);
        signal(SIGPIPE, SIG_IGN);
    }
    if (argc < 2) {
        fprintf(stderr, "usage: %s <url-or-file>\n", argv[0]);
        return 2;
    }
    url = argv[1];
    memset(&s, 0, sizeof s);
    pthread_mutex_init(&s.ring_mu, NULL);
    pthread_cond_init(&s.ring_cv, NULL);
    s.sync_anchor_pts = -1;
    s.pmt_pid = -1;
    s.video_pid = -1;
    s.audio_pid = -1;
    fprintf(stderr, "oa-stream: playing %s\n", url);
    if (strstr(url, ".m3u8")) {
        rc = stream_hls(url, &s);
    } else {
        FILE *in = open_input(url);
        if (in) {
            rc = feed_ts(in, &s) == 0 ? 0 : 1;
            fclose(in);
        }
    }
    stream_stop_decode(&s);
    free(s.a_buf);
    free(s.v_pes);
    free(s.vq_buf);
    fprintf(stderr, "oa-stream: exit rc=%d stop=%d\n", rc, (int)g_stop);
    return rc;
}

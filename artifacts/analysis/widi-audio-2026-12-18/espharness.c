/* esplayer in-process API harness: host the server like aurora
 * (Open + Utils_Initial(WIDI) + Audio_Initial(Tizen branch) +
 * SetStrmInfo(mp4a) + Start + AddInputData(tone.aac frames)).
 * Owner listens for the 440 Hz tone. */
#define _GNU_SOURCE
#include <dlfcn.h>
#include <signal.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

typedef int (*open_fn)(int);
typedef int (*utils_initial_fn)(unsigned char *);
typedef int (*audio_initial_fn)(unsigned char *);
typedef int (*setstrm_fn)(unsigned char *);
typedef int (*start_fn)(unsigned char *);
typedef int (*addinput_fn)(unsigned char *);
typedef int (*stop_fn)(unsigned char *);
typedef int (*terminal_fn)(unsigned char *);

static void on_alarm(int sig)
{
    (void)sig;
    fprintf(stderr, "ALARM\n");
    fflush(stderr);
    _exit(9);
}

static void put32(unsigned char *b, size_t off, uint32_t v)
{
    memcpy(b + off, &v, 4);
}

int main(void)
{
    setvbuf(stdout, NULL, _IOLBF, 0);
    setvbuf(stderr, NULL, _IOLBF, 0);
    signal(SIGALRM, on_alarm);
    alarm(35);
    setenv("GST_PLUGIN_SYSTEM_PATH_1_0",
           "/vendor/lib/gstreamer/gstreamer-1.0:"
           "/vendor/lib/gstreamer/gstreamer-1.0_ext", 1);
    setenv("GST_OMX_CONFIG_DIR", "/vendor", 1);
    setenv("GST_TIZEN3_MM_TZ", "yes", 1);

    void *lib = dlopen("libesplyrclient.so", RTLD_NOW | RTLD_GLOBAL);
    if (!lib) {
        printf("dlopen fail: %s\n", dlerror());
        return 1;
    }
    open_fn es_open = NULL;
    utils_initial_fn utils_initial = NULL;
    audio_initial_fn audio_initial = NULL;
    setstrm_fn set_strm = NULL;
    start_fn audio_start = NULL;
    addinput_fn add_input = NULL;
    stop_fn audio_stop = NULL;
    terminal_fn audio_terminal = NULL;
    void *sy;
    sy = dlsym(lib, "ESPLAYERSRV_Open"); memcpy(&es_open, &sy, sizeof es_open);
    sy = dlsym(lib, "ESPLAYERSRV_Utils_Initial"); memcpy(&utils_initial, &sy, sizeof utils_initial);
    sy = dlsym(lib, "ESPLAYERSRV_Audio_Initial"); memcpy(&audio_initial, &sy, sizeof audio_initial);
    sy = dlsym(lib, "ESPLAYERSRV_Audio_SetStrmInfo"); memcpy(&set_strm, &sy, sizeof set_strm);
    sy = dlsym(lib, "ESPLAYERSRV_Audio_Start"); memcpy(&audio_start, &sy, sizeof audio_start);
    sy = dlsym(lib, "ESPLAYERSRV_Utils_AddInputData"); memcpy(&add_input, &sy, sizeof add_input);
    sy = dlsym(lib, "ESPLAYERSRV_Audio_Stop"); memcpy(&audio_stop, &sy, sizeof audio_stop);
    sy = dlsym(lib, "ESPLAYERSRV_Audio_Terminal"); memcpy(&audio_terminal, &sy, sizeof audio_terminal);
    if (!es_open || !utils_initial || !audio_initial || !set_strm ||
        !audio_start || !add_input) {
        printf("symbols missing\n");
        return 1;
    }
    int rc = es_open(0);
    printf("Open rc=%d\n", rc);
    unsigned char uparam[16];
    memset(uparam, 0, sizeof uparam);
    put32(uparam, 3, 0x49444957u); /* 'WIDI' */
    rc = utils_initial(uparam);
    printf("Utils_Initial rc=%d (0xa1=%d)\n", rc, 0xa1);
    unsigned char idxbuf[16];
    memset(idxbuf, 0, sizeof idxbuf);
    idxbuf[0] = 0;
    rc = audio_initial(idxbuf);
    printf("Audio_Initial rc=%d\n", rc);

    unsigned char *sinfo = calloc(1, 0xc20);
    sinfo[0] = 0;              /* idx */
    sinfo[1] = 0;              /* secureMode */
    put32(sinfo, 2, 0x6134706du); /* 'mp4a' */
    put32(sinfo, 6, 48000);    /* rate */
    put32(sinfo, 10, 1);       /* channels (tone mono) */
    put32(sinfo, 0x12, 0);     /* codec_data size */
    put32(sinfo, 0x1a, 0);     /* drmType */
    rc = set_strm(sinfo);
    printf("SetStrmInfo rc=%d\n", rc);

    unsigned char startp[32];
    memset(startp, 0, sizeof startp);
    startp[0] = 0;
    rc = audio_start(startp);
    printf("Audio_Start rc=%d\n", rc);

    /* Pipeline PLAYING: stock Proc_Cmd start does this; direct
     * Audio_Start does not. Fetch ctx via exported getctxobj. */
    {
        typedef void *(*getctx_fn)(int);
        typedef int (*set_state_fn)(void *, int);
        getctx_fn getctx = NULL;
        sy = dlsym(lib, "_esplayersrv_utils_getctxobj");
        memcpy(&getctx, &sy, sizeof getctx);
        void *gstlib = dlopen("libgstreamer-1.0.so.0", RTLD_NOW | RTLD_GLOBAL);
        set_state_fn set_state = NULL;
        if (gstlib) {
            sy = dlsym(gstlib, "gst_element_set_state");
            memcpy(&set_state, &sy, sizeof set_state);
        }
        void *ctx = getctx ? getctx(0) : NULL;
        printf("ctx=%p\n", ctx);
        /* appsrc is-live for a pipeline clock (PLAYING stuck
         * async without it in harness4/gst-launch variants). */
        {
            typedef void *(*agetctx_fn)(int);
            agetctx_fn agetctx = NULL;
            sy = dlsym(lib, "_esplayersrv_audio_getctxobj");
            memcpy(&agetctx, &sy, sizeof agetctx);
            void *actx = agetctx ? agetctx(0) : NULL;
            printf("actx=%p\n", actx);
            if (actx) {
                void *asrc = *(void **)((unsigned char *)actx + 0x80);
                printf("appsrc=%p\n", asrc);
                void *gobj = dlopen("libgobject-2.0.so.0", RTLD_NOW | RTLD_GLOBAL);
                if (asrc && gobj) {
                    typedef void (*gobj_set_fn)(void *, const char *, ...);
                    gobj_set_fn g_object_set_p = NULL;
                    sy = dlsym(gobj, "g_object_set");
                    memcpy(&g_object_set_p, &sy, sizeof g_object_set_p);
                    if (g_object_set_p) {
                        g_object_set_p(asrc, "is-live", 1, NULL);
                        printf("appsrc is-live set\n");
                    }
                }
            }
        }
        if (ctx && set_state) {
            void *pipe = *(void **)((unsigned char *)ctx + 0x30);
            printf("pipeline=%p\n", pipe);
            if (pipe) {
                int sr = set_state(pipe, 4); /* PLAYING */
                printf("set PLAYING rc=%d\n", sr);
                typedef int (*get_state_fn)(void *, int *, int *,
                                            unsigned long long);
                get_state_fn get_state = NULL;
                if (gstlib) {
                    sy = dlsym(gstlib, "gst_element_get_state");
                    memcpy(&get_state, &sy, sizeof get_state);
                }
                if (get_state) {
                    int st = -1, pend = -1;
                    int gr = get_state(pipe, &st, &pend, 3000000000ULL);
                    printf("get_state rc=%d state=%d pending=%d\n",
                           gr, st, pend);
                }
            }
        }
    }

    FILE *f = fopen("/tmp/tone.aac", "rb");
    if (!f) { perror("tone"); return 1; }
    fseek(f, 0, SEEK_END);
    long flen = ftell(f);
    fseek(f, 0, SEEK_SET);
    unsigned char *data = malloc(flen);
    if (!data || fread(data, 1, flen, f) != (size_t)flen) {
        printf("read fail\n");
        return 1;
    }
    fclose(f);

    unsigned char *desc = calloc(1, 0x100);
    long pos = 0;
    int frames = 0;
    uint64_t pts = 0;
    while (pos + 7 <= flen) {
        if (!(data[pos] == 0xff && (data[pos + 1] & 0xf0) == 0xf0)) {
            pos++;
            continue;
        }
        int framelen = ((data[pos + 3] & 3) << 11) | (data[pos + 4] << 3) |
                       ((data[pos + 5] >> 5) & 7);
        if (framelen < 7 || pos + framelen > flen)
            break;
        memset(desc, 0, 0x100);
        desc[0] = 0;             /* idx */
        desc[2] = 0;             /* not eos */
        put32(desc, 4, 1);       /* audio */
        put32(desc, 9, (uint32_t)(uintptr_t)(data + pos));
        put32(desc, 0xd, (uint32_t)framelen);
        put32(desc, 0x11, (uint32_t)(pts & 0xffffffffu));
        put32(desc, 0x15, (uint32_t)(pts >> 32));
        put32(desc, 0x25, 1);    /* kind1 */
        rc = add_input(desc);
        if (frames < 3 || rc != 0)
            printf("frame %d len=%d rc=%d\n", frames, framelen, rc);
        if (rc != 0)
            break;
        pts += 21333333ULL;
        pos += framelen;
        frames++;
        usleep(5000);
    }
    printf("fed %d frames\n", frames);
    /* EOS */
    memset(desc, 0, 0x100);
    desc[0] = 0;
    desc[2] = 1;
    put32(desc, 4, 1);
    put32(desc, 0x25, 1);
    rc = add_input(desc);
    printf("eos rc=%d\n", rc);
    sleep(8);
    if (audio_stop) {
        unsigned char b[16];
        memset(b, 0, sizeof b);
        printf("Stop rc=%d\n", audio_stop(b));
    }
    if (audio_terminal) {
        unsigned char b[16];
        memset(b, 0, sizeof b);
        printf("Terminal rc=%d\n", audio_terminal(b));
    }
    printf("espharness done\n");
    return 0;
}

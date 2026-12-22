/*
 * mod_source — input switching through the vendor VIN/VPLT/V4L2/DRM path.
 *
 * Recovered from aurora's PLAT_VIU_ChangeInput / plat_vin_slot_connect and
 * libNDAL3/libNDAL_EX. The hardware calls go through oa_source_hal so the
 * exact order and arguments can be host-tested without a TV.
 *
 * Key contracts:
 *   Hal_Vin_Open(index)          0..4 -> /dev/video20/24/21/28/66
 *   Hal_Vin_SelectInput(fd,id)   ioctl(fd,0xc0045627,&id)
 *   Hal_Vin_SetStreamStart(fd)   ioctl(fd,0x40045612,&{1})
 *   Hal_Video_Vpltio_SendCmd(0x4c4,0,&{tableA,tableB},0...)
 *   Hal_Video_Get/Set_V4l2Info   4 words at slot*16
 *   Hal_Video_Get/Set_V4l2FdCommon  9 words
 *   NDAL_VideoExt_OpenDevice(flag,type)
 *   Hal_Audio_EasySelect(0,1,&{1,"adc on"})
 *
 * source.enable remains the policy gate. A disabled module returns -2 and
 * makes no HAL call. Unsupported types fail without touching the display.
 */
#include <errno.h>
#include <pthread.h>
#include <stdarg.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#include <unistd.h>
#include <fcntl.h>
#include <sys/ioctl.h>

#include "openaurora/broadcast.h"
#include "openaurora/channels.h"
#include "openaurora/dev_gpio.h"
#include "openaurora/easi_effects.h"
#include "openaurora/easi_sink.h"
#include "openaurora/earphone.h"
#include "openaurora/video_mute.h"
#include "openaurora/effect_worker.h"

#include "openaurora/events.h"
#include "openaurora/module.h"
#include "openaurora/services.h"
#include "openaurora/hdmi_switch.h"
#include "openaurora/oa_viu_uapi.h"
#include "openaurora/source_hal.h"
#include "openaurora/source_hpd.h"
#include "openaurora/source_loss.h"
#include "openaurora/source_vin.h"
#include "openaurora/src_hotplug.h"
#include "openaurora/tuner_view.h"

/* table A: source type -> Hal_Vin input id (aurora .data 0x013b9e78) */
static const int g_input_id[26] = {
    1, 0, 0, 0, 0, 0, 0, 0, 0, 0,
    2, 0, 0, 0, 0, 1, 2, 3, 3, 66,
    3, 3, 0, 0, 0, 255
};
/* table B: only types 5 and 21 are 1 */
static const int g_input_aux[26] = {
    0, 0, 0, 0, 0, 1, 0, 0, 0, 0,
    0, 0, 0, 0, 0, 0, 0, 0, 0, 0,
    0, 1, 0, 0, 0, 0
};

struct audio_adc_record {
    int id;
    char name[0x28];
};
static const struct audio_adc_record g_adc_on = { 1, "adc on" };
static const struct audio_adc_record g_adc_off = { 0, "adc off" };

struct ext_control {
    uint32_t id, size, reserved2;
    void *ptr;
};
struct ext_controls {
    uint32_t which, count, error_idx, request_fd, reserved;
    struct ext_control *controls;
};

#define MAX_FDS 2

struct ctx {
    const oa_host_api *api;
    const struct oa_source_hal *h;
    int enabled;
    int current;
    int slot_connected;
    int slot_type;
    int resume_relock; /* suspend saw a live slot; resume re-runs connect */
    int audio_refs;
    int fds[MAX_FDS];
    int nfds;
    uint32_t v4l2_info[4];
    uint32_t fdcommon[9];
    struct oa_source_vin_paths vin_paths;  /* PLAT_VIU_NdVideoSetting table */
    /* ABI 3 quiesce: fds are detached and closed on a worker. */
    pthread_t cleanup_thread;
    int cleanup_running;
    int close_fds[MAX_FDS];
    int close_n;
    unsigned cleanup_delay_ms;
    /* dev_src_init's one-shot DEV_SRC_HDMIHotPlug task, started only behind
     * source.enable=1 and source.hotplug_pulse=1. */
    pthread_t pulse_thread;
    int pulse_running;
    /* ICE_VideoSelectSource's stock guard (bIsSTRON equivalent): the slow
     * 500 ms DEV_SRC_ConfigFrontEndDevice pulse also runs when extra-info
     * mode 0x0e byte2 == 1. No unconditional per-switch HPD here. */
    int hdmi_frontend_force;
    unsigned hdmi_hpd_ms;
    /* Stock _ice_CheckHdmiPlugStatus HPD event poll (30 ms after 1.5 s). */
    pthread_t hpd_thread;
    int hpd_running;
    volatile int hpd_stop;
    struct oa_source_hpd_state hpd_state;
    /* source.vin_status: read-only HDMI RX status on /dev/video21. */
    const struct oa_source_vin_io *vin_io;
    int vin_enabled;
    int vin_fd;
    int vin_ready; /* -1 unknown, 0 lost, 1 ready */
    int vin_ready_edge; /* RX 0->1 seen by iface poll; consumed by poll tick */
    int vin_error_logged;
    /* HDMI signal-loss video hide (stock ICE_VideoHide/Show): mask the
     * external video plane while the receiver is unlocked instead of
     * letting the VIU show vertical garbage bars. */
    uint32_t video_timer;
    int video_hidden;
    int video_ready_ticks;
    int crop_check_ticks;
    int crop_pulsed;
    int crop_reconnect_pending;
    int last_active_w;
    int last_active_h;
    int last_hdr;
    int hdr_retry_ticks; /* periodic CSC/HDR retries left (2 s cadence) */
    int last_sync_w2;
    int restore_tried;
    long crop_cooldown_until_ms;
    int video_hidden_ticks;
    int video_retried;
    int video_errors;
    int video_mute_failed;
    int start_show_done; /* one forced unmute after start (reload desync) */
    int desc_zeroed; /* last drm_connect sent zeroed timing (lock timeout) */
    int cold_bringup; /* source.cold_bringup: cold-boot HDMI sequence */
    int inactive_enabled; /* source.inactive_fallback */
    struct oa_source_loss loss; /* source-loss policy state */
    int loss_had_lock;          /* current input reached lock */
    int loss_lock_type;         /* type loss_had_lock belongs to */
    unsigned loss_track_ticks;  /* tuner-position track throttle */
    /* source.tuner_select_effects: pure EASI effect backend bound to the
     * recovered TunerManager display-select model. No device/HAL/UI I/O. */
    int effects_enabled;
    oa_easi_effects effects;
    oa_tuner_select_ops effects_ops;
    /* source.tuner_select_sink: real consumer of the emitted effects. */
    int sink_enabled;
    oa_easi_sink sink;
    oa_effect_worker *effect_worker; /* blocking HAL calls off the loop */
    /* Held from first mute job until stop: the worker calls only this raw
     * pointer, never the host service API. */
    const oa_audio_effect_iface *audio_effect;
    /* source.video_mute: real DRM video mute (plat_drm_set_mute chain). */
    int vm_enabled;
    oa_video_mute vm;
    /* source.earphone: GPIO 117 detector on a 100 ms worker. Detection only;
     * no audio routing is invented for the vendor event-17 consumer. */
    int earphone_enabled;
    pthread_t earphone_thread;
    int earphone_running;
    int earphone_stop;
    struct oa_dev_gpio earphone_gpio;
    oa_earphone earphone;
    pthread_mutex_t earphone_mu;
    uint8_t earphone_events[16];
    unsigned earphone_head, earphone_tail, earphone_fails;
    uint32_t earphone_timer;
};

static struct ctx *g_ctx;

static void close_fds(struct ctx *c)
{
    for (int i = 0; i < c->nfds; i++)
        if (c->fds[i] >= 0 && c->h && c->h->vin_close)
            c->h->vin_close(c->fds[i]);
    c->nfds = 0;
    c->slot_connected = 0;
}

static void close_vin_status(struct ctx *c)
{
    if (c->vin_fd >= 0) {
        if (c->vin_io && c->vin_io->close)
            (void)c->vin_io->close(c->vin_io->context, c->vin_fd);
        c->vin_fd = -1;
    }
}

/* Read the active HDMI RX ready flag. Returns 1 ready, 0 unlocked/lost, or
 * -1 when the status device or read is unavailable. */
static int poll_vin_ready(struct ctx *c)
{
    if (!c->vin_io || !c->vin_io->open || !c->vin_io->read)
        return -1;
    if (c->vin_fd < 0) {
        c->vin_fd = c->vin_io->open(c->vin_io->context);
        if (c->vin_fd < 0)
            return -1;
    }
    uint32_t words[OA_SOURCE_VIN_WORDS];
    memset(words, 0, sizeof words);
    int rc = oa_source_vin_poll(c->vin_io, c->vin_fd, words);
    if (rc < 0) {
        close_vin_status(c);
        return -1;
    }
    return rc;
}

static int open_index(int type)
{
    switch (type) {
    case 0: case 4: case 5: case 20: case 21: return 0;
    case 10: return 1;
    case 14: case 15: case 16: case 17: case 18: return 3;
    case 19: return 4;
    default: return -1; /* 1,2,3,6..9,11..13 and >21 are not VIN slots */
    }
}

/* 0x92e8ac: VPLT 0x4c4 with two user pointers to {tableA,tableB},
 * then Hal_Vin_SelectInput(fd, tableA). VPLT 0x4c4 is
 * PLAT_VIU_SetSRC_Type_Index(A, B) in ntkdriver_nondovi.ko
 * (VPLT_IOC_CmdHandler -> 0x605980); kernel get_user_4 reads
 * *buf and *buf2 separately, so buf2 must be &pair[1]. */
static void vplt_select(struct ctx *c, int fd, int type)
{
    int id = (type >= 0 && type < 26) ? g_input_id[type] : 0;
    int aux = (type >= 0 && type < 26) ? g_input_aux[type] : 0;
    int pair[2] = { id, aux };
    if (c->h->vpltio_send)
        (void)c->h->vpltio_send(0x4c4, 0, &pair[0], &pair[1],
                                 0, 0, 0, 0, 0);
    if (c->h->vin_select)
        c->h->vin_select(fd, id);
}

static int vin_slot_connect(struct ctx *c, int type)
{
    if (type < 0 || type > 21)
        return -1;
    /* plat_vin_slot_connect calls EasySelect for types 4..21 before the
     * connected short-circuit, even when the slot is already connected. */
    if (type >= 4 && c->h->audio_easy_select)
        c->h->audio_easy_select(0, 1, &g_adc_on);

    if (c->slot_connected && c->slot_type == type)
        return 0;
    if (c->slot_connected) {
        /* The vendor PLAT_VIU_ChangeInput disconnects the previous source
         * before connecting a new one. We do the fd/slot part natively; the
         * platform DRM/VDEC disconnect body is not available as a library. */
        close_fds(c);
    }

    int idx = open_index(type);
    if (idx < 0)
        return -1;

    if (idx == 3) {
        int fd1 = c->h->vin_open ? c->h->vin_open(3) : -1;
        if (fd1 < 0)
            return -1;
        vplt_select(c, fd1, type);

        uint32_t info[4];
        memset(info, 0, sizeof info);
        if (c->h->v4l2_info_get) c->h->v4l2_info_get(0, info);
        uint32_t fdinfo[9];
        memset(fdinfo, 0, sizeof fdinfo);
        if (c->h->v4l2_fd_get) c->h->v4l2_fd_get(fdinfo);

        int fd2 = c->h->vin_open ? c->h->vin_open(2) : -1;
        if (fd2 < 0) {
            if (c->h->vin_close) c->h->vin_close(fd1);
            return -1;
        }
        if (c->h->vin_select) c->h->vin_select(fd2, 0);
        if (c->h->vin_start) c->h->vin_start(fd2);

        info[0] = 0;
        info[1] = (uint32_t)fd2;
        info[2] = (uint32_t)fd1;
        info[3] = (uint32_t)type;
        if (c->h->v4l2_info_set)
            c->h->v4l2_info_set(0, (int)info[0], (int)info[1],
                                (int)info[2], (int)info[3]);
        fdinfo[3] = (uint32_t)fd2;
        fdinfo[4] = (uint32_t)fd1;
        if (c->h->v4l2_fd_set)
            c->h->v4l2_fd_set((int)fdinfo[0], (int)fdinfo[1], (int)fdinfo[2],
                              (int)fdinfo[3], (int)fdinfo[4], (int)fdinfo[5],
                              (int)fdinfo[6], (int)fdinfo[7], (int)fdinfo[8]);
        c->fds[0] = fd1;
        c->fds[1] = fd2;
        c->nfds = 2;
        memcpy(c->v4l2_info, info, sizeof info);
        memcpy(c->fdcommon, fdinfo, sizeof fdinfo);
    } else {
        int fd = c->h->vin_open ? c->h->vin_open(idx) : -1;
        if (fd < 0)
            return -1;
        vplt_select(c, fd, type);
        if (c->h->vin_start) c->h->vin_start(fd);

        uint32_t info[4];
        memset(info, 0, sizeof info);
        if (c->h->v4l2_info_get) c->h->v4l2_info_get(0, info);
        info[0] = 0;
        info[1] = (uint32_t)fd;
        info[3] = (uint32_t)type;
        if (c->h->v4l2_info_set)
            c->h->v4l2_info_set(0, (int)info[0], (int)info[1],
                                (int)info[2], (int)info[3]);

        uint32_t fdinfo[9];
        memset(fdinfo, 0, sizeof fdinfo);
        if (c->h->v4l2_fd_get) c->h->v4l2_fd_get(fdinfo);
        int fd_index = idx == 0 ? 0 : idx == 1 ? 1 : 2;
        fdinfo[fd_index] = (uint32_t)fd;
        if (c->h->v4l2_fd_set)
            c->h->v4l2_fd_set((int)fdinfo[0], (int)fdinfo[1], (int)fdinfo[2],
                              (int)fdinfo[3], (int)fdinfo[4], (int)fdinfo[5],
                              (int)fdinfo[6], (int)fdinfo[7], (int)fdinfo[8]);
        c->fds[0] = fd;
        c->nfds = 1;
        memcpy(c->v4l2_info, info, sizeof info);
        memcpy(c->fdcommon, fdinfo, sizeof fdinfo);
    }
    c->slot_connected = 1;
    c->slot_type = type;
    /* Vendor PLAT_VIU_ChangeInput stores the selected type in the NdVideo
     * setting slot for this path (str r5,[r0] @0x00902d60). Our single
     * controlled VIN slot is path 0; the later 13-word TDLayer copy is skipped
     * on this firmware (GetVinParam table pointers are all zero). */
    oa_source_vin_path_set(&c->vin_paths, 0, type);
    if (type >= 4)
        c->audio_refs++;
    return 0;
}

/* plat_vin_slot_disconnect @0x92f108. The V4L2 table carries the old type in
 * word3 and the fd in word1 (single or dual fd2); dual fd1 is word2 of Info.
 * The disconnect VPLT uses type 25 (tableA 255). */
static void vin_slot_disconnect(struct ctx *c)
{
    if (!c->slot_connected)
        return;
    int type = c->slot_type;
    int fd2 = c->nfds > 0 ? c->fds[c->nfds - 1] : -1;
    int fd1 = c->nfds > 1 ? c->fds[0] : -1;
    uint32_t fdinfo[9];
    memcpy(fdinfo, c->fdcommon, sizeof fdinfo);
    switch (type) {
    case 0: case 4: case 5: case 20: case 21:
        fdinfo[0] = 0xffffffffu;
        break;
    case 10:
        fdinfo[1] = 0xffffffffu;
        break;
    case 14: case 15: case 16: case 17: case 18:
        if (fd1 >= 0 && c->h->vin_close) c->h->vin_close(fd1);
        fdinfo[3] = 0xffffffffu;
        fdinfo[4] = 0xffffffffu;
        break;
    case 19:
        fdinfo[2] = 0xffffffffu;
        if (fd1 >= 0 && c->h->vin_close)
            c->h->vin_close(fd1);
        break;
    default:
        break;
    }
    vplt_select(c, fd2, 25);
    if (fd2 >= 0 && c->h->vin_close) c->h->vin_close(fd2);
    if (c->h->v4l2_info_reset) c->h->v4l2_info_reset(0);
    c->v4l2_info[0] = 7;
    c->v4l2_info[1] = c->v4l2_info[2] = 0xffffffffu;
    c->v4l2_info[3] = 25;
    if (c->h->v4l2_fd_set)
        c->h->v4l2_fd_set((int)fdinfo[0], (int)fdinfo[1], (int)fdinfo[2],
                          (int)fdinfo[3], (int)fdinfo[4], (int)fdinfo[5],
                          (int)fdinfo[6], (int)fdinfo[7], (int)fdinfo[8]);
    memcpy(c->fdcommon, fdinfo, sizeof fdinfo);
    c->nfds = 0;
    c->fds[0] = c->fds[1] = -1;
    c->slot_connected = 0;
    if (c->audio_refs > 0) {
        c->audio_refs--;
        if (c->audio_refs == 0 && c->h->audio_easy_select)
            c->h->audio_easy_select(0, 0, &g_adc_off);
    }
}

/* plat_drm_get_dpsource @0x92cac8: V4L2Info word1 is the fd, word2 is the
 * format selector. Types 1..3 use Get_V4l2Drm; other types ask
 * VIDIOC_G_EXT_CTRLS id 0xa00968 (size 0x1a4) into the output buffer. */
static int drm_get_dpsource(struct ctx *c, int dev, int type, uint32_t *out)
{
    uint32_t info[4];
    memset(info, 0, sizeof info);
    if (c->h->v4l2_info_get) c->h->v4l2_info_get(dev, info);

    if (type >= 1 && type <= 3) {
        if (c->h->v4l2_drm_get) c->h->v4l2_drm_get(0, out);
        if (type == 1) out[0] = 0;
        else if (type == 2) out[0] = 1;
        /* type 3 keeps the Get_V4l2Drm result and falls through to the map */
        if (type != 3) {
            out[0x67] = 0;
            return 0;
        }
    } else {
        struct ext_control ctl;
        struct ext_controls ctls;
        uint32_t fds[2];
        int got = 0, last_errno = 0, fi;
        memset(&ctl, 0, sizeof ctl);
        memset(&ctls, 0, sizeof ctls);
        ctl.id = 0xa00968;
        ctl.size = 0x1a4;
        ctl.ptr = out;
        ctls.which = 0xa00000;
        ctls.count = 1;
        ctls.controls = &ctl;
        if (!c->h->ioctl) {
            c->api->log(c->api->priv, OA_LOG_WARN,
                        "source: G_EXT_CTRLS no ioctl type=%d", type);
            return -1;
        }
        fds[0] = info[1];
        fds[1] = info[2];
        /* One fetch like stock plat_drm_get_dpsource (the kernel fills
         * the geometry and tail magic; the remaining words come from our
         * zeroed buffer, not a physY wait). Try the slot's second fd only
         * if the first rejects the ioctl. */
        for (fi = 0; fi < 2 && !got; fi++) {
            if (fi == 1 && fds[1] == fds[0])
                break;
            memset(out, 0, 0x1a4);
            if (c->h->ioctl((int)fds[fi], 0xc0185647UL, &ctls) == 0) {
                got = 1;
                break;
            }
            last_errno = errno;
            c->api->log(c->api->priv, OA_LOG_WARN,
                        "source: G_EXT_CTRLS fd=%u errno=%d type=%d",
                        fds[fi], errno, type);
        }
        if (!got) {
            c->api->log(c->api->priv, OA_LOG_WARN,
                        "source: G_EXT_CTRLS failed on both fds errno=%d type=%d",
                        last_errno, type);
            return -1;
        }
        if (out[0x1c] == 0)
            c->api->log(c->api->priv, OA_LOG_INFO,
                        "source: dpsrc fetch fd1=%u fd2=%u type=%u physY=0 "
                        "devctx=%08x tail=%08x (kernel leaves these caller words)",
                        fds[0], fds[1], info[3], out[0x66], out[0x68]);
    }

    /* Stock switch keys on info[3] (the slot type word), @0092cac8. */
    switch (info[3]) {
    case 0: out[0] = 2; break;
    case 4: case 5: out[0] = 3; break;
    case 0x0e: case 0x0f: case 0x10: case 0x11: case 0x12:
        out[0] = 7; break;
    case 0x13: out[0] = 5; break;
    case 0x14: case 0x15: out[0] = 0x0b; break;
    default: out[0] = 4; break;
    }
    out[0x67] = 0;
    return 0;
}

/* DRM device fallback: Hal_Video_DrmInit's SET_MASTER path is
 * unusable under takeover (boot-held master; vendor EINVAL ->
 * NIPC client handshake blocks forever in _hal_video_drm_open).
 * The actual Set_DPSource op is a raw ioctl (0xc1a46451) on the
 * device fd (Hal_Video_Drm_Set_DpSource, libNDAL3 decompiled),
 * which needs no master — proven by oa-introplay submits from a
 * plain open("/dev/dri/card0"). Open our own fd when the vendor
 * device id is unset. */
static int g_drm_fd = -1;
static int ensure_drm_fd(struct ctx *c)
{
    if (g_drm_fd < 0) {
        g_drm_fd = open("/dev/dri/card0", O_RDWR);
        if (g_drm_fd < 0)
            return -1;
        c->api->log(c->api->priv, OA_LOG_WARN,
                    "source: own card0 fd for Set_DPSource (no DrmInit master)");
    }
    return g_drm_fd;
}

/* Compile-time bisect depth: full G_EXT_CTRLS struct (20B left VIU
 * timing zeroed, which blanked the panel on-TV). */
static unsigned long dpsrc_copy = 420;

static int set_dpsource_raw(struct ctx *c, int fd, const uint32_t *src)
{
    /* Send the first dpsrc_copy bytes of the G_EXT_CTRLS struct
     * (code/plane/timing/crop) with any remaining tail zeroed. The
     * vendor wrapper sends only words 0..2 plus a stack tail (kernel
     * VIU path then uses garbage crop -> stretched display); the raw
     * kernel ioctl is reached through the HAL seam so offline fakes
     * record the full payload. */
    uint32_t buf[105];
    unsigned long n = dpsrc_copy > sizeof buf ? sizeof buf : dpsrc_copy;
    memset(buf, 0, sizeof buf);
    memcpy(buf, src, n);
    if (c->h->drm_dpsource_send)
        return c->h->drm_dpsource_send(fd, buf);
    return ioctl(fd, 0xc1a46451, buf);
}

/* plat_drm_set_mute @0x92cec8 / PLAT_VOUT_EnableBlueScreen @0x8f965c:
 * stock ICE_VideoHide/Show mutes the main video plane when the VIU loses
 * HDMI sync and unmutes on signal lock. The vendor path calls
 * Hal_Video_Drm_Set_Mute(fd, plane, 1, on) -> DRM ioctl 0xc00c6455 with
 * {plane, enable=1, on}. In takeover mode Hal_Video_DrmInit(1) is skipped,
 * so fall back to our own non-master card0 fd; the plane id comes from the
 * plane record or the verified path-0 fallback 0x37. */
static int hdmi_video_plane(struct ctx *c, int *fd_out, unsigned *plane_out)
{
    int fd = c->h->drm_device_id ? c->h->drm_device_id(0) : -1;
    if (fd < 0)
        fd = ensure_drm_fd(c);
    if (fd < 0)
        return -1;
    int ptype = c->h->drm_plane_type ? c->h->drm_plane_type(0) : -1;
    uint32_t pinfo[12];
    memset(pinfo, 0, sizeof pinfo);
    if (ptype >= 0 && c->h->drm_plane_info)
        c->h->drm_plane_info(ptype, pinfo);
    *fd_out = fd;
    *plane_out = pinfo[0] ? pinfo[0] : 0x37u;
    return 0;
}

static int hdmi_video_set_hidden(struct ctx *c, int hidden)
{
    hidden = hidden ? 1 : 0;
    if (!c || !c->h)
        return -1;
    /* Hide trusts the cache (called on transitions only); show
     * always issues the ioctl — the cache can desync from the
     * hardware plane state (e.g. across module reloads), and a
     * redundant unmute is harmless. */
    if (hidden && c->video_hidden)
        return 0;
    int was_hidden = c->video_hidden;
    if (!c->h->drm_set_mute) {
        c->video_mute_failed = 1;
        c->api->log(c->api->priv, OA_LOG_WARN,
                    "source: video mute unsupported");
        return -1;
    }
    int fd = -1;
    unsigned plane = 0;
    if (hdmi_video_plane(c, &fd, &plane) != 0) {
        c->video_mute_failed = 1;
        c->api->log(c->api->priv, OA_LOG_WARN,
                    "source: video mute has no DRM fd");
        return -1;
    }
    int rc = c->h->drm_set_mute(fd, plane, 1, hidden);
    if (rc != 0) {
        c->video_mute_failed = 1;
        c->api->log(c->api->priv, OA_LOG_WARN,
                    "source: video mute fd=%d plane=%u on=%d rc=%d",
                    fd, plane, hidden, rc);
        return -1;
    }
    c->video_hidden = hidden;
    c->video_mute_failed = 0;
    c->video_hidden_ticks = 0;
    c->video_retried = 0;
    if (was_hidden != hidden)
        c->api->log(c->api->priv, OA_LOG_INFO,
                    "source: HDMI video %s (plane %u)",
                    hidden ? "hidden" : "shown", plane);
    return 0;
}

/* HDMI colour conversion: stock ice_PQ_RestoreToDefault selects
 * HDMI PC mode / input CSC for the scaler (@0x7766bc ->
 * PLAT_PQ_SHELL_SetHdmiPC(path,1) + PLAT_PQ_SHELL_SetIPCSC(path)):
 * the kernel derives the CSC mode from the path's signal, so
 * YCbCr SDR and RGB HDR sources both land correctly. Sent at
 * connect and again on signal-lock unmute: a mode-detect/lock
 * cycle overwrites the connect-time value (green tint on the
 * glass after a switch), while stock reapplies PQ at
 * show/position time. (Hardcoding VPLT 0x153 mode 1 = RGB full
 * on path 0 tinted every non-HDMI1 input.) */
static int hdmi_csc_apply(struct ctx *c, int type)
{
    const oa_plat_pq_iface *pq;
    int viu, path, rc;

    if (!c || !c->h)
        return -1;
    viu = type >= 0 ? oa_source_viu_type(type) : -1;
    if (viu < 14 || viu > 17)
        return -1;
    path = viu - 14;
    pq = c->api->lookup(c->api->priv, OA_SVC_PLAT_PQ, 1);
    if (!pq || !pq->set_ipcsc) {
        if (pq)
            c->api->release(c->api->priv, OA_SVC_PLAT_PQ);
        return -1;
    }
    if (pq->set_hdmi_pc)
        (void)pq->set_hdmi_pc(1);
    rc = pq->set_ipcsc(path);
    c->api->release(c->api->priv, OA_SVC_PLAT_PQ);
    c->api->log(c->api->priv, rc == 0 ? OA_LOG_INFO : OA_LOG_WARN, "source: HDMI CSC path %d rc=%d",
                path, rc);
    return rc;
}

/* Reset the global MPFW PQ state to the SDR pipeline. Kernel PQ
 * state is a single global bank: HDR mode or RGB-only left over
 * from an HDR HDMI session would tint every other input (stock
 * calls SetHDRMode(0) on non-HDMI switches, ICE_VideoSelectSource
 * @0x7d5ece, and SetRGBOnlyMode(0) in RestoreToDefault). */
static void pq_sdr_reset(struct ctx *c)
{
    const oa_plat_pq_iface *pq =
        c->api->lookup(c->api->priv, OA_SVC_PLAT_PQ, 1);
    if (!pq)
        return;
    (void)pq->set_hdr_mode(0);
    if (pq->set_rgb_only)
        (void)pq->set_rgb_only(0);
    c->api->release(c->api->priv, OA_SVC_PLAT_PQ);
}

static int cold_viu_call(struct ctx *c, int fn, int a0, int a1, int a2);

/* Current picture mode (DB) for the active source slot, mirroring
 * ui_omarchy's pic_slot: m_current_source, fallback HDMI1 slot 5. */
static int hdr_picmode(struct ctx *c)
{
    int slot = 5, mode = 0;
    const oa_settings_iface *set =
        c->api->lookup(c->api->priv, OA_SVC_SETTINGS, 1);
    if (set) {
        int v = -1;
        if (set->get_int("m_current_source", &v) == 0 && v >= 0 && v < 20)
            slot = v;
        c->api->release(c->api->priv, OA_SVC_SETTINGS);
    }
    {
        const oa_picture_settings_iface *ps =
            c->api->lookup(c->api->priv, OA_SVC_PICTURE_SETTINGS, 1);
        if (ps) {
            if (ps->get_mode(slot, &mode) != 0 || mode < 0 || mode > 4)
                mode = 0;
            c->api->release(c->api->priv, OA_SVC_PICTURE_SETTINGS);
        }
    }
    return mode;
}

/* HDMI HDR apply, mirroring stock ice_PQ_RestoreToDefault's HDMI
 * branch @0x7766bc: GetPicMode -> _ice_PQ_SetPictureMode mapping
 * (flag0->1, mode1->7, mode2->2, else 1) -> HDMI extra info
 * (type 4) -> word1 4->2 fix -> SetHdmiHDRInfo -> SetHDRMode(4)
 * -> plat.pq HDR tail (PQF/PCF push sequence) . Runs at input
 * switch and on RX-ready relocks (a format change such as
 * SDR->HDR on the same input re-locks through the poll tick, not
 * through change_input). If the tail cannot run (files/HAL
 * unavailable) fall back to the SDR pipeline (mode 0).
 * RGBOnly is explicitly cleared so stale state cannot tint
 * this or other inputs. */
static int hdmi_hdr_apply(struct ctx *c, int type)
{
    int hdr_on = 0;
    /* Stock passes the main path (0) to GetHDMIExtraInfo
     * (ice_PQ_RestoreToDefault param_1 & 0xff): the kernel entry
     * bool-collapses path and searches gaKerPortMuxMapping for
     * that mux value; Disconnect clears the entry to 0xff, so
     * path 0 resolves to the currently connected main-path port.
     * Passing viu-14 (3 for HDMI1) searched mux 1 and read an
     * empty block — HDR never applied in native cold boot
     * (verified live via oa-viu fn25: path0 returns the Deck
     * HDR block, path1/3 return zeros). set_ipcsc below still
     * takes the scaler path (viu-14). */
    int viu = type >= 0 ? oa_source_viu_type(type) : -1;
    int path = viu >= 14 && viu <= 17 ? viu - 14 : 0;

    if (c->h->hdmi_extra_info && c->h->hdmi_hdr_set) {
        uint32_t hdr[9];
        memset(hdr, 0, sizeof hdr);
        if (c->h->hdmi_extra_info(0, 4, hdr) == 0) {
            int i, any = 0;
            for (i = 0; i < 9; i++)
                if (hdr[i])
                    any = 1;
            oa_hdmi_hdr_fix(hdr);
            if (!any) {
                c->api->log(c->api->priv, OA_LOG_WARN,
                            "source: HDMI extra info empty type %d",
                            c->current);
            } else {
                int hrc = c->h->hdmi_hdr_set(hdr);
                hdr_on = 1;
                c->api->log(c->api->priv,
                            hrc == 0 ? OA_LOG_INFO : OA_LOG_WARN,
                            "source: HDMI HDR rc=%d %u %u %u %u %u %u %u %u %u",
                            hrc, hdr[0], hdr[1], hdr[2], hdr[3], hdr[4],
                            hdr[5], hdr[6], hdr[7], hdr[8]);
            }
        } else {
            c->api->log(c->api->priv, OA_LOG_WARN,
                        "source: HDMI extra info failed type %d", c->current);
        }
    }
    {
        const oa_plat_pq_iface *pq =
            c->api->lookup(c->api->priv, OA_SVC_PLAT_PQ, 1);
        if (pq) {
            int st = -1;
            int done = 0;
            if (hdr_on && pq->apply_hdr_tail && pq->set_picture_mode_raw) {
                int dbmode = hdr_picmode(c);
                int mapped = dbmode == 1 ? 7 : dbmode == 2 ? 2 : 1;
                int sw6 = cold_viu_call(c, OA_VIU_CALL_SYNCINFO_WORD, 0, 1, 6);
                int w = sw6 > 0 ? (sw6 & 0xffff) : 0;
                int timing = w >= 3840 ? 11 : w >= 1920 ? 10 : 9;
                (void)pq->set_picture_mode_raw(mapped);
                (void)pq->set_hdr_mode(4);
                if (pq->apply_quality)
                    (void)pq->apply_quality(0, 20);
                if (pq->set_rgb_only)
                    (void)pq->set_rgb_only(0);
                if (pq->apply_hdr_tail(timing, dbmode) == 0) {
                    done = 1;
                    c->api->log(c->api->priv, OA_LOG_INFO,
                                "source: HDMI HDR tail applied timing=%d picmode=%d",
                                timing, dbmode);
                } else {
                    (void)pq->set_hdr_mode(0);
                    c->api->log(c->api->priv, OA_LOG_WARN,
                                "source: HDMI HDR tail failed; SDR pipeline");
                }
            }
            if (!done) {
                int sdr_done = 0;

                (void)pq->set_hdr_mode(0);
                if (pq->set_rgb_only)
                    (void)pq->set_rgb_only(0);
                /* SDR common tail (stock RestoreToDefault runs it for
                 * SDR too): re-pushes VD/NR/sharpness/white/black,
                 * colour-compensation and skin data plus SDR dynamic
                 * contrast. Without it the MPFW bank keeps the last
                 * HDR session's values (skin tones off on SDR). The
                 * tail itself issues SetHdmiPC+SetIPCSC in stock
                 * order; fall back to that pair when unavailable. */
                if (pq->apply_quality)
                    (void)pq->apply_quality(0, 20);
                if (pq->apply_sdr_tail) {
                    int dbmode = hdr_picmode(c);
                    int sw6 = cold_viu_call(c, OA_VIU_CALL_SYNCINFO_WORD, 0, 1, 6);
                    int w = sw6 > 0 ? (sw6 & 0xffff) : 0;
                    int timing = w >= 3840 ? 11 : w >= 1920 ? 10 : 9;

                    if (pq->apply_sdr_tail(timing, dbmode) == 0) {
                        sdr_done = 1;
                        c->api->log(c->api->priv, OA_LOG_INFO,
                                    "source: HDMI SDR tail applied timing=%d picmode=%d", timing,
                                    dbmode);
                    } else {
                        c->api->log(c->api->priv, OA_LOG_WARN,
                                    "source: HDMI SDR tail failed; CSC pair only");
                    }
                }
                if (!sdr_done) {
                    if (pq->set_hdmi_pc)
                        (void)pq->set_hdmi_pc(1);
                    (void)pq->set_ipcsc(path);
                }
            }
            if (pq->get_hdr_status(&st) == 0)
                c->api->log(c->api->priv, OA_LOG_INFO,
                            "source: HDMI HDR status=%d", st);
            c->api->release(c->api->priv, OA_SVC_PLAT_PQ);
        }
    }
    c->last_hdr = hdr_on;
    return hdr_on;
}

static void hdmi_frontend_config(struct ctx *c, int viu);

static int drm_connect(struct ctx *c, int dev, int type);
static void drm_disconnect(struct ctx *c, int type);
static int change_input(struct ctx *c, int type);
static int cold_crop_fix(struct ctx *c);

static int iface_inactive_source(int saved_position);
static int resolve_saved_handle(struct ctx *c, int position, uint32_t *handle);

/* Track the saved tuner view position while TV is displayed
 * (InputManager+0x90 equivalent for the loss policy). */
static void track_tuner_position(struct ctx *c)
{
    const oa_tuner_iface *tuner = c->api->lookup
        ? c->api->lookup(c->api->priv, OA_SVC_TUNER, 1) : NULL;
    uint32_t handle = tuner && tuner->selected ? tuner->selected() : 0;
    int pos = -1;
    if (tuner && c->api->release)
        c->api->release(c->api->priv, OA_SVC_TUNER);
    if (!handle) {
        /* No tuner service selected yet this boot: fall back to
         * the first resolvable position (see below). */
        uint32_t h0 = 0;
        if (c->loss.tuner_position < 0 &&
            resolve_saved_handle(c, 0, &h0) == 0 && h0)
            c->loss.tuner_position = 0;
        return;
    }
    {
        const oa_channel_iface *channels = c->api->lookup
            ? c->api->lookup(c->api->priv, OA_SVC_CHANNELS, 1) : NULL;
        const struct oa_channel_snapshot *snapshot =
            channels && channels->snapshot ? channels->snapshot() : NULL;
        if (snapshot &&
            oa_tuner_position_of_handle(snapshot, handle, &pos) == 0)
            c->loss.tuner_position = pos;
        if (channels && c->api->release)
            c->api->release(c->api->priv, OA_SVC_CHANNELS);
        if (pos >= 0)
            return;
    }
    {
        const oa_service_list_iface *services = c->api->lookup
            ? c->api->lookup(c->api->priv, OA_SVC_SERVICE_LIST, 1) : NULL;
        const struct oa_service_list *list =
            services && services->snapshot ? services->snapshot() : NULL;
        if (list && list->rows && list->count > 0 &&
            oa_tuner_position_of_service_handle(list, NULL, list->count,
                                                handle, &pos) == 0)
            c->loss.tuner_position = pos;
        if (services && c->api->release)
            c->api->release(c->api->priv, OA_SVC_SERVICE_LIST);
    }
    if (c->loss.tuner_position < 0) {
        /* No tuner service selected yet this boot: stock keeps a
         * saved position (+0x90); the closest equivalent is the
         * first resolvable position. */
        uint32_t h0 = 0;
        if (resolve_saved_handle(c, 0, &h0) == 0 && h0)
            c->loss.tuner_position = 0;
    }
}

static void video_poll_tick(void *ud)
{
    struct ctx *c = ud;
    if (!c || !c->enabled)
        return;
    if (c->loss_lock_type != c->current) {
        c->loss_lock_type = c->current;
        c->loss_had_lock = 0;
    }
    if (c->current == 0 && c->inactive_enabled &&
        ++c->loss_track_ticks >= 20) {
        c->loss_track_ticks = 0;
        track_tuner_position(c);
    }
    int viu = c->current >= 0 ? oa_source_viu_type(c->current) : -1;
    if (viu < 14 || viu > 17)
        return;
    if (c->vin_ready_edge) {
        c->crop_pulsed = 0;
        /* RX lock edge (iface poll): format may have changed under us
         * (SDR<->HDR). Refetch desc with current timing, then CSC+HDR.
         * VIN-ready ticks may never accumulate for a format the stale
         * desc rejects, so the edge — not tick stability — drives this. */
        int drc;
        c->vin_ready_edge = 0;
        {
            /* Resolution/format change on the same input: kernel
             * mode-detect can latch the scaler zoomed (same
             * stale-latch as after AV excursions). Queue the
             * reconnect relatch only on an actual format change
             * (active size or syncinfo w2 below, HDR state after
             * the refetch): a same-format relock (HPD pulse drop)
             * needs no relatch — the refetch + crop fix already
             * corrected VidSetting, and reconnecting would drop
             * the lock again (observed ~14 s churn after reload). */
            int sw6 = cold_viu_call(c, OA_VIU_CALL_SYNCINFO_WORD, 0, 1, 6);
            int aw = sw6 > 0 ? (sw6 & 0xffff) : 0;
            int ah = sw6 > 0 ? ((sw6 >> 16) & 0xffff) : 0;
            if (aw > 0 && ah > 0) {
                if (c->last_active_w > 0 &&
                    (aw != c->last_active_w || ah != c->last_active_h))
                    c->crop_reconnect_pending = 1;
                c->last_active_w = aw;
                c->last_active_h = ah;
            }
            /* Syncinfo word 2 flips with SDR<->HDR format at
             * constant size (1 SDR, 10 HDR on Deck) — the reliable
             * format-change signal; extra-info HDR flag can be
             * stale mid-transition. */
            int sw2 = cold_viu_call(c, OA_VIU_CALL_SYNCINFO_WORD, 0, 1, 2);
            if (sw2 > 0) {
                if (c->last_sync_w2 >= 0 && sw2 != c->last_sync_w2)
                    c->crop_reconnect_pending = 1;
                c->last_sync_w2 = sw2;
            }
        }
        drc = drm_connect(c, 0, viu);
        c->api->log(c->api->priv, drc == 0 ? OA_LOG_INFO : OA_LOG_WARN,
                    "source: desc refetch on RX edge rc=%d type=%d",
                    drc, c->current);
        (void)hdmi_csc_apply(c, c->current);
        {
            int hon = hdmi_hdr_apply(c, c->current);
            /* SDR<->HDR flips at constant size also leave the
             * scaler zoom-latched (mode-detect rebuild); queue
             * the reconnect relatch when HDR state changed. */
            if (c->last_hdr >= 0 && hon != c->last_hdr)
                c->crop_reconnect_pending = 1;
            c->last_hdr = hon;
            if (hon == 0)
                c->hdr_retry_ticks = 15;
        }
        if (c->api->emit) {
            oa_source_event ev = { .type = (uint8_t)c->current };
            c->api->emit(c->api->priv, OA_TOPIC_SOURCE, &ev);
        }
    }
    int ready = poll_vin_ready(c);
    if (ready == 1) {
        c->video_errors = 0;
        c->video_hidden_ticks = 0;
        if (c->video_ready_ticks < 2)
            c->video_ready_ticks++;
        if (!c->loss_had_lock && c->video_ready_ticks >= 2) {
            int tgt;
            c->loss_had_lock = 1;
            /* Bookkeeping for the loss policy: previous external
             * was TV (-1); record the saved tuner position. If
             * TV was never displayed this boot, resolve it from
             * the tuner's current selection now. */
            if (c->loss.tuner_position < 0)
                track_tuner_position(c);
            (void)oa_source_loss_connected(&c->loss, -1, c->current,
                                           c->loss.tuner_position, &tgt);
        }
        /* A late mode-detect after an input excursion (e.g. AV ->
         * HDMI) can rebuild the scaler crop after our connect-time
         * correction, leaving the picture zoomed with no new RX
         * edge to retrigger. Re-check the crop end against live
         * syncinfo every ~2 s while shown; no-op when correct. */
        if (++c->crop_check_ticks >= 40) {
            c->crop_check_ticks = 0;
            if (!c->video_hidden)
                (void)cold_crop_fix(c);
            /* Settled resolution changes can complete without a
             * VIN ready edge (or after our edge-time syncinfo
             * read). Re-check active size here; a change queues
             * the reconnect relatch below. */
            int sw6 = cold_viu_call(c, OA_VIU_CALL_SYNCINFO_WORD, 0, 1, 6);
            if (sw6 > 0) {
                int aw = sw6 & 0xffff;
                int ah = (sw6 >> 16) & 0xffff;
                if (aw > 0 && ah > 0) {
                    if (c->last_active_w > 0 &&
                        (aw != c->last_active_w || ah != c->last_active_h))
                        c->crop_reconnect_pending = 1;
                    c->last_active_w = aw;
                    c->last_active_h = ah;
                }
            }
            {
                int sw2 = cold_viu_call(c, OA_VIU_CALL_SYNCINFO_WORD, 0, 1, 2);
                if (sw2 > 0) {
                    if (c->last_sync_w2 >= 0 && sw2 != c->last_sync_w2)
                        c->crop_reconnect_pending = 1;
                    c->last_sync_w2 = sw2;
                }
            }
            /* HDMI extra-info (AVI/DRAM) can lag the RX lock by
             * seconds after an HPD pulse (Deck modeset at resume):
             * the show-edge apply reads empty then and HDR never
             * applies (washed-out picture) until a manual
             * re-select. Retry CSC+HDR here while HDR is not
             * applied, bounded to ~30 s after each show/RX edge;
             * on success queue the reconnect relatch so the
             * scaler reprograms with the settled format. */
            if (c->last_hdr == 0 && c->hdr_retry_ticks > 0) {
                int prev_hdr = c->last_hdr;
                int hon;

                c->hdr_retry_ticks--;
                (void)hdmi_csc_apply(c, c->current);
                hon = hdmi_hdr_apply(c, c->current);
                if (hon > 0 && prev_hdr == 0)
                    c->crop_reconnect_pending = 1;
                if (hon == 0 && c->api->emit) {
                    /* Refresh the UI source overlay while muted:
                     * the user sees "Input: HDMI 1" instead of a
                     * bare black/snapshot screen. */
                    oa_source_event ev = {.type = (uint8_t)c->current};

                    c->api->emit(c->api->priv, OA_TOPIC_SOURCE, &ev);
                }
            }
        }
        /* After a non-HDMI excursion (e.g. BACK/AV -> HDMI1), the
         * kernel mode-detect that fires on Deck relock latches the
         * scaler hardware with the transposed crop; VidSetting word
         * writes do not relatch it (zoom persisted with words
         * correct). One full re-select sequence (HPD pulse +
         * disconnect/connect) after lock settles reprograms it —
         * the same sequence that demonstrably fixes the zoom. */
        if (!c->video_hidden && c->crop_reconnect_pending &&
            !c->crop_pulsed && c->video_ready_ticks >= 2) {
            c->crop_pulsed = 1;
            c->crop_reconnect_pending = 0;
            {
                struct timespec ts;
                if (clock_gettime(CLOCK_MONOTONIC, &ts) == 0)
                    c->crop_cooldown_until_ms =
                        (long)ts.tv_sec * 1000L + ts.tv_nsec / 1000000L + 8000L;
            }
            c->api->log(c->api->priv, OA_LOG_WARN,
                        "source: crop relatch via reconnect type %d",
                        c->current);
            {
                int type = c->current;

                /* Self-inflicted reconnect, not a disconnect: clear
                 * the loss-policy lock flag so a slow PC re-train
                 * (>4 s at tick 80) after our own HPD pulse cannot
                 * fire the tuner fallback. Stock's fallback triggers
                 * are HPD cable-unplug and CEC 0x9D, not VIN-ready
                 * loss (SOURCE-LOSS-FALLBACK-2026-11-12 s7). Relock
                 * re-arms loss_had_lock in the ready==1 path. */
                c->loss_had_lock = 0;
                (void)hdmi_video_set_hidden(c, 1);
                drm_disconnect(c, viu);
                vin_slot_disconnect(c);
                c->current = -1;
                (void)change_input(c, type);
            }
        }
        /* Lock settled: show the plane and reapply CSC/HDR. Desc
         * refetch is driven by the RX-ready edge above, not by
         * ready-tick stability. The first settled tick also
         * force-shows once (start_show_done): after a reload our
         * cache says shown while the hardware plane may still
         * be muted from the previous incarnation. */
        /* Stock keeps the plane muted until the format settles
         * (STR snapshot covers acquisition): when syncinfo already
         * reports HDR (word2) but extra-info has not arrived yet,
         * stay hidden — showing now presents transitional garbage
         * (green/static) for seconds. The periodic retry above
         * applies HDR when infoframes land; bounded because the
         * retry window exhausts (then show as before). */
        int hdr_pending = c->last_sync_w2 == 10 && c->last_hdr == 0 && c->hdr_retry_ticks > 0;
        if (c->video_ready_ticks >= 2 && !hdr_pending && (c->video_hidden || !c->start_show_done)) {
            int was_hidden = c->video_hidden;
            if (hdmi_video_set_hidden(c, 0) == 0) {
                c->start_show_done = 1;
                if (was_hidden) {
                    int hon;

                    (void)hdmi_csc_apply(c, c->current);
                    hon = hdmi_hdr_apply(c, c->current);
                    if (hon == 0)
                        c->hdr_retry_ticks = 15;
                }
            }
        } else if (c->video_ready_ticks >= 2 && !c->video_hidden && c->video_mute_failed) {
            /* Signal returned after a fail-open show: reapply CSC once. */
            c->video_mute_failed = 0;
            (void)hdmi_csc_apply(c, c->current);
            hdmi_hdr_apply(c, c->current);
        }
    } else {
        /* Decay, don't reset: the ready query flaps on some
         * timings (extra-info empty), and a hard reset here
         * wedges the plane hidden forever (streak never
         * reaches 2). Sustained loss still decays to 0. */
        if (c->video_ready_ticks > 0)
            c->video_ready_ticks--;
        if (ready == 0) {
            c->video_errors = 0;
            if (!c->video_hidden && !c->video_mute_failed)
                (void)hdmi_video_set_hidden(c, 1);
        } else if (++c->video_errors >= 10 && c->video_hidden) {
            c->api->log(c->api->priv, OA_LOG_WARN,
                        "source: HDMI status unavailable; showing video");
            (void)hdmi_video_set_hidden(c, 0);
        }
        if (ready == 0 && c->video_hidden) {
            /* Bounded no-lock recovery: a select during startup/intro can
             * leave the receiver unlocked indefinitely, which would keep
             * the plane muted (permanent black) forever. Tick is 50 ms:
             * re-pulse HPD once at ~4 s, fail open at ~12 s. */
            if (++c->video_hidden_ticks >= 240) {
                c->api->log(c->api->priv, OA_LOG_WARN,
                            "source: HDMI no lock after retry; showing video");
                if (hdmi_video_set_hidden(c, 0) == 0) {
                    (void)hdmi_csc_apply(c, c->current);
                    hdmi_hdr_apply(c, c->current);
                    /* Stay shown until the next select: re-hiding on the
                     * next lost poll would blink muted/shown forever on
                     * genuine no-signal. */
                    c->video_mute_failed = 1;
                }
            } else if (c->video_hidden_ticks == 80 && !c->video_retried) {
                /* No tuner fallback on VIN-ready loss: stock triggers
                 * are HPD cable-unplug (status 4) and CEC 0x9D, not
                 * RX status (SOURCE-LOSS-FALLBACK-2026-11-12 s7); our
                 * own HPD pulse/relatch makes the PC dark >4 s and
                 * the old branch switched to TV every time. CEC 0x9D
                 * (cec.inactive_fallback) covers Deck sleep; a peer
                 * that only drops signal gets the retry + fail-open
                 * and the UI no-signal dialog. */
                c->video_retried = 1;
                c->api->log(c->api->priv, OA_LOG_WARN,
                            "source: HDMI no lock; HPD re-handshake retry");
                hdmi_frontend_config(c, viu);
            }
        }
    }
}

static void hdmi_video_watch_stop(struct ctx *c, int show)
{
    if (c->video_timer) {
        c->api->timer_del(c->api->priv, c->video_timer);
        c->video_timer = 0;
    }
    c->video_ready_ticks = 0;
    c->video_errors = 0;
    if (show && c->video_hidden)
        (void)hdmi_video_set_hidden(c, 0);
}

static void hdmi_video_watch_start(struct ctx *c)
{
    if (c->video_timer)
        return;
    c->video_ready_ticks = 0;
    c->video_errors = 0;
    c->video_timer = c->api->timer_add(c->api->priv, 50, 50,
                                       video_poll_tick, c);
    if (!c->video_timer) {
        c->api->log(c->api->priv, OA_LOG_WARN,
                    "source: HDMI signal poll timer unavailable");
        if (c->video_hidden)
            (void)hdmi_video_set_hidden(c, 0);
    }
}

/* plat_drm_connect_dpsource @0x92cbe0: fd = Get_DrmDeviceId(0),
 * plane = VideoPath_to_PlaneType(path), pinfo = Get_DrmPlaneInfo(plane),
 * desc = plat_drm_get_dpsource(path, type), desc[1] = pinfo[0], then
 * Hal_Video_Drm_Set_DpSource(fd, desc[0], desc[1], desc[2]) — whose
 * 420B stack copy in practice carries the full fetched desc (stock
 * trace: plane=0x37, physY and tail=0x1234abcd present). We send the
 * fetched struct raw instead of the 3-word HAL wrapper (which left
 * plane word = fetched word1 = 0 and ENOENT'd in the kernel). */
/* Bounded wait for the HDMI receiver to lock the newly selected input
 * before the DPSource fetch. Fetched immediately after S_INPUT/start,
 * descriptor words 3/4 still carry the previous port's htotal/vtotal,
 * which the kernel latches verbatim into modeinfo (vertical bars).
 * Returns 1 when ready was seen; 0 on timeout or when the status poll
 * is unavailable (the caller then zeroes the timing words). */
static int wait_vin_ready(struct ctx *c, int viu)
{
    if (viu < 14 || viu > 18) return 0;
    /* 120 x 50 ms = 6 s: at cold boot the Deck receiver took ~3 s to
     * lock after S_INPUT (2 s budget timed out into zeroed timing and
     * VIU garbage stripes on the panel). */
    for (int i = 0; i < 120; i++) {
        int ready = poll_vin_ready(c);
        if (ready == 1) return 1;
        if (ready < 0) return 0;
        if (i < 119 && c->h->delay_ms) c->h->delay_ms(50);
    }
    return 0;
}

/* Cold-boot HDMI bring-up (source.cold_bringup, coldfull profile only).
 * At cold boot the kernel extsrc modeinfo still carries its 720x480
 * defaults into the G_EXT fetch (words 7/8 and the repeated timing
 * blocks at 0x10/0x1f/0x50 are zero), so the submitted descriptor
 * leaves the VIU scaler unprogrammed (test pattern). Stock aurora
 * avoids this because its stack buffer carries the previous fetch's
 * timing blocks. We overlay the recovered timing blocks for the
 * 4400x2250@60 mode this set's sources run (words verified against
 * the stock-runtime kernel descriptor dump, 2026-12-16) and then run
 * the kernel mode rebuild stock performs via VIU_set_vid
 * (OpenFr2ip + plane commits + FindMode/ConfigMode_HDMI/SetVID
 * through oa-viu). Runtime takeover never enables this: stock has
 * already populated the kernel state. */
/** @brief Repair cold HDMI descriptor geometry using the live receiver timing. */
static int cold_overlay_timing(struct ctx *c, uint32_t *src)
{
    uint32_t aw = 3840u, ah = 2160u;
    /* Active size from live syncinfo (word 6: low16=h_active,
     * high16=v_active): the fetch returns kernel 720x480
     * placeholder defaults there, and hardcoding 3840 cropped a
     * 4096x2160 source. Fall back to 3840x2160 when unavailable. */
    int sw6 = cold_viu_call(c, OA_VIU_CALL_SYNCINFO_WORD, 0, 1, 6);
    int have_sync = oa_source_vin_active_size(sw6, &aw, &ah);
    /* Totals flicker by a line or two during HDR lock acquisition
     * (2250 vs 2251 observed); accept near matches and force exact.
     * Both 3840x2160 (CEA) and 4096x2160 (DCI, e.g. owner PC on
     * HDMI2) use 4400x2250 totals. */
    if (src[3] < 4398u || src[3] > 4402u || src[4] < 2248u || src[4] > 2252u) {
        /* Non-4K totals: fetched totals/porches are live (e.g.
         * 2200x1125 at 1080p) but the fetched active words carry
         * the same kernel 720x480 placeholders as at 4K. Sending
         * them latches a wrong scaler window in kernel modeinfo
         * (1080p on HDMI2 corner-zoomed, crop relatch could not
         * repair it). Force active words from live syncinfo only,
         * keep the fetched timing block untouched. */
        if (!have_sync)
            return 0;
        src[7] = aw;
        src[8] = ah;
        src[0x1b] = aw;
        src[0x1c] = ah;
        src[0x53] = aw;
        src[0x54] = ah;
        return 1;
    }
    src[3] = 4400u;
    src[4] = 2250u;
    /* Active words always come from live syncinfo: the fetch
     * returns kernel 720x480 placeholder defaults there even on
     * live relocks. Timing/porch words are filled only when zero
     * (cold-boot fetch): at runtime the fetched blocks carry the
     * live mode's porches (e.g. 4096x2160 differs from the 3840
     * CEA values below), and forcing CEA porches cropped the
     * picture after resolution changes. Depth/format words
     * (0xb/0xc) likewise preserved when fetched nonzero. */
    const uint32_t ov[][2] = {
        { 7, aw }, { 8, ah }, { 9, 1u },
        { 0x1b, aw }, { 0x1c, ah },
        { 0x53, aw }, { 0x54, ah },
        { 0x68, 0x1234abcdu },
    };
    for (size_t i = 0; i < sizeof ov / sizeof ov[0]; i++)
        src[ov[i][0]] = ov[i][1];
    const uint32_t ovz[][2] = {
        { 0x10, 2250u }, { 0x11, 0x20f1cu }, { 0x12, 6000u },
        { 0x13, 1u }, { 0x14, 1u }, { 0x15, 1u },
        { 0x18, 82u }, { 0x19, 79u }, { 0x1a, 17u },
        { 0x1f, 4400u }, { 0x20, 2250u }, { 0x21, 0x20f1cu },
        { 0x22, 6000u }, { 0x23, 1u }, { 0x24, 1u }, { 0x25, 1u },
        { 0x50, 82u }, { 0x51, 79u }, { 0x52, 17u },
        { 0x57, 4400u }, { 0x58, 2250u }, { 0x59, 0x20f1cu },
        { 0x5a, 6000u }, { 0x5b, 1u }, { 0x5c, 1u }, { 0x5d, 1u },
    };
    for (size_t i = 0; i < sizeof ovz / sizeof ovz[0]; i++)
        if (src[ovz[i][0]] == 0)
            src[ovz[i][0]] = ovz[i][1];
    if (src[0xb] == 0)
        src[0xb] = 8u;
    if (src[0xc] == 0)
        src[0xc] = 2u;
    return 1;
}

static int cold_viu_call(struct ctx *c, int fn, int a0, int a1, int a2)
{
    struct oa_viu_call call;
    int fd = open("/dev/oa-viu", O_RDWR | O_CLOEXEC);
    int rc;
    if (fd < 0)
        return -1;
    memset(&call, 0, sizeof call);
    call.fn = fn;
    call.a0 = a0;
    call.a1 = a1;
    call.a2 = a2;
    rc = ioctl(fd, OA_VIU_IOC_CALL, &call) < 0 ? -errno : call.rc;
    close(fd);
    c->api->log(c->api->priv, OA_LOG_INFO,
                "source: cold oa-viu call fn=%d a0=%d rc=%d", fn, a0, rc);
    return rc;
}

/* Re-apply the scaler crop end from live RX syncinfo when the
 * kernel callback rebuilt it transposed (see cold_post_connect).
 * No-op when correct or when cold bring-up is off. */
static int cold_crop_fix(struct ctx *c)
{
    int sw6, h, v, w8, w9;
    if (!c->cold_bringup)
        return 0;
    sw6 = cold_viu_call(c, OA_VIU_CALL_SYNCINFO_WORD, 0, 1, 6);
    h = sw6 > 0 ? (sw6 & 0xffff) : 0;
    v = sw6 > 0 ? ((sw6 >> 16) & 0xffff) : 0;
    if (h <= 0 || v <= 0)
        return 0;
    w8 = cold_viu_call(c, OA_VIU_CALL_VIDSETTING_WORD, 0, 8, 0);
    w9 = cold_viu_call(c, OA_VIU_CALL_VIDSETTING_WORD, 0, 9, 0);
    if (w8 == h && w9 == v)
        return 0;
    c->api->log(c->api->priv, OA_LOG_WARN,
                "source: cold VidSetting crop %dx%d != syncinfo "
                "%dx%d; correcting", w8, w9, h, v);
    (void)cold_viu_call(c, OA_VIU_CALL_VIDSETTING_WRITE, 0, 8, h);
    (void)cold_viu_call(c, OA_VIU_CALL_VIDSETTING_WRITE, 0, 9, v);
    (void)cold_viu_call(c, OA_VIU_CALL_VIDSETTING_WRITE, 0, 22, h);
    (void)cold_viu_call(c, OA_VIU_CALL_VIDSETTING_WRITE, 0, 23, v);
    /* Re-run the plane commits + HDMI mode config so the scaler
     * hardware latches the corrected VidSetting (SetVID alone
     * early-returns on its state-byte gate; the SETPLANE commit
     * path is what rebuilds the scaler setting at connect). A
     * kernel mode-detect after an AV excursion reprograms the
     * scaler with the transposed crop; word writes alone do not
     * relatch it (zoom persisted with words correct). */
    {
        static const uint32_t layouts[2][4] = {
            { 1920, 1080, 1920, 1080 },
            { 3840, 2160, 1920, 1080 },
        };
        int fd = ensure_drm_fd(c);
        uint32_t pinfo[12];
        int li;
        memset(pinfo, 0, sizeof pinfo);
        if (c->h->drm_plane_info)
            c->h->drm_plane_info(0x37, pinfo);
        if (fd >= 0) {
            for (li = 0; li < 2; li++) {
                uint32_t b7[12] = {
                    pinfo[0] ? pinfo[0] : 0x37u, pinfo[1], pinfo[2], 0, 0, 0,
                    layouts[li][0], layouts[li][1], 0, 0,
                    layouts[li][2] << 16, layouts[li][3] << 16
                };
                (void)ioctl(fd, 0xc03064b7UL, b7);
            }
        }
    }
    (void)cold_viu_call(c, OA_VIU_CALL_CONFIG_MODE_HDMI, 0, 0, 0);
    (void)cold_viu_call(c, OA_VIU_CALL_SET_VID, 0, 0, 0);
    return 1;
}

static void cold_post_connect(struct ctx *c, const uint32_t *pinfo)
{
    int fd = ensure_drm_fd(c);
    /* Stock VIU commits the plane after connect (Hal_Video_Drm_
     * Set_VideoSize); the commits also drive the kernel framebuffer
     * update path that rebuilds the scaler setting. Two layouts as
     * probed live (fb from DrmInit plane info). */
    static const uint32_t layouts[2][4] = {
        { 1920, 1080, 1920, 1080 },
        { 3840, 2160, 1920, 1080 },
    };
    if (!c->cold_bringup)
        return;
    (void)cold_viu_call(c, OA_VIU_CALL_OPEN_FR2IP, 0, 0, 0);
    if (fd >= 0) {
        int li;
        for (li = 0; li < 2; li++) {
            uint32_t b7[12] = {
                pinfo[0] ? pinfo[0] : 0x37u, pinfo[1], pinfo[2], 0, 0, 0,
                layouts[li][0], layouts[li][1], 0, 0,
                layouts[li][2] << 16, layouts[li][3] << 16
            };
            int rc = ioctl(fd, 0xc03064b7UL, b7);
            c->api->log(c->api->priv, OA_LOG_INFO,
                        "source: cold SETPLANE fb=%u lay=%d rc=%d errno=%d",
                        pinfo[2], li, rc, errno);
        }
    }
    (void)cold_viu_call(c, OA_VIU_CALL_FIND_MODE, 0, 0, 0);
    (void)cold_viu_call(c, OA_VIU_CALL_CONFIG_MODE_HDMI, 0, 0, 0);
    (void)cold_viu_call(c, OA_VIU_CALL_SET_VID, 0, 0, 0);
    /* The kernel callback rebuilds the scaler crop-end words
     * (VidSetting +0x20/+0x24 and the +0x58/+0x5c pair) from its
     * syncinfo cache, which at cold boot holds the transposed
     * 1920x1080 values and stretches the picture (stock runtime
     * syncinfo carries the true active size). Restore the crop end
     * from the live RX syncinfo (word 6: low half = h_active,
     * high half = v_active, VPL_SRC_GetSyncInfo2 layout; the same
     * word carries htotal/vtotal in word 7) when it disagrees,
     * then re-apply with SetVID. Values are derived from the
     * running input, not hardcoded. */
    cold_crop_fix(c);
}

static int drm_connect(struct ctx *c, int dev, int type)
{
    int drm_dev = c->h->drm_device_id ? c->h->drm_device_id(0) : -1;
    int plane = c->h->drm_plane_type ? c->h->drm_plane_type(dev) : -1;
    if (drm_dev < 0) {
        drm_dev = ensure_drm_fd(c);
        if (drm_dev < 0)
            return -1;
    }
    if (plane < 0)
        plane = 0x37; /* video plane (DP/VIU main) */
    uint32_t pinfo[12];
    memset(pinfo, 0, sizeof pinfo);
    if (c->h->drm_plane_info) c->h->drm_plane_info(plane, pinfo);

    uint32_t src[0x69];
    memset(src, 0, sizeof src);
    /* HDMI: wait for receiver lock so the fetch returns this port's
     * timing words; stock sends them unzeroed (full 420-byte desc).
     * Only on timeout/unavailable (or non-HDMI) keep the zeroing that
     * avoids latching a previous port's htotal/vtotal into modeinfo.
     * The kernel tail magic at word 0x68 (0x1234abcd) is kept either way. */
    int locked = wait_vin_ready(c, type);
    if (drm_get_dpsource(c, dev, type, src) != 0) {
        c->api->log(c->api->priv, OA_LOG_WARN,
                    "source: dpsrc fetch failed type=%d locked=%d errno=%d",
                    type, locked, errno);
        return -1;
    }
    src[1] = pinfo[0] ? pinfo[0] : 0x37;
    uint32_t fact_w = src[7], fact_h = src[8];
    if (!locked)
        memset(&src[2], 0, 7 * sizeof src[0]);
    if (c->cold_bringup && type >= 14 && type <= 18 &&
        cold_overlay_timing(c, src))
        c->api->log(c->api->priv, OA_LOG_INFO,
                    "source: cold timing overlay applied (%ux%u)",
                    src[3], src[4]);
    c->desc_zeroed = !locked;
    c->api->log(c->api->priv, OA_LOG_INFO,
                "source: dpsrc type=%d code=%u plane=%u geom=%ux%u fact=%ux%u physY=%08x tail=%08x timing=%s",
                type, src[0], src[1], src[3], src[4], fact_w, fact_h,
                src[0x1c], src[0x68], locked ? "fetched" : "zeroed");
    {
        int rc = set_dpsource_raw(c, drm_dev, src);
        if (rc < 0)
            c->api->log(c->api->priv, OA_LOG_WARN,
                        "source: raw Set_DPSource rc=%d errno=%d code=%u a1=%u a2=%u type=%d",
                        rc, errno, src[0], src[1], src[2], type);
        else if (c->cold_bringup && type >= 14 && type <= 18)
            cold_post_connect(c, pinfo);
        return rc == 0 ? 0 : -1;
    }
}

/* plat_drm_disconnect_dpsource @0x92cce0: same plane lookup, then code 0xe
 * and the plane ID in words 0/1 of the Set_DpSource payload. */
static void drm_disconnect(struct ctx *c, int type)
{
    int drm_dev = c->h->drm_device_id ? c->h->drm_device_id(0) : -1;
    int plane = c->h->drm_plane_type ? c->h->drm_plane_type(0) : -1;
    if (drm_dev < 0) {
        drm_dev = ensure_drm_fd(c);
        if (drm_dev < 0)
            return;
    }
    if (plane < 0)
        plane = 0x37;
    uint32_t pinfo[12];
    memset(pinfo, 0, sizeof pinfo);
    if (c->h->drm_plane_info) c->h->drm_plane_info(plane, pinfo);
    uint32_t src[0x69];
    memset(src, 0, sizeof src);
    if (drm_get_dpsource(c, 0, type, src) != 0)
        return;
    src[0] = 0x0e;
    src[1] = pinfo[0] ? pinfo[0] : 0x37;
    (void)set_dpsource_raw(c, drm_dev, src);
}

/* DEV_SRC_ConfigFrontEndDevice @0x008fc6e0, called by ICE_VideoSelectSource
 * for HDMI sources before PLAT_VIU_ChangeInput only when the stock guard
 * matches (bIsSTRON/resume or extra-info mode 0x0e byte2 == 1). Internal
 * HDMI source types 0x0e..0x11 map to port 0..3 (GPIO ids 204..207, pins
 * 274..277 active-low on this set). Stock clears ratio/scramble, programs
 * extra ctrl 8 with the port byte, drives HPD inactive (high), sets RXCLK by
 * port, waits 500 ms and drives HPD active (low). */
static void hdmi_frontend_config(struct ctx *c, int viu)
{
    if (viu < 14 || viu > 17)
        return;
    int port = viu - 14;
    const struct oa_dev_gpio_io *io =
        c->h->dev_gpio_io ? c->h->dev_gpio_io() : NULL;
    if (!io)
        return;
    struct oa_dev_gpio gpio;
    if (oa_dev_gpio_open(&gpio, io) != 0) {
        c->api->log(c->api->priv, OA_LOG_WARN,
                    "source: HDMI%d HPD gpio open failed", port + 1);
        return;
    }
    /* MHL CD_SENSE high skips the whole front-end config for port 0. */
    if (port == 0) {
        struct oa_gpio_desc mhl;
        int level = 0;
        if (oa_dev_gpio_describe(&gpio, 192, &mhl) == 1 &&
            oa_dev_gpio_get_level(&gpio, mhl.pin, &level) == 0 &&
            level == 1) {
            c->api->log(c->api->priv, OA_LOG_INFO,
                        "source: MHL CD_SENSE high, skip HPD port 0");
            oa_dev_gpio_close(&gpio);
            return;
        }
    }
    if (c->h->hdmi_clr_ratio_scramble)
        (void)c->h->hdmi_clr_ratio_scramble(port);
    struct oa_gpio_desc d;
    if (oa_dev_gpio_describe(&gpio, 204 + port, &d) != 1) {
        c->api->log(c->api->priv, OA_LOG_WARN,
                    "source: HDMI%d hotplug descriptor missing", port + 1);
        oa_dev_gpio_close(&gpio);
        return;
    }
    uint8_t port_byte = (uint8_t)port;
    if (c->h->hdmi_extra_ctrl)
        (void)c->h->hdmi_extra_ctrl(8, &port_byte);
    int inactive = (d.active == 0) ? 1 : 0;
    if (oa_dev_gpio_set_level(&gpio, d.pin, inactive) != 0)
        c->api->log(c->api->priv, OA_LOG_WARN,
                    "source: HDMI%d HPD inactive failed", port + 1);
    if (c->h->hdmi_rxclk)
        (void)c->h->hdmi_rxclk(port, 1);
    if (c->h->delay_ms)
        c->h->delay_ms((int)c->hdmi_hpd_ms);
    if (oa_dev_gpio_set_level(&gpio, d.pin, d.active) != 0)
        c->api->log(c->api->priv, OA_LOG_WARN,
                    "source: HDMI%d HPD active failed", port + 1);
    else
        c->api->log(c->api->priv, OA_LOG_INFO,
                    "source: Toggle HDMI%d HPD Successfully (%ums)",
                    port + 1, c->hdmi_hpd_ms);
    oa_dev_gpio_close(&gpio);
}

/* PLAT_VIU_ChangeInput connect half. Path 0 is the main display path used by
 * this set's Bronlijst. The vendor also disconnects the old source and updates
 * aurora-internal NdVideoSetting/VinParam tables; those are not library calls
 * and are deliberately not guessed here. */
static int change_input(struct ctx *c, int type)
{
    if (!c->enabled)
        return -2;
    /* External video-device numbers run to 0x21 (WiDi=29,
     * APM=30); the mapping table covers the full range. */
    if (type < 0 || type >= 0x22)
        return -1;
    /* Stock ICE_VideoSelectSource maps the external video device
     * (ICE_ExternalGetVideoDevice) to the internal PLAT_VIU source
     * type before PLAT_VIU_ChangeInput (icevid_src_mapping table
     * 0x12d7244): HDMI1 17->17, HDMI2 18->14, HDMI3 19->15,
     * HDMI4 22->16, YPbPr 20->10, VGA 16->19, BACK AV 15->4.
     * Public state/events/audio keep the external video device. */
    int viu = oa_source_viu_type(type);
    if (viu < 0)
        return -1;
    /* PLAT_VIU_ChangeInput's early same-source return. */
    if (c->current == type && c->slot_connected) {
        c->api->log(c->api->priv, OA_LOG_INFO,
                    "source: already type %d (viu %d); slot kept", type, viu);
        return 0;
    }
    if (type != 25 && viu != 25 && viu != 2 && viu != 3) {
        int drm_dev = c->h->drm_device_id ? c->h->drm_device_id(0) : -1;
        if (drm_dev < 0 && ensure_drm_fd(c) < 0) {
            c->api->log(c->api->priv, OA_LOG_ERROR,
                        "source: no DRM device fd available; "
                        "type %d not connected", type);
            return -1;
        }
    }
    /* Leaving the WiDi decoder source (viu 2) for HDMI: the
     * miracast helper's introplay fb0 session may have latched
     * the plane to its (now freed) fb and exited without restore
     * (SIGKILL path) — force the frontend rehandshake below so
     * the HDMI connect fully reprograms the scaler/plane
     * (observed black panel on HDMI after cast, 2026-12-18). */
    if (c->current >= 0 && oa_source_viu_type(c->current) == 2 &&
        viu >= 14 && viu <= 17)
        c->hdmi_frontend_force = 1;
    /* ICE_VideoSelectSource @0x7d5a34: for internal HDMI types 14..17,
     * query PLAT_VIN_GetHDMIExtraInfo(path, 0x0e, buf={port}) and run
     * DEV_SRC_ConfigFrontEndDevice only when the stock guard is true:
     * bIsSTRON (resume) or buf.byte2 == 1. The other guarded global
     * 0x175d5c0 is only read/cleared there in the shipped binary. Both
     * guards are cleared after the HDMI block. */
    if (type != 25 && viu != 25 && viu >= 14 && viu <= 17) {
        unsigned char exb2 = 0;
        if (c->h->hdmi_extra_info) {
            uint32_t ex[9];
            memset(ex, 0, sizeof ex);
            ((unsigned char *)ex)[0] = (unsigned char)(viu - 14);
            if (c->h->hdmi_extra_info(0, 14, ex) == 0)
                exb2 = ((unsigned char *)ex)[2];
        }
        if (c->hdmi_frontend_force || exb2 == 1) {
            c->api->log(c->api->priv, OA_LOG_INFO,
                        "source: frontend rehandshake port=%d force=%d exb2=%u",
                        viu - 14, c->hdmi_frontend_force, exb2);
            hdmi_frontend_config(c, viu);
        } else {
            c->api->log(c->api->priv, OA_LOG_INFO,
                        "source: frontend skipped port=%d exb2=%u",
                        viu - 14, exb2);
        }
        c->hdmi_frontend_force = 0;
    }
    int new_is_hdmi = (viu >= 14 && viu <= 17);
    if (new_is_hdmi) {
        /* Mask the external video plane before disconnecting the old source;
         * the HDMI receiver is unlocked until the new port's mode detect
         * finishes, and the VIU would otherwise show vertical bars. */
        c->video_ready_ticks = 0;
        c->video_errors = 0;
        c->video_mute_failed = 0;
        (void)hdmi_video_set_hidden(c, 1);
    }
    /* PLAT_VIU_ChangeInput disconnects the old path before the type gates. */
    if (c->current >= 0) {
        int old_viu = c->slot_connected ? c->slot_type
                                        : oa_source_viu_type(c->current);
        /* Non-HDMI -> HDMI excursion: kernel mode-detect on the
         * returning relock can latch a transposed scaler crop;
         * poll tick re-latches via one reconnect (see there). */
        if (new_is_hdmi && old_viu >= 0 && old_viu < 14)
            c->crop_reconnect_pending = 1;
        drm_disconnect(c, old_viu);
        if (c->slot_connected) {
            vin_slot_disconnect(c);
        } else if (old_viu == 2 || old_viu == 3) {
            if (c->h->video_dec_stop) c->h->video_dec_stop(0);
            if (c->h->video_dec_close) c->h->video_dec_close(0);
        }
        c->current = -1;
    }
    if (!new_is_hdmi) {
        hdmi_video_watch_stop(c, 1);
        /* Clear any global MPFW HDR/RGBOnly state so it cannot
         * bleed into this (non-HDMI) input. */
        pq_sdr_reset(c);
    }
    if (type == 25 || viu == 25)
        return 0;

    if (viu == 1) {
        if (c->h->sd_video_connect) c->h->sd_video_connect();
        if (drm_connect(c, 0, 1) != 0) return -1;
        if (c->h->video_ext_open) c->h->video_ext_open(0, 1);
    } else if (viu == 2 || viu == 3) {
        /* WiDi (viu 2): presentation is owned by oa-miracast's
         * oa-introplay fb0 path (like the boot intro). Calling
         * NDAL_VideoExt_OpenDevice here latches the plane mux to
         * the decoder input and hides the fb0 frames behind VIU
         * bars (observed on-TV 2026-12-18). */
        if (viu == 3 && c->h->video_ext_open)
            c->h->video_ext_open(0, (unsigned)viu);
    } else {
        /* Force FR2IP close/reopen (ChangeInput 0xe) so the
         * DisplayInit-once flag clears and the next submit
         * re-initializes with the VIU inputtype. Without it the
         * boot-time SwDec DisplayInit keeps DP latched as main
         * and VIU never reaches the panel (stretched DP buffer). */
        {
            uint32_t pre[105];
            int fd = ensure_drm_fd(c);
            memset(pre, 0, sizeof pre);
            pre[0] = 0x0e;
            pre[1] = 0x37;
            if (fd >= 0)
                (void)set_dpsource_raw(c, fd, pre);
        }
        if (vin_slot_connect(c, viu) != 0) {
            hdmi_video_watch_stop(c, 1);
            return -1;
        }
        if (drm_connect(c, 0, viu) != 0) {
            hdmi_video_watch_stop(c, 1);
            return -1;
        }
        if (c->h->video_ext_open)
            c->h->video_ext_open(0, (unsigned)viu);
        /* HDMI PHY setup (aurora plat_vin_slot_set_hdmi_phy):
         * VPLT 0x285 {path,enable} + 0x287 {phy word6} +
         * Hal_Vin_SetPcMode(fd, phy word7). Defaults from
         * plat_vin_slot_init table {0,7,7,1,1,0,4,0,0}:
         * word4=1 (enable), word6=4, word7=0. */
        if (viu >= 14 && viu <= 18 && c->h->vpltio_send) {
            unsigned char phy_path = 0;
            unsigned char phy_enable = 1;
            uint32_t phy_word6 = 4;
            uint32_t info[4];
            memset(info, 0, sizeof info);
            if (c->h->v4l2_info_get)
                c->h->v4l2_info_get(0, info);
            c->h->vpltio_send(0x285, 0, &phy_path, &phy_enable,
                              0, 0, 0, 0, 0);
            c->h->vpltio_send(0x287, 0, &phy_word6, NULL,
                              0, 0, 0, 0, 0);
            if (c->h->vin_set_pc_mode)
                c->h->vin_set_pc_mode((int)info[1], 0);
        }
        if (viu >= 14 && viu <= 17)
            (void)hdmi_csc_apply(c, type);
        /* HDMI colour/HDR: extra info + SetHdmiHDRInfo + HDR mode
         * (hdmi_hdr_apply). A failed read skips the set and does not
         * fail the switch. */
        if (viu >= 14 && viu <= 18)
            hdmi_hdr_apply(c, type);
        /* NOTE: a code-0 DTV submit here would latch the panel
         * mux to VIU via DisplayInit(0)+Connect2Avsync, but the
         * resulting timing is garbage (bands) because
         * FillFrameDataDTV expects DTV-layout desc fields.
         * Left out until the FR2IP VIU latch is understood;
         * see FINDINGS 2026-12-15 source switching. */
    }
    if (new_is_hdmi)
        hdmi_video_watch_start(c);
    c->current = type;
    if (c->api->emit) {
        oa_source_event ev = { .type = (uint8_t)type };
        c->api->emit(c->api->priv, OA_TOPIC_SOURCE, &ev);
    }
    c->api->log(c->api->priv, OA_LOG_INFO,
                "source -> type %d (viu %d vin id %d, %d fd)", type, viu,
                viu >= 0 && viu < 26 ? g_input_id[viu] : -1, c->nfds);
    /* HDMI audio companion. -1/-2 must not fail the video switch
     * or close the VIN fds already opened above. */
    if (c->api->lookup) {
        const oa_audio_source_iface *as =
            c->api->lookup(c->api->priv, OA_SVC_AUDIO_SOURCE, 1);
        if (as) {
            if (as->select_video_type)
                (void)as->select_video_type(type);
            if (c->api->release)
                c->api->release(c->api->priv, OA_SVC_AUDIO_SOURCE);
        }
    }
    return 0;
}

static int select_type(int type)
{
    return g_ctx ? change_input(g_ctx, type) : -1;
}
static int iface_current(void)
{
    return g_ctx ? g_ctx->current : -1;
}
static int iface_available(void)
{
    return g_ctx && g_ctx->h ? 1 : 0;
}
static int iface_diag(int *drm_dev, int *plane, unsigned *info4, unsigned *fd9)
{
    struct ctx *c = g_ctx;
    if (!c || !c->h)
        return -1;
    if (drm_dev)
        *drm_dev = c->h->drm_device_id ? c->h->drm_device_id(0) : -1;
    if (plane)
        *plane = c->h->drm_plane_type ? c->h->drm_plane_type(0) : -1;
    if (info4) {
        memset(info4, 0, 4 * sizeof *info4);
        if (c->h->v4l2_info_get) c->h->v4l2_info_get(0, info4);
    }
    if (fd9) {
        memset(fd9, 0, 9 * sizeof *fd9);
        if (c->h->v4l2_fd_get) c->h->v4l2_fd_get(fd9);
    }
    return 0;
}

/* Restore the persisted input (m_current_source slot -> type).
 * Called from m_start and deferred from iface_video_status when
 * the settings service was not yet up at start (boot race).
 * Returns 1 when a persisted input was connected. */
static int restore_persisted_source(struct ctx *c)
{
    static const int slot_type[20] = {
        [0] = 0, [3] = 15, [5] = 17, [6] = 18, [7] = 19,
        [9] = 20, [10] = 16,
    };
    int slot = -1, type;
    const oa_settings_iface *set =
        c->api->lookup(c->api->priv, OA_SVC_SETTINGS, 1);
    if (!set)
        return 0;
    {
        int v = -1;
        if (set->get_int("m_current_source", &v) == 0 && v >= 0 && v < 20)
            slot = v;
    }
    c->api->release(c->api->priv, OA_SVC_SETTINGS);
    type = slot >= 0 ? slot_type[slot] : -1;
    if (type < 0)
        return 0;
    c->api->log(c->api->priv, OA_LOG_INFO,
                "source: restoring persisted input slot %d type %d",
                slot, type);
    (void)change_input(c, type);
    return c->current == type;
}

/* Read-only HDMI RX status. The caller polls; this never switches a source.
 * The direct GET must ignore error_idx: the target kernel leaves it equal to
 * count on success, matching Hal_Vin_GetHdmiStatus. */
static int iface_video_status(void)
{
    struct ctx *c = g_ctx;
    if (!c || !c->vin_enabled || !c->vin_io || !c->vin_io->open ||
        !c->vin_io->read)
        return -1;
    if (c->current < 0 && c->enabled && !c->restore_tried) {
        c->restore_tried = 1;
        if (restore_persisted_source(c))
            return 1;
    }
    if (c->vin_fd < 0) {
        c->vin_fd = c->vin_io->open(c->vin_io->context);
        if (c->vin_fd < 0) {
            if (!c->vin_error_logged) {
                c->api->log(c->api->priv, OA_LOG_WARN,
                            "source: HDMI RX status open failed");
                c->vin_error_logged = 1;
            }
            return -1;
        }
    }
    uint32_t words[OA_SOURCE_VIN_WORDS];
    memset(words, 0, sizeof words);
    int rc = oa_source_vin_poll(c->vin_io, c->vin_fd, words);
    if (rc < 0) {
        if (!c->vin_error_logged) {
            c->api->log(c->api->priv, OA_LOG_WARN,
                        "source: HDMI RX status read failed (%d)", rc);
            c->vin_error_logged = 1;
        }
        close_vin_status(c);
        return -1;
    }
    c->vin_error_logged = 0;
    if (rc != c->vin_ready) {
        int was = c->vin_ready;
        c->vin_ready = rc;
        c->api->log(c->api->priv, OA_LOG_INFO,
                    "source: HDMI RX video %s (w0=%u)",
                    rc ? "ready" : "lost", words[0]);
        /* Lock acquisition edge: format may have changed (SDR<->HDR);
         * poll tick refetches desc + reapplies CSC/HDR from here. */
        if (rc == 1 && was != 1)
            c->vin_ready_edge = 1;
    }
    return rc;
}

struct inactive_ctx {
    struct ctx *mod;
    const oa_tuner_iface *tuner;
    uint32_t handle;
};

static int inactive_select_dtv(void *context)
{
    struct inactive_ctx *i = context;
    return change_input(i->mod, 0);
}

static int inactive_select_tuner(void *context, int position)
{
    (void)position;
    struct inactive_ctx *i = context;
    return i->tuner->select(i->handle);
}

/* Gated CEC 0x9D fallback: resolve the active-list position to a service
 * handle, connect DTV, then select the service. The caller only invokes this
 * while an external source is displayed. */
/* The runtime active list is authoritative; the stored settingsDB inventory
 * is the fallback when no ACTIVEChannelList has been ingested yet. */
static int resolve_saved_handle(struct ctx *c, int position, uint32_t *handle)
{
    const oa_channel_iface *channels = c->api->lookup
        ? c->api->lookup(c->api->priv, OA_SVC_CHANNELS, 1) : NULL;
    const struct oa_channel_snapshot *snapshot =
        channels && channels->snapshot ? channels->snapshot() : NULL;
    if (snapshot && (size_t)position < snapshot->count) {
        struct oa_tuner_view view = {0};
        view.channels = snapshot;
        int rc = oa_tuner_handle_at(&view, position, handle);
        if (channels && c->api->release)
            c->api->release(c->api->priv, OA_SVC_CHANNELS);
        return rc;
    }
    if (channels && c->api->release)
        c->api->release(c->api->priv, OA_SVC_CHANNELS);

    const oa_service_list_iface *services = c->api->lookup
        ? c->api->lookup(c->api->priv, OA_SVC_SERVICE_LIST, 1) : NULL;
    const struct oa_service_list *list =
        services && services->snapshot ? services->snapshot() : NULL;
    if (list && list->rows && list->count > 0) {
        struct oa_tuner_view view = {0};
        view.services = list;
        view.count = list->count;
        int rc = oa_tuner_handle_at(&view, position, handle);
        if (services && c->api->release)
            c->api->release(c->api->priv, OA_SVC_SERVICE_LIST);
        return rc;
    }
    if (services && c->api->release)
        c->api->release(c->api->priv, OA_SVC_SERVICE_LIST);
    return -ENODEV;
}

static int iface_inactive_source(int saved_position)
{
    struct ctx *c = g_ctx;
    if (!c || !c->enabled || !c->inactive_enabled) return -2;
    if (saved_position < 0) return -EINVAL;

    uint32_t handle = 0;
    int rc = resolve_saved_handle(c, saved_position, &handle);
    if (rc < 0) return rc;

    const oa_tuner_iface *tuner = c->api->lookup
        ? c->api->lookup(c->api->priv, OA_SVC_TUNER, 1) : NULL;
    if (!tuner || !tuner->select) {
        if (tuner && c->api->release)
            c->api->release(c->api->priv, OA_SVC_TUNER);
        return -ENODEV;
    }

    struct inactive_ctx inactive = { c, tuner, handle };
    struct oa_source_loss_worker worker = {
        .context = &inactive,
        .select_dtv = inactive_select_dtv,
        .select_tuner_position = inactive_select_tuner
    };
    rc = oa_source_loss_inactive_source(&worker, 1, 1, saved_position);
    if (c->api->release)
        c->api->release(c->api->priv, OA_SVC_TUNER);
    return rc == OA_SOURCE_LOSS_DTV_TUNER ? 0 : rc;
}

/* Live format of the current input from RX syncinfo (word 6 =
 * (v_active<<16)|h_active, word 0 high16 = refresh*100) plus the
 * HDR flag tracked by the poll tick. Read-only; no switching. */
static int iface_signal_info(int type, int *w, int *h, int *fps_x100,
                             int *hdr)
{
    struct ctx *c = g_ctx;
    int sw6, sw0;
    if (!c || !c->enabled || !w || !h || !fps_x100 || !hdr)
        return -1;
    if (type != c->current)
        return -1;
    sw6 = cold_viu_call(c, OA_VIU_CALL_SYNCINFO_WORD, 0, 1, 6);
    if (sw6 <= 0)
        return -1;
    sw0 = cold_viu_call(c, OA_VIU_CALL_SYNCINFO_WORD, 0, 1, 0);
    *w = sw6 & 0xffff;
    *h = (sw6 >> 16) & 0xffff;
    *fps_x100 = sw0 > 0 ? (sw0 >> 16) & 0xffff : 0;
    *hdr = c->last_hdr > 0 ? 1 : 0;
    return (*w > 0 && *h > 0) ? 0 : -1;
}

static const oa_source_iface g_iface = { select_type, iface_current,
                                         iface_available, iface_diag,
                                         iface_video_status,
                                         iface_inactive_source,
                                         iface_signal_info };

/* --- gated replacement for the TunerManager display-select effects --- */

static const char *const easi_names[] = {
    "notify", "mute_on", "mute_off", "hp_mute_on", "hp_mute_off",
    "scart_mute", "spdif_out", "decoder", "hide_video", "show_video",
    "subtitles_off", "teletext_font", "subtitles_restore",
    "select_internal", "select_second", "dual_view_reset", "delay"
};

/* Real consumer: MUTE_ON/OFF drive the HAL-backed speaker mute service and
 * HIDE/SHOW drive the DRM video mute, both on the effect worker. Other effects
 * have no verified replacement backend and are reported unsupported. The EASI
 * mute mapping is a replacement policy (not a proved firmware path), and
 * mod_audio enforces CEC System Audio policy, so avoid CEC-SAM use. */
/* Collect any completed HAL job on the control loop and log it. No backend is
 * touched here; the worker already ran the ioctl/service call off-loop. */
static void collect_effect_results(struct ctx *c)
{
    oa_effect_completion done;
    while (c->effect_worker &&
           oa_effect_worker_take(c->effect_worker, &done) == 1) {
        oa_easi_sink_note_completion(&c->sink, done.status);
        if ((done.effect == OA_EASI_MUTE_ON || done.effect == OA_EASI_MUTE_OFF) &&
            done.status == OA_EASI_APPLIED)
            c->api->log(c->api->priv, OA_LOG_DEBUG,
                        "tuner.select: off-loop mute %d accepted",
                        done.effect == OA_EASI_MUTE_ON ? 1 : 0);
        c->api->log(c->api->priv, OA_LOG_DEBUG,
                    "tuner.select: effect done effect=%d rc=%d status=%d",
                    (int)done.effect, done.rc, done.status);
    }
}

/* Loop-side enqueue: resolve the host service here (api->lookup mutates host
 * hold state and is not thread-safe), copy raw pointers into the job, and let
 * the worker perform the blocking call. Unsupported effects never reach it. */
static int sink_apply(void *ud, enum oa_easi_effect effect, int arg)
{
    struct ctx *c = ud;
    (void)arg;
    oa_effect_job job;
    memset(&job, 0, sizeof job);
    job.effect = effect;

    if (effect == OA_EASI_HIDE_VIDEO || effect == OA_EASI_SHOW_VIDEO) {
        if (!c->vm_enabled)
            return OA_EASI_UNSUPPORTED;
        job.vm = &c->vm;
    } else if (effect == OA_EASI_MUTE_ON || effect == OA_EASI_MUTE_OFF) {
        /* CEC 1.3a System Audio policy is decided on the loop, never by the
         * worker. Absence of cec.audio leaves the local path alone. */
        const oa_cec_audio_iface *cec =
            c->api->lookup(c->api->priv, OA_SVC_CEC_AUDIO, 1);
        if (cec) {
            int blocked = cec->local_volume_permitted &&
                          !cec->local_volume_permitted();
            c->api->release(c->api->priv, OA_SVC_CEC_AUDIO);
            if (blocked)
                return OA_EASI_UNSUPPORTED;
        }
        if (!c->audio_effect) {
            c->audio_effect = c->api->lookup(c->api->priv,
                                             OA_SVC_AUDIO_EFFECT, 1);
            if (!c->audio_effect || !c->audio_effect->set_mute_raw) {
                if (c->audio_effect) {
                    c->api->release(c->api->priv, OA_SVC_AUDIO_EFFECT);
                    c->audio_effect = NULL;
                }
                return OA_EASI_FAILED;
            }
        }
        job.set_mute = c->audio_effect->set_mute_raw;
    } else {
        return OA_EASI_UNSUPPORTED;
    }
    if (!c->effect_worker)
        return OA_EASI_FAILED;
    collect_effect_results(c);
    uint64_t ticket = 0;
    int rc = oa_effect_worker_submit(c->effect_worker, &job, &ticket);
    return rc == 0 ? OA_EASI_QUEUED : OA_EASI_FAILED;
}

static void effects_emit(void *ud, enum oa_easi_effect effect, int arg)
{
    struct ctx *c = ud;
    const char *name = (unsigned)effect < sizeof easi_names / sizeof easi_names[0]
                           ? easi_names[effect] : "unknown";
    int status = OA_EASI_NO_BACKEND;
    if (c->sink_enabled)
        status = oa_easi_sink_dispatch(&c->sink, effect, arg);
    c->api->log(c->api->priv, OA_LOG_DEBUG,
                "tuner.select: %s(%d) sink=%d", name, arg, status);
}

static int iface_tuner_select_display(const oa_tuner_select_inputs *in,
                                      oa_tuner_select_result *out)
{
    struct ctx *c = g_ctx;
    if (!c || !c->effects_enabled)
        return -2;
    collect_effect_results(c);
    oa_easi_effects_bind(&c->effects, &c->effects_ops);
    return oa_tuner_select_display(&c->effects_ops, in, out);
}

static int iface_tuner_select_state(oa_easi_effects_state *out)
{
    struct ctx *c = g_ctx;
    if (!c || !c->effects_enabled)
        return -2;
    return oa_easi_effects_snapshot(&c->effects, out);
}

static int iface_tuner_select_sink_status(oa_easi_sink_state *out)
{
    struct ctx *c = g_ctx;
    if (!c || !c->sink_enabled)
        return -2;
    collect_effect_results(c);
    return oa_easi_sink_snapshot(&c->sink, out);
}

static const oa_tuner_select_iface g_tuner_select_iface = {
    iface_tuner_select_display, iface_tuner_select_state,
    iface_tuner_select_sink_status
};

static int iface_video_mute_set_hidden(int on)
{
    struct ctx *c = g_ctx;
    if (!c || !c->vm_enabled)
        return -2;
    return oa_video_mute_set(&c->vm, on);
}

static int iface_video_mute_state(oa_video_mute_state *out)
{
    struct ctx *c = g_ctx;
    if (!c || !c->vm_enabled)
        return -2;
    return oa_video_mute_snapshot(&c->vm, out);
}

static const oa_video_mute_iface g_video_mute_iface = {
    iface_video_mute_set_hidden, iface_video_mute_state
};

static void stop_earphone(struct ctx *c)
{
    if (!c->earphone_enabled && !c->earphone_running)
        return;
    c->earphone_stop = 1;
    if (c->earphone_running) {
        (void)pthread_join(c->earphone_thread, NULL);
        c->earphone_running = 0;
    }
    if (c->earphone_timer) {
        c->api->timer_del(c->api->priv, c->earphone_timer);
        c->earphone_timer = 0;
    }
    oa_dev_gpio_close(&c->earphone_gpio);
    c->earphone_enabled = 0;
}

static void stop_effect_worker(struct ctx *c)
{
    if (!c->effect_worker)
        return;
    (void)oa_effect_worker_quiesce(c->effect_worker);
    (void)oa_effect_worker_join(c->effect_worker);
    (void)oa_effect_worker_destroy(c->effect_worker);
    c->effect_worker = NULL;
    if (c->audio_effect) {
        c->api->release(c->api->priv, OA_SVC_AUDIO_EFFECT);
        c->audio_effect = NULL;
    }
}

/* Earphone detector: all host API calls stay on the loop. The worker only
 * reads the GPIO and records pending events under a mutex; a loop timer emits
 * them. No vendor event-17 audio routing is invented. */
static int earphone_desc(void *ud, int gpio_id, int *pin, int *normal,
                         int *active)
{
    struct ctx *c = ud;
    struct oa_gpio_desc d;
    int rc = oa_dev_gpio_describe(&c->earphone_gpio, gpio_id, &d);
    if (rc != 1)
        return rc;
    *pin = d.pin;
    *normal = d.normal;
    *active = d.active;
    return 1;
}

static int earphone_level(void *ud, int pin, int *level)
{
    struct ctx *c = ud;
    return oa_dev_gpio_get_level(&c->earphone_gpio, pin, level);
}

static void earphone_event(void *ud, int plugin)
{
    struct ctx *c = ud;
    pthread_mutex_lock(&c->earphone_mu);
    unsigned next = (c->earphone_tail + 1) % 16;
    if (next != c->earphone_head) {
        c->earphone_events[c->earphone_tail] = plugin ? 1u : 0u;
        c->earphone_tail = next;
    }
    pthread_mutex_unlock(&c->earphone_mu);
}

static void earphone_delay(void *ud, unsigned ms)
{
    (void)ud;
    const struct timespec pause = {
        .tv_sec = ms / 1000u,
        .tv_nsec = (long)(ms % 1000u) * 1000000L
    };
    (void)nanosleep(&pause, NULL);
}

static void earphone_log(void *ud, const char *fmt, ...)
{
    (void)ud; (void)fmt; /* worker must not call the host API */
}

static void *earphone_worker(void *v)
{
    struct ctx *c = v;
    const oa_earphone_ops ops = { c, earphone_desc, earphone_level,
                                  earphone_event, earphone_delay, earphone_log };
    while (!c->earphone_stop) {
        if (oa_earphone_poll(&c->earphone, &ops) < 0) {
            pthread_mutex_lock(&c->earphone_mu);
            c->earphone_fails++;
            pthread_mutex_unlock(&c->earphone_mu);
        }
    }
    return NULL;
}

static void earphone_tick(void *ud)
{
    struct ctx *c = ud;
    if (!c || !c->api)
        return;
    pthread_mutex_lock(&c->earphone_mu);
    while (c->earphone_head != c->earphone_tail) {
        oa_earphone_event ev = { c->earphone_events[c->earphone_head] };
        c->earphone_head = (c->earphone_head + 1) % 16;
        pthread_mutex_unlock(&c->earphone_mu);
        c->api->emit(c->api->priv, OA_TOPIC_EARPHONE, &ev);
        c->api->log(c->api->priv, OA_LOG_INFO, "source: earphone %s",
                    ev.plugin ? "plugin" : "plugout");
        pthread_mutex_lock(&c->earphone_mu);
    }
    pthread_mutex_unlock(&c->earphone_mu);
}

static int m_init(const oa_host_api *api, void **out)
{
    if (!api || api->size < sizeof(oa_host_api) || api->abi != OA_ABI_VERSION)
        return -1;
    struct ctx *c = calloc(1, sizeof *c);
    if (!c)
        return -1;
    c->api = api;
    c->h = oa_source_hal();
    c->fds[0] = c->fds[1] = -1;
    c->close_fds[0] = c->close_fds[1] = -1;
    c->current = -1;
    c->vin_io = oa_source_vin_io();
    c->vin_fd = -1;
    c->vin_ready = -1;
    (void)pthread_mutex_init(&c->earphone_mu, NULL);
    *out = c;
    g_ctx = c;
    return 0;
}

/* --------------------------------------------------- HDMI hotplug pulse */
/* dev_src_init creates DEV_SRC_HDMIHotPlug before source selection. The task
 * is one-shot: descriptors -> inactive -> 500 ms -> active. Run it on a
 * worker because the recovered delay is blocking; the host loop and the ABI 3
 * quiesce gate must not wait for it. */
extern const struct oa_dev_gpio_io *oa_dev_gpio_vendor_io(void);

struct pulse_job {
    struct ctx *mod;
    struct oa_dev_gpio gpio;
};

static int pulse_desc(void *ud, int gpio_id, int *pin, int *active)
{
    struct pulse_job *j = ud;
    struct oa_gpio_desc d;
    if (oa_dev_gpio_describe(&j->gpio, gpio_id, &d) != 1)
        return 0;
    *pin = d.pin;
    *active = d.active;
    return 1;
}

static int pulse_get(void *ud, int pin, int *level)
{
    struct pulse_job *j = ud;
    return oa_dev_gpio_get_level(&j->gpio, pin, level);
}

static void pulse_set(void *ud, int pin, int level)
{
    struct pulse_job *j = ud;
    (void)oa_dev_gpio_set_level(&j->gpio, pin, level);
}

static void pulse_delay(void *ud, unsigned ms)
{
    (void)ud;
    struct timespec pause = {
        .tv_sec = ms / 1000u,
        .tv_nsec = (long)(ms % 1000u) * 1000000L
    };
    (void)nanosleep(&pause, NULL);
}

static void pulse_log(void *ud, const char *fmt, ...)
{
    struct pulse_job *j = ud;
    char buf[256];
    va_list ap;
    va_start(ap, fmt);
    vsnprintf(buf, sizeof buf, fmt, ap);
    va_end(ap);
    j->mod->api->log(j->mod->api->priv, OA_LOG_INFO, "source: %s", buf);
}

static void *pulse_worker(void *v)
{
    struct ctx *c = v;
    struct pulse_job job = { .mod = c };
    const struct oa_dev_gpio_io *io = oa_dev_gpio_vendor_io();
    if (!io) {
        c->api->log(c->api->priv, OA_LOG_WARN,
                    "source: hotplug pulse requested without a vendor GPIO transport");
        return NULL;
    }
    int rc = oa_dev_gpio_open(&job.gpio, io);
    if (rc != 0) {
        c->api->log(c->api->priv, OA_LOG_WARN,
                    "source: hotplug /dev/ntgpio open failed (%d)", rc);
        return NULL;
    }
    const oa_src_hotplug_ops ops = {
        .ud = &job,
        .descriptor = pulse_desc,
        .get_level = pulse_get,
        .set_level = pulse_set,
        .delay_ms = pulse_delay,
        .log = pulse_log,
    };
    int n = oa_src_hdmi_hotplug_pulse(&ops);
    c->api->log(c->api->priv, OA_LOG_INFO,
                "source: HDMI hotplug pulse finished (%d descriptor(s))", n);
    if (n >= 0) {
        /* Same-boot marker: stock pulses once in dev_src_init at
         * boot; re-pulsing on every module reload drops the live
         * input's lock. /tmp survives reloads, not reboots. */
        FILE *f = fopen("/tmp/oa-hotplug-pulsed", "w");

        if (f) {
            fputc('1', f);
            fclose(f);
        }
    }
    oa_dev_gpio_close(&job.gpio);
    return NULL;
}

/* _ice_CheckHdmiPlugStatus @0x7f56c8 event path: on a 0->1 HPD transition
 * where the changed index matches the active HDMI source (index + 0x0e),
 * call DEV_SRC_HDMIHotPlugCtrl(type, 1). */
struct hpd_job {
    struct ctx *mod;
    struct oa_dev_gpio gpio;
};

static int hpd_desc(void *ud, int gpio_id, int *pin, int *active)
{
    struct hpd_job *j = ud;
    struct oa_gpio_desc d;
    if (oa_dev_gpio_describe(&j->gpio, gpio_id, &d) != 1)
        return 0;
    *pin = d.pin;
    *active = d.active;
    return 1;
}

static int hpd_get(void *ud, int pin, int *level)
{
    struct hpd_job *j = ud;
    return oa_dev_gpio_get_level(&j->gpio, pin, level);
}

static void hpd_set(void *ud, int pin, int level)
{
    struct hpd_job *j = ud;
    (void)oa_dev_gpio_set_level(&j->gpio, pin, level);
}

static void hpd_delay(void *ud, unsigned ms)
{
    (void)ud;
    struct timespec pause = {
        .tv_sec = ms / 1000u,
        .tv_nsec = (long)(ms % 1000u) * 1000000L
    };
    (void)nanosleep(&pause, NULL);
}

static void hpd_log(void *ud, const char *fmt, ...)
{
    struct hpd_job *j = ud;
    char buf[256];
    va_list ap;
    va_start(ap, fmt);
    vsnprintf(buf, sizeof buf, fmt, ap);
    va_end(ap);
    j->mod->api->log(j->mod->api->priv, OA_LOG_INFO, "source: %s", buf);
}

static int hpd_clr_ratio(void *ud, int port)
{
    struct hpd_job *j = ud;
    if (!j->mod->h->hdmi_clr_ratio_scramble)
        return -1;
    return j->mod->h->hdmi_clr_ratio_scramble(port);
}

static int hpd_rxclk(void *ud, int port, int on)
{
    struct hpd_job *j = ud;
    if (!j->mod->h->hdmi_rxclk)
        return -1;
    return j->mod->h->hdmi_rxclk(port, on);
}

static int run_hdmi_hotplug_ctrl(struct ctx *c, int viu, int enable)
{
    const struct oa_dev_gpio_io *io =
        c->h->dev_gpio_io ? c->h->dev_gpio_io() : NULL;
    if (!io) {
        c->api->log(c->api->priv, OA_LOG_WARN,
                    "source: hotplug event without a GPIO transport");
        return -1;
    }
    struct hpd_job job = { .mod = c };
    if (oa_dev_gpio_open(&job.gpio, io) != 0) {
        c->api->log(c->api->priv, OA_LOG_WARN,
                    "source: hotplug event gpio open failed");
        return -1;
    }
    const oa_src_hotplug_ops ops = {
        .ud = &job,
        .descriptor = hpd_desc,
        .get_level = hpd_get,
        .set_level = hpd_set,
        .delay_ms = hpd_delay,
        .log = hpd_log,
        .clr_ratio = hpd_clr_ratio,
        .rxclk = hpd_rxclk,
    };
    int rc = oa_src_hdmi_hotplug_ctrl(&ops, viu, enable);
    oa_dev_gpio_close(&job.gpio);
    return rc;
}

static int hpd_sleep(struct ctx *c, unsigned ms)
{
    while (ms > 0 && !c->hpd_stop) {
        unsigned step = ms > 20u ? 20u : ms;
        struct timespec pause = {
            .tv_sec = step / 1000u,
            .tv_nsec = (long)(step % 1000u) * 1000000L
        };
        (void)nanosleep(&pause, NULL);
        ms -= step;
    }
    return c->hpd_stop ? -1 : 0;
}

static void hpd_event(struct ctx *c, const struct oa_source_hpd_event *ev)
{
    if (!ev || ev->port < 1 || ev->port > OA_SOURCE_HPD_PORTS)
        return;
    int index = (int)ev->port - 1;
    if (ev->status == OA_SOURCE_HPD_CONNECTED) {
        c->api->log(c->api->priv, OA_LOG_INFO,
                    "source: HPD%d connected", index + 1);
        int viu = c->current >= 0 ? oa_source_viu_type(c->current) : -1;
        if (viu >= 14 && viu <= 17 && viu == index + 14) {
            c->api->log(c->api->priv, OA_LOG_INFO,
                        "source: HPD%d event hotplug ctrl viu=%d",
                        index + 1, viu);
            (void)run_hdmi_hotplug_ctrl(c, viu, 1);
        }
    } else if (ev->status == OA_SOURCE_HPD_DISCONNECTED) {
        c->api->log(c->api->priv, OA_LOG_INFO,
                    "source: HPD%d disconnected", index + 1);
    } else if (ev->status == OA_SOURCE_HPD_ATTRIBUTES_CHANGED) {
        c->api->log(c->api->priv, OA_LOG_INFO,
                    "source: HPD%d attributes changed", index + 1);
    }
}

static void hpd_poll_once(struct ctx *c)
{
    if (!c->h->hpd_ident)
        return;
    for (int i = 0; i < (int)OA_SOURCE_HPD_PORTS; i++) {
        int level = c->h->hpd_ident(i);
        if (level < 0)
            continue;
        struct oa_source_hpd_event events[2];
        int n = oa_source_hpd_update(&c->hpd_state, (unsigned)i + 1,
                                     level ? 1u : 0u, events, 2);
        for (int k = 0; k < n; k++)
            hpd_event(c, &events[k]);
    }
}

static void *hpd_worker(void *v)
{
    struct ctx *c = v;
    if (hpd_sleep(c, OA_SOURCE_HPD_INITIAL_DELAY_MS) != 0)
        return NULL;
    while (!c->hpd_stop) {
        hpd_poll_once(c);
        if (hpd_sleep(c, OA_SOURCE_HPD_POLL_MS) != 0)
            break;
    }
    return NULL;
}

static void apply_auto_color_system(struct ctx *c)
{
    const char *en = c->api->config_get(c->api->priv,
                                        "source.auto_color_system", "0");
    if (!c->enabled || !en || atoi(en) == 0)
        return;
    if (!c->h->vin_open || !c->h->vin_close || !c->h->vin_set_color_system) {
        c->api->log(c->api->priv, OA_LOG_WARN,
                    "source: auto color system unavailable");
        return;
    }
    /* dev_src_init calls plat_vin_slot_set_auto_color_system(2) after
     * creating the hotplug task: Hal_Vin_Open(0), ioctl 0x40085618 with
     * {0x00ff40ff, 0}, Hal_Vin_Close(fd). */
    int fd = c->h->vin_open(0);
    if (fd < 0) {
        c->api->log(c->api->priv, OA_LOG_WARN,
                    "source: auto color VIN(0) open failed (%d)", fd);
        return;
    }
    int rc = c->h->vin_set_color_system(fd, 0x00ff40ffu, 0u);
    c->h->vin_close(fd);
    c->api->log(c->api->priv, OA_LOG_INFO,
                "source: auto color system 2 -> 0x00ff40ff (%d)", rc);
}

static int m_start(void *v)
{
    struct ctx *c = v;
    if (!c->h) return -1;
    long delay = atol(c->api->config_get(c->api->priv,
                                         "source.cleanup_delay_ms", "0"));
    c->cleanup_delay_ms = delay > 0 ? (unsigned)delay : 0;
    c->cleanup_running = 0;
    c->current = -1;
    c->slot_connected = 0;
    c->hdmi_frontend_force = 0;
    c->video_timer = 0;
    c->video_hidden = 0;
    c->video_ready_ticks = 0;
    c->start_show_done = 0;
    c->video_hidden_ticks = 0;
    c->video_retried = 0;
    c->video_errors = 0;
    c->video_mute_failed = 0;
    c->last_hdr = -1;
    c->last_sync_w2 = -1;
    c->last_active_w = 0;
    c->last_active_h = 0;
    c->crop_reconnect_pending = 0;
    c->crop_pulsed = 0;
    {
        const char *ms = c->api->config_get(c->api->priv,
                                            "source.hdmi_hpd_ms", "500");
        int v = ms ? atoi(ms) : 500;
        c->hdmi_hpd_ms = v > 0 ? (unsigned)v : 0;
    }
    oa_source_vin_paths_init(&c->vin_paths);
    c->nfds = 0;
    c->close_n = 0;
    const char *en = c->api->config_get(c->api->priv, "source.enable", "0");
    c->enabled = atoi(en) != 0;
    c->api->log(c->api->priv, OA_LOG_INFO,
                "source: per-type VIN switching %s",
                c->enabled ? "enabled" : "disabled (source.enable=1 to allow)");
    close_vin_status(c);
    const char *vin = c->api->config_get(c->api->priv,
                                         "source.vin_status", "0");
    c->vin_enabled = vin && atoi(vin) != 0;
    c->vin_ready = -1;
    c->vin_error_logged = 0;
    const char *cb = c->api->config_get(c->api->priv,
                                        "source.cold_bringup", "0");
    c->cold_bringup = cb && atoi(cb) != 0;
    if (c->cold_bringup)
        c->api->log(c->api->priv, OA_LOG_INFO,
                    "source: cold HDMI bring-up sequence enabled");
    if (c->vin_enabled)
        c->api->log(c->api->priv, OA_LOG_INFO,
                    "source: HDMI RX status poll enabled (read-only /dev/video21)");
    const char *inactive = c->api->config_get(c->api->priv,
                                              "source.inactive_fallback", "0");
    c->inactive_enabled = inactive && atoi(inactive) != 0;
    oa_source_loss_init(&c->loss);
    c->loss_lock_type = -1;
    if (c->inactive_enabled)
        c->api->log(c->api->priv, OA_LOG_INFO,
                    "source: inactive-source fallback enabled (CEC 0x9D + signal loss)");
    const char *effects = c->api->config_get(c->api->priv,
                                             "source.tuner_select_effects", "0");
    c->effects_enabled = effects && atoi(effects) != 0;
    const char *sink = c->api->config_get(c->api->priv,
                                          "source.tuner_select_sink", "0");
    c->sink_enabled = sink && atoi(sink) != 0;
    if (c->sink_enabled) {
        const oa_easi_sink_io sio = { c, sink_apply };
        oa_easi_sink_init(&c->sink, &sio);
        int wrc = oa_effect_worker_create(&c->effect_worker);
        if (wrc) {
            c->sink_enabled = 0;
            c->api->log(c->api->priv, OA_LOG_WARN,
                        "tuner.select: effect worker failed (%d)", wrc);
        } else {
            c->api->log(c->api->priv, OA_LOG_INFO,
                        "tuner.select: effect sink enabled on worker");
        }
    }
    const char *vm = c->api->config_get(c->api->priv, "source.video_mute", "0");
    c->vm_enabled = vm && atoi(vm) != 0;
    if (c->vm_enabled) {
        const oa_video_mute_io *vio = oa_video_mute_vendor_io();
        if (!vio) {
            c->vm_enabled = 0;
            c->api->log(c->api->priv, OA_LOG_WARN,
                        "video.mute: no vendor backend in this build");
        }
        oa_video_mute_init(&c->vm, vio, OA_VIDEO_MUTE_PATH_MAIN);
        if (c->vm_enabled &&
            c->api->publish(c->api->priv, OA_SVC_VIDEO_MUTE, 1,
                            &g_video_mute_iface) != 0) {
            c->vm_enabled = 0;
            c->api->log(c->api->priv, OA_LOG_WARN,
                        "video.mute service already published");
        } else if (c->vm_enabled) {
            c->api->log(c->api->priv, OA_LOG_INFO,
                        "video.mute: DRM main-video mute enabled");
        }
    }
    if (c->effects_enabled) {
        const oa_easi_effects_io io = { c, effects_emit };
        oa_easi_effects_init(&c->effects, &io);
        if (c->api->publish(c->api->priv, OA_SVC_TUNER_SELECT, 2,
                            &g_tuner_select_iface) != 0)
            c->api->log(c->api->priv, OA_LOG_WARN,
                        "tuner.select service already published");
        else
            c->api->log(c->api->priv, OA_LOG_INFO,
                        "tuner.select: pure display-select effects enabled");
    }
    const char *earphone = c->api->config_get(c->api->priv,
                                              "source.earphone", "0");
    c->earphone_enabled = earphone && atoi(earphone) != 0;
    if (c->earphone_enabled) {
        const struct oa_dev_gpio_io *gpio = oa_dev_gpio_vendor_io();
        int rc = gpio ? oa_dev_gpio_open(&c->earphone_gpio, gpio) : -ENOTSUP;
        long board = atol(c->api->config_get(c->api->priv,
                                             "source.earphone_board_type", "0"));
        const oa_earphone_ops eops = { c, earphone_desc, earphone_level,
                                       earphone_event, earphone_delay,
                                       earphone_log };
        if (rc == 0)
            rc = oa_earphone_init(&c->earphone, &eops, (int)board, -1);
        if (rc || pthread_create(&c->earphone_thread, NULL,
                                 earphone_worker, c) != 0) {
            if (rc == 0)
                oa_dev_gpio_close(&c->earphone_gpio);
            c->earphone_enabled = 0;
            c->api->log(c->api->priv, OA_LOG_WARN,
                        "source: earphone detector unavailable (%d)", rc);
        } else {
            c->earphone_running = 1;
            c->earphone_timer = c->api->timer_add(c->api->priv, 0, 100,
                                                  earphone_tick, c);
            c->api->log(c->api->priv, OA_LOG_INFO,
                        "source: earphone GPIO 117 detector enabled");
        }
    }
    if (c->api->publish(c->api->priv, OA_SVC_SOURCE, 4, &g_iface) != 0)
        c->api->log(c->api->priv, OA_LOG_WARN, "source service already published");

    const char *pulse = c->api->config_get(c->api->priv,
                                           "source.hotplug_pulse", "1");
    if (c->enabled && atoi(pulse) != 0 && access("/tmp/oa-hotplug-pulsed", F_OK) == 0) {
        c->api->log(c->api->priv, OA_LOG_INFO,
                    "source: HDMI hotplug pulse skipped (already pulsed this boot)");
    } else if (c->enabled && atoi(pulse) != 0) {
        int rc = pthread_create(&c->pulse_thread, NULL, pulse_worker, c);
        if (rc == 0) {
            /* Join before the restore below: stock creates the
             * hotplug task in dev_src_init long before the first
             * select; racing it against restore dropped the lock
             * ~1.6 s after a successful connect. */
            (void)pthread_join(c->pulse_thread, NULL);
            c->api->log(c->api->priv, OA_LOG_INFO,
                        "source: HDMI hotplug pulse started");
        } else {
            c->api->log(c->api->priv, OA_LOG_WARN,
                        "source: HDMI hotplug pulse thread failed (%d)", rc);
        }
    }
    c->hpd_stop = 0;
    c->hpd_running = 0;
    oa_source_hpd_init(&c->hpd_state);
    /* Prime the poll baseline from current levels before restore:
     * stock's first poll (1.5 s in) precedes any source select, so
     * its zero-init previous-bytes never fire a connected event
     * for the already-active port. Our restore selects within
     * ~100 ms, and the unprimed first poll fired HotPlugCtrl on
     * the live input, dropping its lock seconds after connect. */
    if (c->h->hpd_ident) {
        for (int i = 0; i < (int)OA_SOURCE_HPD_PORTS; i++) {
            int level = c->h->hpd_ident(i);

            if (level >= 0)
                c->hpd_state.level[i] = level ? 1 : 0;
        }
    }
    const char *hpd = c->api->config_get(c->api->priv,
                                         "source.hpd_poll", "1");
    if (c->enabled && atoi(hpd) != 0) {
        if (!c->h->hpd_ident) {
            c->api->log(c->api->priv, OA_LOG_WARN,
                        "source: HPD poll unavailable (no hpd_ident)");
        } else if (pthread_create(&c->hpd_thread, NULL, hpd_worker, c) == 0) {
            c->hpd_running = 1;
            c->api->log(c->api->priv, OA_LOG_INFO,
                        "source: HPD poll started (1500ms then 30ms)");
        } else {
            c->api->log(c->api->priv, OA_LOG_WARN,
                        "source: HPD poll thread failed");
        }
    }
    apply_auto_color_system(c);
    /* Restore the persisted input (deferred retry from
     * iface_video_status covers the settings-service boot race). */
    if (c->enabled && restore_persisted_source(c))
        c->restore_tried = 1;
    return 0;
}

static void *cleanup_worker(void *v)
{
    struct ctx *c = v;
    if (c->cleanup_delay_ms) {
        const struct timespec pause = {
            .tv_sec = c->cleanup_delay_ms / 1000u,
            .tv_nsec = (long)(c->cleanup_delay_ms % 1000u) * 1000000L
        };
        (void)nanosleep(&pause, NULL);
    }
    for (int i = 0; i < c->close_n; i++) {
        if (c->close_fds[i] >= 0 && c->h && c->h->vin_close)
            c->h->vin_close(c->close_fds[i]);
        c->close_fds[i] = -1;
    }
    c->close_n = 0;
    return NULL;
}

static int m_quiesce(void *v)
{
    struct ctx *c = v;
    if (!c) return 0;
    hdmi_video_watch_stop(c, 1);
    if (c->pulse_running) {
        int rc = pthread_tryjoin_np(c->pulse_thread, NULL);
        if (rc == EBUSY)
            return -EAGAIN;
        c->pulse_running = 0;
    }
    if (c->hpd_running) {
        c->hpd_stop = 1;
        int rc = pthread_tryjoin_np(c->hpd_thread, NULL);
        if (rc == EBUSY)
            return -EAGAIN;
        c->hpd_running = 0;
    }
    if (c->earphone_enabled || c->earphone_running) {
        c->earphone_stop = 1;
        if (c->earphone_running) {
            int rc = pthread_tryjoin_np(c->earphone_thread, NULL);
            if (rc == EBUSY)
                return -EAGAIN;
            c->earphone_running = 0;
        }
        if (c->earphone_timer) {
            c->api->timer_del(c->api->priv, c->earphone_timer);
            c->earphone_timer = 0;
        }
        oa_dev_gpio_close(&c->earphone_gpio);
        c->earphone_enabled = 0;
    }
    if (c->cleanup_running) {
        for (int i = 0; i < 10; i++) {
            int rc = pthread_tryjoin_np(c->cleanup_thread, NULL);
            if (rc == 0) { c->cleanup_running = 0; return 0; }
            if (rc != EBUSY) { c->cleanup_running = 0; return -EIO; }
            const struct timespec pause = { .tv_nsec = 5000000 };
            (void)nanosleep(&pause, NULL);
        }
        return -EAGAIN;
    }
    close_vin_status(c);
    c->vin_enabled = 0;
    c->vin_ready = -1;
    c->inactive_enabled = 0;
    c->enabled = 0;
    if (c->effects_enabled) {
        c->api->release(c->api->priv, OA_SVC_TUNER_SELECT);
        c->api->unpublish(c->api->priv, OA_SVC_TUNER_SELECT);
        c->effects_enabled = 0;
    }
    c->sink_enabled = 0;
    if (c->effect_worker && oa_effect_worker_quiesce(c->effect_worker) == -EAGAIN)
        return -EAGAIN;
    if (c->effect_worker) {
        if (oa_effect_worker_join(c->effect_worker))
            return -EIO;
        (void)oa_effect_worker_destroy(c->effect_worker);
        c->effect_worker = NULL;
        if (c->audio_effect) {
            c->api->release(c->api->priv, OA_SVC_AUDIO_EFFECT);
            c->audio_effect = NULL;
        }
    }
    if (c->vm_enabled) {
        c->api->release(c->api->priv, OA_SVC_VIDEO_MUTE);
        c->api->unpublish(c->api->priv, OA_SVC_VIDEO_MUTE);
        c->vm_enabled = 0;
    }
    c->api->release(c->api->priv, OA_SVC_SOURCE);
    c->api->unpublish(c->api->priv, OA_SVC_SOURCE);
    if (c->nfds == 0) return 0;

    c->close_n = c->nfds;
    for (int i = 0; i < c->nfds; i++) {
        c->close_fds[i] = c->fds[i];
        c->fds[i] = -1;
    }
    c->nfds = 0;
    c->slot_connected = 0;
    c->current = -1;
    if (!c->cleanup_delay_ms) {
        for (int i = 0; i < c->close_n; i++) {
            if (c->close_fds[i] >= 0 && c->h && c->h->vin_close)
                c->h->vin_close(c->close_fds[i]);
            c->close_fds[i] = -1;
        }
        c->close_n = 0;
        return 0;
    }
    int rc = pthread_create(&c->cleanup_thread, NULL, cleanup_worker, c);
    if (rc) {
        for (int i = 0; i < c->close_n; i++) {
            if (c->close_fds[i] >= 0 && c->h && c->h->vin_close)
                c->h->vin_close(c->close_fds[i]);
            c->close_fds[i] = -1;
        }
        c->close_n = 0;
        return -EIO;
    }
    c->cleanup_running = 1;
    return -EAGAIN;
}

static void m_stop(void *v)
{
    struct ctx *c = v;
    stop_earphone(c);
    hdmi_video_watch_stop(c, 1);
    c->hpd_stop = 1;
    if (c->hpd_running) {
        (void)pthread_join(c->hpd_thread, NULL);
        c->hpd_running = 0;
    }
    if (c->pulse_running) {
        (void)pthread_join(c->pulse_thread, NULL);
        c->pulse_running = 0;
    }
    close_vin_status(c);
    c->vin_enabled = 0;
    c->vin_ready = -1;
    c->inactive_enabled = 0;
    c->enabled = 0;
    if (c->effects_enabled) {
        c->api->release(c->api->priv, OA_SVC_TUNER_SELECT);
        c->api->unpublish(c->api->priv, OA_SVC_TUNER_SELECT);
        c->effects_enabled = 0;
    }
    c->sink_enabled = 0;
    stop_effect_worker(c);
    if (c->vm_enabled) {
        c->api->release(c->api->priv, OA_SVC_VIDEO_MUTE);
        c->api->unpublish(c->api->priv, OA_SVC_VIDEO_MUTE);
        c->vm_enabled = 0;
    }
    c->api->release(c->api->priv, OA_SVC_SOURCE);
    c->api->unpublish(c->api->priv, OA_SVC_SOURCE);
    if (c->cleanup_running) {
        (void)pthread_join(c->cleanup_thread, NULL);
        c->cleanup_running = 0;
    }
    close_fds(c);
    c->current = -1;
}

static void m_destroy(void *v)
{
    struct ctx *c = v;
    stop_earphone(c);
    hdmi_video_watch_stop(c, 1);
    stop_effect_worker(c);
    c->hpd_stop = 1;
    if (c->hpd_running) {
        (void)pthread_join(c->hpd_thread, NULL);
        c->hpd_running = 0;
    }
    if (c->pulse_running) {
        (void)pthread_join(c->pulse_thread, NULL);
        c->pulse_running = 0;
    }
    if (c->cleanup_running) {
        (void)pthread_join(c->cleanup_thread, NULL);
        c->cleanup_running = 0;
    }
    close_vin_status(c);
    close_fds(c);
    if (g_ctx == v)
        g_ctx = NULL;
    pthread_mutex_destroy(&c->earphone_mu);
    free(v);
}

/* VIN/DRM fds survive RAM suspend in-kernel, but VIU/PHY state does
 * not (observed on-TV: inputs stuck/garbage after wake until the
 * module was reloaded). Suspend records a live slot; resume drops
 * the slot cache, forces the HDMI frontend rehandshake (stock's
 * bIsSTRON resume guard) and re-runs the full connect path for the
 * same type, which also re-runs the cold VIU mode rebuild. */
static int m_suspend(void *v)
{
    struct ctx *c = v;
    if (c && c->current >= 0 && c->slot_connected)
        c->resume_relock = 1;
    return 0;
}
static int m_resume(void *v)
{
    struct ctx *c = v;
    if (!c || !c->resume_relock)
        return 0;
    c->resume_relock = 0;
    if (!c->enabled || c->current < 0)
        return 0;
    int type = c->current;
    c->slot_connected = 0;
    c->hdmi_frontend_force = 1;
    int rc = change_input(c, type);
    if (c->api)
        c->api->log(c->api->priv, rc == 0 ? OA_LOG_INFO : OA_LOG_WARN,
                    "source: resume re-lock type %d rc=%d", type, rc);
    return rc == 0 ? 0 : -1;
}

static const oa_module g_module = {
    .magic = OA_MODULE_MAGIC,
    .abi = OA_ABI_VERSION,
    .size = sizeof(oa_module),
    .name = "source",
    .version = "0.2",
    .requires = { OA_SVC_PLAT, "" },
    .init = m_init,
    .start = m_start,
    .stop = m_stop,
    .destroy = m_destroy,
    .quiesce = m_quiesce,
    .suspend = m_suspend,
    .resume = m_resume,
};

OA_MODULE_EXPORT(g_module)

/*
 * mod_plat — the vendor platform bring-up, in the vendor's order.
 *
 * Everything below is read out of the firmware, not guessed:
 *
 *   aurora main()                       @006b7320
 *     └─ FUN_007431d8
 *          ICE_InitialiseSystemMemory → ICE_DebugInit → profileManagerStart
 *          → ICE_HardwareInit → ICE_InitRTC → eclipseStart
 *
 *   ICE_HardwareInit                    @007551a0   (waits for /tmp/ntkdriver_completed)
 *     └─ PLAT_DRV_INI_Init              @0089b6e4
 *          Hal_Audio_Protect_Init(0)  (vendor passes an explicit 0; return ignored)
 *          Hal_Audio_Mixer_Ctrl_Init()
 *          Hal_Audio_Proxy_Init()
 *          plat_common_init("DVIF")     @009247f8
 *              Hal_Video_Vpltio_Init()
 *              Hal_Video_V4l2InfoInit()
 *              Hal_Video_DrmShareMemCreate()
 *              Hal_Video_DrmInit(1)
 *              Hal_Video_Vpltio_SendCmd(0x302, 0, &src, …)   src = 1 (DVIF)
 *          Hal_Gpio_Init()
 *          Hal_Iic_Init()
 *          plat_vin_slot_init()         (PLAT_*, internal to aurora — see the log line)
 *          NDAL_VideoExt_OpenDevice(0, 10)
 *
 * The vendor only logs a failing GPIO/IIC/VIN stage and continues; the audio
 * prelude returns are ignored entirely. ICE_HardwareInit then runs
 * DEV_INI_Init (PCB layout, GPIO, source, panel, NIM, IIC, amp, SPI,
 * NIM-DTV, MTD) regardless of these results. This module is the HAL half;
 * the DEV_* stages are owned separately and are not called here.
 *
 * Why this module exists: the audio HAL cannot be called before the prelude (calling it cold killed
 * the process, MEMORY 2026-10-30), and the display bring-up must run after it — openaurora used to
 * call plat_common_init from mod_display with the prelude never having run, and never did GPIO, I2C,
 * VIN or the video-device open at all.
 *
 *   plat.enable   0 = do nothing (default 1)
 *   plat.drm_init 0 = skip Hal_Video_DrmInit(1) and keep a vendor-initialized
 *                 OSD layer (takeover full-system mode; default 1)
 *   plat.vin      0 = skip the VIN-slot stage (default 1; it is PLAT_* inside aurora, so this is the
 *                 one stage we can only approximate)
 *   plat.driver_wait 1/0 = wait for the kernel driver completion marker before the audio prelude;
 *                 unset auto-detects the set (/dev/ntkled). Default marker
 *                 /tmp/ntkdriver_completed, plat.driver_timeout_ms 60000 (0 = wait forever, the
 *                 vendor loop has no timeout).
 */
#include <fcntl.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#include <unistd.h>

#include "openaurora/events.h"
#include "openaurora/module.h"
#include "openaurora/services.h"
#include "openaurora/vendor_audio.h"

struct ctx {
    const oa_host_api *api;
    int ready;
    int errors;   /* bitmask, see STAGE_* below */
};

#define STAGE_AUDIO_PRECHECK (1u << 0)
#define STAGE_COMMON         (1u << 1)
#define STAGE_GPIO           (1u << 2)
#define STAGE_IIC            (1u << 3)
#define STAGE_VIN            (1u << 4)
#define STAGE_VIDEO_DEVICE   (1u << 5)
#define STAGE_DRIVER         (1u << 6)

#define STAGE_TAIL   (STAGE_GPIO | STAGE_IIC | STAGE_VIDEO_DEVICE)

/* aurora's VIN slot tables: 7 slots of 9 words, plus a 3-word side table per slot, plus 0x150 bytes
 * of slot state. Defaults from plat_vin_slot_init @0092e9c4. */
#define VIN_SLOTS     7
#define VIN_SLOT_WORDS 9
static uint32_t g_vin_slots[VIN_SLOTS][VIN_SLOT_WORDS];
static uint32_t g_vin_side[VIN_SLOTS][3];
static unsigned char g_vin_state[0x150];

/* Panel data for the cold-boot panel set (see plat_set_panel_cold).
 * g_panel_struct is the vendor PLAT_VOUT panel struct (0x74 bytes,
 * width at +0x5e, height at +0x60) recovered from stock aurora's
 * global at 0x19d4aa0 on this set (3840x2160 panel); g_panel_lit is
 * the 32-byte literal prefix aurora copies into the NDAL struct at
 * 0x8f811c. Both are panel-specific constants for this target set. */
static const unsigned char g_panel_struct[116] = {
    0x1b,0x01,0x00,0x00,0x1b,0x56,0x58,0x31,0x5f,0x44,0x69,0x72,
    0x65,0x63,0x74,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,
    0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,
    0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x01,0x00,0x00,
    0x01,0x00,0x00,0x00,0x01,0x00,0x00,0x00,0x00,0x01,0x00,0x00,
    0x00,0x00,0x00,0x00,0xf4,0x01,0xf4,0x01,0x0a,0x00,0x32,0x00,
    0x00,0x0f,0x70,0x08,0x30,0x11,0x16,0x00,0x3a,0x00,0x50,0x00,
    0x8c,0x0a,0x05,0x00,0x10,0x00,0x15,0x00,0x08,0xe8,0x00,0x0f,
    0x70,0x08,0x30,0x11,0x16,0x00,0x3a,0x00,0x50,0x00,0xca,0x08,
    0x05,0x00,0x10,0x00,0x15,0x00,0x08,0xe8,
};
static const unsigned char g_panel_lit[32] = {
    0xa5,0x4a,0x9d,0x01,0x4f,0xf4,0x80,0x4c,0x2d,0xe9,0xf0,0x47,
    0xad,0xeb,0x0c,0x0c,0xcc,0xf8,0x60,0x0f,0x41,0xf6,0x68,0x58,
    0xa0,0xb0,0xc0,0xf2,0x79,0x18,0xd8,0xf8,
};

static struct ctx *g_ctx;
/* Vendor plat_common_init is idempotent through the process-global
 * DAT_019e59a8. The first call runs the Vpltio/V4L2/sharemem/DRM sequence and
 * sets this flag; later starts only log. The vendor never reloads a module, so
 * a DSO reload resetting this is a project-side difference. */
static int g_common_done;
static int g_common_drm = -1;

/* ------------------------------------------------------------- vendor HAL */

#ifndef OA_NO_VENDOR
extern void Hal_Video_Vpltio_Init(void);
extern void Hal_Video_V4l2InfoInit(void);
extern void Hal_Video_DrmShareMemCreate(void);
extern void Hal_Video_DrmInit(int enable);
extern int Hal_Video_Vpltio_SendCmd(int cmd, int a, void *buf, int b, int c, int d, int e, int f,
                                    int g);
extern int Hal_Gpio_Init(void);
extern int Hal_Iic_Init(void);
extern void NDAL_VideoExt_OpenDevice(int flag, unsigned index);
extern void NDAL_VideoExt_SetPanel(void *panel, int flag);
extern int NDAL_VideoExt_STBC_FreshWDT(void);
/* PQ application (libNDAL3 Hal_PQ_*, ioctl 0xba87 on gs32Ndp_PQ_fd
 * from libNDAL_EX). Signatures recovered from aurora PLAT_PQ_SHELL_*
 * setters @0x909598..0x909901 and Hal_PQ_SetPictureQuality
 * (libNDAL3 @0x4e7c048c): caller struct {u32 pad[2]; u32 *payload},
 * per-type payload words (contrast w9-11, brightness w12=eSrc +
 * w13=(G<<16)|R, w14=B, sharpness w15 u16, hue byte64). */
extern int Hal_PQ_SetPictureQuality(int type, void *caller);
extern int Hal_PQ_SetPictureMode(int mode);
extern int Hal_PQ_SetSaturation(int value);
extern int Hal_PQ_SetSaturationSub(int value);
extern int Hal_PQ_SetHdmiPC(int on);
extern int Hal_PQ_GetHDRStatus(int param_1, int *param_2);
extern int Hal_PQ_VideoDecoder(int index, int value);
extern int Hal_PQ_SetRGBOnlyMode(int on);
extern int gs32Ndp_PQ_fd;
/* 84-byte by-value SendSetCmd image (NDAL_VenderVideoExt_SendSetCmd). */
struct oa_pq_set_cmd {
    uint32_t cmd;
    uint32_t zero[11];
    uint32_t *info;
    uint32_t tail[8];
};
extern int NDAL_VenderVideoExt_SendSetCmd(struct oa_pq_set_cmd cmd);
#else
static int Hal_Audio_Protect_Init(int arg) { (void)arg; return 0; }
static int Hal_Audio_Mixer_Ctrl_Init(void) { return 0; }
static int Hal_Audio_Proxy_Init(void) { return 0; }
static void Hal_Video_Vpltio_Init(void) {}
static void Hal_Video_V4l2InfoInit(void) {}
static void Hal_Video_DrmShareMemCreate(void) {}
static void Hal_Video_DrmInit(int enable) { (void)enable; }
static int Hal_Video_Vpltio_SendCmd(int cmd, int a, void *buf, int b, int c, int d, int e, int f,
                                    int g)
{
    (void)cmd; (void)a; (void)buf; (void)b; (void)c; (void)d; (void)e; (void)f; (void)g;
    return 0;
}
static int Hal_Gpio_Init(void) { return 0; }
static int Hal_Iic_Init(void) { return 0; }
static void NDAL_VideoExt_OpenDevice(int flag, unsigned index) { (void)flag; (void)index; }
static void NDAL_VideoExt_SetPanel(void *panel, int flag) { (void)panel; (void)flag; }
static int NDAL_VideoExt_STBC_FreshWDT(void) { return 0; }
static int Hal_PQ_SetPictureQuality(int type, void *caller)
{ (void)type; (void)caller; return -1; }
static int Hal_PQ_SetPictureMode(int mode) { (void)mode; return -1; }
static int Hal_PQ_SetSaturation(int value) { (void)value; return -1; }
static int Hal_PQ_SetSaturationSub(int value) { (void)value; return -1; }
static int Hal_PQ_SetHdmiPC(int on) { (void)on; return -1; }
static int Hal_PQ_GetHDRStatus(int p1, int *p2)
{ (void)p1; (void)p2; return -1; }
static int Hal_PQ_VideoDecoder(int index, int value)
{ (void)index; (void)value; return -1; }
static int Hal_PQ_SetRGBOnlyMode(int on) { (void)on; return -1; }
static int gs32Ndp_PQ_fd = -1;
struct oa_pq_set_cmd {
    uint32_t cmd;
    uint32_t zero[11];
    uint32_t *info;
    uint32_t tail[8];
};
static int NDAL_VenderVideoExt_SendSetCmd(struct oa_pq_set_cmd cmd)
{ (void)cmd; return 0; }
#endif

/* ---------------------------------------------------------------- iface */

static int iface_ready(void)
{
    return g_ctx ? g_ctx->ready : -1;
}

static int iface_errors(void)
{
    return g_ctx ? g_ctx->errors : -1;
}

static const oa_plat_iface g_iface = { iface_ready, iface_errors };

/* ------------------------------------------------------------ plat.pq */
/* PQ register application replicating PLAT_PQ_SHELL_Set* (aurora
 * @0x909598..): build the caller struct {u32 pad[2]; u32 *payload}
 * and call Hal_PQ_SetPictureQuality(type, caller). Scaling from UI
 * 0..100 to PQ register domains is clamped-linear using the ranges
 * from the firmware PQ debug menu (Contrast 0~63, Sharpness 0~31,
 * Color 0~63, Hue -32~32); stock uses a PQF.bin-parsed per-mode
 * table (FUN_00772548) whose exact values are not yet recovered —
 * documented approximation, applied on change only. */
/* Stock opens /dev/ndppq O_RDWR in NDAL_VenderVideoExt_init
 * (libNDAL_EX @0x4db58338, assigned to gs32Ndp_PQ_fd); our plat
 * OpenDevice(0,10) path does not reach it (fd stays -1, verified
 * on-TV), so open lazily here with the same flags. */
static int pq_fd_ok(void)
{
    if (gs32Ndp_PQ_fd < 0) {
        int fd = open("/dev/ndppq", O_RDWR);
        if (fd >= 0)
            gs32Ndp_PQ_fd = fd;
    }
    return gs32Ndp_PQ_fd > 0;
}

static int pq_scale(int v, int hi)
{
    if (v < 0) v = 0;
    if (v > 100) v = 100;
    return (v * hi + 50) / 100;
}

static int pq_quality(int type, uint32_t *payload)
{
    struct { uint32_t pad[2]; uint32_t *payload; } caller;
    if (!pq_fd_ok())
        return -1;
    memset(&caller, 0, sizeof caller);
    caller.payload = payload;
    int rc = Hal_PQ_SetPictureQuality(type, &caller);
    if (g_ctx)
        g_ctx->api->log(g_ctx->api->priv,
                        rc < 0 ? OA_LOG_WARN : OA_LOG_INFO,
                        "plat.pq: type=%d rc=%d fd=%d", type, rc,
                        gs32Ndp_PQ_fd);
    return rc < 0 ? -1 : 0;
}

static int pq_set_brightness(int value)
{
    uint32_t payload[32];
    uint32_t v = value < 0 ? 0 : value > 100 ? 100 : (uint32_t)value;
    memset(payload, 0, sizeof payload);
    payload[12] = 0;                    /* eSrc */
    payload[13] = (v << 16) | v;        /* G,R offsets */
    payload[14] = v;                    /* B offset */
    return pq_quality(1, payload);
}

static int pq_set_contrast(int value)
{
    uint32_t payload[32];
    uint32_t v = (uint32_t)pq_scale(value, 63);
    memset(payload, 0, sizeof payload);
    payload[9] = payload[10] = payload[11] = v;
    return pq_quality(0, payload);
}

static int pq_set_sharpness(int value)
{
    uint32_t payload[32];
    memset(payload, 0, sizeof payload);
    payload[15] = (uint32_t)pq_scale(value, 31);
    return pq_quality(6, payload);
}

static int pq_set_colour(int value)
{
    int v = pq_scale(value, 63);
    if (!pq_fd_ok())
        return -1;
    /* Stock ICE_PictureControlSetColour also drives xvYCC PC color;
     * omitted here (documented divergence). */
    if (Hal_PQ_SetSaturation(v) < 0)
        return -1;
    return Hal_PQ_SetSaturationSub(v) < 0 ? -1 : 0;
}

static int pq_set_hue(int value)
{
    uint32_t payload[32];
    int reg = (value - 50) * 32 / 50;
    if (reg < -32) reg = -32;
    if (reg > 31) reg = 31;
    memset(payload, 0, sizeof payload);
    payload[16] = (uint32_t)(uint8_t)(int8_t)reg;
    return pq_quality(0xb, payload);
}

static int pq_set_picture_mode(int mode)
{
    if (mode < 0 || mode > 4)
        return -1;
    if (!pq_fd_ok())
        return -1;
    /* Stock ICE_PictureControlSetPictureMode maps SPORT(4) to 0. */
    return Hal_PQ_SetPictureMode(mode == 4 ? 0 : mode) < 0 ? -1 : 0;
}

/* SendSetCmd-based PQ commands (PLAT_PQ_SHELL_SetHDRMode @0x90fba0:
 * image word0=subcmd, word1=arg; SetIPCSC @0x90a6ac likewise). */
static int pq_send_word1(uint32_t subcmd, uint32_t arg)
{
    struct oa_pq_set_cmd cmd;
    if (!pq_fd_ok())
        return -1;
    memset(&cmd, 0, sizeof cmd);
    cmd.cmd = subcmd;
    cmd.zero[0] = arg;
    return NDAL_VenderVideoExt_SendSetCmd(cmd) == 1 ? 0 : -1;
}

static int pq_set_hdr_mode(int mode)
{
    return pq_send_word1(0x1f, (uint32_t)mode);
}

static int pq_set_ipcsc(int path)
{
    return pq_send_word1(3, (uint32_t)path);
}

/* PLAT_PQ_SHELL_SetPictureQuality @0x909390: image word0=1, word1=a,
 * word2=b, rest zero, via NDAL_VenderVideoExt_SendSetCmd. Stock's HDR
 * path sends (0,20) right after SetHDRMode(4) (ICE_GetVideoHDRType
 * @0x7dbd3e). */
static int pq_apply_quality(int a, int b)
{
    struct oa_pq_set_cmd cmd;
    if (!pq_fd_ok())
        return -1;
    memset(&cmd, 0, sizeof cmd);
    cmd.cmd = 1;
    cmd.zero[0] = (uint32_t)a;
    cmd.zero[1] = (uint32_t)b;
    return NDAL_VenderVideoExt_SendSetCmd(cmd) == 1 ? 0 : -1;
}

static int pq_set_hdmi_pc(int on)
{
    if (!pq_fd_ok())
        return -1;
    return Hal_PQ_SetHdmiPC(on) < 0 ? -1 : 0;
}

static int pq_get_hdr_status(int *out)
{
    int v = 0;
    if (!out || !pq_fd_ok())
        return -1;
    if (Hal_PQ_GetHDRStatus(0, &v) < 0)
        return -1;
    *out = v;
    return 0;
}

/* PLAT_PQ_SHELL_SetVideoDecoder @0x90c0b8 -> Hal_PQ_VideoDecoder;
 * PQF VD table index 3 is saturation (128 for HDMI). */
static int pq_set_video_decoder(int index, int value)
{
    if (!pq_fd_ok())
        return -1;
    return Hal_PQ_VideoDecoder(index, value) < 0 ? -1 : 0;
}

/* PLAT_PQ_SHELL_SetRGBOnlyMode @0x90cb60 -> Hal_PQ_SetRGBOnlyMode. */
static int pq_set_rgb_only(int on)
{
    if (!pq_fd_ok())
        return -1;
    return Hal_PQ_SetRGBOnlyMode(on) < 0 ? -1 : 0;
}

static const oa_plat_pq_iface g_pq_iface = {
    pq_set_brightness, pq_set_contrast, pq_set_sharpness, pq_set_colour,
    pq_set_hue, pq_set_picture_mode, pq_fd_ok, pq_set_hdr_mode,
    pq_set_ipcsc, pq_set_hdmi_pc, pq_get_hdr_status, pq_apply_quality,
    pq_set_video_decoder, pq_set_rgb_only
};

/* --------------------------------------------------------------- module */

static uint64_t monotonic_ms(void)
{
    struct timespec ts;
    if (clock_gettime(CLOCK_MONOTONIC, &ts) != 0) return 0;
    return (uint64_t)ts.tv_sec * 1000u + (uint64_t)ts.tv_nsec / 1000000u;
}

/* Vendor order, ICE_HardwareInit @007551a0: before PLAT_DRV_INI_Init @0089b6e4
 * it polls access("/tmp/ntkdriver_completed", R_OK) every 50 ms and logs the
 * wait time. The loop has no vendor timeout; ours is configurable (0 = none)
 * so a host/offline run can never wait forever. Auto mode is enabled only on
 * the set (/dev/ntkled), matching mod_power's host-safety probe. */
static int wait_driver_marker(struct ctx *c)
{
    const char *force = c->api->config_get(c->api->priv, "plat.driver_wait", NULL);
    int enabled = force ? atoi(force) != 0 : access("/dev/ntkled", F_OK) == 0;
    if (!enabled) return 0;
    const char *path = c->api->config_get(c->api->priv, "plat.driver_marker",
                                          "/tmp/ntkdriver_completed");
    long timeout = atol(c->api->config_get(c->api->priv,
                                           "plat.driver_timeout_ms", "60000"));
    if (timeout < 0) timeout = 60000;
    c->api->log(c->api->priv, OA_LOG_INFO,
                "plat: waiting for %s (ICE_HardwareInit order)", path);
    uint64_t started = monotonic_ms();
    while (access(path, R_OK) != 0) {
        uint64_t elapsed = monotonic_ms() - started;
        if (timeout && elapsed >= (uint64_t)timeout) {
            c->errors |= STAGE_DRIVER;
            c->api->log(c->api->priv, OA_LOG_ERROR,
                        "plat: %s not readable after %lu ms; refusing HAL bring-up",
                        path, (unsigned long)elapsed);
            return -1;
        }
        usleep(50000);
    }
    c->api->log(c->api->priv, OA_LOG_INFO,
                "plat: driver marker ready after %lu ms",
                (unsigned long)(monotonic_ms() - started));
    return 0;
}

/* Cold-boot panel set (PLAT_VIU_Init -> PLAT_VOUT_SetPanel ->
 * NDAL_VideoExt_SetPanel @0x8f7eb4/@0x4db58fd4): builds the 0x7c-byte
 * NDAL panel struct from the vendor panel struct exactly as aurora
 * does (literal prefix at +0x0c, panel fields from +0x34, width/
 * height zero-extended u16s at +0x66/+0x68) and sends it. Without
 * this the kernel panel DE size stays 0 at cold boot and the VIU
 * scaler dst lands at half size (verified live 2026-12-16: DE
 * height 0 -> 2160 after this call, matching stock). Cold profile
 * only (plat.drm_init=1): runtime takeover inherits stock's panel. */
static void plat_set_panel_cold(struct ctx *c)
{
    unsigned char s[0x7c];
    const unsigned char *p = g_panel_struct;
    memset(s, 0, sizeof s);
    s[4] = 1; /* (flag == 0) for the aurora SetPanel(s, 0) call */
    memcpy(s + 0x0c, g_panel_lit, sizeof g_panel_lit);
    s[0x34] = p[0x2d];
    s[0x35] = p[0x2e];
    s[0x36] = p[0x2f];
    s[0x37] = p[0x30];
    s[0x38] = p[0x31];
    s[0x39] = p[0x32];
    memcpy(s + 0x3c, p + 0x34, 4);
    s[0x40] = p[0x38];
    s[0x41] = p[0x39];
    memcpy(s + 0x42, p + 0x3a, 2);
    memcpy(s + 0x44, p + 0x3c, 2);
    memcpy(s + 0x46, p + 0x3e, 2);
    memcpy(s + 0x48, p + 0x40, 2);
    memcpy(s + 0x4a, p + 0x42, 2);
    memcpy(s + 0x4c, p + 0x44, 2);
    memcpy(s + 0x4e, p + 0x46, 2);
    memcpy(s + 0x50, p + 0x48, 4);
    memcpy(s + 0x54, p + 0x4c, 4);
    memcpy(s + 0x58, p + 0x50, 4);
    memcpy(s + 0x5c, p + 0x54, 4);
    memcpy(s + 0x60, p + 0x58, 4);
    memcpy(s + 0x62, p + 0x5a, 2);
    memcpy(s + 0x64, p + 0x5c, 2);
    { uint32_t v = *(const uint16_t *)(p + 0x5e); memcpy(s + 0x66, &v, 4); }
    { uint32_t v = *(const uint16_t *)(p + 0x60); memcpy(s + 0x68, &v, 4); }
    memcpy(s + 0x6a, p + 0x62, 2);
    memcpy(s + 0x6c, p + 0x64, 2);
    memcpy(s + 0x6e, p + 0x66, 2);
    memcpy(s + 0x72, p + 0x6a, 4);
    memcpy(s + 0x76, p + 0x6e, 4);
    memcpy(s + 0x7a, p + 0x72, 2);
    NDAL_VideoExt_SetPanel(s, 0);
    c->api->log(c->api->priv, OA_LOG_INFO,
                "plat: NDAL_VideoExt_SetPanel cold (%ux%u)",
                *(const uint16_t *)(p + 0x5e), *(const uint16_t *)(p + 0x60));
}

static int m_init(const oa_host_api *api, void **out)
{
    if (!api || api->size < sizeof(oa_host_api) || api->abi != OA_ABI_VERSION)
        return -1;
    struct ctx *c = calloc(1, sizeof *c);
    if (!c)
        return -1;
    c->api = api;
    *out = c;
    g_ctx = c;
    return 0;
}

/* Vendor plat_common_init("DVIF") @009247f8. It is a void/always-zero
 * function guarded by DAT_019e59a8; the first call runs the four HAL inits and
 * the 0x302 DVIF SendCmd, later calls do nothing. PLAT_DRV_INI_Init checks the
 * return anyway but can never observe a failure. */
static void common_init(struct ctx *c, int drm_init)
{
    if (g_common_done) {
        c->api->log(c->api->priv, OA_LOG_INFO,
                    "plat: common init already done (vendor idempotence); skipping");
        if (drm_init != g_common_drm)
            c->api->log(c->api->priv, OA_LOG_WARN,
                        "plat: common init ran with drm %d; requested drm %d ignored until process restart",
                        g_common_drm, drm_init);
        return;
    }
    Hal_Video_Vpltio_Init();
    Hal_Video_V4l2InfoInit();
    Hal_Video_DrmShareMemCreate();
    if (drm_init)
        Hal_Video_DrmInit(1);
    else
        c->api->log(c->api->priv, OA_LOG_WARN,
                    "plat: Hal_Video_DrmInit skipped; preserving the vendor OSD");
    unsigned char src = 1;                        /* DVIF; vendor passes a byte */
    Hal_Video_Vpltio_SendCmd(0x302, 0, &src, 0, 0, 0, 0, 0, 0);
    g_common_done = 1;
    g_common_drm = drm_init;
    c->api->log(c->api->priv, OA_LOG_INFO,
                "plat: common init (vpltio/v4l2/sharemem, drm %d, DVIF)", drm_init);
}

#ifdef OA_PLAT_TEST
/* Test-only: the vendor flag is process-global; let one host process exercise
 * fresh-start and idempotent-start cases without spawning a child. */
void oa_plat_test_reset_common(void)
{
    g_common_done = 0;
    g_common_drm = -1;
}
#endif

static int m_start(void *v)
{
    struct ctx *c = v;
    if (c->api->config_get(c->api->priv, "plat.enable", "1")[0] != '1') {
        c->api->log(c->api->priv, OA_LOG_WARN, "plat: disabled by config, HAL left uninitialised");
        return -1;
    }

    /* 1. audio prelude — vendor calls Protect(0)/Mixer/Proxy and ignores every
     * return. A failure is logged but never blocks the later stages. */
    c->ready = 0; c->errors = 0;
    if (wait_driver_marker(c) != 0)
        return -1;
    int protect_rc = Hal_Audio_Protect_Init(0);
    int mixer_rc = Hal_Audio_Mixer_Ctrl_Init();
    int proxy_rc = Hal_Audio_Proxy_Init();
    if (protect_rc || mixer_rc || proxy_rc) {
        c->errors |= STAGE_AUDIO_PRECHECK;
        c->api->log(c->api->priv, OA_LOG_WARN,
                    "plat: audio prelude returned (protect %d, mixer %d, proxy %d); vendor continues",
                    protect_rc, mixer_rc, proxy_rc);
    }
    c->api->log(c->api->priv, OA_LOG_INFO, "plat: audio prelude (Protect/Mixer/Proxy)");

    /* 2. plat_common_init("DVIF") */
    int drm_init = c->api->config_get(c->api->priv, "plat.drm_init", "1")[0] == '1';
    common_init(c, drm_init);

    /* 3. GPIO and I2C */
    if (Hal_Gpio_Init() != 0) {
        c->errors |= STAGE_GPIO;
        c->api->log(c->api->priv, OA_LOG_WARN, "plat: Hal_Gpio_Init failed");
    }
    if (Hal_Iic_Init() != 0) {
        c->errors |= STAGE_IIC;
        c->api->log(c->api->priv, OA_LOG_WARN, "plat: Hal_Iic_Init failed");
    }

    /* 4. VIN slots: plat_vin_slot_init @0092e9c4 is pure data (no HAL calls) - it fills 7 slot
     *    descriptors with {0,7,7,1,1,0,4,0,0} plus a parallel {7,0,25} table, then zeroes 0x150
     *    bytes of slot state. Reproduced here so our slot model starts from the vendor's defaults;
     *    mod_source drives slot 0 through Hal_Vin_*. */
    for (int i = 0; i < VIN_SLOTS; i++) {
        static const uint32_t defaults[VIN_SLOT_WORDS] = { 0, 7, 7, 1, 1, 0, 4, 0, 0 };
        static const uint32_t side[3] = { 7, 0, 0x19 };
        memcpy(g_vin_slots[i], defaults, sizeof defaults);
        memcpy(g_vin_side[i], side, sizeof side);
    }
    memset(g_vin_state, 0, sizeof g_vin_state);
    c->api->log(c->api->priv, OA_LOG_INFO, "plat: VIN slot defaults (%d slots)", VIN_SLOTS);

    /* 5. the video device aurora opens last */
    NDAL_VideoExt_OpenDevice(0, 10);
    c->api->log(c->api->priv, OA_LOG_INFO, "plat: NDAL_VideoExt_OpenDevice(0,10)");
    if (drm_init)
        plat_set_panel_cold(c);

    /* 5b. Watchdog feasibility test.
     *
     * aurora feeds the MCU watchdog from a thread: ICE_HardwareInit does
     *     if (ICE_HardwareWatchdog(1) == 1) FROST_ThreadCreate(...)   - default timeout 10 s
     * and the kick itself is PLAT_SYS_KickWatchDog() -> NDAL_VideoExt_STBC_FreshWDT().
     * Historical2026-10-31 probe returned1 after platform bring-up; a cold
     * call reset the set. That scalar does not establish rejection, watchdog
     * refresh or independent-process feasibility. The paired MCU authority,
     * lifecycle and actual return contract need firmware analysis before any
     * further hardware run. Default-off historical probe, not a takeover plan.
     */
    if (c->api->config_get(c->api->priv, "plat.wdt_probe", "0")[0] == '1') {
        int rc = NDAL_VideoExt_STBC_FreshWDT();
        c->api->log(c->api->priv, rc == 0 ? OA_LOG_INFO : OA_LOG_WARN,
                    "plat: FreshWDT probe -> %d (%#x)", rc, rc);
    }

    c->ready = 1;
    c->api->publish(c->api->priv, OA_SVC_PLAT, 1, &g_iface);
    c->api->publish(c->api->priv, OA_SVC_PLAT_PQ, 1, &g_pq_iface);
    c->api->log(c->api->priv, OA_LOG_INFO,
                "plat: pq published (fd=%d ok=%d)", gs32Ndp_PQ_fd,
                pq_fd_ok());
    /* Be precise about what this means: the vendor's bring-up calls mostly return void, so a stage
     * having "run" is not the same as having succeeded. Audio prelude and GPIO/I2C report status; the display
     * path (common init, video device) can only be judged by its effect. */
    c->api->log(c->api->priv, OA_LOG_INFO,
                "plat: sequence done (gpio/iic errors %#x; common/video unverifiable: void returns)",
                c->errors);
    return 0;
}

static void m_stop(void *v)
{
    struct ctx *c = v;
    c->api->unpublish(c->api->priv, OA_SVC_PLAT_PQ);
    c->api->unpublish(c->api->priv, OA_SVC_PLAT);
    c->ready = 0;
    /* No quiesce hook: this module owns no worker, heap cleanup or reversible
     * device close after start. The HAL bring-up above is process-global and
     * the firmware has no recovered de-init sequence; unpublishing is the whole
     * synchronous teardown. A reload must not be read as driver/HAL reset, and
     * a real-HAL reload after bring-up remains unaccepted (OpenDevice installs
     * a process-global fd, not a per-module lease). */
}

static void m_destroy(void *v)
{
    if (g_ctx == v)
        g_ctx = NULL;
    free(v);
}

/* RAM suspend freezes the whole system; plat HAL handles (GPIO/I2C
 * fds) survive in-kernel. Panel timing registers can reset across
 * suspend on this SoC family (the cold DE-height-0 failure mode),
 * so the cold profile re-applies the panel set on resume, mirroring
 * the init step. Runtime takeover (plat.drm_init=0) inherits
 * stock's panel and does nothing, as at init. */
static int m_suspend(void *v)
{
    (void)v;
    return 0;
}

static int m_resume(void *v)
{
    struct ctx *c = v;
    if (!c || !c->api)
        return 0;
    if (c->api->config_get(c->api->priv, "plat.drm_init", "1")[0] == '1') {
        plat_set_panel_cold(c);
        c->api->log(c->api->priv, OA_LOG_INFO,
                    "plat: panel reapplied on resume");
    }
    return 0;
}

static const oa_module g_module = {
    .magic = OA_MODULE_MAGIC,
    .abi = OA_ABI_VERSION,
    .size = sizeof(oa_module),
    .name = "plat",
    .version = "0.1",
    .requires = { "" },
    .init = m_init,
    .start = m_start,
    .stop = m_stop,
    .destroy = m_destroy,
    .suspend = m_suspend,
    .resume = m_resume,
};

OA_MODULE_EXPORT(g_module)

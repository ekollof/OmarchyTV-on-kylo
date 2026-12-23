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
#include "openaurora/spi_dev.h"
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
extern int Hal_PQ_SetColorCompensation(int value);
extern int Hal_PQ_SetOffsetGain(int mode, int value);
extern int Hal_PQ_SetBLE(int value);
extern int Hal_PQ_PostSharpness(int index, int value);
extern int Hal_PQ_PostPostSharpness(int index, int value);
extern int Hal_PQ_SetScartUltraBlack(int black, int bright);
extern int Hal_PQ_SetBlackAdjust(int mode, int value);
extern int Hal_PQ_ClearWhite2(int enable, int cb, int cr);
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
static int Hal_PQ_SetColorCompensation(int value) { (void)value; return -1; }
static int Hal_PQ_SetOffsetGain(int mode, int value)
{ (void)mode; (void)value; return -1; }
static int Hal_PQ_SetBLE(int value) { (void)value; return -1; }
static int Hal_PQ_PostSharpness(int index, int value)
{ (void)index; (void)value; return -1; }
static int Hal_PQ_PostPostSharpness(int index, int value)
{ (void)index; (void)value; return -1; }
static int Hal_PQ_SetScartUltraBlack(int black, int bright)
{ (void)black; (void)bright; return -1; }
static int Hal_PQ_SetBlackAdjust(int mode, int value)
{ (void)mode; (void)value; return -1; }
static int Hal_PQ_ClearWhite2(int enable, int cb, int cr)
{ (void)enable; (void)cb; (void)cr; return -1; }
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

/* NOTE: live HDR re-pushes poisoned MPFW on-TV (sticky
 * dark until reboot) when sent outside the connect
 * sequence: standalone DisplayInfo/HDRPara re-pushes and
 * tail re-runs without the SetHDRMode(4)+quality re-send.
 * pq_set_picture_mode replicates the full connect order
 * (Hal mapped -> SetHDRMode(4) -> quality -> tail) and is
 * verified safe live; brightness DisplayInfo re-pushes
 * (FUN_00772670 panel-struct replication) remain TODO.
 * Hal setter scaling is exact (PQ_OSD_MAPPING +
 * _ice_LinearConvert). See PICTURE-UI addendum 5. */
static int g_pq_picmode = 0;
static int g_pq_hdr_timing = -1;
static int pq_apply_tail_impl(int timing, int picmode, int live, int hdr);
static int pq_apply_quality(int a, int b);
static int pq_set_hdr_mode(int mode);
static int pq_phy_convert(int item, int value);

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
    int v = value < 0 ? 0 : value > 100 ? 100 : value;
    int phy = pq_phy_convert(0, v);
    memset(payload, 0, sizeof payload);
    payload[12] = 0;                    /* eSrc */
    payload[13] = ((uint32_t)(uint16_t)phy << 16) | (uint16_t)phy;
    payload[14] = (uint16_t)phy;        /* B offset */
    return pq_quality(1, payload);
}

static int pq_set_contrast(int value)
{
    uint32_t payload[32];
    uint32_t v = (uint32_t)(uint16_t)pq_phy_convert(1, value);
    memset(payload, 0, sizeof payload);
    payload[9] = payload[10] = payload[11] = v;
    return pq_quality(0, payload);
}

static int pq_set_sharpness(int value)
{
    uint32_t payload[32];
    memset(payload, 0, sizeof payload);
    payload[15] = (uint32_t)(uint16_t)pq_phy_convert(5, value);
    return pq_quality(6, payload);
}

static int pq_set_colour(int value)
{
    int v = pq_phy_convert(2, value);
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
    /* Stock ICE_PictureControlSetPictureMode maps SPORT(4) to 0,
     * re-runs RestoreToDefault (internal order: Hal mapped
     * mode -> SetHDRMode(4) -> SetPictureQuality(0,20) ->
     * tail), then _ice_PQ_SetPictureMode. Earlier live tail
     * re-runs without the HDRMode/quality re-send poisoned
     * MPFW on-TV; this replicates the full connect order. */
    {
        int m = mode == 4 ? 0 : mode;
        int mapped = m == 1 ? 7 : m == 2 ? 2 : 1;
        int rc;
        g_pq_picmode = m;
        if (Hal_PQ_SetPictureMode(mapped) < 0)
            return -1;
        if (g_pq_hdr_timing < 0)
            return 0;
        (void)pq_set_hdr_mode(4);
        (void)pq_apply_quality(0, 20);
        rc = pq_apply_tail_impl(g_pq_hdr_timing, m, 0, 1);
        if (g_ctx)
            g_ctx->api->log(g_ctx->api->priv,
                            rc ? OA_LOG_WARN : OA_LOG_INFO,
                            "plat.pq: HDR picmode %d live tail rc=%d",
                            m, rc);
        return rc;
    }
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
    if (mode == 0)
        g_pq_hdr_timing = -1;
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

/* Raw saturation (no UI scaling): firmware PQF/PCF saturation-comp
 * values are already register-domain (147 for HDR10/HDMI). */
static int pq_set_saturation_raw(int value)
{
    if (!pq_fd_ok())
        return -1;
    if (Hal_PQ_SetSaturation(value) < 0)
        return -1;
    return Hal_PQ_SetSaturationSub(value) < 0 ? -1 : 0;
}

/* PLAT_PQ_SHELL_SetColorCompensation @0x90d50c -> Hal. */
static int pq_set_color_compensation(int value)
{
    if (!pq_fd_ok())
        return -1;
    return Hal_PQ_SetColorCompensation(value) < 0 ? -1 : 0;
}

/* Generic three-word SendSetCmd image {subcmd, a, b, c, 0...}. */
static int pq_send_word3(uint32_t subcmd, uint32_t a, uint32_t b, uint32_t c)
{
    struct oa_pq_set_cmd cmd;
    if (!pq_fd_ok())
        return -1;
    memset(&cmd, 0, sizeof cmd);
    cmd.cmd = subcmd;
    cmd.zero[0] = a;
    cmd.zero[1] = b;
    cmd.zero[2] = c;
    return NDAL_VenderVideoExt_SendSetCmd(cmd) == 1 ? 0 : -1;
}

/* Generic two-word SendSetCmd image {subcmd, a, b, 0...}
 * (PLAT_PQ_SHELL_SetYCDelay, Set_MpegNR and SetAdaptive pattern). */
static int pq_send_word2(uint32_t subcmd, uint32_t a, uint32_t b)
{
    struct oa_pq_set_cmd cmd;
    if (!pq_fd_ok())
        return -1;
    memset(&cmd, 0, sizeof cmd);
    cmd.cmd = subcmd;
    cmd.zero[0] = a;
    cmd.zero[1] = b;
    return NDAL_VenderVideoExt_SendSetCmd(cmd) == 1 ? 0 : -1;
}

/* Hal_PQ_SetPictureMode without the UI-sport mapping (stock connect
 * path _ice_PQ_SetPictureMode @0x77465c maps DB mode itself). */
static int pq_set_picture_mode_raw(int mode)
{
    if (!pq_fd_ok())
        return -1;
    return Hal_PQ_SetPictureMode(mode) < 0 ? -1 : 0;
}

static int pq_set_offset_gain(int mode, int value)
{
    if (!pq_fd_ok())
        return -1;
    return Hal_PQ_SetOffsetGain(mode, value) < 0 ? -1 : 0;
}

static int pq_set_ble(int value)
{
    if (!pq_fd_ok())
        return -1;
    return Hal_PQ_SetBLE(value) < 0 ? -1 : 0;
}

/* Sharpness register value without UI scaling (PQF SR_GAIN). */
static int pq_set_sharpness_raw(int value)
{
    uint32_t payload[32];
    memset(payload, 0, sizeof payload);
    payload[15] = (uint32_t)(uint16_t)value;
    return pq_quality(6, payload);
}

/* --- PQF.bin / PCF.pcf value lookup -----------------------------------
 * Stock parsers: PQF.bin by ice_PQ_ParsingDBFile's helpers
 * (FUN_00771b20: NR/SHARP/VD groups), PCF.pcf by FUN_00771a60's
 * section parsers. Both are comma CSV with rows
 * ",<item>,<v0>,<v1>,..." (CRLF). We look values up by item name
 * at a column index instead of replicating the BSS layouts. */
static int pq_csv_value(const char *path, const char *section,
                        const char *item, int col, int *out)
{
    FILE *f = fopen(path, "r");
    char *line = NULL;
    size_t cap = 0;
    ssize_t len;
    int in_section = section == NULL;
    int rc = -1;
    if (!f)
        return -1;
    while ((len = getline(&line, &cap, f)) >= 0) {
        char *save = NULL;
        char *tok;
        int idx = 0;
        /* Section headers are single-token lines (no leading comma). */
        if (len > 0 && line[0] != ',') {
            size_t L = (size_t)len;
            while (L > 0 && (line[L - 1] == '\r' || line[L - 1] == '\n'))
                line[--L] = '\0';
            if (!in_section) {
                if (strcmp(line, section) == 0)
                    in_section = 1;
                continue;
            }
            if (strcmp(line, section) != 0)
                break;
            continue;
        }
        if (!in_section)
            continue;
        tok = strtok_r(line, ",", &save);
        while (tok) {
            if (idx == 0 && strcmp(tok, item) == 0) {
                int c;
                rc = -1;
                for (c = 0; c <= col; c++) {
                    tok = strtok_r(NULL, ",", &save);
                    if (!tok)
                        break;
                    if (c == col) {
                        *out = atoi(tok);
                        rc = 0;
                    }
                }
                break;
            }
            idx++;
            tok = strtok_r(NULL, ",", &save);
        }
        if (rc == 0)
            break;
    }
    free(line);
    fclose(f);
    return rc;
}

/* Exact stock UI scaling: FUN_00772548 @0x772548 reads a
 * 16-byte entry (logic_min u32, logic_bp u16, logic_max u16,
 * phy_min/phy_bp/phy_max u16) from the parsed PCF table at
 * base+0x1088c + idx*0x10 and calls _ice_LinearConvert
 * @0x77247c; the 12-bit adjustments sign-extend phy values.
 * The parsed table is PCF.pcf section PQ_OSD_MAPPING
 * (items in blocks of 12 per picmode: idx = item +
 * block*12, block = picmode 1->1, 2->2, else 0 — verified
 * against SetBrightness/SetColour index bases 0/12/24 and
 * 2/14/26). Falls back to the raw value if PCF unreadable. */
static int pq_phy_convert(int item, int value)
{
    static const char *const rows[6] = {
        "logic_min", "logic_breakpoint", "logic_max",
        "phy_min", "phy_breakpoint", "phy_max",
    };
    int v[6], i, col;
    int blk = g_pq_picmode == 1 ? 1 : g_pq_picmode == 2 ? 2 : 0;
    int p5, p6, p7;
    col = blk * 12 + item;
    for (i = 0; i < 6; i++)
        if (pq_csv_value("/conf/PCF.pcf", "PQ_OSD_MAPPING",
                         rows[i], col, &v[i]) != 0)
            return value;
    p5 = (uint16_t)v[3];
    p6 = (uint16_t)v[4];
    p7 = (uint16_t)v[5];
    if (p7 < p5)
        p5 -= 0x1000;
    if (p6 > 0x7ff)
        p6 -= 0x1000;
    if (value == v[0])
        return p5;
    if (value != v[2]) {
        if (value == v[1])
            return p6;
        if (value < v[1]) {
            if (v[0] < v[1])
                return p5 + (value - v[0]) * (p6 - p5) / (v[1] - v[0]);
            return p5;
        }
        if (v[1] < v[2])
            return p6 + (value - v[1]) * (p7 - p6) / (v[2] - v[1]);
    }
    return p7;
}

static int pqf_val(const char *item, int block, int timing, int *out)
{
    return pq_csv_value("/conf/PQF.bin", NULL, item,
                        block * 26 + timing, out);
}

static int pcf_hdr_val(const char *item, int col, int *out)
{
    /* PQ_COLOR_HDR section: col = type*28 + source*7 + picmode.
     * Caller passes HDR10(0)/HDMI(0) folded into col. */
    return pq_csv_value("/conf/PCF.pcf", "PQ_COLOR_HDR", item, col, out);
}

/* aurora .rodata weights table @0x12a4dc0 (verified:
 * round(1024*(i/255)^2.2) for all 256 entries). */
static const unsigned short pq_wtab[256] = {
    0,0,0,0,0,0,0,0,1,1,1,1,1,1,2,2,
    2,3,3,3,4,4,5,5,6,6,7,7,8,9,9,10,
    11,11,12,13,14,15,16,16,17,18,19,20,21,23,24,25,
    26,27,28,30,31,32,34,35,36,38,39,41,42,44,46,47,
    49,51,52,54,56,58,60,61,63,65,67,69,71,73,76,78,
    80,82,84,87,89,91,94,96,99,101,104,106,109,111,114,117,
    119,122,125,128,131,133,136,139,142,145,148,152,155,158,161,164,
    168,171,174,178,181,184,188,191,195,199,202,206,210,213,217,221,
    225,229,233,237,241,245,249,253,257,261,265,269,274,278,282,287,
    291,296,300,305,309,314,319,323,328,333,338,342,347,352,357,362,
    367,372,377,383,388,393,398,404,409,414,420,425,431,436,442,447,
    453,459,464,470,476,482,488,494,499,505,511,518,524,530,536,542,
    548,555,561,568,574,580,587,593,600,607,613,620,627,634,640,647,
    654,661,668,675,682,689,696,704,711,718,725,733,740,747,755,762,
    770,778,785,793,801,808,816,824,832,840,848,856,864,872,880,888,
    896,904,913,921,929,938,946,955,963,972,980,989,998,1006,1015,1024,
};

/* DisplayInfo (SendSetCmd 34) + HDRPara (36) push, factored
 * out of the HDR tail (stock FUN_00772670 @0x772670).
 * The luminance word uVar36 is computed via the flag-0
 * defaults path (panel struct absent: local_74=500,
 * gamma index 1023 mode 0). NOTE: standalone re-pushes of
 * this pair outside the full tail poisoned MPFW state
 * on-TV (sticky dark until reboot) — only call from the
 * tail. Stock's standalone FUN_00772670 calls from the
 * brightness/contrast setters rely on the panel struct +
 * LinearConvert table (PCF+0x1088c), not yet replicated.
 * HDRPara p1 byte1 (stock scaled-lum uVar23) remains 0. */
static int pq_push_hdr_displayinfo(int picmode)
{
    static const char *const di_items[10] = {
        "DispInfoR_X", "DispInfoR_Y", "DispInfoG_X", "DispInfoG_Y",
        "DispInfoB_X", "DispInfoB_Y", "DispInfoW_X", "DispInfoW_Y",
        "DispInfo_Max", "DispInfo_Min",
    };
    uint32_t di[10] = { 0 };
    uint32_t words[6];
    uint32_t hp[3] = { 0, 0, 0 };
    int bratio = 20, protect = 0, oetf = 255, light = 0, wp = 0;
    int gamut = 1, power = 95, cwgt = 96;
    struct oa_pq_set_cmd cmd;
    int fails = 0, i;
    for (i = 0; i < 10; i++)
        if (pq_csv_value("/conf/PCF.pcf", "PQ_HDR", di_items[i],
                         picmode, (int *)&di[i]) != 0)
            fails++;
    if (pq_csv_value("/conf/PCF.pcf", "PQ_HDR", "HDRPara_Bratio",
                     picmode, &bratio) != 0)
        fails++;
    if (pq_csv_value("/conf/PCF.pcf", "PQ_HDR", "HDRPara_ProtectRatio",
                     picmode, &protect) != 0)
        fails++;
    if (pq_csv_value("/conf/PCF.pcf", "PQ_HDR", "HDRPara_OetfBlend",
                     picmode, &oetf) != 0)
        fails++;
    if (pq_csv_value("/conf/PCF.pcf", "PQ_HDR", "HDRPara_LightWgt",
                     picmode, &light) != 0)
        fails++;
    if (pq_csv_value("/conf/PCF.pcf", "PQ_HDR", "HDRPara_WhitePoint",
                     picmode, &wp) != 0)
        fails++;
    if (pq_csv_value("/conf/PCF.pcf", "PQ_HDR", "HDRPara_GamutTarget",
                     picmode, &gamut) != 0)
        fails++;
    if (pq_csv_value("/conf/PCF.pcf", "PQ_HDR", "HDRPara_Power",
                     picmode, &power) != 0)
        fails++;
    if (pq_csv_value("/conf/PCF.pcf", "PQ_HDR", "HDRPara_ColorWgt",
                     picmode, &cwgt) != 0)
        fails++;
    words[0] = di[0] | (di[1] << 16);
    words[1] = di[2] | (di[3] << 16);
    words[2] = di[4] | (di[5] << 16);
    words[3] = di[6] | (di[7] << 16);
    {
        int gr = 4058, gg = 3867, gb = 4091;
        uint32_t mx = di[8] & 0xffffu;
        uint32_t ir, ig, ib, t1, t2, t3, u22, u36;
        (void)pq_csv_value("/conf/PCF.pcf", "PQ_GAMMA", "PQ_1023", 0, &gr);
        (void)pq_csv_value("/conf/PCF.pcf", "PQ_GAMMA", "PQ_1023", 1, &gg);
        (void)pq_csv_value("/conf/PCF.pcf", "PQ_GAMMA", "PQ_1023", 2, &gb);
        ir = (uint32_t)((gr & 0xffff) >> 4); if (ir > 0xff) ir = 0xff;
        ig = (uint32_t)((gg & 0xffff) >> 4); if (ig > 0xff) ig = 0xff;
        ib = (uint32_t)((gb & 0xffff) >> 4); if (ib > 0xff) ib = 0xff;
        t1 = pq_wtab[ig];
        t2 = pq_wtab[ir];
        t3 = pq_wtab[ib];
        t1 = (t1 * ((mx * 0x2f8u) >> 10)) >> 10;
        t2 = (((mx * 0xa0u) >> 10) * t2) >> 10;
        t3 = (t3 * ((mx * 100u) >> 10)) >> 10;
        u22 = (500u * ((t1 + t2 + t3) & 0xffffu)) / 1000u;
        u36 = u22 < 10001u ? u22 + 15u : 10000u;
        words[4] = u36 | (di[9] << 16);
    }
    words[5] = 1; /* eOETFMode (PCF PQ_HDR row 10) */
    memset(&cmd, 0, sizeof cmd);
    cmd.cmd = 34;
    cmd.info = words;
    if (!pq_fd_ok() || NDAL_VenderVideoExt_SendSetCmd(cmd) != 1)
        fails++;
    /* FUN_00772670 packing: p1={Bratio, scaled-lum, OetfBlend,
     * LightWgt&0xff}, p2={LightWgt, WhitePoint},
     * p3={GamutTarget, Power, ColorWgt, next-picsmode Bratio}.
     * Scaled-lum byte (stock uVar23) not yet replicated: 0. */
    hp[0] = (uint32_t)(bratio & 0xff) | ((uint32_t)(oetf & 0xff) << 16) |
            ((uint32_t)(light & 0xff) << 24);
    hp[1] = (uint32_t)(light & 0xffff) | ((uint32_t)(wp & 0xffff) << 16);
    hp[2] = (uint32_t)(gamut & 0xff) | ((uint32_t)(power & 0xff) << 8) |
            ((uint32_t)(cwgt & 0xff) << 16) | ((uint32_t)(bratio & 0xff) << 24);
    (void)protect;
    memset(&cmd, 0, sizeof cmd);
    cmd.cmd = 0x24;
    cmd.info = hp;
    if (!pq_fd_ok() || NDAL_VenderVideoExt_SendSetCmd(cmd) != 1)
        fails++;
    return fails;
}

/* HDR PQ tail (stage 1): push sequence from stock
 * ice_PQ_RestoreToDefault's HDMI branch after SetHDRMode(4)
 * (aurora @0x776a5e..0x7777fa), values parsed at runtime from
 * /conf/PQF.bin (VD/NR/SHARP groups, parser FUN_00771b20) and
 * the PQ_COLOR_HDR section of /conf/PCF.pcf (FUN_00771a60).
 * Order: YCDelay, OffsetGain x6, VideoDecoder x8 (index 4 is
 * PQF saturation item 3 — stock skips index 3), HdmiPC, IPCSC,
 * FactoryNR, MpegNR, Sharpness, AdaptiveLuma/Chroma, BLE,
 * ColorCompensation, CM4 skin data. Softpix sums are taken as
 * zero (status-0 path; gains are then the PCF wVals verbatim).
 * White/black adjust and DisplayInfo/HDRPara included below. */
static int pq_apply_tail_impl(int timing, int picmode, int live, int hdr)
{
    int fails = 0, i, rc;
    static const char *const vd_items[10] = {
        "PQ_VD_AGC_MODE", "PQ_VD_MANUAL_GAIN", "PQ_VD_IF_COMP_TYPE",
        "PQ_VD_SATURATION", "PQ_VD_SECAM_LUMA_FILTER_SEL",
        "PQ_VD_SECAM_CHROMA_FILTER_SEL", "PQ_VD_RGB_LUMA_DELAY",
        "PQ_VD_RGB_CHROMA_DELAY", "PQ_VD_YC_DELAY_STEP",
        "PQ_VD_YC_DELAY_SELECT",
    };
    static const char *const nr_items[16] = {
        "PQ_TNR_OFF_STRENGTH", "PQ_TNR_LOW_STRENGTH",
        "PQ_TNR_MID_STRENGTH", "PQ_TNR_HIGH_STRENGTH",
        "PQ_SNR_OFF_STRENGTH", "PQ_SNR_LOW_STRENGTH",
        "PQ_SNR_MID_STRENGTH", "PQ_SNR_HIGH_STRENGTH",
        "PQ_BNR_OFF_GAIN", "PQ_BNR_LOW_GAIN", "PQ_BNR_MID_GAIN",
        "PQ_BNR_HIGH_GAIN", "PQ_BNR_OFF_LOW_TH", "PQ_BNR_LOW_MID_TH",
        "PQ_BNR_MID_HIGH_TH", "PQ_BNR_GRADIENT_FLAT_TH",
    };
    int vd[10] = { 0 }, nr[16] = { 0 }, sr_gain = 0;
    int og_mode[6] = { 0 }, og_val[6] = { 0 };
    int sat_comp = 147, skin_hh = 133, skin_hs = 490;
    if (timing < 0 || timing > 25 || picmode < 0 || picmode > 4)
        return -1;
    g_pq_picmode = picmode;
    for (i = 0; i < 10; i++)
        if (pqf_val(vd_items[i], picmode, timing, &vd[i]) != 0)
            fails++;
    for (i = 0; i < 16; i++)
        if (pqf_val(nr_items[i], picmode, timing, &nr[i]) != 0)
            fails++;
    if (pqf_val("PQ_SR_GAIN", picmode, timing, &sr_gain) != 0)
        fails++;
    for (i = 0; i < 6; i++) {
        char name[40];
        snprintf(name, sizeof name, "SetOffsetGain_emode_Step%d", i);
        if (pcf_hdr_val(name, picmode, &og_mode[i]) != 0)
            fails++;
        snprintf(name, sizeof name, "SetOffsetGain_wVal_Step%d", i);
        if (pcf_hdr_val(name, picmode, &og_val[i]) != 0)
            fails++;
    }
    if (pcf_hdr_val("PQ_COLOR_SATURATION_COMP", picmode, &sat_comp) != 0)
        fails++;
    if (pcf_hdr_val("PQ_COLOR_SKINDATA_HH", picmode, &skin_hh) != 0)
        fails++;
    if (pcf_hdr_val("PQ_COLOR_SKINDATA_HS", picmode, &skin_hs) != 0)
        fails++;
    if (fails > 20)
        return -1;

    fails = 0;
    if (pq_send_word2(0x3d, (uint32_t)vd[8], (uint32_t)vd[9]) != 0)
        fails++;
    for (i = 0; i < 6; i++)
        if (pq_set_offset_gain(og_mode[i], og_val[i]) != 0)
            fails++;
    {
        static const int vd_idx[8] = { 0, 1, 2, 4, 5, 6, 7, 8 };
        static const int vd_src[8] = { 0, 1, 2, 3, 4, 5, 6, 7 };
        for (i = 0; i < 8; i++)
            if (pq_set_video_decoder(vd_idx[i], vd[vd_src[i]]) != 0)
                fails++;
    }
    if (pq_set_hdmi_pc(1) != 0)
        fails++;
    if (pq_set_ipcsc(0) != 0)
        fails++;
    {
        struct oa_pq_set_cmd cmd;
        memset(&cmd, 0, sizeof cmd);
        cmd.cmd = 0x26; /* SetFactoryNR */
        cmd.zero[0] = (uint32_t)timing;
        cmd.zero[1] = (uint32_t)nr[0];
        cmd.zero[2] = (uint32_t)nr[4];
        cmd.zero[3] = (uint32_t)nr[1];
        cmd.zero[4] = (uint32_t)nr[5];
        cmd.zero[5] = (uint32_t)nr[2];
        cmd.zero[6] = (uint32_t)nr[6];
        cmd.zero[7] = (uint32_t)nr[3];
        cmd.zero[8] = (uint32_t)nr[7];
        if (NDAL_VenderVideoExt_SendSetCmd(cmd) != 1)
            fails++;
    }
    for (i = 0; i < 4; i++)
        if (pq_send_word2(0x10, (uint32_t)i, (uint32_t)nr[8 + i]) != 0)
            fails++;
    for (i = 0; i < 3; i++)
        if (pq_send_word2(0x11, (uint32_t)i, (uint32_t)nr[12 + i]) != 0)
            fails++;
    if (pq_send_word2(0x12, (uint32_t)nr[15], 0) != 0)
        fails++;
    if (pq_set_sharpness_raw(sr_gain) != 0)
        fails++;
    { /* PostSharpness family enabled (bisect step 1) */
        /* Post-sharpness family (FUN_00772bdc/772e5c/772f58/772b38,
         * SHARP byte items 1-15,17-23 + VD ultra-black bytes).
         * Hal direct for Post/PostPost/Scart; SendSetCmd 0x14
         * (SRTI) / 0x13 (TI) with {path=0, index, value}. */
        static const char *const sharp_items[24] = {
            "PQ_SR_GAIN", "PQ_SR_GAIN_H1", "PQ_SR_GAIN_H2",
            "PQ_SR_GAIN_H3", "PQ_SR_GAIN_H4", "PQ_SR_GAIN_V1",
            "PQ_SR_GAIN_V2", "PQ_SR_GAIN_V3", "PQ_SR_CORING_H",
            "PQ_SR_CORING_V", "PQ_LTI_GAIN", "PQ_LTI_CORING",
            "PQ_LTI_RANGE", "PQ_CTI_GAIN", "PQ_CTI_CORING",
            "PQ_CTI_RANGE", "PQ_HLPF_PEAKING_GAIN",
            "PQ_POST_SR_GAIN_H1", "PQ_POST_SR_GAIN_H2",
            "PQ_POST_SR_GAIN_H3", "PQ_POST_SR_GAIN_H4",
            "PQ_POST_SR_GAIN_V1", "PQ_POST_SR_GAIN_V2",
            "PQ_POST_SR_GAIN_V3",
        };
        int sh[24] = { 0 };
        for (i = 1; i < 24; i++)
            if (pqf_val(sharp_items[i], picmode, timing, &sh[i]) != 0)
                fails++;
        if (pq_fd_ok()) {
            for (i = 0; i < 9; i++)
                if (Hal_PQ_PostSharpness(i, sh[1 + i]) < 0)
                    fails++;
            for (i = 0; i < 7; i++)
                if (Hal_PQ_PostPostSharpness(i, sh[17 + i]) < 0)
                    fails++;
            {
                int ub = 0, ubr = 0;
                if (pqf_val("PQ_VD_ULTRA_BLACK_BLACK", picmode, timing, &ub) != 0)
                    fails++;
                if (pqf_val("PQ_VD_ULTRA_BLACK_BRIGHT", picmode, timing, &ubr) != 0)
                    fails++;
                if (Hal_PQ_SetScartUltraBlack(ub, ubr) < 0)
                    fails++;
            }
        } else {
            fails++;
        }
        if (pq_send_word3(0x14, 0, 0, (uint32_t)sh[10]) != 0)
            fails++;
        if (pq_send_word3(0x14, 0, 1, (uint32_t)sh[11]) != 0)
            fails++;
        if (pq_send_word3(0x14, 0, 4, (uint32_t)sh[12]) != 0)
            fails++;
        if (pq_send_word3(0x13, 0, 2, (uint32_t)sh[13]) != 0)
            fails++;
        if (pq_send_word3(0x13, 0, 3, (uint32_t)sh[14]) != 0)
            fails++;
        if (pq_send_word3(0x13, 0, 5, (uint32_t)sh[15]) != 0)
            fails++;
    }
    {
        /* White/black adjust (softpix-0 path @0x7774fa sums):
         * SetBlackAdjust(1, BLE_GAIN), WhiteTone2(1, WHITETONE,
         * WHITETONE_Cr), WhiteAdjust(0,0) — PCF PQ_COLOR_HDR
         * entry halfwords 1,3,4. */
        int ble = 0, wt = 160, wtcr = 128;
        if (pcf_hdr_val("PQ_COLOR_BLE_GAIN", picmode, &ble) != 0)
            fails++;
        if (pcf_hdr_val("PQ_COLOR_WHITETONE", picmode, &wt) != 0)
            fails++;
        if (pcf_hdr_val("PQ_COLOR_WHITETONE_Cr", picmode, &wtcr) != 0)
            fails++;
        if (!pq_fd_ok() || Hal_PQ_SetBlackAdjust(1, ble) < 0)
            fails++;
        if (!pq_fd_ok() || Hal_PQ_ClearWhite2(1, wt, wtcr) < 0)
            fails++;
        if (pq_send_word2(0x41, 0, 0) != 0) /* WhiteAdjust(0,0) */
            fails++;
    }
    if (pq_send_word2(0x40, 1, 0) != 0) /* AdaptiveLuma(1) */
        fails++;
    if (pq_send_word2(0x3f, 1, 0) != 0) /* AdaptiveChroma(1) */
        fails++;
    if (pq_set_ble(200) != 0)
        fails++;
    if (pq_set_color_compensation(sat_comp) != 0)
        fails++;
    if (pq_send_word2(0x18, (uint32_t)skin_hh, (uint32_t)skin_hs) != 0)
        fails++;
    {
        /* Dynamic contrast (_ice_PQ_SetDynamicContrast(0,0) stock
         * flag-off path): curve base by HDR status (SDR 0, HDR10 6;
         * PCF PQ_DC Dark/Normal/Bright groups of 18) via SendSetCmd
         * 0x15, then shell mode 1 via Hal type2 payload[18]. Softpix
         * curve offsets taken as zero (status-0 path). */
        unsigned char dark[18] = { 0 }, norm[18] = { 0 }, bright[18] = { 0 };
        struct oa_pq_set_cmd cmd;
        uint32_t payload[24];
        for (i = 0; i < 18; i++) {
            char name[24];
            int dv = 0, nv = 0, bv = 0;
            snprintf(name, sizeof name, "PQ_DC_VALUE_%d", i + 1);
            if (pq_csv_value("/conf/PCF.pcf", "PQ_DC", name, hdr ? 18 : 0, &dv) != 0)
                fails++;
            if (pq_csv_value("/conf/PCF.pcf", "PQ_DC", name, hdr ? 19 : 1, &nv) != 0)
                fails++;
            if (pq_csv_value("/conf/PCF.pcf", "PQ_DC", name, hdr ? 20 : 2, &bv) != 0)
                fails++;
            dark[i] = (unsigned char)dv;
            norm[i] = (unsigned char)nv;
            bright[i] = (unsigned char)bv;
        }
        memset(&cmd, 0, sizeof cmd);
        cmd.cmd = 0x15;
        cmd.info = (uint32_t *)dark;
        cmd.tail[0] = (uint32_t)(uintptr_t)norm;
        cmd.tail[1] = (uint32_t)(uintptr_t)bright;
        if (!pq_fd_ok() || NDAL_VenderVideoExt_SendSetCmd(cmd) != 1)
            fails++;
        memset(payload, 0, sizeof payload);
        payload[18] = 1;
        if (pq_quality(2, payload) != 0)
            fails++;
    }
    {
        /* WB param (FUN_00776568 colour-temp level 1 path):
         * wb.txt line values via Hal type4 payload[20..25]
         * (R/G/B gains, R/G/B offsets — payload offsets from
         * SetWBParam asm: params copied to payload+80 bytes;
         * payload[0..5] here zeroed the gains -> black screen). */
        FILE *f = fopen("/conf/wb.txt", "r");
        uint32_t payload[24];
        memset(payload, 0, sizeof payload);
        if (f) {
            char *line = NULL;
            size_t cap = 0;
            if (getline(&line, &cap, f) >= 0) {
                char *save = NULL, *tok = strtok_r(line, ",", &save);
                int k;
                for (k = 0; k < 6 && tok; k++) {
                    payload[20 + k] = (uint32_t)atoi(tok);
                    tok = strtok_r(NULL, ",", &save);
                }
            }
            free(line);
            fclose(f);
            if (pq_quality(4, payload) != 0)
                fails++;
        }
    }
    if (!live)
        fails += pq_push_hdr_displayinfo(picmode);
    rc = fails ? -1 : 0;
    if (rc == 0)
        g_pq_hdr_timing = hdr ? timing : -1;
    if (g_ctx)
        g_ctx->api->log(g_ctx->api->priv, rc ? OA_LOG_WARN : OA_LOG_INFO,
                        "plat.pq: %s tail timing=%d picmode=%d fails=%d", hdr ? "HDR" : "SDR",
                        timing, picmode, fails);
    return rc;
}

static int pq_apply_hdr_tail(int timing, int picmode)
{
    return pq_apply_tail_impl(timing, picmode, 0, 1);
}

static int pq_apply_sdr_tail(int timing, int picmode)
{
    return pq_apply_tail_impl(timing, picmode, 0, 0);
}

static const oa_plat_pq_iface g_pq_iface = {pq_set_brightness,
                                            pq_set_contrast,
                                            pq_set_sharpness,
                                            pq_set_colour,
                                            pq_set_hue,
                                            pq_set_picture_mode,
                                            pq_fd_ok,
                                            pq_set_hdr_mode,
                                            pq_set_ipcsc,
                                            pq_set_hdmi_pc,
                                            pq_get_hdr_status,
                                            pq_apply_quality,
                                            pq_set_video_decoder,
                                            pq_set_rgb_only,
                                            pq_set_saturation_raw,
                                            pq_set_color_compensation,
                                            pq_set_picture_mode_raw,
                                            pq_apply_hdr_tail,
                                            pq_apply_sdr_tail};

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
    /* Per-step logs: common init occasionally blocks ~3 s in one
     * of these HAL calls (boot variance, 2026-12-19); timestamps
     * pinpoint the wait. */
    Hal_Video_Vpltio_Init();
    c->api->log(c->api->priv, OA_LOG_INFO, "plat: common: vpltio done");
    Hal_Video_V4l2InfoInit();
    c->api->log(c->api->priv, OA_LOG_INFO, "plat: common: v4l2info done");
    Hal_Video_DrmShareMemCreate();
    c->api->log(c->api->priv, OA_LOG_INFO, "plat: common: sharemem done");
    if (drm_init) {
        Hal_Video_DrmInit(1);
        c->api->log(c->api->priv, OA_LOG_INFO, "plat: common: drminit done");
    } else {
        c->api->log(c->api->priv, OA_LOG_WARN,
                    "plat: Hal_Video_DrmInit skipped; preserving the vendor OSD");
    }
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

/* Permanent EDID HDR advertisement (gated plat.edid_hdr=1):
 * stock derives the regular profile by inserting HDR blocks
 * (setVSVDB2RegularEDID @0x778b00); the empirical equivalent
 * proven on-TV sets the ST2084 bit in the HDMI VSDB HDR_EOTF
 * byte (OUI+7) of every replicated profile copy in SPI
 * partition 0 (addr 0x20000, 64 KiB) and fixes the CEA ext
 * checksum. Transport: DEV ioctls on /dev/ntkspi (erase
 * 0x40185320, write 0x4018531f — Hal raw write does not
 * program this flash). Idempotent: when the bit is already
 * set everywhere this is read-only. One-time backup to
 * /buffer/spi-part0-backup-autopatch.bin before first write;
 * readback verified after. */
static void edid_hdr_patch(struct ctx *c)
{
    oa_spi spi;
    uint8_t *part, *orig;
    int found = 0, changed = 0;
    uint32_t off;
    if (c->api->config_get(c->api->priv, "plat.edid_hdr", "0")[0] != '1')
        return;
    part = malloc(65536);
    orig = malloc(65536);
    if (!part || !orig) {
        free(part);
        free(orig);
        return;
    }
    if (oa_spi_open(&spi, NULL, OA_SPI_DEFAULT_DEVICE) != 0 ||
        !oa_spi_read(&spi, 0x20000u, 65536u, part)) {
        c->api->log(c->api->priv, OA_LOG_WARN,
                    "plat: EDID HDR patch: SPI read failed, skipped");
        free(part);
        free(orig);
        oa_spi_close(&spi);
        return;
    }
    memcpy(orig, part, 65536);
    for (off = 0; off + 128u <= 65536u; off += 128u) {
        static const uint8_t magic[8] = { 0x00, 0xff, 0xff, 0xff,
                                          0xff, 0xff, 0xff, 0x00 };
        int exts, e;
        if (memcmp(part + off, magic, 8) != 0)
            continue;
        exts = part[off + 126];
        for (e = 0; e < exts; e++) {
            uint32_t x = off + 128u * (uint32_t)(e + 1);
            uint32_t pos;
            if (x + 128u > 65536u || part[x] != 2)
                continue;
            for (pos = x + 4; pos + 1 < x + 127;) {
                uint32_t tag = part[pos] >> 5;
                uint32_t len = part[pos] & 31u;
                if (len == 0)
                    break;
                if (tag == 3 && len >= 11u &&
                    part[pos + 1] == 0x03 && part[pos + 2] == 0x0c &&
                    part[pos + 3] == 0x00) {
                    uint8_t *eotf = &part[pos + 1 + 7];
                    found++;
                    if (!(*eotf & 0x02u)) {
                        unsigned sum = 0;
                        uint32_t i;
                        *eotf |= 0x02u;
                        changed++;
                        for (i = 0; i < 127u; i++)
                            sum += part[x + i];
                        part[x + 127] = (uint8_t)(0u - (sum & 0xffu));
                    }
                }
                pos += len + 1u;
            }
        }
    }
    c->api->log(c->api->priv, OA_LOG_INFO,
                "plat: EDID HDR patch: %d VSDB, %d to patch",
                found, changed);
    if (changed > 0) {
        FILE *bf = fopen("/buffer/spi-part0-backup-autopatch.bin", "wx");
        uint8_t *back;
        int ok;
        if (bf) {
            (void)fwrite(orig, 1, 65536, bf);
            fclose(bf);
        }
        ok = oa_spi_erase_write(&spi, 0x20000u, part, 65536u);
        back = malloc(65536);
        if (ok && back && oa_spi_read(&spi, 0x20000u, 65536u, back))
            ok = memcmp(back, part, 65536) == 0;
        else
            ok = 0;
        free(back);
        c->api->log(c->api->priv, ok ? OA_LOG_INFO : OA_LOG_WARN,
                    "plat: EDID HDR patch %s (%d copies)",
                    ok ? "written+verified" : "write FAILED", changed);
        if (!ok)
            c->errors |= 0x100;
    }
    free(part);
    free(orig);
    oa_spi_close(&spi);
}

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
    if (drm_init && access("/tmp/oa-panel-set", F_OK) != 0)
        plat_set_panel_cold(c);
    else if (drm_init)
        /* oa-splash already issued the early cold SetPanel this
         * boot (marker written on its return); re-issuing here
         * would only re-blank the panel mid-boot. Resume still
         * reapplies unconditionally above. */
        c->api->log(c->api->priv, OA_LOG_INFO,
                    "plat: cold SetPanel skipped (early splash set)");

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

    edid_hdr_patch(c);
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
    /* Quiesce returns 0 immediately (see m_quiesce): this module owns
     * no worker, heap cleanup or reversible device close after start.
     * The HAL bring-up above is process-global and the firmware has no
     * recovered de-init sequence; unpublishing is the whole synchronous
     * teardown. A reload must not be read as driver/HAL reset, and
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
/* Suspend class KEEP: no workers/timers/fallible releases exist
 * to complete; HAL handles are process-global and retained
 * across suspend by design (see m_stop). */
static int m_quiesce(void *v)
{
    (void)v;
    return 0;
}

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
    .quiesce = m_quiesce,
};

OA_MODULE_EXPORT(g_module)

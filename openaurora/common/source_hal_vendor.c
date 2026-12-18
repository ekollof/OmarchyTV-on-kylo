/* Production source HAL table: direct libNDAL3/libNDAL_EX calls. */
#include "openaurora/source_hal.h"

#include <errno.h>
#include <fcntl.h>
#include <stddef.h>
#include <string.h>
#include <sys/ioctl.h>
#include <unistd.h>

#ifdef OA_NO_VENDOR
static int no_open(int index) { (void)index; return -1; }
static void no_close(int fd) { (void)fd; }
static void no_select(int fd, int id) { (void)fd; (void)id; }
static void no_start(int fd) { (void)fd; }
static void no_audio(int path, int id, const void *rec)
{
    (void)path; (void)id; (void)rec;
}
static int no_vplt(int cmd, int a, void *buf, void *buf2, int c, int d,
                   int e, int f, int g)
{
    (void)cmd; (void)a; (void)buf; (void)buf2; (void)c; (void)d;
    (void)e; (void)f; (void)g;
    return -1;
}
static void no_info_get(int index, void *out) { (void)index; (void)out; }
static void no_info_set(int index, int w0, int w1, int w2, int w3)
{
    (void)index; (void)w0; (void)w1; (void)w2; (void)w3;
}
static void no_info_reset(int index) { (void)index; }
static void no_drm_get(int index, void *out) { (void)index; (void)out; }
static void no_fd_get(void *out) { (void)out; }
static void no_fd_set(int w0, int w1, int w2, int w3, int w4,
                      int w5, int w6, int w7, int w8)
{
    (void)w0; (void)w1; (void)w2; (void)w3; (void)w4;
    (void)w5; (void)w6; (void)w7; (void)w8;
}
static int no_device(int index) { (void)index; return -1; }
static int no_plane(int path) { (void)path; return -1; }
static void no_plane_info(int plane, void *out) { (void)plane; (void)out; }
static void no_dp(int dev, int w0, int w1, int w2)
{
    (void)dev; (void)w0; (void)w1; (void)w2;
}
static void no_video_ext(int flag, unsigned type) { (void)flag; (void)type; }
static void no_dec_stop(int path) { (void)path; }
static void no_dec_close(int path) { (void)path; }
static void no_sd(void) {}
static int no_ioctl(int fd, unsigned long request, void *arg)
{
    (void)fd; (void)request; (void)arg;
    return -1;
}
static int no_color(int fd, uint32_t v0, uint32_t v1)
{
    (void)fd; (void)v0; (void)v1;
    return -1;
}
static void no_pc_mode(int fd, uint32_t mode) { (void)fd; (void)mode; }
static int no_dpsource_send(int dev, const void *desc)
{
    (void)dev; (void)desc;
    return -1;
}
static int no_hdmi_extra(int path, int mode, uint32_t *words)
{
    (void)path; (void)mode; (void)words;
    return -1;
}
static int no_hdmi_hdr(const uint32_t *words)
{
    (void)words;
    return -1;
}
static int no_hdmi_clr(int port) { (void)port; return -1; }
static int no_hdmi_extra_ctrl(int ctrl, void *value)
{
    (void)ctrl; (void)value;
    return -1;
}
static int no_hdmi_rxclk(int port, int on)
{
    (void)port; (void)on;
    return -1;
}
static const struct oa_dev_gpio_io *no_dev_gpio_io(void) { return NULL; }
static void no_delay_ms(int ms) { (void)ms; }
static int no_hpd_ident(int index) { (void)index; return -1; }
static int no_drm_set_mute(int fd, unsigned plane, int enable, int on)
{
    (void)fd; (void)plane; (void)enable; (void)on;
    return -1;
}
static const struct oa_source_hal g_hal = {
    no_open, no_close, no_select, no_start, no_audio, no_vplt,
    no_info_get, no_info_set, no_info_reset, no_drm_get, no_fd_get, no_fd_set,
    no_device, no_plane, no_plane_info, no_dp, no_video_ext,
    no_dec_stop, no_dec_close, no_sd, no_ioctl, no_color, no_pc_mode,
    no_dpsource_send, no_hdmi_extra, no_hdmi_hdr,
    no_hdmi_clr, no_hdmi_extra_ctrl, no_hdmi_rxclk, no_dev_gpio_io,
    no_delay_ms, no_hpd_ident, no_drm_set_mute
};
#else
extern int Hal_Vin_Open(int index);
extern void Hal_Vin_Close(int fd);
extern void Hal_Vin_SelectInput(int fd, int id);
extern void Hal_Vin_SetStreamStart(int fd);
extern int Hal_Vin_SetColorSystem(int fd, int unused, uint32_t v0, uint32_t v1);
extern void Hal_Vin_SetPcMode(int fd, uint32_t mode);
extern void Hal_Audio_EasySelect(int path, int id, const void *records);
extern int Hal_Video_Vpltio_SendCmd(int cmd, int a, void *buf, void *buf2,
                                    int c, int d, int e, int f, int g);
extern void Hal_Video_Get_V4l2Info(int index, void *out);
extern void Hal_Video_Set_V4l2Info(int index, int w0, int w1, int w2, int w3);
extern void Hal_Video_Reset_V4l2Info(int index);
extern void Hal_Video_Get_V4l2Drm(int index, void *out);
extern void Hal_Video_Get_V4l2FdCommon(void *out);
extern void Hal_Video_Set_V4l2FdCommon(int w0, int w1, int w2, int w3, int w4,
                                       int w5, int w6, int w7, int w8);
extern int Hal_Video_Get_DrmDeviceId(int index);
extern int Hal_Video_VideoPath_to_PlaneType(int path);
extern void Hal_Video_Get_DrmPlaneInfo(int plane, void *out);
extern void Hal_Video_Drm_Set_DpSource(int dev, int w0, int w1, int w2);
extern void NDAL_VideoExt_OpenDevice(int flag, unsigned type);
extern void Hal_VideoDec_Close(int path);

static int hal_ioctl(int fd, unsigned long request, void *arg)
{
    return ioctl(fd, request, arg);
}
static void hal_dec_stop(int path)
{
    /* PLAT_DEC_StopVideoDecoding is internal to aurora; Hal_VideoDec_Streamoff
     * is part of its body but only with the decoder state. Keep the stage
     * explicit without inventing the missing state machine. */
    (void)path;
}
/* No-op for now: this stack never opens a Hal_VideoDec decoder
 * (the WiDi/app paths use NDAL_VideoExt_OpenDevice, and no
 * receiver is implemented), and Hal_VideoDec_Close on an
 * unopened path segfaults in vendor NDAL (observed on-TV
 * 2026-12-18: leaving the WiDi source for APM/HDMI crashed the
 * core). Wire a real open/close pair when a decoder consumer
 * exists. */
static void hal_dec_close(int path) { (void)path; }
static void hal_sd_video_connect(void)
{
    /* PLAT_DEC_SdVideoConnect is internal to aurora; the low-level type-1
     * path is not used by this set's Bronlijst. Keep the slot explicit. */
}
static int hal_vin_color_system(int fd, uint32_t v0, uint32_t v1)
{
    /* plat_vin_slot_set_auto_color_system @0x0092ec80 passes the table words
     * in r2/r3; Hal ignores r1 and sends ioctl 0x40085618 with {v0,v1}. */
    return Hal_Vin_SetColorSystem(fd, 0, v0, v1);
}
extern int NDAL_VideoExt_GetHDMIExtraInfo(unsigned path, unsigned mode,
                                         void *buf);
extern int NDAL_VideoExt_Set_HDMI_ClrRatioScramble(unsigned port);
extern int NDAL_VideoExt_SetHDMIExtraCtrl(unsigned char ctrl, void *value);
extern int NDAL_VideoExt_SetHDMIRXCLK(unsigned port, unsigned char on);
extern const struct oa_dev_gpio_io *oa_dev_gpio_vendor_io(void);
/* 84-byte by-value image. The first 16 bytes travel in r0-r3 and the
 * rest on the stack, which is what SendSetCmd homes. */
struct oa_pq_set_cmd {
    uint32_t cmd;
    uint32_t zero[11];
    uint32_t *info;
    uint32_t tail[8];
};
_Static_assert(sizeof(struct oa_pq_set_cmd) == OA_HDMI_HDR_SET_BYTES,
               "SendSetCmd argument image");
_Static_assert(offsetof(struct oa_pq_set_cmd, info) == 0x30,
               "HDR pointer offset");
extern int NDAL_VenderVideoExt_SendSetCmd(struct oa_pq_set_cmd cmd);

static int hal_hdmi_extra(int path, int mode, uint32_t *words)
{
    int rc;
    if (!words || path < 0 || mode < 0)
        return -1;
    rc = NDAL_VideoExt_GetHDMIExtraInfo((unsigned)path, (unsigned)mode, words);
    return rc == 0 ? 0 : -1;
}
static int hal_hdmi_hdr(const uint32_t *words)
{
    struct oa_pq_set_cmd cmd;
    int rc;
    if (!words)
        return -1;
    memset(&cmd, 0, sizeof cmd);
    cmd.cmd = OA_HDMI_HDR_SET_CMD;
    cmd.info = (uint32_t *)words;
    rc = NDAL_VenderVideoExt_SendSetCmd(cmd);
    if (rc == 1)
        return 0;
    /* SendSetCmd uses NDAL's process-global PQ fd. When that fd was
     * never opened, repeat the same 0xba87 image on /dev/ndppq:
     * word 0 is subcommand 0x8a and word 12 points at the nine words. */
    {
        uint32_t image[OA_HDMI_HDR_SET_BYTES / 4];
        int fd, ir, err;
        memset(image, 0, sizeof image);
        image[0] = OA_HDMI_HDR_SET_SUB;
        image[0x30 / 4] = (uint32_t)(uintptr_t)words;
        fd = open("/dev/ndppq", O_RDWR);
        if (fd < 0)
            return -errno;
        ir = ioctl(fd, 0xba87, image);
        err = errno;
        close(fd);
        return ir == 0 ? 0 : (err ? -err : -1);
    }
}
static int hal_hdmi_clr_ratio(int port)
{
    return NDAL_VideoExt_Set_HDMI_ClrRatioScramble((unsigned)port);
}
static int hal_hdmi_extra_ctrl(int ctrl, void *value)
{
    return NDAL_VideoExt_SetHDMIExtraCtrl((unsigned char)ctrl, value);
}
static int hal_hdmi_rxclk(int port, int on)
{
    return NDAL_VideoExt_SetHDMIRXCLK((unsigned)port,
                                      (unsigned char)(on ? 1 : 0));
}
static const struct oa_dev_gpio_io *hal_dev_gpio_io(void)
{
    return oa_dev_gpio_vendor_io();
}
static void hal_delay_ms(int ms)
{
    if (ms > 0)
        usleep((useconds_t)ms * 1000u);
}
extern int Hal_Gpio_Read(int pin, int *level);
static int hal_hpd_ident(int index)
{
    /* PLAT_VIU_GET_HDMI_IDENT @0x901a38: arg-1 indexes the 0x139f448 table
     * {202,200,201}; arg 0/other uses the 0xcb (203) fallback. */
    static const int pins[3] = { 202, 200, 201 };
    unsigned idx = ((unsigned)index - 1u) & 0xffu;
    int pin = idx < 3u ? pins[idx] : 203;
    int level = 0;
    if (Hal_Gpio_Read(pin, &level) != 0)
        return 0;
    return level & 0xff;
}
extern int Hal_Video_Drm_Set_Mute(int fd, unsigned plane, int enable, int on);
static int hal_drm_set_mute(int fd, unsigned plane, int enable, int on)
{
    return Hal_Video_Drm_Set_Mute(fd, plane, enable, on);
}
static int hal_dpsource_send(int dev, const void *desc)
{
    /* Hal_Video_Drm_Set_DpSource copies 420 bytes from a stack frame
     * holding only its 3 arguments, so the tail was undefined; sending the
     * fetched desc directly through the same kernel ioctl is the faithful
     * payload minus the stack garbage. */
    if (dev < 0 || !desc) return -1;
    return ioctl(dev, 0xc1a46451UL, (void *)desc) == 0 ? 0 : -1;
}
static const struct oa_source_hal g_hal = {
    Hal_Vin_Open, Hal_Vin_Close, Hal_Vin_SelectInput, Hal_Vin_SetStreamStart,
    Hal_Audio_EasySelect, Hal_Video_Vpltio_SendCmd,
    Hal_Video_Get_V4l2Info, Hal_Video_Set_V4l2Info, Hal_Video_Reset_V4l2Info,
    Hal_Video_Get_V4l2Drm, Hal_Video_Get_V4l2FdCommon,
    Hal_Video_Set_V4l2FdCommon,
    Hal_Video_Get_DrmDeviceId, Hal_Video_VideoPath_to_PlaneType,
    Hal_Video_Get_DrmPlaneInfo, Hal_Video_Drm_Set_DpSource,
    NDAL_VideoExt_OpenDevice, hal_dec_stop, hal_dec_close,
    hal_sd_video_connect, hal_ioctl, hal_vin_color_system,
    Hal_Vin_SetPcMode, hal_dpsource_send, hal_hdmi_extra, hal_hdmi_hdr,
    hal_hdmi_clr_ratio, hal_hdmi_extra_ctrl, hal_hdmi_rxclk,
    hal_dev_gpio_io, hal_delay_ms, hal_hpd_ident, hal_drm_set_mute
};
#endif

const struct oa_source_hal *oa_source_hal(void)
{
    return &g_hal;
}

/* Source-switch HAL seam.
 *
 * The sequence is recovered from aurora's PLAT_VIU_ChangeInput /
 * plat_vin_slot_connect and the shipped libNDAL3/libNDAL_EX wrappers. The
 * module must be host-testable without a TV, so every hardware call goes
 * through this table. Production uses common/source_hal_vendor.c; the fake
 * test supplies its own oa_source_hal().
 *
 * All pointers are caller-owned. Get_V4l2Info is 4 words; FdCommon is 9
 * words; Get_V4l2Drm and the V4L2 ext-control payload are 0x1a4 bytes.
 */
#ifndef OPENAURORA_SOURCE_HAL_H
#define OPENAURORA_SOURCE_HAL_H

#include <stdint.h>

/* NDAL_VenderVideoExt_SendSetCmd homes 0x54 argument bytes. Command
 * 0x23 is rewritten to PQ subcommand 0x8a at word 0; the nine HDR
 * words are a pointer at byte 0x30. ioctl is 0xba87 on the NDAL fd. */
#define OA_HDMI_HDR_SET_BYTES 0x54u
#define OA_HDMI_HDR_SET_CMD 0x23u
#define OA_HDMI_HDR_SET_SUB 0x8au

struct oa_dev_gpio_io;

struct oa_source_hal {
    int (*vin_open)(int index);            /* 0..4 -> /dev/video20/24/21/28/66 */
    void (*vin_close)(int fd);
    void (*vin_select)(int fd, int id);
    void (*vin_start)(int fd);
    void (*audio_easy_select)(int path, int id, const void *records);
    /* Matches libNDAL3 Hal_Video_Vpltio_SendCmd register layout:
     * w0=cmd(r0), w1=buf(r2), w2=buf2(r3), w3..w7=stack, w8=a(r1).
     * Commands 0x4c4/0x285 use two user pointers (buf, buf2). */
    int (*vpltio_send)(int cmd, int a, void *buf, void *buf2, int c, int d,
                       int e, int f, int g);
    void (*v4l2_info_get)(int index, void *out4);
    void (*v4l2_info_set)(int index, int w0, int w1, int w2, int w3);
    void (*v4l2_info_reset)(int index);
    void (*v4l2_drm_get)(int index, void *out_1a4);
    void (*v4l2_fd_get)(void *out9);
    void (*v4l2_fd_set)(int w0, int w1, int w2, int w3, int w4,
                        int w5, int w6, int w7, int w8);
    int (*drm_device_id)(int index);
    int (*drm_plane_type)(int path);
    void (*drm_plane_info)(int plane, void *out12);
    void (*drm_set_dpsource)(int dev, int w0, int w1, int w2);
    void (*video_ext_open)(int flag, unsigned type);
    void (*video_dec_stop)(int path);      /* PLAT_DEC_StopVideoDecoding */
    void (*video_dec_close)(int path);     /* Hal_VideoDec_Close */
    void (*sd_video_connect)(void);        /* PLAT_DEC_SdVideoConnect, type 1 */
    int (*ioctl)(int fd, unsigned long request, void *arg);
    /* plat_vin_slot_set_auto_color_system: open VIN(0), set the color-system
     * words, close. The vendor calls it from dev_src_init after creating the
     * hotplug task; the two words are table entry 2 = 0x00ff40ff, 0. */
    int (*vin_set_color_system)(int fd, uint32_t v0, uint32_t v1);
    /* plat_vin_slot_set_hdmi_phy: Hal_Vin_SetPcMode(fd, phy word7). */
    void (*vin_set_pc_mode)(int fd, uint32_t mode);
    /* Raw 420-byte DP-source descriptor send (ioctl 0xc1a46451). Kept on
     * the seam so host/qemu fakes see the exact payload and kernel-module
     * builds can intercept it. */
    int (*drm_dpsource_send)(int dev, const void *desc);
    /* PLAT_VIN_GetHDMIExtraInfo: NDAL returns 0 on success. mode 4 is
     * the 9-word HDMI info block. */
    int (*hdmi_extra_info)(int path, int mode, uint32_t *words9);
    /* PLAT_PQ_SHELL_SetHdmiHDRInfo via SendSetCmd. words9 is the
     * already-fixed nine-word block. */
    int (*hdmi_hdr_set)(const uint32_t *words9);
    /* DEV_SRC_ConfigFrontEndDevice @0x8fc6e0: clear ratio/scramble,
     * HDMI extra ctrl 8, HPD GPIO toggle via dev_gpio, RXCLK by port,
     * 500 ms delay. */
    int (*hdmi_clr_ratio_scramble)(int port);
    int (*hdmi_extra_ctrl)(int ctrl, void *value);
    int (*hdmi_rxclk)(int port, int on);
    const struct oa_dev_gpio_io *(*dev_gpio_io)(void);
    void (*delay_ms)(int ms);
    /* PLAT_VIU_GET_HDMI_IDENT @0x901a38: index 0..3 maps through the
     * 0x139f448 table to Hal_Gpio_Read pins 203,202,200,201 and returns
     * the raw nonzero/zero level (or -1 on an invalid argument). */
    int (*hpd_ident)(int index);
    /* plat_drm_set_mute -> Hal_Video_Drm_Set_Mute(fd, plane, 1, on),
     * ioctl 0xc00c6455 with three words {plane, enable, on}. Used by
     * stock ICE_VideoHide/Show (PLAT_VOUT_EnableBlueScreen) on VIU
     * lost-signal/signal-lock to hide the external video path. */
    int (*drm_set_mute)(int fd, unsigned plane, int enable, int on);
};

const struct oa_source_hal *oa_source_hal(void);

#endif

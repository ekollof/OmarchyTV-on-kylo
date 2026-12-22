/* Shared ioctl ABI for the oa-viu kernel module (/dev/oa-viu).
 *
 * oa-viu is the thin kernel-side owner for the Novatek VIU/DP source
 * latch: user space keeps the source state machine and descriptor
 * policy; the module invokes the shipped ntkdriver_nondovi entry points
 * directly and exposes the small connect-info state for debugging /
 * forcing a latch without depending on vendor HAL side effects.
 */
#ifndef OPENAURORA_OA_VIU_UAPI_H
#define OPENAURORA_OA_VIU_UAPI_H

#ifdef __KERNEL__
#include <linux/types.h>
#include <linux/ioctl.h>
typedef u32 oa_u32;
typedef s32 oa_s32;
#else
#include <stdint.h>
#include <sys/ioctl.h>
typedef uint32_t oa_u32;
typedef int32_t oa_s32;
#endif

#define OA_VIU_CONNECT_INFO_SIZE 0x74
#define OA_VIU_DP_DESC_SIZE 0x1a4

struct oa_viu_info {
    oa_u32 magic;
    oa_u32 version;
    oa_u32 change_input_addr;
    oa_u32 get_connect_addr;
    oa_u32 get_dp_desc_addr;
    oa_u32 set_dp_source_addr;
    oa_u32 connect_info_addr;
};

struct oa_viu_conn {
    unsigned char data[OA_VIU_CONNECT_INFO_SIZE];
};

struct oa_viu_desc {
    oa_u32 dev;
    oa_u32 reserved;
    unsigned char desc[OA_VIU_DP_DESC_SIZE];
};

struct oa_viu_dp_source {
    oa_u32 path;
    oa_u32 reserved;
    unsigned char desc[OA_VIU_DP_DESC_SIZE];
};

struct oa_viu_change {
    oa_s32 path;
    oa_s32 source;
    oa_s32 rc;
    oa_u32 reserved;
};

/* Direct-call escape hatch for cold-boot display bring-up experiments:
 * invokes a fixed table of ntkdriver_nondovi entry points by index so
 * the caller can replay stock boot-time kernel state (test-pattern
 * off, SetVID, FR2IP open) without a module rebuild per experiment. */
#define OA_VIU_CALL_SET_TEST_PATTERN 0 /* PLAT_VIU_SetTestPattern(a0) */
#define OA_VIU_CALL_SET_VID 1          /* PLAT_VIU_SetVID(a0, a1) */
#define OA_VIU_CALL_OPEN_FR2IP 2       /* NDP_ExtSrc_OpenFr2ip(a0, a1) */
#define OA_VIU_CALL_DRM_OPEN 3         /* KER_FR2IP_DRM_Open(a0, NULL) */
#define OA_VIU_CALL_GET_TEST_PATTERN_ID 4 /* PLAT_VIU_GetTestPatternID() */
#define OA_VIU_CALL_IS_AVAILABLE 5     /* VPL_FR2IP_IsAvailable(a0) */
#define OA_VIU_CALL_VIU_INIT_DONE 6    /* *gbPLAT_VIU_InitDone */
#define OA_VIU_CALL_VIU_INITIAL 7      /* PLAT_VIU_Initial() */
#define OA_VIU_CALL_GET_SRC_TYPE 8     /* VPL_SRC_GetSrcType(a0) */
#define OA_VIU_CALL_BUILD_MODE_BY_RES 9 /* VPL_SRC_MODE_BuildModeByRes(a0,a1,a2,a3) */
#define OA_VIU_CALL_VIDSETTING_WORD 10 /* gstVidSetting[a0*0x7c + a1] (word offset) */
#define OA_VIU_CALL_GET_SRC_INTERFACE 11 /* VPL_SRC_GetSrcInterface(a0) */
#define OA_VIU_CALL_FIND_MODE 12      /* _SRC_MODE_FindMode(a0); rc=mode idx byte */
#define OA_VIU_CALL_CONFIG_MODE 13    /* FindMode+ConfigMode(a0); rc=mode idx */
#define OA_VIU_CALL_SYNCINFO_WORD 14  /* VPL_SRC_GetSyncInfo2(a0,buf,a1); rc=buf word[a2] */
#define OA_VIU_CALL_MODEPARAM_WORD 15 /* VPL_SRC_MODE_GetModeParam(a0); rc=word[a1] */
#define OA_VIU_CALL_CONFIG_MODE_HDMI 16 /* _SRC_MODE_ConfigMode_HDMI(a0) */
#define OA_VIU_CALL_PANEL_DE_SIZE 17  /* VPL_SCLR_Output_GetPanelDESize(&w,&h) -> rc=w | h<<16 */
#define OA_VIU_CALL_MAX_DEI_FB_SIZE 18 /* VPL_SCLR_CTRL_GetMaxDeiFbSize(a0) */
#define OA_VIU_CALL_VIDSETTING_WRITE 19 /* gstVidSetting[a0*0x7c+a1] = a2 */
#define OA_VIU_CALL_WAKE_TASK 20        /* wake_up_process(find_get_task_by_vpid(a0)); rc=was_woken; kernel threads only */
#define OA_VIU_CALL_SET_CSC_MODE 21     /* VPL_SCLR_SetCSCmodeHDR(a0=path<2, a1=mode<=16); rc=ret */
#define OA_VIU_CALL_GET_MODEINFO_WORD 22 /* VPL_SRC_MODE_GetModeInfo(a0); rc=word[a1<60] */
#define OA_VIU_CALL_GET_VIDSETUP_CSC                                                               \
    23 /* PLAT_PQIF_GetVIDSetupIPCSC(a0,local); rc=enCSCMode(word1) */
#define OA_VIU_CALL_GET_VIDSETUP_CS                                                                \
    24 /* PLAT_PQIF_GetVIDSetupIPCSC(a0,local); rc=enColorSpace(word0) */
#define OA_VIU_CALL_GET_EXTRA_WORD 25 /* VPL_HDMI_GetExtraInfo(a0=path,a1=mode,buf9); rc=buf[a2] */

struct oa_viu_call {
    oa_s32 fn;
    oa_s32 a0;
    oa_s32 a1;
    oa_s32 a2;
    oa_s32 a3;
    oa_s32 rc;
    oa_u32 reserved;
};

#define OA_VIU_IOC_MAGIC 'V'
#define OA_VIU_IOC_INFO _IOR(OA_VIU_IOC_MAGIC, 1, struct oa_viu_info)
#define OA_VIU_IOC_GET_CONN _IOR(OA_VIU_IOC_MAGIC, 2, struct oa_viu_conn)
#define OA_VIU_IOC_SET_CONN _IOW(OA_VIU_IOC_MAGIC, 3, struct oa_viu_conn)
#define OA_VIU_IOC_GET_DESC _IOWR(OA_VIU_IOC_MAGIC, 4, struct oa_viu_desc)
#define OA_VIU_IOC_SET_DP_SOURCE _IOWR(OA_VIU_IOC_MAGIC, 5, struct oa_viu_dp_source)
#define OA_VIU_IOC_CHANGE_INPUT _IOWR(OA_VIU_IOC_MAGIC, 6, struct oa_viu_change)
#define OA_VIU_IOC_CALL _IOWR(OA_VIU_IOC_MAGIC, 7, struct oa_viu_call)

#define OA_VIU_MAGIC 0x4f415649u /* "OAVI" */
#define OA_VIU_VERSION 1u

#endif

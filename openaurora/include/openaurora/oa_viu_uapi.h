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

#define OA_VIU_IOC_MAGIC 'V'
#define OA_VIU_IOC_INFO _IOR(OA_VIU_IOC_MAGIC, 1, struct oa_viu_info)
#define OA_VIU_IOC_GET_CONN _IOR(OA_VIU_IOC_MAGIC, 2, struct oa_viu_conn)
#define OA_VIU_IOC_SET_CONN _IOW(OA_VIU_IOC_MAGIC, 3, struct oa_viu_conn)
#define OA_VIU_IOC_GET_DESC _IOWR(OA_VIU_IOC_MAGIC, 4, struct oa_viu_desc)
#define OA_VIU_IOC_SET_DP_SOURCE _IOWR(OA_VIU_IOC_MAGIC, 5, struct oa_viu_dp_source)
#define OA_VIU_IOC_CHANGE_INPUT _IOWR(OA_VIU_IOC_MAGIC, 6, struct oa_viu_change)

#define OA_VIU_MAGIC 0x4f415649u /* "OAVI" */
#define OA_VIU_VERSION 1u

#endif

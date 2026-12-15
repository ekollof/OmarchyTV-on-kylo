/* Shared ioctl ABI for the oa-dummap kernel module (/dev/oa-dummap).
 *
 * The NDP DRM driver never makes dumb GEMs mmap-able through the DRM fd.
 * oa-dummap maps a physical range supplied as the mmap file offset
 * (offset = phys, page aligned) with write-combine attributes, and can
 * resolve a dumb GEM handle from a DRM fd to its physical address via the
 * driver's own GEM lookup so mod_display can mmap the scanout buffer.
 */
#ifndef OPENAURORA_OA_DUMMAP_UAPI_H
#define OPENAURORA_OA_DUMMAP_UAPI_H

#ifdef __KERNEL__
#include <linux/types.h>
#include <linux/ioctl.h>
typedef u32 oa_u32;
#else
#include <stdint.h>
#include <sys/ioctl.h>
typedef uint32_t oa_u32;
#endif

struct oa_dummap_phys {
    oa_u32 drm_fd;
    oa_u32 handle;
    oa_u32 phys;
    oa_u32 size;
};

/* Resolve a dumb GEM handle opened on drm_fd to its physical address. */
#define OA_DUMMAP_IOC_PHYS _IOWR('D', 1, struct oa_dummap_phys)

#endif

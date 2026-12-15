#include <linux/module.h>
#include <linux/kernel.h>
#include <linux/init.h>
#include <linux/types.h>
#include <linux/device.h>
#include <linux/platform_device.h>
#include <linux/mutex.h>

struct drm_master;
extern void drm_master_put(struct drm_master **master);

/* Detach the current DRM master (if any) from a DRM device.
 *
 * On this TV the DRM master is held from boot by an early opener
 * (inherited fds in system daemons), so Hal_Video_DrmInit's
 * SET_MASTER ioctl (0x641e) always fails EINVAL and the vendor
 * HAL falls into its NIPC client path, which blocks forever
 * waiting for a master handshake that never comes. Clearing
 * dev->master (drm_setmaster_ioctl checks dev+0x2c in the
 * running kernel; master_mutex at dev+0x60) lets the next
 * SET_MASTER succeed: the caller becomes master/server.
 *
 * mode 0 = report only, mode 1 = detach via drm_master_put.
 * NOTE: the drvdata layout is not the drm_device base (drvdata+0x2c
 * reads 0 while a master exists), so mode 1 does not clear a live
 * master; inherited card0 fds are dropped with oa-closefd instead.
 * Scan modes that dereferenced candidate pointers oopsed and were
 * removed — do not reintroduce wild kernel dereferences.
 */
static char *devname = "ndp-drm.0";
static unsigned long mode;
static unsigned long master_off = 0x2c;
static unsigned long base_off;
module_param(devname, charp, 0644);
MODULE_PARM_DESC(devname, "platform device name (ndp-drm.0)");
module_param(mode, ulong, 0644);
MODULE_PARM_DESC(mode, "0=report 1=clear master");
module_param(master_off, ulong, 0644);
MODULE_PARM_DESC(master_off, "offset of master in embedded drm_device");
module_param(base_off, ulong, 0644);
MODULE_PARM_DESC(base_off, "offset of drm_device inside drvdata");

static int __init oa_drmmaster_init(void)
{
    struct device *d;
    void *drv;
    struct drm_master **mp;
    d = bus_find_device_by_name(&platform_bus_type, NULL, devname);
    if (!d) {
        printk(KERN_INFO "oa-drmmaster: device %s not found\n", devname);
        return -ENODEV;
    }
    drv = dev_get_drvdata(d);
    if (!drv) {
        printk(KERN_INFO "oa-drmmaster: %s has no drvdata\n", devname);
        put_device(d);
        return -ENODEV;
    }
    /* No locking: drvdata may embed drm_device at base_off, and
     * master_mutex offset is only valid relative to the real
     * drm_device base. Callers run this at takeover start when
     * no DRM ioctls are in flight. */
    mp = (struct drm_master **)((char *)drv + base_off + master_off);
    printk(KERN_INFO "oa-drmmaster: %s drvdata=%p master(+0x%lx)=%p\n",
           devname, drv, base_off + master_off, *mp);
    if (mode == 0) {
        volatile u32 *w = (volatile u32 *)drv;
        int i;
        for (i = 0; i < 16; i += 4)
            printk(KERN_INFO "oa-drmmaster: drv+0x%02x: %08x %08x %08x %08x\n",
                   i * 4, w[i], w[i + 1], w[i + 2], w[i + 3]);
    }
    if (mode == 1 && *mp) {
        drm_master_put(mp);
        printk(KERN_INFO "oa-drmmaster: master cleared (now %p)\n", *mp);
    }
    put_device(d);
    return 0;
}

static void __exit oa_drmmaster_exit(void)
{
}

module_init(oa_drmmaster_init);
module_exit(oa_drmmaster_exit);

MODULE_LICENSE("GPL");
MODULE_AUTHOR("openaurora");
MODULE_DESCRIPTION("detach DRM master from ndp-drm device");

#include <linux/module.h>
#include <linux/kernel.h>
#include <linux/init.h>
#include <linux/types.h>
#include <linux/fs.h>
#include <linux/miscdevice.h>
#include <linux/mm.h>
#include <linux/file.h>
#include <linux/uaccess.h>
#include <linux/kdev_t.h>

#include "oa_dummap_uapi.h"

extern unsigned long kallsyms_lookup_name(const char *name);

/* oa-dummap: map a physical framebuffer range (mmap offset = phys) and
 * resolve a DRM GEM handle to its physical address.
 *
 * The NDP DRM driver never makes dumb GEMs mmap-able through the DRM fd,
 * and the NDAL map-offset token is not usable for mmap. The vendor HAL
 * never mmaps dumb buffers. This module exposes /dev/oa-dummap:
 *   mmap(offset=phys, len)  write-combined remap_pfn_range
 *   OA_DUMMAP_IOC_PHYS      drm_gem_object_lookup(fd,handle) +
 *                           ndp_drm_gem_phyical_addr_device(obj)
 * One module load serves all buffers and reloads; root-only device.
 */
#define OA_DRM_MAJOR 226
#define OA_DUMMAP_MAX_LEN (64UL << 20)

typedef void *(*oa_gem_lookup_fn)(void *dev, u32 handle);
typedef void (*oa_gem_unref_fn)(void *obj);
typedef u32 (*oa_gem_phys_fn)(void *obj);

static oa_gem_lookup_fn p_gem_lookup;
static oa_gem_unref_fn p_gem_unref;
static oa_gem_phys_fn p_gem_phys;
typedef void *(*oa_idr_find_fn)(void *idr, int id);
static oa_idr_find_fn p_idr_find;
static void *p_drm_minors_idr;

static int oa_dummap_mmap(struct file *filp, struct vm_area_struct *vma)
{
    unsigned long len = vma->vm_end - vma->vm_start;
    unsigned long pfn = vma->vm_pgoff;
    (void)filp;
    if (!pfn || !len || len > OA_DUMMAP_MAX_LEN)
        return -EINVAL;
    if (pfn + (len >> PAGE_SHIFT) < pfn)
        return -EINVAL;
    vma->vm_page_prot = pgprot_writecombine(vm_get_page_prot(vma->vm_flags));
    if (remap_pfn_range(vma, vma->vm_start, pfn, len, vma->vm_page_prot))
        return -EAGAIN;
    return 0;
}

static long oa_dummap_ioctl(struct file *filp, unsigned int cmd,
                            unsigned long arg)
{
    void __user *argp = (void __user *)arg;
    (void)filp;
    if (cmd != OA_DUMMAP_IOC_PHYS)
        return -ENOTTY;
    if (!p_gem_lookup || !p_gem_unref || !p_gem_phys ||
        !p_idr_find || !p_drm_minors_idr)
        return -ENOSYS;
    {
        struct oa_dummap_phys op;
        struct file *f;
        void *obj;
        void *dev;
        int rc = 0;
        if (copy_from_user(&op, argp, sizeof op))
            return -EFAULT;
        if ((int)op.drm_fd < 0 || !op.handle)
            return -EINVAL;
        f = fget((int)op.drm_fd);
        if (!f)
            return -EBADF;
        /* Vendor DRM lookup takes the drm_device; the card0 file carries
         * neither private_data nor rdev. minor->dev (+12) is the
         * drm_device (dev_private at +24, set by vendor drv_load). */
        dev = NULL;
        {
            int id;
            for (id = 0; id < 2 && !dev; id++) {
                void *minor = p_idr_find(p_drm_minors_idr, id);
                void *cand;
                if (!minor)
                    continue;
                cand = *(void **)((char *)minor + 12);
                if (cand && *(void **)((char *)cand + 24))
                    dev = cand;
            }
        }
        if (!dev) {
            fput(f);
            return -ENODEV;
        }
        obj = p_gem_lookup(dev, op.handle);
        if (!obj) {
            fput(f);
            return -ENOENT;
        }
        op.phys = p_gem_phys(obj);
        if (!op.phys)
            rc = -ENOENT;
        p_gem_unref(obj);
        fput(f);
        if (rc)
            return rc;
        if (copy_to_user(argp, &op, sizeof op))
            return -EFAULT;
        return 0;
    }
}

static const struct file_operations oa_dummap_fops = {
    .owner = THIS_MODULE,
    .mmap = oa_dummap_mmap,
    .unlocked_ioctl = oa_dummap_ioctl,
};

static struct miscdevice oa_dummap_dev = {
    .minor = MISC_DYNAMIC_MINOR,
    .name = "oa-dummap",
    .fops = &oa_dummap_fops,
};

static int __init oa_dummap_init(void)
{
    int rc;
    p_gem_lookup = (oa_gem_lookup_fn) kallsyms_lookup_name("drm_gem_object_lookup");
    p_gem_unref = (oa_gem_unref_fn)
        kallsyms_lookup_name("drm_gem_object_unreference_unlocked");
    p_gem_phys = (oa_gem_phys_fn)
        kallsyms_lookup_name("ndp_drm_gem_phyical_addr_device");
    p_idr_find = (oa_idr_find_fn)kallsyms_lookup_name("idr_find_slowpath");
    p_drm_minors_idr = (void *)kallsyms_lookup_name("drm_minors_idr");
    rc = misc_register(&oa_dummap_dev);
    if (rc)
        return rc;
    printk(KERN_INFO "oa-dummap: /dev/%s ready (lookup=%p unref=%p phys=%p idrfind=%p minorsidr=%p)\n",
           oa_dummap_dev.name, p_gem_lookup, p_gem_unref, p_gem_phys,
           p_idr_find, p_drm_minors_idr);
    return 0;
}

static void __exit oa_dummap_exit(void)
{
    misc_deregister(&oa_dummap_dev);
    printk(KERN_INFO "oa-dummap: exit\n");
}

module_init(oa_dummap_init);
module_exit(oa_dummap_exit);

MODULE_LICENSE("GPL");
MODULE_AUTHOR("openaurora");
MODULE_DESCRIPTION("mmap physical CMA/dumb framebuffers and resolve dumb GEM phys");

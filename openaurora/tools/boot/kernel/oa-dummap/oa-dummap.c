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

typedef void *(*oa_gem_lookup_fn)(void *filp, u32 handle);
typedef void (*oa_gem_unref_fn)(void *obj);
typedef u32 (*oa_gem_phys_fn)(void *obj);

static oa_gem_lookup_fn p_gem_lookup;
static oa_gem_unref_fn p_gem_unref;
static oa_gem_phys_fn p_gem_phys;
static void *p_drm_open;

/* Vendor kernel struct file layout differs from the build tree (vendor
 * CONFIG_DEBUG_SPINLOCK=y): drm_open stores file->private_data at +0xb4
 * (ker0 0x8040dea0: str r4,[r6,#0xb4], also read by drm_read at 0x8040e19c)
 * and sets drm_file->filp at +0x54 (0x8040dea4). file->f_op is +0x14 and
 * file_operations.open is +0x30 (ntkndpdrm ndp_drm_driver_fops+0x30 ->
 * drm_open). Only accept a file whose fops->open is drm_open, then require
 * the private_data->filp back-pointer to match. */
#define OA_VENDOR_FILE_FOP_OFF       0x14
#define OA_VENDOR_FOPS_OPEN_OFF      0x30
#define OA_VENDOR_FILE_PRIVATE_OFF   0xb4
#define OA_VENDOR_DRMFILE_FILP_OFF   0x54

static void *oa_vendor_drm_file(struct file *f)
{
    void *fop;
    void *priv;

    if (!f)
        return NULL;
    fop = *(void **)((char *)f + OA_VENDOR_FILE_FOP_OFF);
    if (!fop || *(void **)((char *)fop + OA_VENDOR_FOPS_OPEN_OFF) != p_drm_open)
        return NULL;
    priv = *(void **)((char *)f + OA_VENDOR_FILE_PRIVATE_OFF);
    if (!priv ||
        *(void **)((char *)priv + OA_VENDOR_DRMFILE_FILP_OFF) != f)
        return NULL;
    return priv;
}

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
    if (!p_gem_lookup || !p_gem_unref || !p_gem_phys || !p_drm_open)
        return -ENOSYS;
    {
        struct oa_dummap_phys op;
        struct file *f;
        void *drm_file;
        void *obj;
        int rc = 0;
        if (copy_from_user(&op, argp, sizeof op))
            return -EFAULT;
        if ((int)op.drm_fd < 0 || !op.handle)
            return -EINVAL;
        f = fget((int)op.drm_fd);
        if (!f)
            return -EBADF;
        /* Vendor drm_gem_object_lookup takes drm_file*, not drm_device*
         * (ker0 0x8040f170 locks filp->table_lock at +0x44 and looks up
         * filp->object_idr at +0x1c). */
        drm_file = oa_vendor_drm_file(f);
        if (!drm_file) {
            fput(f);
            return -EINVAL;
        }
        obj = p_gem_lookup(drm_file, op.handle);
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
    p_drm_open = (void *)kallsyms_lookup_name("drm_open");
    rc = misc_register(&oa_dummap_dev);
    if (rc)
        return rc;
    printk(KERN_INFO "oa-dummap: /dev/%s ready (lookup=%p unref=%p phys=%p open=%p)\n",
           oa_dummap_dev.name, p_gem_lookup, p_gem_unref, p_gem_phys,
           p_drm_open);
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

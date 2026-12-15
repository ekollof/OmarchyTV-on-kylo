#include <linux/module.h>
#include <linux/kernel.h>
#include <linux/init.h>
#include <linux/types.h>
#include <linux/fs.h>
#include <linux/miscdevice.h>
#include <linux/mm.h>
#include <linux/slab.h>

/* oa-dummap: mmap a physical CMA/dumb buffer to userspace.
 *
 * The ndp DRM driver never registers a vma offset for dumb GEM
 * objects (its _4k dumb-create variant skips
 * drm_gem_create_mmap_offset), so DRM mmap of a dumb buffer always
 * EINVALs, and the NDAL map-off token cannot be mmap'd either.
 * Vendor HAL never mmaps dumb buffers. This module exposes a
 * single-buffer misc device whose mmap remaps the supplied phys
 * range write-combined, mirroring dma_mmap_wc (the vanilla CMA
 * mmap semantics). One load covers one allocation (params phys +
 * size); reload it per buffer.
 *
 * phys comes from the NDAL map-off (0xb3) return token for the
 * dumb handle (verified equal to the CMA phys on-TV by readback).
 */
static unsigned long phys;
static unsigned long size = 0x1000;
module_param(phys, ulong, 0644);
MODULE_PARM_DESC(phys, "physical address of the buffer to map");
module_param(size, ulong, 0644);
MODULE_PARM_DESC(size, "bytes to map (rounded down to page)");

static int oa_dummap_mmap(struct file *filp, struct vm_area_struct *vma)
{
    unsigned long len = vma->vm_end - vma->vm_start;
    unsigned long pfn = phys >> PAGE_SHIFT;
    if (vma->vm_pgoff != 0)
        return -EINVAL;
    if (len > (size & PAGE_MASK))
        return -EINVAL;
    vma->vm_page_prot = pgprot_writecombine(vm_get_page_prot(vma->vm_flags));
    if (remap_pfn_range(vma, vma->vm_start, pfn, len, vma->vm_page_prot))
        return -EAGAIN;
    return 0;
}

static const struct file_operations oa_dummap_fops = {
    .owner = THIS_MODULE,
    .mmap = oa_dummap_mmap,
};

static struct miscdevice oa_dummap_dev = {
    .minor = MISC_DYNAMIC_MINOR,
    .name = "oa-dummap",
    .fops = &oa_dummap_fops,
};

static int __init oa_dummap_init(void)
{
    int rc;
    if (!phys || !size)
        return -EINVAL;
    rc = misc_register(&oa_dummap_dev);
    if (rc)
        return rc;
    printk(KERN_INFO "oa-dummap: /dev/%s phys=%lx size=%lx minor=%d\n",
           oa_dummap_dev.name, phys, size & PAGE_MASK, oa_dummap_dev.minor);
    return 0;
}

static void __exit oa_dummap_exit(void)
{
    misc_deregister(&oa_dummap_dev);
}

module_init(oa_dummap_init);
module_exit(oa_dummap_exit);

MODULE_LICENSE("GPL");
MODULE_AUTHOR("openaurora");
MODULE_DESCRIPTION("mmap a physical CMA dumb buffer to userspace");

#include <linux/module.h>
#include <linux/kernel.h>
#include <linux/init.h>
#include <linux/types.h>
#include <linux/io.h>

/* General-purpose memory density scanner.
 *
 * Addressing (amode): 0 = phys via ioremap, 1 = phys via direct map
 * (VA = phys + delta), 2 = raw kernel VA.
 *
 * Mask modes (per 4KB block, thresh words must match):
 *   0 nonzero word
 *   1 alpha byte == 0xFF
 *   2 alpha == 0xFF and word != 0xFFFFFFFF (opaque pixel vs poison)
 *   3 alpha byte == 0x00
 *   4 word == value
 * Coalesced matching ranges are printed with printk ("oa-scan ...").
 */
static unsigned long base;
static unsigned long bytes;
static unsigned long delta;
static unsigned long amode;
static unsigned long mask = 2;
static unsigned long thresh = 900;
static unsigned long value;
module_param(base, ulong, 0644);
MODULE_PARM_DESC(base, "physical base or VA");
module_param(bytes, ulong, 0644);
MODULE_PARM_DESC(bytes, "byte count");
module_param(delta, ulong, 0644);
MODULE_PARM_DESC(delta, "direct-map delta VA-phys (amode 1)");
module_param(amode, ulong, 0644);
MODULE_PARM_DESC(amode, "0=ioremap 1=direct 2=raw VA");
module_param(mask, ulong, 0644);
MODULE_PARM_DESC(mask, "0=nonzero 1=alphaFF 2=alphaFF!full 3=alpha00 4=eq value");
module_param(thresh, ulong, 0644);
MODULE_PARM_DESC(thresh, "matching words per 4KB block (default 900; mask0: 1)");
module_param(value, ulong, 0644);
MODULE_PARM_DESC(value, "word value (mask 4)");

static int word_matches(u32 w)
{
    switch (mask) {
    case 0:
        return w != 0;
    case 1:
        return (w >> 24) == 0xff;
    case 3:
        return (w >> 24) == 0;
    case 4:
        return w == (u32)value;
    default:
        return (w >> 24) == 0xff && w != 0xffffffffu;
    }
}

static int __init oa_scan_init(void)
{
    unsigned long off = 0;
    unsigned long range_start = 0;
    int in_range = 0;
    int ranges = 0;
    if (!bytes)
        return -EINVAL;
    while (off < bytes) {
        unsigned long chunk = bytes - off;
        volatile u32 *p;
        unsigned long i, nwords;
        int mapped = 0;
        if (chunk > 0x800000)
            chunk = 0x800000;
        if (amode == 2) {
            p = (volatile u32 *)(base + off);
        } else if (amode == 1) {
            p = (volatile u32 *)(base + off + delta);
        } else {
            p = ioremap(base + off, chunk);
            if (!p)
                return -ENOMEM;
            mapped = 1;
        }
        nwords = chunk / 4;
        for (i = 0; i < nwords; i += 1024) {
            unsigned long j;
            int cnt = 0;
            for (j = i; j < i + 1024 && j < nwords; j++) {
                if (word_matches(p[j]))
                    cnt++;
            }
            if ((unsigned long)cnt >= thresh) {
                if (!in_range) {
                    in_range = 1;
                    range_start = base + off + i * 4;
                }
            } else if (in_range) {
                in_range = 0;
                ranges++;
                if (ranges <= 256)
                    printk(KERN_INFO "oa-scan dense %08lx-%08lx\n",
                           range_start, base + off + i * 4);
            }
        }
        if (mapped)
            iounmap((void *)p);
        off += chunk;
    }
    if (in_range) {
        ranges++;
        if (ranges <= 256)
            printk(KERN_INFO "oa-scan dense %08lx-%08lx\n",
                   range_start, base + bytes);
    }
    printk(KERN_INFO "oa-scan done ranges=%d mask=%lu thresh=%lu\n",
           ranges, mask, thresh);
    return 0;
}

static void __exit oa_scan_exit(void)
{
}

module_init(oa_scan_init);
module_exit(oa_scan_exit);

MODULE_LICENSE("GPL");
MODULE_AUTHOR("openaurora");
MODULE_DESCRIPTION("general memory density scanner");

#include <linux/module.h>
#include <linux/kernel.h>
#include <linux/init.h>
#include <linux/types.h>
#include <linux/io.h>
#include <asm/cacheflush.h> /* set_memory_rw/ro + flush_icache_range (4.9) */

/* General-purpose physical-memory peek/poke/copy/fill/dump module.
 *
 * Addressing (amode/amode2):
 *   0 = phys via ioremap (device/MMIO/fb carveout)
 *   1 = phys via direct map (VA = phys + delta; system RAM)
 *   2 = raw kernel VA (addr is already a virtual address)
 *
 * Modes:
 *   0 dump   printk count words (cap 4096) at addr
 *   1 read   r0 = word[0] at addr (r1 = word[1] if count > 1)
 *   2 write  word[0] at addr = value; r0 = readback
 *   3 fill   count words at addr = value; r0/r1 = first/last readback
 *   4 copy   count words addr -> addr2 (amode2 for destination)
 *
 * WARNING: modes 2/3/4 write arbitrary memory. A wrong address can
 * panic the kernel or wedge the display. Reboot recovers runtime
 * MMIO/RAM state; the USB restore stick covers persistent damage.
 */
static unsigned long mode;
static unsigned long amode;
static unsigned long amode2;
static unsigned long addr;
static unsigned long addr2;
static unsigned long delta;
static unsigned long count = 1;
static unsigned long value;
static unsigned long r0, r1, r2, r3;
module_param(mode, ulong, 0644);
MODULE_PARM_DESC(mode, "0=dump 1=read 2=write 3=fill 4=copy");
module_param(amode, ulong, 0644);
MODULE_PARM_DESC(amode, "src addr mode 0=ioremap 1=direct 2=raw VA");
module_param(amode2, ulong, 0644);
MODULE_PARM_DESC(amode2, "dst addr mode for copy (0=ioremap 1=direct 2=raw VA)");
module_param(addr, ulong, 0644);
MODULE_PARM_DESC(addr, "source phys or VA");
module_param(addr2, ulong, 0644);
MODULE_PARM_DESC(addr2, "destination phys or VA (copy)");
module_param(delta, ulong, 0644);
MODULE_PARM_DESC(delta, "direct-map delta VA-phys (amode 1)");
module_param(count, ulong, 0644);
MODULE_PARM_DESC(count, "word count");
module_param(value, ulong, 0644);
MODULE_PARM_DESC(value, "u32 value (write/fill)");
module_param(r0, ulong, 0444);
module_param(r1, ulong, 0444);
module_param(r2, ulong, 0444);
module_param(r3, ulong, 0444);

static volatile u32 *map_range(unsigned long a, unsigned long bytes,
                               unsigned long m, int *mapped)
{
    *mapped = 0;
    if (m == 2)
        return (volatile u32 *)a;
    if (m == 1)
        return (volatile u32 *)(a + delta);
    {
        volatile u32 *p = ioremap(a, bytes);
        if (p)
            *mapped = 1;
        return p;
    }
}

/* Raw-VA text writes: the vendor kernel does not export
 * set_memory_rw/ro (present in kallsyms but absent from __ksymtab;
 * live insmod verified 2026-12-19), so no protection flipping is
 * available from a module. If module text is ROX the VA write faults
 * loudly in init (load fails, no state change) — fail-safe. Writes
 * are followed by flush_icache_range: D-cache writes are not
 * visible to the I-cache on this ARMv7. */
static int text_range_set_rw(unsigned long a, size_t bytes, int rw)
{
    (void)a;
    (void)bytes;
    (void)rw;
    return 0;
}

static int __init oa_peekpoke_init(void)
{
    volatile u32 *p, *d;
    int mapped = 0, mapped2 = 0;
    unsigned long i, n = count ? count : 1;
    if (!addr && !addr2)
        return -EINVAL;
    if (mode == 4) {
        if (!addr || !addr2)
            return -EINVAL;
        p = map_range(addr, n * 4, amode, &mapped);
        d = map_range(addr2, n * 4, amode2, &mapped2);
        if (!p || !d) {
            if (mapped)
                iounmap((void *)p);
            if (mapped2)
                iounmap((void *)d);
            return -ENOMEM;
        }
        if (amode2 == 2 && text_range_set_rw(addr2, n * 4, 1) != 0) {
            printk(KERN_ERR "oa-peekpoke: set_memory_rw(%lx) failed\n",
                   addr2);
            if (mapped)
                iounmap((void *)p);
            if (mapped2)
                iounmap((void *)d);
            return -EPERM;
        }
        for (i = 0; i < n; i++)
            d[i] = p[i];
        if (amode2 == 2) {
            flush_icache_range(addr2, addr2 + n * 4);
            text_range_set_rw(addr2, n * 4, 0);
        }
        r0 = d[0];
        r1 = d[n - 1];
        r2 = p[0];
        printk(KERN_INFO "oa-peekpoke: copied %lu words %lx -> %lx\n",
               n, addr, addr2);
        if (mapped)
            iounmap((void *)p);
        if (mapped2)
            iounmap((void *)d);
        return 0;
    }
    if (mode == 0 && n > 4096)
        n = 4096;
    p = map_range(addr, n * 4, amode, &mapped);
    if (!p)
        return -ENOMEM;
    if (mode == 0) {
        for (i = 0; i < n; i += 8) {
            printk(KERN_INFO "oa-peek %08lx: %08x %08x %08x %08x %08x %08x %08x %08x\n",
                   addr + i * 4, p[i], i + 1 < n ? p[i + 1] : 0,
                   i + 2 < n ? p[i + 2] : 0, i + 3 < n ? p[i + 3] : 0,
                   i + 4 < n ? p[i + 4] : 0, i + 5 < n ? p[i + 5] : 0,
                   i + 6 < n ? p[i + 6] : 0, i + 7 < n ? p[i + 7] : 0);
        }
        r0 = n ? p[0] : 0;
    } else if (mode == 1) {
        r0 = p[0];
        r1 = n > 1 ? p[1] : 0;
        r2 = n > 2 ? p[2] : 0;
        r3 = n > 3 ? p[3] : 0;
    } else if (mode == 2) {
        if (amode == 2 && text_range_set_rw(addr, 4, 1) != 0) {
            printk(KERN_ERR "oa-peekpoke: set_memory_rw(%lx) failed\n",
                   addr);
            if (mapped)
                iounmap((void *)p);
            return -EPERM;
        }
        p[0] = (u32)value;
        if (amode == 2) {
            flush_icache_range(addr, addr + 4);
            text_range_set_rw(addr, 4, 0);
        }
        r0 = p[0];
    } else if (mode == 3) {
        if (amode == 2 && text_range_set_rw(addr, n * 4, 1) != 0) {
            printk(KERN_ERR "oa-peekpoke: set_memory_rw(%lx) failed\n",
                   addr);
            if (mapped)
                iounmap((void *)p);
            return -EPERM;
        }
        for (i = 0; i < n; i++)
            p[i] = (u32)value;
        if (amode == 2) {
            flush_icache_range(addr, addr + n * 4);
            text_range_set_rw(addr, n * 4, 0);
        }
        r0 = p[0];
        r1 = p[n - 1];
        printk(KERN_INFO "oa-peekpoke: filled %lu words at %lx with %08lx\n",
               n, addr, value);
    } else {
        iounmap((void *)p);
        return -EINVAL;
    }
    if (mapped)
        iounmap((void *)p);
    return 0;
}

static void __exit oa_peekpoke_exit(void)
{
}

module_init(oa_peekpoke_init);
module_exit(oa_peekpoke_exit);

MODULE_LICENSE("GPL");
MODULE_AUTHOR("openaurora");
MODULE_DESCRIPTION("general physical memory peek/poke/dump/copy/fill");

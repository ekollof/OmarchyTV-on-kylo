#include <linux/module.h>
#include <linux/kernel.h>
#include <linux/init.h>
#include <linux/types.h>

extern unsigned long kallsyms_lookup_name(const char *name);

/* One-shot FR2IP symbol/table probe: resolves the runtime VAs,
 * calls IsAvailable/RemapPath2DevId for path/devid 0..1 and dumps
 * gstSrcInputSetting (128 B). Read-only unless poke_table=1, which
 * writes entry0 = {type(+8)=5, devid(+0xc)=0} so CloseFr2ip's
 * IsAvailable gate passes for devid 0 (see WP-INTRO-VIDEO). */
static unsigned long poke_table;
module_param(poke_table, ulong, 0644);

typedef int (*avail_fn)(int);
typedef int (*remap_fn)(int);

static const char *const names[] = {
    "VPL_FR2IP_IsAvailable",
    "VPL_FR2IP_RemapPath2DevId",
    "VPL_FR2IP_DecideDevID",
    "_Extsrc_CloseFr2ip",
    "gstSrcInputSetting",
    "stFr2ipSysCtrlCtx",
    "st_FR2IP_Kernel_Contex",
    "FR2IP_SYS_DisplayInitX",
    "KER_FR2IP_DRM_SET_DP_SOURCE",
    NULL
};

static int __init oa_sym_init(void)
{
    unsigned long addrs[16];
    int i;
    for (i = 0; names[i]; i++) {
        addrs[i] = kallsyms_lookup_name(names[i]);
        printk(KERN_INFO "oa-sym: %s = %lx\n", names[i], addrs[i]);
    }
    if (addrs[0]) {
        avail_fn avail = (avail_fn)addrs[0];
        printk(KERN_INFO "oa-sym: IsAvailable(0)=%d IsAvailable(1)=%d\n",
               avail(0), avail(1));
    }
    if (addrs[1]) {
        remap_fn remap = (remap_fn)addrs[1];
        printk(KERN_INFO "oa-sym: RemapPath2DevId(0)=%d RemapPath2DevId(1)=%d\n",
               remap(0), remap(1));
    }
    if (addrs[4]) {
        u32 *t = (u32 *)addrs[4];
        for (i = 0; i < 32; i += 4)
            printk(KERN_INFO "oa-sym: src[%02x]= %08x %08x %08x %08x\n",
                   i * 4, t[i], t[i + 1], t[i + 2], t[i + 3]);
        if (poke_table) {
            /* entry0: word+8 = 5 (type), byte+0xc = devid 0 */
            t[2] = 5;
            t[3] = 0;
            printk(KERN_INFO "oa-sym: poked entry0 type=5 devid=0\n");
            for (i = 0; i < 32; i += 4)
                printk(KERN_INFO "oa-sym: src[%02x]= %08x %08x %08x %08x\n",
                       i * 4, t[i], t[i + 1], t[i + 2], t[i + 3]);
            if (addrs[0]) {
                avail_fn avail = (avail_fn)addrs[0];
                printk(KERN_INFO "oa-sym: after poke IsAvailable(0)=%d\n",
                       avail(0));
            }
        }
    }
    return 0;
}

static void __exit oa_sym_exit(void)
{
}

module_init(oa_sym_init);
module_exit(oa_sym_exit);

MODULE_LICENSE("GPL");
MODULE_AUTHOR("openaurora");
MODULE_DESCRIPTION("FR2IP symbol/table probe for intro playback");

#include <linux/module.h>
#include <linux/kernel.h>
#include <linux/init.h>
#include <linux/types.h>

extern unsigned long kallsyms_lookup_name(const char *name);

/* Call FR2IP_SYS_DisplayInitX(sysctx, {dolby, inputtype, kerctx})
 * by VA lookup. Used to force FR2IP SYS re-init with a chosen
 * inputtype (0=DTV 1=DP 2=SwDec 3=DP10) so the panel mux can
 * latch to VIU after a drm_connect. The wrapper
 * FR2IP_SYS_DisplayInit is unusable under takeover (its ctx
 * pointer table is NULL), hence the direct X call. */
static unsigned long devid;
static unsigned long inputtype;
static unsigned long ker_base;
static unsigned long sys_base;
static unsigned long dolby;
static unsigned long fn_addr;
module_param(devid, ulong, 0644);
MODULE_PARM_DESC(devid, "FR2IP devid (0)");
module_param(inputtype, ulong, 0644);
MODULE_PARM_DESC(inputtype, "inputtype enum 0..3");
module_param(ker_base, ulong, 0644);
MODULE_PARM_DESC(ker_base, "st_FR2IP_Kernel_Contex VA");
module_param(sys_base, ulong, 0644);
MODULE_PARM_DESC(sys_base, "stFr2ipSysCtrlCtx VA");
module_param(dolby, ulong, 0644);
MODULE_PARM_DESC(dolby, "dolby flag byte");
module_param(fn_addr, ulong, 0644);
MODULE_PARM_DESC(fn_addr, "FR2IP_SYS_DisplayInitX VA override");

struct dispinit_params {
    u8 dolby;
    u8 _pad[3];
    u32 inputtype;
    void *kerctx;
};

typedef int (*dispinitx_fn)(void *ctx, struct dispinit_params *p);

static int __init oa_dispinit_init(void)
{
    unsigned long fn = fn_addr ? fn_addr :
        kallsyms_lookup_name("FR2IP_SYS_DisplayInitX");
    struct dispinit_params p;
    void *ctx;
    int rc;
    if (!fn) {
        printk(KERN_INFO "oa-dispinit: FR2IP_SYS_DisplayInitX not found\n");
        return -ENOENT;
    }
    if (!sys_base) {
        printk(KERN_INFO "oa-dispinit: sys_base required\n");
        return -EINVAL;
    }
    ctx = (void *)(sys_base + devid * 0x1cf8);
    memset(&p, 0, sizeof p);
    p.dolby = (u8)dolby;
    p.inputtype = (u32)inputtype;
    p.kerctx = (void *)(ker_base + devid * 0x690 + 0x14);
    printk(KERN_INFO "oa-dispinit: call fn=%lx ctx=%p dev=%lu type=%lu kerctx=%p\n",
           fn, ctx, devid, inputtype, p.kerctx);
    rc = ((dispinitx_fn)fn)(ctx, &p);
    printk(KERN_INFO "oa-dispinit: rc=%d\n", rc);
    return 0;
}

static void __exit oa_dispinit_exit(void)
{
}

module_init(oa_dispinit_init);
module_exit(oa_dispinit_exit);

MODULE_LICENSE("GPL");
MODULE_AUTHOR("openaurora");
MODULE_DESCRIPTION("force FR2IP SYS DisplayInit with chosen inputtype");

#include <linux/module.h>
#include <linux/kernel.h>
#include <linux/init.h>
#include <linux/types.h>
#include <linux/io.h>
#include <linux/timer.h>
#include <linux/jiffies.h>
#include <linux/kprobes.h>

extern unsigned long kallsyms_lookup_name(const char *name);

/* Display-path tracer. Modes:
 *   0 poll      timer samples SYS ctx / KER ctx / MPEG2BE regs and
 *               printks only changed words ("oa-trace ...")
 *   1 kprobe    probes on MPEG2IP_SetFBAddr (frame slots + phys)
 *   2 kprobe    probe on KER_FR2IP_DRM_SET_DP_SOURCE (desc words)
 *   3 both probes (no poll)
 * Poll addresses are module parameters (VAs change per boot):
 *   sys_base = stFr2ipSysCtrlCtx VA, ker_base = st_FR2IP_Kernel_Contex VA
 * Probe addresses default to kallsyms_lookup_name; override with
 * setfb_addr / kerdp_addr (module VA + file offset).
 * WARNING: poll dereferences the supplied VAs directly; a wrong
 * base faults in timer context. Kprobe handlers range-check frame
 * pointers before dereferencing.
 */
static unsigned long mode;
static unsigned long interval_ms = 200;
static unsigned long max_samples;
static unsigned long max_hits;
static unsigned long sys_base;
static unsigned long ker_base;
static unsigned long setfb_addr;
static unsigned long kerdp_addr;
module_param(mode, ulong, 0644);
MODULE_PARM_DESC(mode, "0=poll 1=probe SetFBAddr 2=probe DP_SOURCE 3=both probes");
module_param(interval_ms, ulong, 0644);
MODULE_PARM_DESC(interval_ms, "poll interval ms");
module_param(max_samples, ulong, 0644);
MODULE_PARM_DESC(max_samples, "poll stop after N samples (0=until unload)");
module_param(max_hits, ulong, 0644);
MODULE_PARM_DESC(max_hits, "kprobe print cap per probe (0=unlimited)");
module_param(sys_base, ulong, 0644);
MODULE_PARM_DESC(sys_base, "stFr2ipSysCtrlCtx VA");
module_param(ker_base, ulong, 0644);
MODULE_PARM_DESC(ker_base, "st_FR2IP_Kernel_Contex VA");
module_param(setfb_addr, ulong, 0644);
MODULE_PARM_DESC(setfb_addr, "MPEG2IP_SetFBAddr VA override");
module_param(kerdp_addr, ulong, 0644);
MODULE_PARM_DESC(kerdp_addr, "KER_FR2IP_DRM_SET_DP_SOURCE VA override");

/* ---- poll sampler ---- */
static struct timer_list oa_timer;
static volatile u32 *reg_base;
static unsigned long sample_no;
static int seeded;
static const unsigned long sys_offs[] = {
    0xa0, 0x1b48, 0x1b54, 0x1b80,
    0x290, 0x294, 0x2a0, 0x2a4,
    0x888, 0x88c, 0x898, 0x89c,
    0xe80, 0xe84, 0xe90, 0xe94
};
static u32 prev_sys[2][16];
static u32 prev_ker[2][32];
static u32 prev_reg[2][64];

static void sample(unsigned long t)
{
    int dev, i;
    for (dev = 0; dev < 2; dev++) {
        if (sys_base) {
            volatile u8 *c = (volatile u8 *)(sys_base + dev * 0x1cf8);
            for (i = 0; i < 16; i++) {
                u32 v = *(volatile u32 *)(c + sys_offs[i]);
                if (seeded && v != prev_sys[dev][i])
                    printk(KERN_INFO "oa-trace t=%lu SYS%d +0x%lx: %08x -> %08x\n",
                           t, dev, sys_offs[i], prev_sys[dev][i], v);
                prev_sys[dev][i] = v;
            }
        }
        if (ker_base) {
            volatile u32 *k =
                (volatile u32 *)(ker_base + dev * 0x690);
            for (i = 0; i < 32; i++) {
                u32 v = k[i];
                if (seeded && v != prev_ker[dev][i])
                    printk(KERN_INFO "oa-trace t=%lu KER%d +0x%02x: %08x -> %08x\n",
                           t, dev, i * 4, prev_ker[dev][i], v);
                prev_ker[dev][i] = v;
            }
        }
        if (reg_base) {
            volatile u32 *r = reg_base + dev * 64;
            for (i = 0; i < 64; i++) {
                u32 v = r[i];
                /* +0xa4/+0xa8 free-running counters, +0xf0 CRC:
                 * change every sample and drown real transitions */
                if (i == 41 || i == 42 || i == 60) {
                    prev_reg[dev][i] = v;
                    continue;
                }
                if (seeded && v != prev_reg[dev][i])
                    printk(KERN_INFO "oa-trace t=%lu REG%d +0x%02x: %08x -> %08x\n",
                           t, dev, i * 4, prev_reg[dev][i], v);
                prev_reg[dev][i] = v;
            }
        }
    }
    seeded = 1;
}

static void oa_timer_fn(unsigned long data)
{
    sample_no++;
    sample(sample_no);
    if (max_samples && sample_no >= max_samples) {
        printk(KERN_INFO "oa-trace: poll done after %lu samples\n",
               sample_no);
        return;
    }
    mod_timer(&oa_timer, jiffies + msecs_to_jiffies(interval_ms));
}

/* ---- kprobe handlers ---- */
static unsigned long hits_setfb, hits_kerdp;

static int ptr_ok(unsigned long p)
{
    return p >= 0x60000000UL && p < 0x90000000UL;
}

static void frame_words(unsigned long f, u32 *w)
{
    int i;
    for (i = 0; i < 3; i++)
        w[i] = 0;
    if (!ptr_ok(f))
        return;
    w[0] = *(volatile u32 *)(f + 0x0c);
    w[1] = *(volatile u32 *)(f + 0x10);
    w[2] = *(volatile u32 *)(f + 0x14);
}

static int setfb_pre(struct kprobe *p, struct pt_regs *regs)
{
    unsigned long mainf = regs->ARM_r1;
    unsigned long slotA = regs->ARM_r2;
    unsigned long slotB = regs->ARM_r3;
    unsigned long slotC = *(unsigned long *)regs->ARM_sp;
    unsigned long sel = *(unsigned long *)(regs->ARM_sp + 4);
    u32 wm[3], wa[3], wb[3], wc[3];
    hits_setfb++;
    if (max_hits && hits_setfb > max_hits)
        return 0;
    frame_words(mainf, wm);
    frame_words(slotA, wa);
    frame_words(slotB, wb);
    frame_words(slotC, wc);
    printk(KERN_INFO
           "oa-trace SetFBAddr #%lu sel=%lu main=%lx[%08x %08x %08x] A=%lx[%08x %08x %08x] B=%lx[%08x %08x %08x] C=%lx[%08x %08x %08x]\n",
           hits_setfb, sel, mainf, wm[0], wm[1], wm[2],
           slotA, wa[0], wa[1], wa[2], slotB, wb[0], wb[1], wb[2],
           slotC, wc[0], wc[1], wc[2]);
    return 0;
}

static int kerdp_pre(struct kprobe *p, struct pt_regs *regs)
{
    unsigned long dev = regs->ARM_r0;
    unsigned long desc = regs->ARM_r1;
    hits_kerdp++;
    if (max_hits && hits_kerdp > max_hits)
        return 0;
    if (!ptr_ok(desc)) {
        printk(KERN_INFO "oa-trace DP_SOURCE #%lu dev=%lu desc=%lx (bad ptr)\n",
               hits_kerdp, dev, desc);
        return 0;
    }
    printk(KERN_INFO
           "oa-trace DP_SOURCE #%lu dev=%lu w0=%08x plane=%08x w1b=%u physY=%08x devctx=%08x tail68=%08x\n",
           hits_kerdp, dev,
           *(volatile u32 *)(desc + 0x00), *(volatile u32 *)(desc + 0x04),
           *(volatile u32 *)(desc + 0x6c), *(volatile u32 *)(desc + 0x70),
           *(volatile u32 *)(desc + 0x198), *(volatile u32 *)(desc + 0x1a0));
    return 0;
}

static struct kprobe kp_setfb = { .pre_handler = setfb_pre };
static struct kprobe kp_kerdp = { .pre_handler = kerdp_pre };
static int probed_setfb, probed_kerdp;

static int __init oa_trace_init(void)
{
    int err = 0;
    if (mode == 0) {
        reg_base = ioremap(0xfc100000, 0x1000);
        setup_timer(&oa_timer, oa_timer_fn, 0);
        sample_no = 0;
        mod_timer(&oa_timer, jiffies + msecs_to_jiffies(interval_ms));
        printk(KERN_INFO "oa-trace: poll start interval=%lu sys=%lx ker=%lx regs=%p\n",
               interval_ms, sys_base, ker_base, reg_base);
        return 0;
    }
    if (mode == 1 || mode == 3) {
        kp_setfb.addr = (kprobe_opcode_t *)(setfb_addr ? setfb_addr :
            kallsyms_lookup_name("MPEG2IP_SetFBAddr"));
        if (!kp_setfb.addr)
            return -ENOENT;
        err = register_kprobe(&kp_setfb);
        if (err) {
            printk(KERN_INFO "oa-trace: SetFBAddr probe err %d\n", err);
            return err;
        }
        probed_setfb = 1;
    }
    if (mode == 2 || mode == 3) {
        kp_kerdp.addr = (kprobe_opcode_t *)(kerdp_addr ? kerdp_addr :
            kallsyms_lookup_name("KER_FR2IP_DRM_SET_DP_SOURCE"));
        if (!kp_kerdp.addr) {
            err = -ENOENT;
            goto out_fail;
        }
        err = register_kprobe(&kp_kerdp);
        if (err) {
            printk(KERN_INFO "oa-trace: DP_SOURCE probe err %d\n", err);
            goto out_fail;
        }
        probed_kerdp = 1;
    }
    printk(KERN_INFO "oa-trace: probes on (setfb=%d kerdp=%d)\n",
           probed_setfb, probed_kerdp);
    return 0;
out_fail:
    if (probed_setfb)
        unregister_kprobe(&kp_setfb);
    return err;
}

static void __exit oa_trace_exit(void)
{
    if (probed_setfb)
        unregister_kprobe(&kp_setfb);
    if (probed_kerdp)
        unregister_kprobe(&kp_kerdp);
    del_timer_sync(&oa_timer);
    if (reg_base)
        iounmap((void *)reg_base);
    printk(KERN_INFO "oa-trace: exit (samples=%lu setfb=%lu kerdp=%lu)\n",
           sample_no, hits_setfb, hits_kerdp);
}

module_init(oa_trace_init);
module_exit(oa_trace_exit);

MODULE_LICENSE("GPL");
MODULE_AUTHOR("openaurora");
MODULE_DESCRIPTION("display path tracer: poll-diff + SetFBAddr/DP_SOURCE kprobes");

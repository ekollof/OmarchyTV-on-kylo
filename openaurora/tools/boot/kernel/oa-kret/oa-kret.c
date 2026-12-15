#include <linux/module.h>
#include <linux/kernel.h>
#include <linux/init.h>
#include <linux/types.h>
#include <linux/kprobes.h>

extern unsigned long kallsyms_lookup_name(const char *name);

/* Return-value tracer for display-path functions.
 * Probes (by kallsyms name unless addrN given):
 *   DEV_SRC_GetSourceDescription, VPL_SRC_MODE_ChangeInput,
 *   PLAT_VIU_ChangeInput
 * Prints entry args (r0/r1) and return value (r0 at return). */
static unsigned long addr1, addr2, addr3;
static unsigned long r0_1, r0_2, r0_3;
module_param(addr1, ulong, 0644);
MODULE_PARM_DESC(addr1, "DEV_SRC_GetSourceDescription VA override");
module_param(addr2, ulong, 0644);
MODULE_PARM_DESC(addr2, "VPL_SRC_MODE_ChangeInput VA override");
module_param(addr3, ulong, 0644);
MODULE_PARM_DESC(addr3, "PLAT_VIU_ChangeInput VA override");
module_param(r0_1, ulong, 0444);
module_param(r0_2, ulong, 0444);
module_param(r0_3, ulong, 0444);

struct inst_data {
    unsigned long arg0;
    unsigned long arg1;
};

static int entry1(struct kretprobe_instance *ri, struct pt_regs *regs)
{
    struct inst_data *d = (struct inst_data *)ri->data;
    d->arg0 = regs->ARM_r0;
    d->arg1 = regs->ARM_r1;
    return 0;
}

static int entry2(struct kretprobe_instance *ri, struct pt_regs *regs)
{
    struct inst_data *d = (struct inst_data *)ri->data;
    d->arg0 = regs->ARM_r0;
    d->arg1 = regs->ARM_r1;
    return 0;
}

static int entry3(struct kretprobe_instance *ri, struct pt_regs *regs)
{
    struct inst_data *d = (struct inst_data *)ri->data;
    d->arg0 = regs->ARM_r0;
    d->arg1 = regs->ARM_r1;
    return 0;
}

static int ret1(struct kretprobe_instance *ri, struct pt_regs *regs)
{
    struct inst_data *d = (struct inst_data *)ri->data;
    r0_1++;
    printk(KERN_INFO "oa-kret GetSourceDescription in=%lu ret=%lx\n",
           d->arg0, regs->ARM_r0);
    return 0;
}

static int ret2(struct kretprobe_instance *ri, struct pt_regs *regs)
{
    struct inst_data *d = (struct inst_data *)ri->data;
    r0_2++;
    printk(KERN_INFO "oa-kret SRC_MODE_ChangeInput dev=%lu ret=%lx\n",
           d->arg0, regs->ARM_r0);
    return 0;
}

static int ret3(struct kretprobe_instance *ri, struct pt_regs *regs)
{
    struct inst_data *d = (struct inst_data *)ri->data;
    r0_3++;
    printk(KERN_INFO "oa-kret PLAT_VIU_ChangeInput dev=%lu in=%lu ret=%lx\n",
           d->arg0, d->arg1, regs->ARM_r0);
    return 0;
}

static struct kretprobe kr1 = {
    .entry_handler = entry1, .handler = ret1, .data_size = sizeof(struct inst_data),
};
static struct kretprobe kr2 = {
    .entry_handler = entry2, .handler = ret2, .data_size = sizeof(struct inst_data),
};
static struct kretprobe kr3 = {
    .entry_handler = entry3, .handler = ret3, .data_size = sizeof(struct inst_data),
};
static int on1, on2, on3;

static int arm_one(struct kretprobe *kr, unsigned long addr,
                   const char *name, int *on)
{
    int err;
    kr->kp.addr = (kprobe_opcode_t *)(addr ? addr :
                                      kallsyms_lookup_name(name));
    if (!kr->kp.addr) {
        printk(KERN_INFO "oa-kret: no addr for %s\n", name);
        return -ENOENT;
    }
    err = register_kretprobe(kr);
    if (err) {
        printk(KERN_INFO "oa-kret: register %s err %d\n", name, err);
        return err;
    }
    *on = 1;
    return 0;
}

static int __init oa_kret_init(void)
{
    int err;
    err = arm_one(&kr1, addr1, "DEV_SRC_GetSourceDescription", &on1);
    if (err)
        return err;
    err = arm_one(&kr2, addr2, "VPL_SRC_MODE_ChangeInput", &on2);
    if (err)
        goto fail;
    err = arm_one(&kr3, addr3, "PLAT_VIU_ChangeInput", &on3);
    if (err)
        goto fail;
    printk(KERN_INFO "oa-kret: armed\n");
    return 0;
fail:
    if (on1)
        unregister_kretprobe(&kr1);
    if (on2)
        unregister_kretprobe(&kr2);
    return err;
}

static void __exit oa_kret_exit(void)
{
    if (on1)
        unregister_kretprobe(&kr1);
    if (on2)
        unregister_kretprobe(&kr2);
    if (on3)
        unregister_kretprobe(&kr3);
    printk(KERN_INFO "oa-kret: exit counts %lu %lu %lu\n", r0_1, r0_2, r0_3);
}

module_init(oa_kret_init);
module_exit(oa_kret_exit);

MODULE_LICENSE("GPL");
MODULE_AUTHOR("openaurora");
MODULE_DESCRIPTION("return-value tracer for VIU/SRC mode change path");

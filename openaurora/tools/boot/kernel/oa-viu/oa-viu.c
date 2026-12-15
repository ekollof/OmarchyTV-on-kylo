#include <linux/module.h>
#include <linux/kernel.h>
#include <linux/init.h>
#include <linux/types.h>
#include <linux/fs.h>
#include <linux/miscdevice.h>
#include <linux/uaccess.h>
#include <linux/slab.h>
#include <linux/mutex.h>

#include "oa_viu_uapi.h"

extern unsigned long kallsyms_lookup_name(const char *name);

/* oa-viu: kernel-side owner for the Novatek VIU/DP source latch.
 *
 * The shipped ntkdriver_nondovi exports the VIU switch entry points but
 * keeps its connect-info state (ndp_SRC_ConnectInfo) private. Stock
 * aurora depends on several kernel/HDMI V4L2 side effects to populate
 * that state before Set_DpSource's reconnect path does anything.
 * This module calls the same kernel functions directly and exposes the
 * small connect-info state for diagnostics/forcing, so source switching
 * does not depend on vendor HAL stack layout or hidden state.
 */
typedef int (*oa_change_input_fn)(int path, int source);
typedef void *(*oa_get_connect_fn)(void);
typedef void *(*oa_get_dp_desc_fn)(int dev);
typedef void (*oa_set_dp_source_fn)(int path, const void *desc);

static oa_change_input_fn p_change_input;
static oa_get_connect_fn p_get_connect;
static oa_get_dp_desc_fn p_get_dp_desc;
static oa_set_dp_source_fn p_set_dp_source;
static struct mutex viu_lock;

static long oa_viu_ioctl(struct file *filp, unsigned int cmd,
                         unsigned long arg)
{
    void __user *argp = (void __user *)arg;
    (void)filp;

    switch (cmd) {
    case OA_VIU_IOC_INFO: {
        struct oa_viu_info info;
        memset(&info, 0, sizeof info);
        info.magic = OA_VIU_MAGIC;
        info.version = OA_VIU_VERSION;
        info.change_input_addr = (oa_u32)(unsigned long)p_change_input;
        info.get_connect_addr = (oa_u32)(unsigned long)p_get_connect;
        info.get_dp_desc_addr = (oa_u32)(unsigned long)p_get_dp_desc;
        info.set_dp_source_addr = (oa_u32)(unsigned long)p_set_dp_source;
        info.connect_info_addr = (oa_u32)(unsigned long)p_get_connect();
        if (copy_to_user(argp, &info, sizeof info))
            return -EFAULT;
        return 0;
    }
    case OA_VIU_IOC_GET_CONN: {
        struct oa_viu_conn conn;
        void *kp;
        if (!p_get_connect)
            return -ENOSYS;
        kp = p_get_connect();
        if (!kp)
            return -ENODEV;
        mutex_lock(&viu_lock);
        memcpy(conn.data, kp, sizeof conn.data);
        mutex_unlock(&viu_lock);
        if (copy_to_user(argp, &conn, sizeof conn))
            return -EFAULT;
        return 0;
    }
    case OA_VIU_IOC_SET_CONN: {
        struct oa_viu_conn conn;
        void *kp;
        if (!p_get_connect)
            return -ENOSYS;
        if (copy_from_user(&conn, argp, sizeof conn))
            return -EFAULT;
        kp = p_get_connect();
        if (!kp)
            return -ENODEV;
        mutex_lock(&viu_lock);
        memcpy(kp, conn.data, sizeof conn.data);
        mutex_unlock(&viu_lock);
        return 0;
    }
    case OA_VIU_IOC_GET_DESC: {
        struct oa_viu_desc d;
        void *kp;
        if (!p_get_dp_desc)
            return -ENOSYS;
        if (copy_from_user(&d, argp, sizeof d))
            return -EFAULT;
        if (d.dev >= 2)
            return -EINVAL;
        kp = p_get_dp_desc((int)d.dev);
        if (!kp)
            return -ENODEV;
        mutex_lock(&viu_lock);
        memcpy(d.desc, kp, sizeof d.desc);
        mutex_unlock(&viu_lock);
        if (copy_to_user(argp, &d, sizeof d))
            return -EFAULT;
        return 0;
    }
    case OA_VIU_IOC_SET_DP_SOURCE: {
        struct oa_viu_dp_source s;
        if (!p_set_dp_source)
            return -ENOSYS;
        if (copy_from_user(&s, argp, sizeof s))
            return -EFAULT;
        if (s.path > 7)
            return -EINVAL;
        mutex_lock(&viu_lock);
        p_set_dp_source((int)s.path, s.desc);
        mutex_unlock(&viu_lock);
        return 0;
    }
    case OA_VIU_IOC_CHANGE_INPUT: {
        struct oa_viu_change ch;
        if (!p_change_input)
            return -ENOSYS;
        if (copy_from_user(&ch, argp, sizeof ch))
            return -EFAULT;
        if (ch.path < 0 || ch.path > 7 || ch.source < 0 || ch.source > 0xff)
            return -EINVAL;
        mutex_lock(&viu_lock);
        ch.rc = p_change_input((int)ch.path, (int)ch.source);
        mutex_unlock(&viu_lock);
        if (copy_to_user(argp, &ch, sizeof ch))
            return -EFAULT;
        return 0;
    }
    default:
        return -ENOTTY;
    }
}

static const struct file_operations oa_viu_fops = {
    .owner = THIS_MODULE,
    .unlocked_ioctl = oa_viu_ioctl,
};

static struct miscdevice oa_viu_dev = {
    .minor = MISC_DYNAMIC_MINOR,
    .name = "oa-viu",
    .fops = &oa_viu_fops,
};

static void resolve_all(void)
{
    p_change_input = (oa_change_input_fn)
        kallsyms_lookup_name("NDP_ExtSrc_ChangeInput");
    p_get_connect = (oa_get_connect_fn)
        kallsyms_lookup_name("NDP_ExtSrc_GetConnectInfo");
    p_get_dp_desc = (oa_get_dp_desc_fn)
        kallsyms_lookup_name("NDP_VIDEO_GET_DP_SOURCE");
    p_set_dp_source = (oa_set_dp_source_fn)
        kallsyms_lookup_name("NDP_VIDEO_SET_DP_SOURCE");
}

static int __init oa_viu_init(void)
{
    int rc;
    resolve_all();
    if (!p_change_input || !p_get_connect || !p_get_dp_desc ||
        !p_set_dp_source) {
        printk(KERN_INFO "oa-viu: missing ntkdriver_nondovi symbols "
               "(change=%p conn=%p desc=%p setdp=%p)\n",
               p_change_input, p_get_connect, p_get_dp_desc, p_set_dp_source);
        return -ENOENT;
    }
    mutex_init(&viu_lock);
    rc = misc_register(&oa_viu_dev);
    if (rc)
        return rc;
    printk(KERN_INFO "oa-viu: /dev/%s ready change=%p conn=%p desc=%p setdp=%p\n",
           oa_viu_dev.name, p_change_input, p_get_connect, p_get_dp_desc,
           p_set_dp_source);
    return 0;
}

static void __exit oa_viu_exit(void)
{
    misc_deregister(&oa_viu_dev);
    printk(KERN_INFO "oa-viu: exit\n");
}

module_init(oa_viu_init);
module_exit(oa_viu_exit);

MODULE_LICENSE("GPL");
MODULE_AUTHOR("openaurora");
MODULE_DESCRIPTION("kernel-side VIU/DP connect-info owner for openaurora");

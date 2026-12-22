#include <linux/module.h>
#include <linux/kernel.h>
#include <linux/init.h>
#include <linux/types.h>
#include <linux/fs.h>
#include <linux/miscdevice.h>
#include <linux/uaccess.h>
#include <linux/slab.h>
#include <linux/mutex.h>
#include <linux/pid.h>
#include <linux/rcupdate.h>
#include <linux/sched.h>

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
typedef int (*oa_one_arg_fn)(int a0);
typedef int (*oa_two_arg_fn)(int a0, int a1);
typedef int (*oa_two_arg_ptr_fn)(int a0, void *a1);
typedef int (*oa_no_arg_fn)(void);
typedef int (*oa_four_arg_fn)(int a0, int a1, int a2, int a3);
typedef struct task_struct *(*oa_find_task_fn)(pid_t);

static oa_change_input_fn p_change_input;
static oa_get_connect_fn p_get_connect;
static oa_get_dp_desc_fn p_get_dp_desc;
static oa_set_dp_source_fn p_set_dp_source;
static oa_one_arg_fn p_set_test_pattern;
static oa_two_arg_fn p_set_vid;
static oa_two_arg_fn p_open_fr2ip;
static oa_two_arg_ptr_fn p_drm_open;
static oa_no_arg_fn p_get_test_pattern_id;
static oa_one_arg_fn p_is_available;
static int *p_viu_init_done;
static oa_no_arg_fn p_viu_initial;
static oa_one_arg_fn p_get_src_type;
static oa_four_arg_fn p_build_mode_by_res;
static unsigned char *p_vid_setting;
static oa_one_arg_fn p_get_src_interface;
static oa_one_arg_fn p_find_mode;
static oa_two_arg_fn p_config_mode;
static unsigned char *p_mode_task_ctrl;
static int (*p_get_syncinfo2)(int path, void *out, int flag);
static void *(*p_get_modeparam)(int path);
static oa_one_arg_fn p_config_mode_hdmi;
static oa_two_arg_fn p_set_cscmode_hdr;
static void *(*p_get_modeinfo)(int);
static void (*p_get_vidsetup_ipcsc)(int, void *);
static int (*p_get_extra_info)(int, int, void *);
static int (*p_get_panel_de_size)(unsigned short *w, unsigned short *h);
static oa_one_arg_fn p_get_max_dei_fb_size;
static oa_find_task_fn p_find_task_by_vpid;
static unsigned char syncinfo_buf[0x80];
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
    case OA_VIU_IOC_CALL: {
        struct oa_viu_call call;
        if (copy_from_user(&call, argp, sizeof call))
            return -EFAULT;
        /* Deliberately no viu_lock here: these are cold-boot bring-up
         * experiments against vendor entry points that may fault at
         * cold state (PLAT_VIU_SetTestPattern(0) oopsed live on
         * 2026-12-16). Holding the lock across the call wedges every
         * later ioctl behind the dead owner; without it a fault
         * kills only the calling process. */
        switch (call.fn) {
        case OA_VIU_CALL_SET_TEST_PATTERN:
            if (!p_set_test_pattern) return -ENOSYS;
            call.rc = p_set_test_pattern(call.a0);
            break;
        case OA_VIU_CALL_SET_VID:
            if (!p_set_vid) return -ENOSYS;
            call.rc = p_set_vid(call.a0, call.a1);
            break;
        case OA_VIU_CALL_OPEN_FR2IP:
            if (!p_open_fr2ip) return -ENOSYS;
            call.rc = p_open_fr2ip(call.a0, call.a1);
            break;
        case OA_VIU_CALL_DRM_OPEN:
            if (!p_drm_open) return -ENOSYS;
            call.rc = p_drm_open(call.a0, NULL);
            break;
        case OA_VIU_CALL_GET_TEST_PATTERN_ID:
            if (!p_get_test_pattern_id) return -ENOSYS;
            call.rc = p_get_test_pattern_id();
            break;
        case OA_VIU_CALL_IS_AVAILABLE:
            if (!p_is_available) return -ENOSYS;
            call.rc = p_is_available(call.a0);
            break;
        case OA_VIU_CALL_VIU_INIT_DONE:
            if (!p_viu_init_done) return -ENOSYS;
            call.rc = *p_viu_init_done;
            break;
        case OA_VIU_CALL_VIU_INITIAL:
            if (!p_viu_initial) return -ENOSYS;
            call.rc = p_viu_initial();
            break;
        case OA_VIU_CALL_GET_SRC_TYPE:
            if (!p_get_src_type) return -ENOSYS;
            call.rc = p_get_src_type(call.a0);
            break;
        case OA_VIU_CALL_BUILD_MODE_BY_RES:
            if (!p_build_mode_by_res) return -ENOSYS;
            call.rc = p_build_mode_by_res(call.a0, call.a1, call.a2, call.a3);
            break;
        case OA_VIU_CALL_VIDSETTING_WORD: {
            uint32_t v;
            if (!p_vid_setting) return -ENOSYS;
            if (call.a0 < 0 || call.a0 > 6 || call.a1 < 0 || call.a1 >= 31)
                return -EINVAL;
            v = *(uint32_t *)(p_vid_setting + call.a0 * 0x7c + call.a1 * 4);
            call.rc = (oa_s32)v;
            break;
        }
        case OA_VIU_CALL_GET_SRC_INTERFACE:
            if (!p_get_src_interface) return -ENOSYS;
            call.rc = p_get_src_interface(call.a0);
            break;
        case OA_VIU_CALL_FIND_MODE:
            if (!p_find_mode || !p_mode_task_ctrl) return -ENOSYS;
            call.rc = p_find_mode(call.a0);
            call.rc = p_mode_task_ctrl[call.a0 * 0x10];
            break;
        case OA_VIU_CALL_CONFIG_MODE: {
            int idx;
            if (!p_find_mode || !p_config_mode || !p_mode_task_ctrl)
                return -ENOSYS;
            p_find_mode(call.a0);
            idx = p_mode_task_ctrl[call.a0 * 0x10];
            call.rc = p_config_mode(call.a0, idx);
            call.a1 = idx;
            break;
        }
        case OA_VIU_CALL_SYNCINFO_WORD: {
            int grc;
            if (!p_get_syncinfo2) return -ENOSYS;
            if (call.a2 < 0 || call.a2 >= 32) return -EINVAL;
            memset(syncinfo_buf, 0, sizeof syncinfo_buf);
            grc = p_get_syncinfo2(call.a0, syncinfo_buf, call.a1);
            /* vendor convention here: 1 = filled, 0 = bad args */
            if (grc < 0) { call.rc = grc; break; }
            call.rc = (oa_s32)*(uint32_t *)(syncinfo_buf + call.a2 * 4);
            break;
        }
        case OA_VIU_CALL_MODEPARAM_WORD: {
            uint32_t *mp;
            if (!p_get_modeparam) return -ENOSYS;
            if (call.a1 < 0 || call.a1 >= 32) return -EINVAL;
            mp = (uint32_t *)p_get_modeparam(call.a0);
            if (!mp) return -ENODEV;
            call.rc = (oa_s32)mp[call.a1];
            break;
        }
        case OA_VIU_CALL_CONFIG_MODE_HDMI:
            if (!p_config_mode_hdmi) return -ENOSYS;
            call.rc = p_config_mode_hdmi(call.a0);
            break;
        case OA_VIU_CALL_PANEL_DE_SIZE: {
            unsigned short w = 0, h = 0;
            int grc;
            if (!p_get_panel_de_size) return -ENOSYS;
            grc = p_get_panel_de_size(&w, &h);
            call.rc = grc < 0 ? grc : (int)((h << 16) | w);
            break;
        }
        case OA_VIU_CALL_MAX_DEI_FB_SIZE:
            if (!p_get_max_dei_fb_size) return -ENOSYS;
            call.rc = p_get_max_dei_fb_size(call.a0);
            break;
        case OA_VIU_CALL_VIDSETTING_WRITE:
            if (!p_vid_setting) return -ENOSYS;
            if (call.a0 < 0 || call.a0 > 6 || call.a1 < 0 || call.a1 >= 31)
                return -EINVAL;
            *(uint32_t *)(p_vid_setting + call.a0 * 0x7c + call.a1 * 4) =
                (uint32_t)call.a2;
            call.rc = call.a2;
            break;
        case OA_VIU_CALL_WAKE_TASK: {
            /* Wake a never-started kthread (e.g. _NerveMTask had
             * utime=stime=0 since boot: creator never woke it).
             * Kernel threads only, by pid. find_task_by_vpid is
             * not exported in 4.9, hence the kallsyms-resolved
             * pointer; wake_up_process/put_task_struct are. */
            struct task_struct *task;
            int kth;
            if (call.a0 <= 0)
                return -EINVAL;
            if (!p_find_task_by_vpid)
                return -ENOSYS;
            rcu_read_lock();
            task = p_find_task_by_vpid((pid_t)call.a0);
            kth = task && (task->flags & PF_KTHREAD);
            if (kth)
                get_task_struct(task);
            rcu_read_unlock();
            if (!task)
                return -ESRCH;
            if (!kth)
                return -EPERM;
            call.rc = wake_up_process(task) ? 1 : 0;
            put_task_struct(task);
            break;
        }
        case OA_VIU_CALL_SET_CSC_MODE:
            if (!p_set_cscmode_hdr) return -ENOSYS;
            if (call.a0 < 0 || call.a0 > 1 || call.a1 < 0 || call.a1 > 16)
                return -EINVAL;
            call.rc = p_set_cscmode_hdr(call.a0, call.a1);
            break;
        case OA_VIU_CALL_GET_VIDSETUP_CSC:
        case OA_VIU_CALL_GET_VIDSETUP_CS: {
            uint32_t local3[3] = { 0, 0, 0 };

            if (!p_get_vidsetup_ipcsc) return -ENOSYS;
            if (call.a0 < 0 || call.a0 > 1)
                return -EINVAL;
            p_get_vidsetup_ipcsc(call.a0, local3);
            call.rc = (oa_s32)local3[call.fn == OA_VIU_CALL_GET_VIDSETUP_CSC ? 1 : 0];
            break;
        }
        case OA_VIU_CALL_GET_EXTRA_WORD: {
            uint32_t xbuf[9];
            int xrc;

            if (!p_get_extra_info) return -ENOSYS;
            if (call.a2 < 0 || call.a2 >= 9)
                return -EINVAL;
            memset(xbuf, 0, sizeof xbuf);
            xrc = p_get_extra_info(call.a0, call.a1, xbuf);
            call.rc = xrc < 0 ? xrc : (oa_s32)xbuf[call.a2];
            break;
        }
        case OA_VIU_CALL_GET_MODEINFO_WORD: {
            uint32_t *mi;
            if (!p_get_modeinfo) return -ENOSYS;
            if (call.a0 < 0 || call.a0 > 4 || call.a1 < 0 || call.a1 >= 60)
                return -EINVAL;
            mi = (uint32_t *)p_get_modeinfo(call.a0);
            if (!mi) return -ENODEV;
            call.rc = (oa_s32)mi[call.a1];
            break;
        }
        default:
            return -EINVAL;
        }
        if (copy_to_user(argp, &call, sizeof call))
            return -EFAULT;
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
    /* Cold-boot display bring-up entries (optional; CALL ioctl
     * returns -ENOSYS per-entry when absent). */
    p_set_test_pattern = (oa_one_arg_fn)
        kallsyms_lookup_name("PLAT_VIU_SetTestPattern");
    p_set_vid = (oa_two_arg_fn)
        kallsyms_lookup_name("PLAT_VIU_SetVID");
    p_open_fr2ip = (oa_two_arg_fn)
        kallsyms_lookup_name("NDP_ExtSrc_OpenFr2ip");
    p_drm_open = (oa_two_arg_ptr_fn)
        kallsyms_lookup_name("KER_FR2IP_DRM_Open");
    p_get_test_pattern_id = (oa_no_arg_fn)
        kallsyms_lookup_name("PLAT_VIU_GetTestPatternID");
    p_is_available = (oa_one_arg_fn)
        kallsyms_lookup_name("VPL_FR2IP_IsAvailable");
    p_viu_init_done = (int *)kallsyms_lookup_name("gbPLAT_VIU_InitDone");
    p_viu_initial = (oa_no_arg_fn)
        kallsyms_lookup_name("PLAT_VIU_Initial");
    p_get_src_type = (oa_one_arg_fn)
        kallsyms_lookup_name("VPL_SRC_GetSrcType");
    p_build_mode_by_res = (oa_four_arg_fn)
        kallsyms_lookup_name("VPL_SRC_MODE_BuildModeByRes");
    p_vid_setting = (unsigned char *)
        kallsyms_lookup_name("gstVidSetting");
    p_get_src_interface = (oa_one_arg_fn)
        kallsyms_lookup_name("VPL_SRC_GetSrcInterface");
    p_find_mode = (oa_one_arg_fn)
        kallsyms_lookup_name("_SRC_MODE_FindMode");
    p_config_mode = (oa_two_arg_fn)
        kallsyms_lookup_name("_SRC_MODE_ConfigMode");
    p_mode_task_ctrl = (unsigned char *)
        kallsyms_lookup_name("gstModeTaskCtrl");
    p_get_syncinfo2 = (int (*)(int, void *, int))
        kallsyms_lookup_name("VPL_SRC_GetSyncInfo2");
    p_get_modeparam = (void *(*)(int))
        kallsyms_lookup_name("VPL_SRC_MODE_GetModeParam");
    p_config_mode_hdmi = (oa_one_arg_fn)
        kallsyms_lookup_name("_SRC_MODE_ConfigMode_HDMI");
    p_get_panel_de_size = (int (*)(unsigned short *, unsigned short *))
        kallsyms_lookup_name("VPL_SCLR_Output_GetPanelDESize");
    p_get_max_dei_fb_size = (oa_one_arg_fn)
        kallsyms_lookup_name("VPL_SCLR_CTRL_GetMaxDeiFbSize");
    p_set_cscmode_hdr = (oa_two_arg_fn)
        kallsyms_lookup_name("VPL_SCLR_SetCSCmodeHDR");
    p_get_modeinfo = (void *(*)(int))
        kallsyms_lookup_name("VPL_SRC_MODE_GetModeInfo");
    p_get_vidsetup_ipcsc = (void (*)(int, void *))
        kallsyms_lookup_name("PLAT_PQIF_GetVIDSetupIPCSC");
    p_get_extra_info = (int (*)(int, int, void *))
        kallsyms_lookup_name("VPL_HDMI_GetExtraInfo");
    /* find_task_by_vpid is not exported in 4.9 (wake_up_process is);
     * resolve it like the vendor entries above. Deliberately not in
     * the bogus-resolution slots[] guard below (that checks data vars
     * near self; this is a kernel-text function pointer). */
    p_find_task_by_vpid = (oa_find_task_fn)
        kallsyms_lookup_name("find_task_by_vpid");
    /* The vendor kallsyms_lookup_name returned bogus addresses inside
     * this module for some non-exported symbols (PLAT_VIU_SetTestPattern
     * and NDP_ExtSrc_OpenFr2ip resolved to oa_viu+0xc90/0xca4; calling
     * them faulted with PC in our own bss, 2026-12-16). Null any
     * resolution landing near our own text so the CALL ioctl returns
     * -ENOSYS instead of jumping into data. */
    {
        unsigned long self = (unsigned long)&viu_lock;
        printk(KERN_INFO "oa-viu: self anchor &viu_lock=%lx\n", self);
        unsigned long *slots[24] = {
            (unsigned long *)&p_set_test_pattern,
            (unsigned long *)&p_set_vid,
            (unsigned long *)&p_open_fr2ip,
            (unsigned long *)&p_drm_open,
            (unsigned long *)&p_get_test_pattern_id,
            (unsigned long *)&p_is_available,
            (unsigned long *)&p_viu_init_done,
            (unsigned long *)&p_viu_initial,
            (unsigned long *)&p_get_src_type,
            (unsigned long *)&p_build_mode_by_res,
            (unsigned long *)&p_vid_setting,
            (unsigned long *)&p_get_src_interface,
            (unsigned long *)&p_find_mode,
            (unsigned long *)&p_config_mode,
            (unsigned long *)&p_mode_task_ctrl,
            (unsigned long *)&p_get_syncinfo2,
            (unsigned long *)&p_get_modeparam,
            (unsigned long *)&p_config_mode_hdmi,
            (unsigned long *)&p_get_panel_de_size,
            (unsigned long *)&p_get_max_dei_fb_size,
            (unsigned long *)&p_set_cscmode_hdr,
            (unsigned long *)&p_get_modeinfo,
            (unsigned long *)&p_get_vidsetup_ipcsc,
            (unsigned long *)&p_get_extra_info,
        };
        int i;
        printk(KERN_INFO "oa-viu: var addrs tp=%p openfr2ip=%p "
               "drmopen=%p\n",
               &p_set_test_pattern, &p_open_fr2ip, &p_drm_open);
        for (i = 0; i < (int)(sizeof(slots) / sizeof(slots[0])); i++) {
            unsigned long v = *slots[i];
            printk(KERN_INFO "oa-viu: slot %d var=%p val=%lx\n",
                   i, slots[i], v);
            if (v && v > self - 0x8000 && v < self + 0x8000) {
                printk(KERN_INFO "oa-viu: bogus resolution %lx near "
                       "self %lx, disabling\n", v, self);
                *slots[i] = 0;
            }
        }
    }
}

static int __init oa_viu_init(void)
{
    int rc;
    /* NOTE: mutex_init must run before resolve_all: with the compat
     * build headers its writes land past &viu_lock on the bss-layout
     * neighbours behind it (the first CALL pointer variables were
     * observed corrupted to &viu_lock-relative values when resolved
     * beforehand, 2026-12-16). */
    mutex_init(&viu_lock);
    resolve_all();
    if (!p_change_input || !p_get_connect || !p_get_dp_desc ||
        !p_set_dp_source) {
        printk(KERN_INFO "oa-viu: missing ntkdriver_nondovi symbols "
               "(change=%p conn=%p desc=%p setdp=%p)\n",
               p_change_input, p_get_connect, p_get_dp_desc, p_set_dp_source);
        return -ENOENT;
    }
    rc = misc_register(&oa_viu_dev);
    if (rc)
        return rc;
    printk(KERN_INFO "oa-viu: /dev/%s ready change=%p conn=%p desc=%p setdp=%p\n",
           oa_viu_dev.name, p_change_input, p_get_connect, p_get_dp_desc,
           p_set_dp_source);
    printk(KERN_INFO "oa-viu: call entries tp=%p setvid=%p openfr2ip=%p "
           "drmopen=%p gettp=%p avail=%p\n",
           p_set_test_pattern, p_set_vid, p_open_fr2ip, p_drm_open,
           p_get_test_pattern_id, p_is_available);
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

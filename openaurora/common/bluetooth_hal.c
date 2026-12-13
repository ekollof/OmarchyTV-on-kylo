/* libbsa client; see bluetooth_hal.h for the recovered contracts. */
#include "openaurora/bluetooth_hal.h"

#include <dlfcn.h>
#include <errno.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <unistd.h>

#define BT_PARAM_SIZE 256

typedef void (*init_fn)(void *param);
typedef int (*op_fn)(void *param);
typedef void (*ops_cb)(void *msg);

struct oa_bluetooth_hal {
    void *handle;
    int owns_handle;
    init_fn mgt_open_init, ops_enable_init, disc_start_init, disc_abort_init;
    init_fn sec_bond_init, av_open_init, hh_open_init;
    init_fn av_close_init, hh_close_init, sec_remove_init, hh_remove_init;
    op_fn mgt_open, ops_enable, disc_start, disc_abort;
    op_fn sec_bond, av_open, hh_open;
    op_fn av_close, hh_close, sec_remove, hh_remove;
    oa_bt_disc_cb cb;
    void *cb_ud;
};

static void bt_ops_callback(void *msg)
{
    (void)msg; /* vendor routes ops messages to its ICE callback; unused */
}

static void bt_mgt_callback(void *msg)
{
    (void)msg; /* vendor bluetooth_server_callback routes mgmt events; unused */
}

/* BSA discovery callback signature (bluetooth_discovey_callback):
 * (status int, record byte*). Reached through a file-scope trampoline
 * because the BSA param carries a bare function pointer. */
static oa_bluetooth_hal *g_active_hal;

static void bt_disc_trampoline(int status, const uint8_t *record)
{
    oa_bluetooth_hal *hal = g_active_hal;
    oa_bt_device dev;
    if (!hal)
        return;
    if (status == 1) {
        if (hal->cb)
            hal->cb(1, NULL, hal->cb_ud);
        return;
    }
    if (status != 0 || !record)
        return;
    if (!oa_bluetooth_hal_accept_record(record))
        return;
    memset(&dev, 0, sizeof dev);
    memcpy(dev.addr, record, 6);
    memcpy(dev.cod, record + 6, 3);
    memcpy(dev.name, record + 9, sizeof dev.name - 1);
    dev.name[sizeof dev.name - 1] = '\0';
    memcpy(&dev.word104, record + 0x104, 4);
    memcpy(&dev.word108, record + 0x108, 4);
    if (hal->cb)
        hal->cb(0, &dev, hal->cb_ud);
}

int oa_bluetooth_hal_accept_record(const uint8_t *record)
{
    if (!record || record[9] == '\0')
        return 0;
    /* Vendor skip rule from bluetooth_discovey_callback. */
    if ((record[6] & 0x08) && (record[7] & 0x04) &&
        ((record[8] & 0x24) == 0x24 || (record[8] & 0x3c) == 0x3c))
        return 0;
    return 1;
}

static void *sym(oa_bluetooth_hal *hal, const char *name)
{
    void *p = dlsym(RTLD_DEFAULT, name);
    if (!p && hal->handle)
        p = dlsym(hal->handle, name);
    return p;
}

static void load_sym(oa_bluetooth_hal *hal, void *dst, const char *name)
{
    void *p = sym(hal, name);
    memcpy(dst, &p, sizeof p);
}

#define BT_SYM_INIT(field, name)                                               \
    do {                                                                       \
        load_sym(hal, &hal->field, name);                                      \
        if (!hal->field)                                                       \
            goto missing;                                                      \
    } while (0)
#define BT_SYM_OP(field, name)                                                 \
    do {                                                                       \
        load_sym(hal, &hal->field, name);                                      \
        if (!hal->field)                                                       \
            goto missing;                                                      \
    } while (0)

int oa_bluetooth_hal_open(oa_bluetooth_hal **out, const char *libpath)
{
    oa_bluetooth_hal *hal;
    uint8_t param[BT_PARAM_SIZE];
    if (!out)
        return -EINVAL;
    hal = calloc(1, sizeof *hal);
    if (!hal)
        return -ENOMEM;
    if (libpath)
        hal->handle = dlopen(libpath, RTLD_NOW | RTLD_GLOBAL);
    if (!hal->handle)
        hal->handle = dlopen("libbsa.so", RTLD_NOW | RTLD_GLOBAL);
    if (hal->handle)
        hal->owns_handle = 1;
    BT_SYM_INIT(mgt_open_init, "BSA_MgtOpenInit");
    BT_SYM_OP(mgt_open, "BSA_MgtOpen");
    BT_SYM_INIT(ops_enable_init, "BSA_OpsEnableInit");
    BT_SYM_OP(ops_enable, "BSA_OpsEnable");
    BT_SYM_INIT(disc_start_init, "BSA_DiscStartInit");
    BT_SYM_OP(disc_start, "BSA_DiscStart");
    BT_SYM_INIT(disc_abort_init, "BSA_DiscAbortInit");
    BT_SYM_OP(disc_abort, "BSA_DiscAbort");
    BT_SYM_INIT(sec_bond_init, "BSA_SecBondInit");
    BT_SYM_OP(sec_bond, "BSA_SecBond");
    BT_SYM_INIT(av_open_init, "BSA_AvOpenInit");
    BT_SYM_OP(av_open, "BSA_AvOpen");
    BT_SYM_INIT(hh_open_init, "BSA_HhOpenInit");
    BT_SYM_OP(hh_open, "BSA_HhOpen");
    BT_SYM_INIT(av_close_init, "BSA_AvCloseInit");
    BT_SYM_OP(av_close, "BSA_AvClose");
    BT_SYM_INIT(hh_close_init, "BSA_HhCloseInit");
    BT_SYM_OP(hh_close, "BSA_HhClose");
    BT_SYM_INIT(sec_remove_init, "BSA_SecRemoveDeviceInit");
    BT_SYM_OP(sec_remove, "BSA_SecRemoveDevice");
    BT_SYM_INIT(hh_remove_init, "BSA_HhRemoveDevInit");
    BT_SYM_OP(hh_remove, "BSA_HhRemoveDev");

    /* ice_BluetoothConnectToDeamon: open the BSA management channel
     * first (path "/tmp/", callback at +100, 5 retries). Stock
     * ICE_BluetoothOpen proceeds regardless, but OpsEnable needs the
     * mgmt channel open in this process — acc16 rejected without it. */
    memset(param, 0, sizeof param);
    hal->mgt_open_init(param);
    strncpy((char *)param, "/tmp/", 100);
    param[99] = 0;
    {
        ops_cb cbp = bt_mgt_callback;
        memcpy(param + 100, &cbp, sizeof cbp);
    }
    {
        int ok = 0;
        for (int i = 0; i < 5 && !ok; i++)
            ok = hal->mgt_open(param) == 0;
        if (!ok) {
            if (hal->owns_handle)
                dlclose(hal->handle);
            free(hal);
            return -EIO;
        }
    }

    /* ice_bluetooth_start_ops bring-up. */
    memset(param, 0, sizeof param);
    hal->ops_enable_init(param);
    param[2] = 0x7f;
    memcpy(param + 3, "Object Push Server Service", 27);
    {
        ops_cb cbp = bt_ops_callback;
        /* Stock ice_bluetooth_start_ops @0x7cfebc stores the callback
         * at param+0x9c ([r7+0xa0], param base r7+4); +0x98 was wrong
         * and BSA_OpsEnable rejected the enable on-TV (acc16). */
        memcpy(param + 0x9c, &cbp, sizeof cbp);
    }
    if (hal->ops_enable(param) != 0) {
        /* Library and symbols loaded, but BSA rejected enable (stack
         * not ready): distinguish from a load failure. */
        if (hal->owns_handle)
            dlclose(hal->handle);
        free(hal);
        return -EIO;
    }
    /* Stock creates the images dir on ops_enable success (unchecked). */
    (void)mkdir("/tmp/bluetooth_images", 0755);
    *out = hal;
    return 0;

missing:
    if (hal->owns_handle)
        dlclose(hal->handle);
    free(hal);
    return -ENODEV;
}

void oa_bluetooth_hal_close(oa_bluetooth_hal *hal)
{
    if (!hal)
        return;
    if (g_active_hal == hal)
        g_active_hal = NULL;
    if (hal->owns_handle)
        dlclose(hal->handle);
    free(hal);
}

int oa_bluetooth_hal_start_discovery(oa_bluetooth_hal *hal, int mode,
                                     oa_bt_disc_cb cb, void *ud)
{
    uint8_t param[BT_PARAM_SIZE];
    if (!hal)
        return -ENODEV;
    hal->cb = cb;
    hal->cb_ud = ud;
    g_active_hal = hal;
    memset(param, 0, sizeof param);
    hal->disc_start_init(param);
    memcpy(param, &mode, 4);
    {
        /* word1 is a callback pointer: 4 bytes on the ARM target
         * (vendor layout: +0 mode, +4 cb, +8 timeout=20). */
        void (*cbp)(int, const uint8_t *) = bt_disc_trampoline;
        memcpy(param + 4, &cbp, sizeof cbp);
        int timeout = 20;
        memcpy(param + 4 + sizeof cbp, &timeout, 4);
    }
    {
        /* Preserve the raw BSA status (negated) instead of flattening
         * to -EIO: acc17 rejected DiscStart with the stock layout, and
         * the specific BSA_FAIL_* code is the diagnostic we need. */
        int st = hal->disc_start(param);
        return st == 0 ? 0 : (st > 0 ? -st : st);
    }
}

int oa_bluetooth_hal_stop_discovery(oa_bluetooth_hal *hal)
{
    uint8_t param[BT_PARAM_SIZE];
    if (!hal)
        return -ENODEV;
    memset(param, 0, sizeof param);
    hal->disc_abort_init(param);
    return hal->disc_abort(param) == 0 ? 0 : -EIO;
}

int oa_bluetooth_hal_sec_bond(oa_bluetooth_hal *hal, const uint8_t addr[6])
{
    uint8_t param[BT_PARAM_SIZE];
    if (!hal || !addr)
        return -ENODEV;
    memset(param, 0, sizeof param);
    hal->sec_bond_init(param);
    memcpy(param, addr, 6);
    return hal->sec_bond(param) == 0 ? 0 : -EIO;
}

int oa_bluetooth_hal_av_open(oa_bluetooth_hal *hal, const uint8_t addr[6],
                             uint8_t type_byte)
{
    uint8_t param[BT_PARAM_SIZE];
    if (!hal || !addr)
        return -ENODEV;
    memset(param, 0, sizeof param);
    hal->av_open_init(param);
    memcpy(param, addr, 6);
    param[6] = type_byte;
    param[7] = 0;
    return hal->av_open(param) == 0 ? 0 : -EIO;
}

int oa_bluetooth_hal_hh_open(oa_bluetooth_hal *hal, const uint8_t addr[6],
                             uint8_t param_byte, int subtype_class)
{
    static const uint8_t flags[] = { 0x00, 0x12, 0x36, 0x01, 0x37 };
    uint8_t param[BT_PARAM_SIZE];
    if (!hal || !addr)
        return -ENODEV;
    if (subtype_class < 0 || subtype_class > 4)
        return -EINVAL;
    memset(param, 0, sizeof param);
    hal->hh_open_init(param);
    memcpy(param, addr, 6);
    param[6] = param_byte;
    param[7] = flags[subtype_class];
    return hal->hh_open(param) == 0 ? 0 : -EIO;
}

int oa_bluetooth_hal_av_close(oa_bluetooth_hal *hal, uint8_t type_byte)
{
    uint8_t param[BT_PARAM_SIZE];
    int status, tries = 11;
    if (!hal)
        return -ENODEV;
    memset(param, 0, sizeof param);
    hal->av_close_init(param);
    param[0] = type_byte;
    status = hal->av_close(param);
    /* Vendor busy-retry (status 0x2be), 11 tries 100 ms apart. */
    while (status == 0x2be && --tries > 0) {
        usleep(100000);
        status = hal->av_close(param);
    }
    return status == 0 ? 0 : -EIO;
}

int oa_bluetooth_hal_hh_close(oa_bluetooth_hal *hal, const uint8_t addr[6],
                              uint8_t param_byte)
{
    uint8_t param[BT_PARAM_SIZE];
    if (!hal || !addr)
        return -ENODEV;
    memset(param, 0, sizeof param);
    hal->hh_close_init(param);
    param[0] = param_byte;
    (void)hal->hh_close(param); /* vendor logs failure, still removes */
    memset(param, 0, sizeof param);
    hal->sec_remove_init(param);
    memcpy(param, addr, 6);
    return hal->sec_remove(param) == 0 ? 0 : -EIO;
}

int oa_bluetooth_hal_remove_device(oa_bluetooth_hal *hal,
                                   const uint8_t addr[6])
{
    uint8_t param[BT_PARAM_SIZE];
    int rc;
    if (!hal || !addr)
        return -ENODEV;
    memset(param, 0, sizeof param);
    hal->sec_remove_init(param);
    memcpy(param, addr, 6);
    rc = hal->sec_remove(param) == 0 ? 0 : -EIO;
    memset(param, 0, sizeof param);
    hal->hh_remove_init(param);
    memcpy(param, addr, 6);
    if (hal->hh_remove(param) != 0)
        rc = -EIO;
    return rc;
}

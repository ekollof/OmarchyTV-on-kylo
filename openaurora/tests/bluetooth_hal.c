/* libbsa client: fake BSA_* symbols record param bytes; the captured
 * discovery callback from the DiscStart param is invoked directly. */
#include <assert.h>
#include <errno.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>

#include "openaurora/bluetooth_hal.h"

/* Fake libbsa (linked into this test binary; found via RTLD_DEFAULT). */
static uint8_t g_seen[256];
static int g_calls[16];
/* Slots 6..9 are AvClose/HhClose/SecRemove/HhRemoveDev (recorded by
 * literal below); C_MGT_OPEN takes slot 10. */
enum { C_OPS_ENABLE, C_DISC_START, C_DISC_ABORT, C_SEC_BOND, C_AV_OPEN,
       C_HH_OPEN, C_6_UNUSED, C_7_UNUSED, C_8_UNUSED, C_9_UNUSED,
       C_MGT_OPEN, C_N };

static uint8_t g_mgt_seen[256];
static int g_mgt_fail_times; /* next N BSA_MgtOpen calls return nonzero */

static void record(int which, const void *param)
{
    memcpy(g_seen, param, sizeof g_seen);
    g_calls[which]++;
}

static void fill_init(void *param)
{
    memset(param, 0xee, 256); /* *Init defaults marker */
}

void BSA_MgtOpenInit(void *p) { fill_init(p); }
int BSA_MgtOpen(void *p)
{
    memcpy(g_mgt_seen, p, sizeof g_mgt_seen);
    record(C_MGT_OPEN, p);
    return g_mgt_fail_times-- > 0 ? 1 : 0;
}
void BSA_OpsEnableInit(void *p) { fill_init(p); }
int BSA_OpsEnable(void *p) { record(C_OPS_ENABLE, p); return 0; }
void BSA_DiscStartInit(void *p) { fill_init(p); }
static int g_disc_status;
int BSA_DiscStart(void *p) { record(C_DISC_START, p); return g_disc_status; }
void BSA_DiscAbortInit(void *p) { fill_init(p); }
int BSA_DiscAbort(void *p) { record(C_DISC_ABORT, p); return 0; }
void BSA_SecBondInit(void *p) { fill_init(p); }
int BSA_SecBond(void *p) { record(C_SEC_BOND, p); return 0; }
void BSA_AvOpenInit(void *p) { fill_init(p); }
int BSA_AvOpen(void *p) { record(C_AV_OPEN, p); return 0; }
void BSA_HhOpenInit(void *p) { fill_init(p); }
int BSA_HhOpen(void *p) { record(C_HH_OPEN, p); return 0; }
void BSA_AvCloseInit(void *p) { fill_init(p); }
static int g_avclose_busy; /* remaining 0x2be replies queued by the test */
int BSA_AvClose(void *p)
{
    record(6, p);
    if (g_avclose_busy > 0) { g_avclose_busy--; return 0x2be; }
    return 0;
}
void BSA_HhCloseInit(void *p) { fill_init(p); }
int BSA_HhClose(void *p) { record(7, p); return 0; }
void BSA_SecRemoveDeviceInit(void *p) { fill_init(p); }
int BSA_SecRemoveDevice(void *p) { record(8, p); return 0; }
void BSA_HhRemoveDevInit(void *p) { fill_init(p); }
int BSA_HhRemoveDev(void *p) { record(9, p); return 0; }

typedef void (*disc_cb_t)(int, const uint8_t *);

static int g_cb_status[8];
static char g_cb_name[8][64];
static int g_cb_addr0[8];
static unsigned g_cb_count;

static void client_cb(int status, const oa_bt_device *dev, void *ud)
{
    (void)ud;
    assert(g_cb_count < 8);
    g_cb_status[g_cb_count] = status;
    if (dev) {
        snprintf(g_cb_name[g_cb_count], 64, "%s", dev->name);
        g_cb_addr0[g_cb_count] = dev->addr[0];
    } else {
        g_cb_name[g_cb_count][0] = '\0';
    }
    g_cb_count++;
}

int main(void)
{
    oa_bluetooth_hal *hal = NULL;
    const uint8_t addr[6] = { 0x11, 0x22, 0x33, 0x44, 0x55, 0x66 };

    /* Vendor record filter (bluetooth_discovey_callback). */
    uint8_t rec[0x118];
    memset(rec, 0, sizeof rec);
    memcpy(rec + 9, "Speaker", 8);
    assert(oa_bluetooth_hal_accept_record(rec) == 1);
    rec[6] = 0x08; rec[7] = 0x04; rec[8] = 0x24;
    assert(oa_bluetooth_hal_accept_record(rec) == 0); /* COD skip rule */
    rec[8] = 0x3d; /* (0x3d&0x3c)==0x3c */
    assert(oa_bluetooth_hal_accept_record(rec) == 0);
    rec[6] = 0;
    assert(oa_bluetooth_hal_accept_record(rec) == 1);
    rec[9] = '\0';
    assert(oa_bluetooth_hal_accept_record(rec) == 0); /* empty name */

    /* Ops bring-up: byte2 0x7f, service string at +3, cb word +0x9c
     * (firmware ice_bluetooth_start_ops @0x7cfebc; +0x98 was the
     * acc16 on-TV rejection cause, zero there must stay zero). */
    assert(oa_bluetooth_hal_open(&hal, NULL) == 0 && hal);
    assert(g_calls[C_OPS_ENABLE] == 1);
    assert(g_seen[2] == 0x7f);
    assert(!memcmp(g_seen + 3, "Object Push Server Service", 27));
    {
        void *cb = NULL;
        memcpy(&cb, g_seen + 0x9c, sizeof cb);
        assert(cb != NULL);
        /* +0x98 must stay untouched (fake *Init marker 0xee). */
        assert(g_seen[0x98] == 0xee && g_seen[0x99] == 0xee);
    }

    /* Mgmt channel must open before OpsEnable (ice_Bluetooth-
     * ConnectToDeamon): path "/tmp/" at +0, byte99=0, cb at +100. */
    assert(g_calls[C_MGT_OPEN] == 1);
    assert(!memcmp(g_mgt_seen, "/tmp/", 6));
    assert(g_mgt_seen[99] == 0);
    {
        void *cb = NULL;
        memcpy(&cb, g_mgt_seen + 100, sizeof cb);
        assert(cb != NULL);
    }
    /* Retry: fail twice then succeed within the 5-attempt budget. */
    g_mgt_fail_times = 2;
    {
        oa_bluetooth_hal *h2 = NULL;
        int before = g_calls[C_MGT_OPEN];
        assert(oa_bluetooth_hal_open(&h2, NULL) == 0 && h2);
        assert(g_calls[C_MGT_OPEN] == before + 3);
        oa_bluetooth_hal_close(h2);
    }
    /* Exhausted retries: open fails -EIO, OpsEnable never reached. */
    g_mgt_fail_times = 99;
    {
        oa_bluetooth_hal *h3 = NULL;
        int mgt_before = g_calls[C_MGT_OPEN];
        int ops_before = g_calls[C_OPS_ENABLE];
        assert(oa_bluetooth_hal_open(&h3, NULL) == -EIO && !h3);
        assert(g_calls[C_MGT_OPEN] == mgt_before + 5);
        assert(g_calls[C_OPS_ENABLE] == ops_before);
    }
    g_mgt_fail_times = 0;

    /* Discovery start: word0 mode, word1 callback, word2 = 20. */
    assert(oa_bluetooth_hal_start_discovery(hal, 0x8c, client_cb, NULL) == 0);
    assert(g_calls[C_DISC_START] == 1);
    {
        int mode = 0, timeout = 0;
        disc_cb_t cb = NULL;
        memcpy(&mode, g_seen, 4);
        memcpy(&cb, g_seen + 4, sizeof cb);
        memcpy(&timeout, g_seen + 4 + sizeof cb, 4);
        assert(mode == 0x8c && timeout == 20 && cb != NULL);
        /* status 0 device record forwarded (parsed name/addr). */
        memset(rec, 0, sizeof rec);
        memcpy(rec, addr, 6);
        memcpy(rec + 9, "Headphones", 11);
        cb(0, rec);
        assert(g_cb_count == 1 && g_cb_status[0] == 0);
        assert(!strcmp(g_cb_name[0], "Headphones"));
        assert(g_cb_addr0[0] == 0x11);
        /* filtered record dropped. */
        rec[6] = 0x08; rec[7] = 0x04; rec[8] = 0x24;
        cb(0, rec);
        assert(g_cb_count == 1);
        /* status 1 = complete, device NULL. */
        cb(1, NULL);
        assert(g_cb_count == 2 && g_cb_status[1] == 1);
    }
    /* Raw BSA failure status is preserved negated (acc17 diagnostic). */
    g_disc_status = 7;
    assert(oa_bluetooth_hal_start_discovery(hal, 0, client_cb, NULL) == -7);
    g_disc_status = 0;

    assert(oa_bluetooth_hal_stop_discovery(hal) == 0);
    assert(g_calls[C_DISC_ABORT] == 1);

    /* SecBond: addr at +0. */
    assert(oa_bluetooth_hal_sec_bond(hal, addr) == 0);
    assert(g_calls[C_SEC_BOND] == 1 && !memcmp(g_seen, addr, 6));

    /* AvOpen: addr +0, type byte +6, zero +7. */
    assert(oa_bluetooth_hal_av_open(hal, addr, 0x5a) == 0);
    assert(g_calls[C_AV_OPEN] == 1 && !memcmp(g_seen, addr, 6) &&
           g_seen[6] == 0x5a && g_seen[7] == 0);

    /* HhOpen: addr +0, param +6, flags +7 by class. */
    assert(oa_bluetooth_hal_hh_open(hal, addr, 7, 2) == 0);
    assert(g_calls[C_HH_OPEN] == 1 && !memcmp(g_seen, addr, 6) &&
           g_seen[6] == 7 && g_seen[7] == 0x36);
    assert(oa_bluetooth_hal_hh_open(hal, addr, 7, 5) == -EINVAL);

    /* AvClose: type byte at +0; busy status 0x2be retried (2 queued
     * busy replies -> 3 calls) after 100 ms vendor delays. */
    g_avclose_busy = 2;
    assert(oa_bluetooth_hal_av_close(hal, 0x5a) == 0);
    assert(g_calls[6] == 3 && g_seen[0] == 0x5a);
    g_avclose_busy = 99; /* exhausts the 11-try vendor budget */
    assert(oa_bluetooth_hal_av_close(hal, 0x5a) == -EIO);
    assert(g_calls[6] == 3 + 11);

    /* HhClose: param byte at +0, then SecRemoveDevice(addr). */
    assert(oa_bluetooth_hal_hh_close(hal, addr, 7) == 0);
    assert(g_calls[7] == 1 && g_calls[8] == 1 && !memcmp(g_seen, addr, 6));

    /* RemoveDevice: SecRemoveDevice + HhRemoveDev, addr at +0 each. */
    assert(oa_bluetooth_hal_remove_device(hal, addr) == 0);
    assert(g_calls[8] == 2 && g_calls[9] == 1 && !memcmp(g_seen, addr, 6));

    oa_bluetooth_hal_close(hal);
    puts("ok bluetooth hal: ops/discovery/bond/av/hid param layouts, filter, callback, close retry/remove");
    return 0;
}

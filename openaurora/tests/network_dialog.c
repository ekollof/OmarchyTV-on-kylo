/* Netwerk tab catalogue: initialiseFields @0xe738cc slot
 * ids/labels/types, state gates and device-value construction.
 * Pure host test. */
#include <assert.h>
#include <errno.h>
#include <stdio.h>
#include <string.h>

#include "openaurora/network_dialog.h"

static void expect_row(int slot, const oa_network_flags *f, int id, int type,
                       const char *label)
{
    oa_network_row r;
    assert(oa_network_resolve(slot, f, &r) == 0);
    assert(r.id == id && r.type == type && !strcmp(r.label, label));
}

int main(void)
{
    oa_network_flags f;
    oa_network_row r;
    assert(oa_network_flags_default(&f) == 0);
    assert(oa_network_flags_default(NULL) == -EINVAL);
    assert(oa_network_resolve(0, NULL, &r) == -EINVAL);
    assert(oa_network_resolve(-1, &f, &r) == -EINVAL);
    assert(oa_network_resolve(OA_NETWORK_SLOTS, &f, &r) == -EINVAL);

    /* Defaults (wireless, FTI done, nothing saved/WPS/wake): 0,1,4,5. */
    assert(oa_network_visible_count(&f) == 4);
    assert(oa_network_visible_count(NULL) == -EINVAL);
    assert(oa_network_visible_slot(&f, 0) == 0);
    assert(oa_network_visible_slot(&f, 1) == 1);
    assert(oa_network_visible_slot(&f, 2) == 4);
    assert(oa_network_visible_slot(&f, 3) == 5);
    assert(oa_network_visible_slot(&f, 4) == -1);

    expect_row(0, &f, 0, 2, "NETWORK_TYPE");
    assert(oa_network_resolve(0, &f, &r) == 0 && r.value_count == 2);
    assert(r.values[0].value == 1 && !strcmp(r.values[0].label, "IP_WIRELESS_DEVICE"));
    assert(r.values[1].value == 3 && !strcmp(r.values[1].label, "DISABLED"));
    expect_row(1, &f, 1, 4, "SCAN_WIRELESS_NETWORKS");
    expect_row(4, &f, 4, 4, "INTERNET_SPEED_TEST");
    expect_row(5, &f, 0x5c, 4, "ADVANCE_SETTINGS");
    assert(oa_network_resolve(2, &f, &r) == -ENOENT);
    assert(oa_network_resolve(3, &f, &r) == -ENOENT);
    assert(oa_network_resolve(6, &f, &r) == -ENOENT);
    assert(oa_network_resolve(7, &f, &r) == -ENOENT);

    /* Device list builds slot-0 values in order, DISABLED appended. */
    f.devices[0] = 0;
    f.devices[1] = 2;
    f.devices[2] = 1;
    f.device_count = 3;
    assert(oa_network_resolve(0, &f, &r) == 0 && r.value_count == 4);
    assert(r.values[0].value == 0 && !strcmp(r.values[0].label, "IP_WIRED_DEVICE"));
    assert(r.values[1].value == 2 && !strcmp(r.values[1].label, "WIFI_DIRECT"));
    assert(r.values[2].value == 1 && !strcmp(r.values[2].label, "IP_WIRELESS_DEVICE"));
    assert(r.values[3].value == 3 && !strcmp(r.values[3].label, "DISABLED"));
    f.devices[0] = 1;
    f.device_count = 1;

    /* State gates. */
    f.state = 3;
    assert(oa_network_visible_count(&f) == 1);
    assert(oa_network_resolve(4, &f, &r) == -ENOENT);
    f.state = 0;
    assert(oa_network_resolve(1, &f, &r) == -ENOENT);
    f.state = 1;
    f.wps_available = 1;
    expect_row(3, &f, 3, 4, "WPS_EASY_SETUP");
    f.any_profile_saved = 1;
    expect_row(2, &f, 2, 4, "DISCONNECT");
    f.fti_incomplete = 1;
    assert(oa_network_resolve(1, &f, &r) == -ENOENT);
    assert(oa_network_resolve(2, &f, &r) == -ENOENT);
    f.fti_incomplete = 0;
    f.customer_tpvision = 1;
    expect_row(6, &f, 6, 4, "MAIN_CLEAR_APPS_MEMORY");
    f.wake_enabled = 1;
    f.wake_on = 1;
    expect_row(7, &f, 7, 2, "WAKE_ON");
    assert(oa_network_resolve(7, &f, &r) == 0 && r.value_count == 2);
    assert(r.values[0].value == 0 && !strcmp(r.values[0].label, "OFF"));
    assert(r.values[1].value == 1 && !strcmp(r.values[1].label, "ON"));

    puts("ok network catalogue: 8 slots, state gates, device values");
    return 0;
}

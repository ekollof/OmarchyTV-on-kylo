/* Installation-tab menu catalogue: initialiseFields @0xd2a5cd slot
 * ids/labels and the gate resolver (outer predicate + per-slot flags).
 * Pure host test. */
#include <assert.h>
#include <errno.h>
#include <stdio.h>
#include <string.h>

#include "openaurora/installation_menu.h"

static void expect_row(int slot, const oa_installation_menu_flags *f, int id,
                       const char *label)
{
    oa_installation_menu_row r;
    assert(oa_installation_menu_resolve(slot, f, &r) == 0);
    assert(r.id == id && r.type == OA_INSTALLATION_MENU_TYPE_BUTTON &&
           !strcmp(r.label, label));
}

int main(void)
{
    oa_installation_menu_flags f;
    oa_installation_menu_row r;
    assert(oa_installation_menu_flags_default(&f) == 0);
    assert(oa_installation_menu_flags_default(NULL) == -EINVAL);
    assert(oa_installation_menu_resolve(0, NULL, &r) == -EINVAL);
    assert(oa_installation_menu_resolve(-1, &f, &r) == -EINVAL);
    assert(oa_installation_menu_resolve(OA_INSTALLATION_MENU_SLOTS, &f, &r) ==
           -EINVAL);

    /* Defaults: all 16 visible (15 loop slots + appended final item). */
    assert(oa_installation_menu_visible_count(&f) == 16);
    assert(oa_installation_menu_visible_count(NULL) == -EINVAL);
    assert(oa_installation_menu_visible_slot(&f, 0) == 0);
    assert(oa_installation_menu_visible_slot(&f, 15) == 15);
    assert(oa_installation_menu_visible_slot(&f, 16) == -1);

    expect_row(0, &f, 0xd2, "TKGS_SETTINGS_TITLE");
    expect_row(1, &f, 0xd4, "FRANSAT");
    expect_row(2, &f, 0x55, "AUTO_SEARCH");
    expect_row(3, &f, 0x5f, "MANUAL_SEARCH");
    expect_row(4, &f, 0x5a, "NETWORK_SEARCH");
    expect_row(5, &f, 0x62, "ANALOGUE_FINE_TUNE");
    expect_row(6, &f, 0xa6, "SATELLITE_SETTINGS");
    expect_row(7, &f, 0x61, "INSTALLATION_SETTINGS");
    expect_row(8, &f, 99, "CLEAR_SERVICE_LIST");
    expect_row(9, &f, 0xe6, "CHANGE_PIN_CODE");
    expect_row(10, &f, 0xa1, "NETWORK_LIST");
    expect_row(11, &f, 0x8e, "EXPORT_CHANNEL_LIST_TO_USB");
    expect_row(12, &f, 0x8f, "IMPORT_CHANNEL_LIST_FROM_USB");
    expect_row(13, &f, 100, "POLSAT_HOME_TRANSPONDER");
    expect_row(14, &f, 0x60, "SIGNAL_INFORMATION");
    expect_row(15, &f, 0x50, "FIRST_TIME_INSTALLATION");

    /* Outer predicate off: only the appended final item remains. */
    f.list_enabled = 0;
    assert(oa_installation_menu_visible_count(&f) == 1);
    assert(oa_installation_menu_visible_slot(&f, 0) == 15);
    assert(oa_installation_menu_resolve(2, &f, &r) == -ENOENT);
    f.list_enabled = 1;

    /* Shared slot 11/12 gate drops both. */
    f.f_slot11_12 = 0;
    assert(oa_installation_menu_resolve(11, &f, &r) == -ENOENT);
    assert(oa_installation_menu_resolve(12, &f, &r) == -ENOENT);
    assert(oa_installation_menu_visible_count(&f) == 14);

    puts("ok installation menu catalogue: 16 slots, gates, outer predicate");
    return 0;
}

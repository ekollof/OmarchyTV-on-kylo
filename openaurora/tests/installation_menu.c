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

    /* Select routing (DialogNavigator::handleInstallationMenuResult):
     * navigate arms with log codes, gated satellite navmsgs, USB probe,
     * recording-busy prompt, unknown ids. */
    {
        oa_installation_action a;
        #define ACT(id, f4d, f4f, rec, usb) \
            (assert(oa_installation_menu_action((id), (f4d), (f4f), (rec), \
                                                (usb), &a) == 0), a)
        assert(ACT(0x55, 0, 0, 0, 0).kind == OA_INST_ACT_AUTO_SEARCH &&
               a.log_code == 0x18);
        assert(ACT(0x50, 0, 0, 0, 0).kind == OA_INST_ACT_FIRST_TIME &&
               a.log_code == 0x1e);
        assert(ACT(0x5a, 0, 0, 0, 0).kind == OA_INST_ACT_NETWORK_SEARCH &&
               a.log_code == 0x1a);
        assert(ACT(0x5f, 0, 0, 0, 0).kind == OA_INST_ACT_MANUAL_SEARCH &&
               a.log_code == 0x19);
        assert(ACT(0x60, 0, 0, 0, 0).kind == OA_INST_ACT_SIGNAL_INFO &&
               a.log_code == 0x1d);
        assert(ACT(0x61, 0, 0, 0, 0).kind == OA_INST_ACT_INSTALL_SETTINGS &&
               a.log_code == 0x1c);
        assert(ACT(0x62, 0, 0, 0, 0).kind == OA_INST_ACT_FINE_TUNE &&
               a.log_code == 0x1b);
        assert(ACT(0xd2, 0, 0, 0, 0).kind == OA_INST_ACT_TKGS);
        assert(ACT(0xd4, 0, 0, 0, 0).kind == OA_INST_ACT_FRANSAT);
        assert(ACT(0xe6, 0, 0, 0, 0).kind == OA_INST_ACT_PIN_CHANGE);
        assert(ACT(99, 0, 0, 0, 0).kind == OA_INST_ACT_CLEAR_SERVICES &&
               a.navmsg == 0x4e);
        assert(ACT(100, 0, 0, 0, 0).kind == OA_INST_ACT_NONE);
        assert(ACT(100, 1, 0, 0, 0).kind == OA_INST_ACT_POLSAT &&
               a.navmsg == 0x87);
        assert(ACT(0xa1, 0, 0, 0, 0).kind == OA_INST_ACT_NETWORK_LIST &&
               a.navmsg == 0x24);
        assert(ACT(0xa6, 0, 0, 0, 0).kind == OA_INST_ACT_NONE);
        assert(ACT(0xa6, 1, 0, 0, 0).kind == OA_INST_ACT_SAT_SETTINGS &&
               a.navmsg == 0x3d);
        assert(ACT(0xa6, 1, 1, 1, 0).kind == OA_INST_ACT_PROMPT_BUSY);
        assert(ACT(0xa6, 1, 1, 4, 0).kind == OA_INST_ACT_PROMPT_BUSY);
        assert(ACT(0xa6, 1, 1, 0, 0).kind == OA_INST_ACT_SAT_SETTINGS);
        assert(ACT(0xa7, 1, 0, 0, 0).navmsg == 0x3b);
        assert(ACT(0xa8, 1, 0, 0, 0).navmsg == 0x3c);
        assert(ACT(0xa9, 1, 0, 0, 0).navmsg == 0x3e);
        assert(ACT(0xa7, 0, 0, 0, 0).kind == OA_INST_ACT_NONE);
        assert(ACT(0x8e, 0, 0, 0, 0).kind == OA_INST_ACT_NONE);
        assert(ACT(0x8e, 0, 0, 0, 1).kind == OA_INST_ACT_USB_OP);
        assert(ACT(0x8f, 0, 0, 0, 1).kind == OA_INST_ACT_USB_OP);
        assert(ACT(0x1234, 1, 1, 1, 1).kind == OA_INST_ACT_NONE);
        assert(oa_installation_menu_action(0x55, 0, 0, 0, 0, NULL) ==
               -EINVAL);
        #undef ACT
    }

    puts("ok installation menu catalogue: 16 slots, gates, outer predicate, select routing");
    return 0;
}

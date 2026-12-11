/* System-tab menu catalogue: initialiseFields @0xeacde5 slot
 * ids/labels and the gate resolver. Pure host test. */
#include <assert.h>
#include <errno.h>
#include <stdio.h>
#include <string.h>

#include "openaurora/system_menu.h"

static void expect_row(int slot, const oa_system_menu_flags *f, int id,
                       const char *label)
{
    oa_system_menu_row r;
    assert(oa_system_menu_resolve(slot, f, &r) == 0);
    assert(r.id == id && r.type == OA_SYSTEM_MENU_TYPE_BUTTON &&
           !strcmp(r.label, label));
}

int main(void)
{
    oa_system_menu_flags f;
    oa_system_menu_row r;
    assert(oa_system_menu_flags_default(&f) == 0);
    assert(oa_system_menu_flags_default(NULL) == -EINVAL);
    assert(oa_system_menu_resolve(0, NULL, &r) == -EINVAL);
    assert(oa_system_menu_resolve(-1, &f, &r) == -EINVAL);
    assert(oa_system_menu_resolve(OA_SYSTEM_MENU_SLOTS, &f, &r) == -EINVAL);

    /* Defaults: all 12 visible, in slot order. */
    assert(oa_system_menu_visible_count(&f) == 12);
    assert(oa_system_menu_visible_count(NULL) == -EINVAL);
    assert(oa_system_menu_visible_slot(&f, 0) == 0);
    assert(oa_system_menu_visible_slot(&f, 11) == 11);
    assert(oa_system_menu_visible_slot(&f, 12) == -1);

    expect_row(0, &f, 0xb1, "CONDITIONAL_ACCESS");
    expect_row(1, &f, 0x4f, "LANGUAGE");
    expect_row(2, &f, 0xf0, "PRIVACY");
    expect_row(3, &f, 0xa2, "PARENTAL_SETTINGS");
    expect_row(4, &f, 0xa3, "DATE_TIME_SETTINGS");
    expect_row(5, &f, 0xa4, "SOURCES");
    expect_row(6, &f, 0xad, "ACCESSIBILITY");
    expect_row(7, &f, 0xae, "Netflix");
    expect_row(8, &f, 0xaf, "PRIVACY_SETTINGS_SAMBA_ACR");
    expect_row(9, &f, 0x121, "DEVICE_SETTINGS");
    expect_row(10, &f, 0x129, "VOICE_ASSISTANT");
    expect_row(11, &f, 0xb0, "MORE_STR");

    /* Gates drop rows individually. */
    f.f_parental_base = 0;
    assert(oa_system_menu_resolve(3, &f, &r) == -ENOENT);
    assert(oa_system_menu_resolve(11, &f, &r) == -ENOENT);
    assert(oa_system_menu_visible_count(&f) == 10);
    f.f_parental_base = 1;
    f.rc_type_20 = 1;
    assert(oa_system_menu_resolve(3, &f, &r) == -ENOENT);
    assert(oa_system_menu_visible_count(&f) == 11);
    f.rc_type_20 = 0;
    f.device_settings = 0;
    assert(oa_system_menu_resolve(9, &f, &r) == -ENOENT);
    f.device_settings = 1;
    f.f_condacc = 0;
    assert(oa_system_menu_visible_slot(&f, 0) == 1);

    puts("ok system menu catalogue: 12 button slots, gate resolver");
    return 0;
}

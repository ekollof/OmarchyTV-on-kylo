/* InstallationSettingsMenuDialog catalogue: two binary rows and
 * their gates (initialiseFields @0xd297e0). Pure host test. */
#include <assert.h>
#include <errno.h>
#include <stdio.h>
#include <string.h>

#include "openaurora/installation_settings.h"

int main(void)
{
    oa_installation_settings_flags f;
    oa_installation_settings_row r;

    assert(oa_installation_settings_flags_default(&f) == 0);
    assert(oa_installation_settings_flags_default(NULL) == -EINVAL);
    assert(oa_installation_settings_visible_count(&f) == 2);
    assert(oa_installation_settings_visible_count(NULL) == -EINVAL);
    assert(oa_installation_settings_visible_slot(&f, 0) == 0);
    assert(oa_installation_settings_visible_slot(&f, 1) == 1);
    assert(oa_installation_settings_visible_slot(&f, 2) == -1);

    assert(oa_installation_settings_resolve(0, &f, 0, 1, &r) == 0);
    assert(r.id == 0 && !strcmp(r.label, "STANDBY_SEARCH_STR") &&
           !strcmp(r.value0, "OFF") && !strcmp(r.value1, "ON") &&
           r.current == 0 && !strcmp(r.persist_key, "m_standby_search"));
    assert(oa_installation_settings_resolve(1, &f, 0, 1, &r) == 0);
    assert(r.id == 1 && !strcmp(r.label, "DYNAMIC_CHANNEL_UPDATE_STR") &&
           !strcmp(r.value0, "DISABLED") && !strcmp(r.value1, "ENABLED") &&
           r.current == 1 &&
           !strcmp(r.persist_key, "m_dynamic_channel_update"));

    /* Slot 0 needs both DemoApp predicate and f_4b7. */
    f.demo_predicate = 0;
    assert(oa_installation_settings_resolve(0, &f, 0, 0, &r) == -ENOENT);
    assert(oa_installation_settings_visible_count(&f) == 1);
    assert(oa_installation_settings_visible_slot(&f, 0) == 1);
    f.demo_predicate = 1;
    f.f_4b7 = 0;
    assert(oa_installation_settings_resolve(0, &f, 0, 0, &r) == -ENOENT);
    f.f_4b7 = 1;

    /* Slot 1 needs f_4c8. */
    f.f_4c8 = 0;
    assert(oa_installation_settings_resolve(1, &f, 0, 0, &r) == -ENOENT);
    assert(oa_installation_settings_visible_count(&f) == 1);
    f.f_4c8 = 1;

    assert(oa_installation_settings_resolve(-1, &f, 0, 0, &r) == -EINVAL);
    assert(oa_installation_settings_resolve(2, &f, 0, 0, &r) == -EINVAL);
    assert(oa_installation_settings_resolve(0, NULL, 0, 0, &r) == -EINVAL);
    assert(oa_installation_settings_resolve(0, &f, 0, 0, NULL) == -EINVAL);

    puts("ok installation settings catalogue: 2 binary rows, gates, currents");
    return 0;
}

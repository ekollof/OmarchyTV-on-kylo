/* SatelliteSettingsDialog catalogue + dispatch (initialiseFields
 * @0xda7adc, doNavigateSatelliteSettingsDialog @0xd19358). */
#include <assert.h>
#include <errno.h>
#include <stdio.h>
#include <string.h>

#include "openaurora/satellite_settings.h"

int main(void)
{
    oa_satellite_settings_flags f;
    oa_satellite_settings_row r;

    assert(oa_satellite_settings_flags_default(&f) == 0);
    assert(oa_satellite_settings_flags_default(NULL) == -EINVAL);
    assert(oa_satellite_settings_visible_count(&f) == 4);
    assert(oa_satellite_settings_visible_count(NULL) == -EINVAL);

    assert(oa_satellite_settings_resolve(0, &f, &r) == 0 && r.id == 0xa7 &&
           !strcmp(r.label, "SATELLITE_LIST"));
    assert(oa_satellite_settings_resolve(1, &f, &r) == 0 && r.id == 0xa8 &&
           !strcmp(r.label, "ANTENNA_INSTALLATION"));
    assert(oa_satellite_settings_resolve(2, &f, &r) == 0 && r.id == 0xaa &&
           !strcmp(r.label, "SATCODX"));
    assert(oa_satellite_settings_resolve(3, &f, &r) == 0 && r.id == 0xa9 &&
           !strcmp(r.label, "SATELLITE_TUNER_CONFIGURATION"));
    assert(oa_satellite_settings_visible_slot(&f, 3) == 3);
    assert(oa_satellite_settings_visible_slot(&f, 4) == -1);

    /* Gates: 0xaa needs f_11b, 0xa9 needs multi-tuner. */
    f.f_11b = 0;
    assert(oa_satellite_settings_resolve(2, &f, &r) == -ENOENT);
    assert(oa_satellite_settings_visible_count(&f) == 3);
    assert(oa_satellite_settings_visible_slot(&f, 2) == 3);
    f.f_11b = 1;
    f.multi_tuner = 0;
    assert(oa_satellite_settings_resolve(3, &f, &r) == -ENOENT);
    assert(oa_satellite_settings_resolve(-1, &f, &r) == -EINVAL);
    assert(oa_satellite_settings_resolve(4, &f, &r) == -EINVAL);
    assert(oa_satellite_settings_resolve(0, NULL, &r) == -EINVAL);

    /* Dispatch. */
    assert(oa_satellite_settings_action(0xa7, 0) == OA_SAT_ACT_NAVMSG_3B);
    assert(oa_satellite_settings_action(0xa8, 1) == OA_SAT_ACT_NAVMSG_3C);
    assert(oa_satellite_settings_action(0xa8, 0) == OA_SAT_ACT_ANTENNA_INLINE);
    assert(oa_satellite_settings_action(0xa9, 0) == OA_SAT_ACT_NAVMSG_3E);
    assert(oa_satellite_settings_action(0xaa, 0) == OA_SAT_ACT_NAVMSG_3F);
    assert(oa_satellite_settings_action(0xa6, 1) == OA_SAT_ACT_NONE);

    puts("ok satellite settings catalogue: 4 rows, gates, dispatch");
    return 0;
}

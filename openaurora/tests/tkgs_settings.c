/* TkgsSettingsMenuDialog catalogue + Select dispatch.
 * Pins initialiseFields @0xdaea00 rows and onSelectPress
 * @0xdae8b8 dispatch. */
#include <assert.h>
#include <errno.h>
#include <stdio.h>
#include <string.h>

#include "openaurora/tkgs_settings.h"

int main(void)
{
    oa_tkgs_row r;

    assert(oa_tkgs_resolve(0, 0, &r) == 0 && r.id == 0 &&
           !strcmp(r.label, "TKGS_START_UPDATE") &&
           r.type == OA_TKGS_TYPE_BUTTON && r.value_count == 0 &&
           r.selectable == 1);
    assert(oa_tkgs_resolve(1, 0, &r) == 0 && r.id == 1 &&
           !strcmp(r.label, "TKGS_OPERATING_MODE") &&
           r.type == OA_TKGS_TYPE_CHOICE && r.value_count == 3 &&
           !strcmp(r.values[0], "TKGS_AUTOMOTIC") &&
           !strcmp(r.values[1], "TKGS_CUSTOMIZABLE") &&
           !strcmp(r.values[2], "TKGS_OFF"));
    assert(oa_tkgs_resolve(2, 0, &r) == 0 && r.id == 2 &&
           !strcmp(r.label, "TKGS_UPDATE_FREQ"));
    /* Preferred list selectable only when downloaded. */
    assert(oa_tkgs_resolve(3, 0, &r) == 0 && r.selectable == 0);
    assert(oa_tkgs_resolve(3, 1, &r) == 0 && r.selectable == 1 &&
           !strcmp(r.label, "TKGS_PREFERRED_LIST"));
    assert(oa_tkgs_resolve(4, 0, &r) == 0 && r.id == 4 &&
           !strcmp(r.label, "TKGS_RESET_LIST_VERSION"));
    assert(oa_tkgs_resolve(-1, 0, &r) == -EINVAL);
    assert(oa_tkgs_resolve(5, 0, &r) == -EINVAL);
    assert(oa_tkgs_resolve(0, 0, NULL) == -EINVAL);

    assert(oa_tkgs_select_action(0, 0) == OA_TKGS_ACT_NAVMSG_2F);
    assert(oa_tkgs_select_action(2, 0) == OA_TKGS_ACT_NAVMSG_30);
    assert(oa_tkgs_select_action(3, 0) == OA_TKGS_ACT_NAVMSG_31);
    assert(oa_tkgs_select_action(4, 0) == OA_TKGS_ACT_RESET_VERSION);
    assert(oa_tkgs_select_action(1, 0) == OA_TKGS_ACT_NONE);
    assert(oa_tkgs_select_action(0, 1) == OA_TKGS_ACT_NONE); /* scanning */
    assert(oa_tkgs_select_action(4, 1) == OA_TKGS_ACT_NONE);

    puts("ok tkgs catalogue: 5 rows, mode values, downloaded gate, dispatch");
    return 0;
}

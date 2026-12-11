/* InstallationAntennaTypeDialog catalogue + navigator dispatch
 * (initialiseFields @0xda2360, doNavigateAntennaInstallationDialog
 * @0xd199b0). */
#include <assert.h>
#include <errno.h>
#include <stdio.h>
#include <string.h>

#include "openaurora/antenna_type.h"

int main(void)
{
    oa_antenna_type_flags f;
    oa_antenna_type_row r;

    assert(oa_antenna_type_flags_default(&f) == 0);
    assert(oa_antenna_type_flags_default(NULL) == -EINVAL);
    assert(oa_antenna_type_visible_count(&f) == 2);
    assert(oa_antenna_type_visible_count(NULL) == -EINVAL);

    /* Slot 0 with unicable: ids 0,1,2. */
    f.current_type = 2;
    assert(oa_antenna_type_resolve(0, &f, &r) == 0 && r.id == 0 &&
           !strcmp(r.label, "ANTENNA_TYPE") && r.value_count == 3 &&
           r.value_ids[0] == 0 && r.value_ids[1] == 1 &&
           r.value_ids[2] == 2 && r.current == 2 &&
           !strcmp(r.values[1], "ANTENNA_TYPE_UNICABLE"));
    /* Without unicable: ids 0,2 (not renumbered); current 2 -> idx 1. */
    f.unicable_available = 0;
    assert(oa_antenna_type_resolve(0, &f, &r) == 0 && r.value_count == 2 &&
           r.value_ids[1] == 2 && r.current == 1 &&
           !strcmp(r.values[1], "ANTENNA_TYPE_DISEQC_SWITCH"));
    f.unicable_available = 1;
    f.current_type = 1;
    assert(oa_antenna_type_resolve(0, &f, &r) == 0 && r.current == 1);

    /* Slot 1 version, gated. */
    f.current_version = 1;
    assert(oa_antenna_type_resolve(1, &f, &r) == 0 && r.id == 1 &&
           !strcmp(r.label, "VERSION") && r.value_count == 2 &&
           !strcmp(r.values[0], "DISEQC_VERSION_1_0") &&
           !strcmp(r.values[1], "DISEQC_VERSION_1_1") && r.current == 1);
    f.version_available = 0;
    assert(oa_antenna_type_resolve(1, &f, &r) == -ENOENT);
    assert(oa_antenna_type_visible_count(&f) == 1);
    assert(oa_antenna_type_resolve(2, &f, &r) == -EINVAL);
    assert(oa_antenna_type_resolve(0, NULL, &r) == -EINVAL);

    /* Navigator dispatch by antenna type word. */
    assert(oa_antenna_type_dialog_for(0) == OA_ANTENNA_DIALOG_DIRECT);
    assert(oa_antenna_type_dialog_for(1) == OA_ANTENNA_DIALOG_UNICABLE);
    assert(oa_antenna_type_dialog_for(2) == OA_ANTENNA_DIALOG_DISEQC);
    assert(oa_antenna_type_dialog_for(3) == OA_ANTENNA_DIALOG_AUTOSEARCH);
    assert(oa_antenna_type_dialog_for(-1) == OA_ANTENNA_DIALOG_AUTOSEARCH);

    puts("ok antenna type catalogue: rows, value ids, gates, dispatch");
    return 0;
}

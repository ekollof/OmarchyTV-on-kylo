/* SatcoDxDialog catalogue + navigator dispatch (initialiseFields
 * @0xda38b4, onSelectPress @0xda37d4,
 * doNavigateSatcoDXDialog @0xd1a0d8). */
#include <assert.h>
#include <errno.h>
#include <stdio.h>
#include <string.h>

#include "openaurora/satcodx.h"

int main(void)
{
    oa_satcodx_row r;

    assert(oa_satcodx_resolve(0, &r) == 0 && r.id == 0xab &&
           !strcmp(r.label, "UPLOAD_SATCODX"));
    assert(oa_satcodx_resolve(1, &r) == 0 && r.id == 0xac &&
           !strcmp(r.label, "DOWNLOAD_SATCODX"));
    assert(oa_satcodx_resolve(-1, &r) == -EINVAL);
    assert(oa_satcodx_resolve(2, &r) == -EINVAL);
    assert(oa_satcodx_resolve(0, NULL) == -EINVAL);

    /* Index-based dialog results (onSelectPress ends with index). */
    assert(oa_satcodx_action(0, 1) == OA_SATCODX_ACT_UPLOAD);
    assert(oa_satcodx_action(1, 1) == OA_SATCODX_ACT_DISPLAY_LIST);
    assert(oa_satcodx_action(0x29a, 1) == OA_SATCODX_ACT_BACK_SETTINGS);
    /* Not ready: prompt path regardless of result. */
    assert(oa_satcodx_action(0, 0) == OA_SATCODX_ACT_PROMPT);
    assert(oa_satcodx_action(1, 0) == OA_SATCODX_ACT_PROMPT);
    assert(oa_satcodx_action(7, 1) == OA_SATCODX_ACT_NONE);

    puts("ok satcodx catalogue: rows, index dispatch, ready gate");
    return 0;
}

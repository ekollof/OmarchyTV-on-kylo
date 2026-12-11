/* FransatMenuDialog catalogue + dispatch (initialiseFields
 * @0xdb2ae8, doNavigateFransatMenu @0xd26d18). */
#include <assert.h>
#include <errno.h>
#include <stdio.h>
#include <string.h>

#include "openaurora/fransat.h"

int main(void)
{
    oa_fransat_row r;
    static const struct { int id; const char *label; int act; } want[] = {
        { 0xd5, "PARENTAL_CONTROL", OA_FRANSAT_ACT_PARENTAL },
        { 0xd6, "SYSTEM_INFORMATION", OA_FRANSAT_ACT_SYSTEM_INFO },
        { 0xd7, "RECEPTION_INFORMATION", OA_FRANSAT_ACT_CHANNEL_LIST },
        { 0xd8, "CAS_MODULE", OA_FRANSAT_ACT_CAS },
        { 0xd9, "UPGRADE", OA_FRANSAT_ACT_UPGRADE },
    };
    for (int i = 0; i < OA_FRANSAT_SLOTS; i++) {
        assert(oa_fransat_resolve(i, &r) == 0);
        assert(r.id == want[i].id && !strcmp(r.label, want[i].label));
        assert(oa_fransat_action(r.id) == want[i].act);
    }
    assert(oa_fransat_resolve(-1, &r) == -EINVAL);
    assert(oa_fransat_resolve(5, &r) == -EINVAL);
    assert(oa_fransat_resolve(0, NULL) == -EINVAL);
    assert(oa_fransat_action(0x50) == OA_FRANSAT_ACT_NONE);

    puts("ok fransat catalogue: 5 rows, dispatch map");
    return 0;
}

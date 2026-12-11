/* NetworkInstallationMenuDialog catalogue + dispatch.
 * Pins initialiseFields @0xdba92c rows/gates and the navigator
 * dispatch in doNavigateNetworkSearchDialog @0xd261cc. */
#include <assert.h>
#include <errno.h>
#include <stdio.h>
#include <string.h>

#include "openaurora/network_search.h"

int main(void)
{
    oa_network_search_flags f;
    oa_network_search_row rows[4];
    int st = -1;

    assert(oa_network_search_flags_default(&f) == 0);
    assert(oa_network_search_flags_default(NULL) == -EINVAL);
    assert(oa_network_search_resolve(NULL, rows, 4) == -EINVAL);

    /* Defaults: terrestrial, cable, satellite. */
    assert(oa_network_search_resolve(&f, rows, 4) == 3);
    assert(rows[0].id == 0x56 && !strcmp(rows[0].label, "SEARCH_TYPE_TERRESTRIAL") &&
           !rows[0].is_literal);
    assert(rows[1].id == 0x59 && !strcmp(rows[1].label, "SEARCH_TYPE_CABLE"));
    assert(rows[2].id == 0x5e && !strcmp(rows[2].label, "SATELLITE") &&
           rows[2].is_literal);

    /* Satellite row needs both info flags. */
    f.sat_flag_b = 0;
    assert(oa_network_search_resolve(&f, rows, 4) == 2);
    f.sat_flag_b = 1;
    f.sat_flag_a = 0;
    assert(oa_network_search_resolve(&f, rows, 4) == 2);
    f.sat_flag_a = 1;

    /* DIXONS-eng literals for terrestrial/cable only. */
    f.dixons_eng = 1;
    assert(oa_network_search_resolve(&f, rows, 4) == 3);
    assert(!strcmp(rows[0].label, "Digital Aerial") && rows[0].is_literal);
    assert(!strcmp(rows[1].label, "Digital Cable") && rows[1].is_literal);
    assert(!strcmp(rows[2].label, "SATELLITE"));

    /* Dispatch. */
    assert(oa_network_search_action(0x56, 1, &st) == OA_NS_ACT_AUTO_SEARCH &&
           st == 5);
    assert(oa_network_search_action(0x59, 1, &st) == OA_NS_ACT_AUTO_SEARCH &&
           st == 6);
    assert(oa_network_search_action(0x5e, 1, &st) == OA_NS_ACT_SAT_MANUAL);
    assert(oa_network_search_action(0x5e, 0, &st) == OA_NS_ACT_SAT_WARNING);
    assert(oa_network_search_action(0x60, 1, &st) == OA_NS_ACT_NONE);
    assert(oa_network_search_action(0x56, 1, NULL) == OA_NS_ACT_AUTO_SEARCH);

    puts("ok network search catalogue: rows, satellite gate, dispatch");
    return 0;
}

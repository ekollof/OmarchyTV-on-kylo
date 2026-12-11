/* InstallationType values: names + SearchType forwarding map
 * (doNavigateAutoSearchDialog call sites @0xd257d2/58c0/593e). */
#include <assert.h>
#include <stdio.h>
#include <string.h>

#include "openaurora/installation_type.h"

int main(void)
{
    assert(!strcmp(oa_inst_type_name(1), "FASTSCAN_ANTENNA"));
    assert(!strcmp(oa_inst_type_name(2), "GENERIC"));
    assert(!strcmp(oa_inst_type_name(5), "ANTENNA_INSTALL"));
    assert(!strcmp(oa_inst_type_name(10), "FRANSAT"));
    assert(!strcmp(oa_inst_type_name(11), "FRANSAT"));
    assert(!strcmp(oa_inst_type_name(12), "FRANSAT_OP_FASTSCAN"));
    assert(!strcmp(oa_inst_type_name(16), "CABLE"));
    assert(!strcmp(oa_inst_type_name(18), "CABLE_NETWORK"));
    assert(!strcmp(oa_inst_type_name(19), "POLSAT"));
    assert(!strcmp(oa_inst_type_name(21), "POLSAT"));
    assert(oa_inst_type_name(0)[0] == '\0');
    assert(oa_inst_type_name(99)[0] == '\0');
    assert(oa_inst_type_name(-1)[0] == '\0');

    /* Forwarding map both directions at recovered call sites. */
    assert(oa_inst_type_for_search_type(0) == 2);
    assert(oa_inst_type_for_search_type(3) == 16);
    assert(oa_inst_type_for_search_type(5) == 14);
    assert(oa_inst_type_for_search_type(6) == 18);
    assert(oa_inst_type_for_search_type(7) == -1);
    assert(oa_inst_type_for_search_type(1) == -1);

    assert(oa_inst_type_search_type(2) == 0);
    assert(oa_inst_type_search_type(16) == 3);
    assert(oa_inst_type_search_type(14) == 5);
    assert(oa_inst_type_search_type(18) == 6);
    assert(oa_inst_type_search_type(5) == -1);
    assert(oa_inst_type_search_type(12) == -1);

    puts("ok installation type: names, search-type forwarding both ways");
    return 0;
}

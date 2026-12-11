/* Dual-satellite-cable selection flow (init @0xda3438,
 * onSelectPress @0xda3190, doNavigateSatCableInstallationDialog
 * @0xd13d8c). */
#include <assert.h>
#include <stdio.h>
#include <string.h>

#include "openaurora/sat_cable.h"

int main(void)
{
    assert(!strcmp(oa_sat_cable_title_key(0),
                   "SATELLITE_TUNER_CONFIGURATION"));
    assert(!strcmp(oa_sat_cable_title_key(1), "FIRST_TIME_INSTALLATION"));

    assert(oa_sat_cable_entry_allowed(1) == 1);
    assert(oa_sat_cable_entry_allowed(0) == 0);

    assert(!strcmp(oa_sat_cable_info_key(0), "ONE_RECORDING_AT_A_TIME"));
    assert(!strcmp(oa_sat_cable_info_key(1), "TWO_RECORDINGS_ALLOWED"));
    assert(!strcmp(oa_sat_cable_info_key(7), "TWO_RECORDINGS_ALLOWED"));

    assert(oa_sat_cable_enable_network_type(1) == 1);
    assert(oa_sat_cable_enable_network_type(0) == 0);

    /* Result dispatch. */
    assert(oa_sat_cable_result_action(0, 1, 1, 1, 0) ==
           OA_SATCABLE_ACT_NAVMSG_3C);
    assert(oa_sat_cable_result_action(0, 1, 1, 0, 0) ==
           OA_SATCABLE_ACT_NAVMSG_2);
    assert(oa_sat_cable_result_action(0, 1, 0, 1, 1) ==
           OA_SATCABLE_ACT_NAVMSG_10);
    assert(oa_sat_cable_result_action(0, 1, 0, 1, 0) ==
           OA_SATCABLE_ACT_NAVMSG_2);
    assert(oa_sat_cable_result_action(0x29a, 1, 0, 0, 0) ==
           OA_SATCABLE_ACT_PARENT_REPLAY);
    assert(oa_sat_cable_result_action(0x29a, 0, 0, 0, 0) ==
           OA_SATCABLE_ACT_NONE);
    assert(oa_sat_cable_result_action(5, 1, 1, 1, 1) == OA_SATCABLE_ACT_NONE);

    puts("ok sat cable: title, gate, info keys, result dispatch");
    return 0;
}

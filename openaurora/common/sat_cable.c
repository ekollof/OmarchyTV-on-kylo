/* Dual-satellite-cable selection flow; see sat_cable.h. */
#include "openaurora/sat_cable.h"

const char *oa_sat_cable_title_key(int vt15c_nonzero)
{
    return vt15c_nonzero ? "FIRST_TIME_INSTALLATION"
                         : "SATELLITE_TUNER_CONFIGURATION";
}

int oa_sat_cable_entry_allowed(int multi_tuner_supported)
{
    return multi_tuner_supported != 0;
}

const char *oa_sat_cable_info_key(int selection)
{
    return selection ? "TWO_RECORDINGS_ALLOWED" : "ONE_RECORDING_AT_A_TIME";
}

int oa_sat_cable_enable_network_type(int selection)
{
    return selection != 0;
}

int oa_sat_cable_result_action(int result, int from_param,
                               int changed_possible, int dual_now,
                               int vt8c_nonzero)
{
    if (result == 0) {
        if (changed_possible && dual_now)
            return OA_SATCABLE_ACT_NAVMSG_3C;
        return vt8c_nonzero ? OA_SATCABLE_ACT_NAVMSG_10
                            : OA_SATCABLE_ACT_NAVMSG_2;
    }
    if (result == 0x29a && from_param)
        return OA_SATCABLE_ACT_PARENT_REPLAY;
    return OA_SATCABLE_ACT_NONE;
}

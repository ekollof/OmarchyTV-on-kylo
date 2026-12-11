/* Antenna tune-apply model; see antenna_tune.h. */
#include "openaurora/antenna_tune.h"

#include <string.h>

void oa_ant_tune_plan_build(int antenna_type, int satellite_valid,
                            int fransat_profile_active,
                            oa_ant_tune_plan *out)
{
    if (!out)
        return;
    memset(out, 0, sizeof *out);
    out->configure_type = antenna_type;
    if (antenna_type != 0 && !satellite_valid) {
        out->valid = 0;
        out->clear_settings = 1;
        return;
    }
    out->valid = 1;
    switch (antenna_type) {
    case 1: /* Unicable */
        out->unicable_call = 1;
        break;
    case 2: /* DiseqcSwitch */
        out->switch_type = 3;
        break;
    default: /* Direct */
        out->switch_type = 0;
        break;
    }
    out->do_tune = !fransat_profile_active;
}

int oa_ant_tune_next_timer(int tune_executed, int tune_ret)
{
    if (!tune_executed)
        return OA_ANT_TIMER_NONE;
    return tune_ret == 0 ? OA_ANT_TIMER_TUNE : OA_ANT_TIMER_SIGNAL;
}

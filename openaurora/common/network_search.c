/* NetworkInstallationMenuDialog catalogue; see header. */
#include "openaurora/network_search.h"

#include <errno.h>

int oa_network_search_flags_default(oa_network_search_flags *out)
{
    if (!out)
        return -EINVAL;
    out->dixons_eng = 0;
    out->sat_flag_a = 1;
    out->sat_flag_b = 1;
    return 0;
}

int oa_network_search_resolve(const oa_network_search_flags *flags,
                              oa_network_search_row *out, unsigned max)
{
    unsigned n = 0;
    if (!flags || !out)
        return -EINVAL;
    if (max == 0)
        return 0;
    out[n].id = 0x56;
    out[n].label = flags->dixons_eng ? "Digital Aerial"
                                      : "SEARCH_TYPE_TERRESTRIAL";
    out[n].is_literal = flags->dixons_eng;
    n++;
    if (n >= max)
        return (int)n;
    out[n].id = 0x59;
    out[n].label = flags->dixons_eng ? "Digital Cable" : "SEARCH_TYPE_CABLE";
    out[n].is_literal = flags->dixons_eng;
    n++;
    if (flags->sat_flag_a && flags->sat_flag_b && n < max) {
        out[n].id = 0x5e;
        out[n].label = "SATELLITE";
        out[n].is_literal = 1;
        n++;
    }
    return (int)n;
}

int oa_network_search_action(int item_id, int satellite_ready,
                             int *search_type)
{
    if (search_type)
        *search_type = -1;
    switch (item_id) {
    case 0x56:
        if (search_type)
            *search_type = 5;
        return OA_NS_ACT_AUTO_SEARCH;
    case 0x59:
        if (search_type)
            *search_type = 6;
        return OA_NS_ACT_AUTO_SEARCH;
    case 0x5e:
        return satellite_ready ? OA_NS_ACT_SAT_MANUAL
                               : OA_NS_ACT_SAT_WARNING;
    default:
        return OA_NS_ACT_NONE;
    }
}

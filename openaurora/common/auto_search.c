/* AutoInstallationMenuDialog catalogue; see auto_search.h. */
#include "openaurora/auto_search.h"

#include <errno.h>

static int push(oa_auto_search_row *out, unsigned max, unsigned *n,
                int id, const char *label, int is_literal)
{
    if (*n >= max)
        return 0;
    out[*n].id = id;
    out[*n].label = label;
    out[*n].is_literal = is_literal;
    (*n)++;
    return 1;
}

int oa_auto_search_flags_default(oa_auto_search_flags *out)
{
    if (!out)
        return -EINVAL;
    out->f_cable = 1;
    out->f_satellite = 1;
    out->f_analogue = 1;
    out->dixons_eng = 0;
    out->country = 0;
    out->upc_country = 0;
    out->preferred_dvbc = 0;
    return 0;
}

int oa_auto_search_resolve(const oa_auto_search_flags *flags,
                           oa_auto_search_row *out, unsigned max)
{
    unsigned n = 0;
    int reordered;
    if (!flags || !out)
        return -EINVAL;
    reordered = flags->country == 0x1b ||
                (flags->upc_country && flags->preferred_dvbc == 0xc);

    /* Terrestrial/digital item (0x56): vendor label selection —
     * with neither feature flag it is DIGITAL_STR, otherwise the
     * terrestrial lookup (DIXONS-eng literal override applies in
     * both built branches when a flag is set). */
    if (reordered) {
        if (flags->f_cable)
            push(out, max, &n, 0x59,
                 flags->dixons_eng ? "Digital Cable" : "SEARCH_TYPE_CABLE",
                 flags->dixons_eng);
        if (flags->f_analogue)
            push(out, max, &n, 0x57, "ANALOGUE_STR", 0);
    }
    if (!flags->f_cable && !flags->f_satellite)
        push(out, max, &n, 0x56, "DIGITAL_STR", 0);
    else if (flags->dixons_eng)
        push(out, max, &n, 0x56, "Digital Aerial", 1);
    else
        push(out, max, &n, 0x56, "SEARCH_TYPE_TERRESTRIAL", 0);
    if (!reordered) {
        if (flags->f_cable)
            push(out, max, &n, 0x59,
                 flags->dixons_eng ? "Digital Cable" : "SEARCH_TYPE_CABLE",
                 flags->dixons_eng);
        if (flags->f_analogue)
            push(out, max, &n, 0x57, "ANALOGUE_STR", 0);
    }
    if (flags->f_satellite)
        push(out, max, &n, 0x5d, "SATELLITE_SEARCH", 0);
    return (int)n;
}

int oa_auto_search_type_for_id(int item_id, int preferred_dvbc_network,
                               int country, int ziggo_upc_enabled)
{
    switch (item_id) {
    case 0x56:
        return 0;
    case 0x57:
        return 1;
    case 0x58:
        return 2;
    case 0x59:
        return (preferred_dvbc_network == 1 ||
                (country == 0x1b && ziggo_upc_enabled))
                   ? 6
                   : 3;
    case 0x5d:
        return 7;
    default:
        return -1;
    }
}

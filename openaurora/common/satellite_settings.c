/* SatelliteSettingsDialog catalogue; see header. */
#include "openaurora/satellite_settings.h"

#include <errno.h>

static int present(const oa_satellite_settings_flags *f, int slot)
{
    switch (slot) {
    case 2:
        return f->f_11b;
    case 3:
        return f->multi_tuner;
    default:
        return 1;
    }
}

int oa_satellite_settings_flags_default(oa_satellite_settings_flags *out)
{
    if (!out)
        return -EINVAL;
    out->f_11b = 1;
    out->multi_tuner = 1;
    return 0;
}

int oa_satellite_settings_resolve(int slot,
                                  const oa_satellite_settings_flags *flags,
                                  oa_satellite_settings_row *out)
{
    static const oa_satellite_settings_row cat[] = {
        { 0xa7, "SATELLITE_LIST" },
        { 0xa8, "ANTENNA_INSTALLATION" },
        { 0xaa, "SATCODX" },
        { 0xa9, "SATELLITE_TUNER_CONFIGURATION" },
    };
    if (!flags || !out || slot < 0 || slot >= OA_SATELLITE_SLOTS)
        return -EINVAL;
    if (!present(flags, slot))
        return -ENOENT;
    *out = cat[slot];
    return 0;
}

int oa_satellite_settings_visible_count(
    const oa_satellite_settings_flags *flags)
{
    int n = 0;
    if (!flags)
        return -EINVAL;
    for (int slot = 0; slot < OA_SATELLITE_SLOTS; slot++)
        if (present(flags, slot))
            n++;
    return n;
}

int oa_satellite_settings_visible_slot(
    const oa_satellite_settings_flags *flags, unsigned visible_index)
{
    if (!flags)
        return -1;
    for (int slot = 0; slot < OA_SATELLITE_SLOTS; slot++) {
        if (!present(flags, slot))
            continue;
        if (visible_index == 0)
            return slot;
        visible_index--;
    }
    return -1;
}

int oa_satellite_settings_action(int item_id, int satellite_ready)
{
    switch (item_id) {
    case 0xa7:
        return OA_SAT_ACT_NAVMSG_3B;
    case 0xa8:
        return satellite_ready ? OA_SAT_ACT_NAVMSG_3C
                               : OA_SAT_ACT_ANTENNA_INLINE;
    case 0xa9:
        return OA_SAT_ACT_NAVMSG_3E;
    case 0xaa:
        return OA_SAT_ACT_NAVMSG_3F;
    default:
        return OA_SAT_ACT_NONE;
    }
}

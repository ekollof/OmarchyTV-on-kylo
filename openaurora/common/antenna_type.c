/* InstallationAntennaTypeDialog catalogue; see antenna_type.h. */
#include "openaurora/antenna_type.h"

#include <errno.h>

int oa_antenna_type_flags_default(oa_antenna_type_flags *out)
{
    if (!out)
        return -EINVAL;
    out->unicable_available = 1;
    out->version_available = 1;
    out->current_type = 0;
    out->current_version = 0;
    return 0;
}

static int clamp_value(int v, int count)
{
    if (v < 0)
        return 0;
    if (v >= count)
        return count - 1;
    return v;
}

int oa_antenna_type_resolve(int slot, const oa_antenna_type_flags *flags,
                            oa_antenna_type_row *out)
{
    if (!flags || !out || slot < 0 || slot >= OA_ANTENNA_SLOTS)
        return -EINVAL;
    if (slot == 1 && !flags->version_available)
        return -ENOENT;
    if (slot == 0) {
        int idx = 0;
        out->id = 0;
        out->label = "ANTENNA_TYPE";
        out->values[idx] = "ANTENNA_TYPE_DIRECT";
        out->value_ids[idx++] = 0;
        if (flags->unicable_available) {
            out->values[idx] = "ANTENNA_TYPE_UNICABLE";
            out->value_ids[idx++] = 1;
        }
        out->values[idx] = "ANTENNA_TYPE_DISEQC_SWITCH";
        out->value_ids[idx++] = 2;
        out->value_count = idx;
        out->current = clamp_value(flags->current_type, out->value_count);
        /* current_type is a value id; map to index when present. */
        for (int i = 0; i < idx; i++)
            if (out->value_ids[i] == flags->current_type)
                out->current = i;
    } else {
        out->id = 1;
        out->label = "VERSION";
        out->values[0] = "DISEQC_VERSION_1_0";
        out->values[1] = "DISEQC_VERSION_1_1";
        out->value_ids[0] = 0;
        out->value_ids[1] = 1;
        out->value_count = 2;
        out->current = clamp_value(flags->current_version, 2);
    }
    return 0;
}

int oa_antenna_type_visible_count(const oa_antenna_type_flags *flags)
{
    if (!flags)
        return -EINVAL;
    return flags->version_available ? 2 : 1;
}

int oa_antenna_type_dialog_for(int antenna_type)
{
    switch (antenna_type) {
    case 0:
        return OA_ANTENNA_DIALOG_DIRECT;
    case 1:
        return OA_ANTENNA_DIALOG_UNICABLE;
    case 2:
        return OA_ANTENNA_DIALOG_DISEQC;
    default:
        return OA_ANTENNA_DIALOG_AUTOSEARCH;
    }
}

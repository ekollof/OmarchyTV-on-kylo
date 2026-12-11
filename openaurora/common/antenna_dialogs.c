/* Antenna settings dialogs structure; see antenna_dialogs.h. */
#include "openaurora/antenna_dialogs.h"

#include <errno.h>
#include <stdio.h>
#include <string.h>

int oa_ant_direct_offer_all(unsigned tuner_index)
{
    /* Vendor: index < 0x12 and bit set in mask 0x2b022. */
    if (tuner_index >= 0x12u)
        return 0;
    return (0x2b022u >> (tuner_index & 0xffu)) & 1u;
}

int oa_ant_diseqc_offer_all(unsigned tuner_index)
{
    if (tuner_index >= 0x16u)
        return 0;
    return (0x2ab022u >> (tuner_index & 0xffu)) & 1u;
}

int oa_ant_save_branch(unsigned installation_type)
{
    if (installation_type < 0x13u &&
        !((0x66002u >> (installation_type & 0xffu)) & 1u)) {
        if (installation_type == 0xf || installation_type == 0x10)
            return OA_ANT_SAVE_KEY_211;
        return OA_ANT_SAVE_MAIN;
    }
    return OA_ANT_SAVE_KEY_212;
}

void oa_ant_diseqc_port_label(const char *base, int port_index, char *out,
                              size_t len)
{
    if (!out || len == 0)
        return;
    snprintf(out, len, "%s%d)", base ? base : "", port_index + 1);
}

int oa_ant_unicable_offer_all(unsigned tuner_index)
{
    if (tuner_index >= 0x16u)
        return 0;
    return (0x22b022u >> (tuner_index & 0xffu)) & 1u;
}

int oa_ant_unicable_case5_offer_all(unsigned tuner_index)
{
    if (tuner_index >= 0x12u)
        return 0;
    return (0x2b022u >> (tuner_index & 0xffu)) & 1u;
}

int oa_ant_unicable_fetch_current(unsigned tuner_index)
{
    unsigned shifted;
    if (tuner_index < 2u)
        return 0;
    shifted = tuner_index - 2u;
    if (shifted >= 0x14u)
        return 0;
    return (0x95409u >> shifted) & 1u;
}

int oa_ant_unicable_in_s(unsigned tuner_index)
{
    return tuner_index == 1u || tuner_index == 13u ||
           tuner_index == 15u || tuner_index == 17u;
}

int oa_ant_unicable_resolve(int slot, int multi_tuner, int dual_cable,
                            unsigned tuner_index, oa_unicable_slot *out)
{
    static const oa_unicable_slot base[] = {
        { 0, "STANDARD", 2, OA_UNI_VALUES_VERSION12 },
        { 1, "SATELLITE_POSITION_1", 2, 0 },
        { 2, "SATELLITE_POSITION_2", 2, 0 },
        { 3, "USER_BAND", 2, 0 },
        { 4, "BAND_FREQ", 13, OA_UNI_VALUES_NONE },
        { 5, "USER_BAND (2)", 2, 0 },
        { 6, "BAND_FREQ (2)", 13, OA_UNI_VALUES_NONE },
    };
    if (!out || slot < 0 || slot > 6)
        return -EINVAL;
    if ((slot == 5 || slot == 6) && !(multi_tuner && dual_cable))
        return -ENOENT;
    *out = base[slot];
    switch (slot) {
    case 1:
    case 2:
        out->values_kind = oa_ant_unicable_offer_all(tuner_index)
                               ? OA_UNI_VALUES_MULTI_SATS
                               : OA_UNI_VALUES_SINGLE;
        break;
    case 3:
        out->values_kind = oa_ant_unicable_offer_all(tuner_index)
                               ? OA_UNI_VALUES_BANDS
                               : OA_UNI_VALUES_SINGLE;
        break;
    case 5:
        out->values_kind = oa_ant_unicable_case5_offer_all(tuner_index)
                               ? OA_UNI_VALUES_BANDS
                               : OA_UNI_VALUES_SINGLE;
        break;
    default:
        break;
    }
    return 0;
}

const char *oa_ant_unicable_slot_label(int slot)
{
    switch (slot) {
    case 1:
        return "SATELLITE_POSITION_1";
    case 2:
        return "SATELLITE_POSITION_2";
    case 3:
        return "USER_BAND";
    case 4:
        return "BAND_FREQ";
    case 6:
        return "STANDARD";
    default:
        return "";
    }
}

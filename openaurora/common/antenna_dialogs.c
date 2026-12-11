/* Antenna settings dialogs structure; see antenna_dialogs.h. */
#include "openaurora/antenna_dialogs.h"

#include <errno.h>
#include <stdio.h>
#include <stdlib.h>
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

int oa_ant_init_dispatch(int antenna_type_word)
{
    switch (antenna_type_word) {
    case 0:
        return OA_ANT_INIT_DIRECT;
    case 1:
        return OA_ANT_INIT_UNICABLE;
    case 2:
        return OA_ANT_INIT_DISEQC;
    default:
        return OA_ANT_INIT_NONE;
    }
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

int oa_ant_unicable_default_freq(int band)
{
    static const int table[32] = {
        1210, 1420, 1680, 2040, 985,  1050, 1115, 1275, 1340, 1485, 1550,
        1615, 1745, 1810, 1875, 1940, 1530, 1566, 1602, 1638, 1716, 1752,
        1788, 1824, 1860, 1896, 1932, 1968, 2004, 2076, 2112, 2148,
    };
    if (band < 1 || band > 32)
        return 0;
    return table[band - 1];
}

int oa_ant_unicable_apply(oa_unicable_state *st, int slot, int value,
                          unsigned tuner_index, int sat_count)
{
    if (!st)
        return -1;
    switch (slot) {
    case 0:
        st->standard = value != 0;
        break;
    case 1:
        if (value != st->pos1) {
            st->pos1 = value;
            if (value == sat_count && value != st->pos2) {
                st->current_sat = st->pos2;
                st->pos_sel = 2;
            } else {
                st->current_sat = value;
                st->pos_sel = 1;
            }
        }
        break;
    case 2:
        if (value != st->pos2) {
            st->pos2 = value;
            if (value == sat_count && value != st->pos1) {
                st->current_sat = st->pos1;
                st->pos_sel = 1;
            } else {
                st->current_sat = value;
                st->pos_sel = 2;
            }
        }
        break;
    case 3: {
        int band = value;
        if (!st->standard && band > 8)
            band = band == 32 ? 8 : 1;
        st->band1 = band;
        if (!st->freq1_dirty && oa_ant_unicable_offer_all(tuner_index)) {
            int f = oa_ant_unicable_default_freq(band);
            if (f > 0)
                st->freq1 = f;
        }
        break;
    }
    case 4:
        if (value != st->freq1 && oa_ant_unicable_offer_all(tuner_index)) {
            st->freq1 = value;
            st->freq1_dirty = 1;
        }
        break;
    case 5:
        if (!st->standard && value > 8)
            value = value == 32 ? 8 : 1;
        st->band2 = value;
        break;
    case 6:
        if (value != st->freq2 && oa_ant_unicable_offer_all(tuner_index))
            st->freq2 = value;
        break;
    default:
        return -1;
    }
    return 0;
}

int oa_ant_numeric_parse(const char *text, int hex_mode)
{
    long acc = 0;
    long weight = 1;
    int i;
    if (!text)
        return 0;
    if (hex_mode == 7)
        return (int)strtol(text, NULL, 16);
    for (i = (int)strlen(text) - 1; i >= 0; i--) {
        const char *hit = strchr("0123456789", text[i]);
        if (hit) {
            acc += (long)(hit - "0123456789") * weight;
            weight *= 10;
        }
    }
    return (int)acc;
}

int oa_ant_numeric_clamp(int value, int minv, int maxv)
{
    if (maxv >= 0 && value > maxv)
        value = maxv;
    if (minv >= 0 && value < minv)
        value = minv;
    return value;
}

void oa_ant_numeric_format(int value, int max_chars, int hex_mode,
                           int zero_pad, char *out, size_t len)
{
    char num[32];
    if (!out || len == 0)
        return;
    if (hex_mode == 7)
        snprintf(num, sizeof num, "%X", (unsigned)value);
    else
        snprintf(num, sizeof num, "%d", value);
    if (zero_pad && max_chars > 0) {
        size_t nl = strlen(num);
        if (nl < (size_t)max_chars && value >= 0) {
            char padded[40];
            size_t pad = (size_t)max_chars - nl;
            if (pad >= sizeof padded)
                pad = sizeof padded - 1;
            memset(padded, '0', pad);
            memcpy(padded + pad, num, nl + 1);
            snprintf(out, len, "%s", padded);
            return;
        }
    }
    snprintf(out, len, "%s", num);
    (void)max_chars;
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

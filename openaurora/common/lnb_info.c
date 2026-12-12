/* NovoLNBInfo defaults; see lnb_info.h. */
#include "openaurora/lnb_info.h"

#include <string.h>

void oa_lnb_apply_defaults(int band_type, oa_lnb_info *out)
{
    uint32_t u38 = 0;
    if (!out)
        return;
    memset(out, 0, sizeof *out);
    out->w[0x24 / 4] = 0xffffffffu;
    out->w[0x3c / 4] = 0xffffffffu;
    out->w[0x28 / 4] = 1;
    out->w[0x40 / 4] = 0;
    out->w[0x2c / 4] = 1;
    if (band_type == 1) {
        out->w[0x1c / 4] = 0x2968;
        u38 = 0x254e;
        out->w[0x30 / 4] = 0x2616;
    } else if (band_type == 0) {
        out->w[0x1c / 4] = 0;
        out->w[0x30 / 4] = 0x141e;
        out->w[0x38 / 4] = 0;
    } else {
        out->w[0x1c / 4] = 0;
        out->w[0x30 / 4] = band_type == 2 ? 0x52d0 : 0;
    }
    if (band_type != 0)
        out->w[0x38 / 4] = u38;
    out->w[0x4c / 4] = 2;
    out->w[0x04 / 4] = (uint32_t)band_type;
    out->w[0x08 / 4] = 1;
}

const char *oa_lnb_column_name(int index)
{
    static const char *const names[OA_LNB_COLUMNS] = {
        "m_band_type",                "m_diseqc_motor_position",
        "m_diseqc_motor_type",        "m_diseqc_repeat_count",
        "m_diseqc_switch_type",       "m_diseqc_version",
        "m_high_frequency",           "m_high_frequency_highband",
        "m_id",                       "m_lnb_type",
        "m_lnb_voltage",              "m_low_frequency",
        "m_low_frequency_highband",   "m_medium_frequency",
        "m_satellite_id",             "m_satellite_position",
        "m_second_user_band",         "m_second_user_band_frequency",
        "m_tone_22kHz_mode",          "m_tuner_type",
        "m_unicable_standart",        "m_user_band",
        "m_user_band_frequency",
    };
    if (index < 0 || index >= OA_LNB_COLUMNS)
        return "";
    return names[index];
}

int oa_lnb_column_offset(int index)
{
    if (index < 0 || index >= OA_LNB_COLUMNS)
        return -1;
    return 4 * (index + 1);
}

ssize_t oa_lnb_find_index(const oa_lnb_info *rows, size_t count, int32_t id)
{
    size_t i;
    if (!rows && count)
        return -1;
    for (i = 0; i < count; i++) {
        if ((int32_t)rows[i].w[0x24 / 4] == id)
            return (ssize_t)i;
    }
    return -1;
}

int oa_lnb_get_with_id(const oa_lnb_info *rows, size_t count, int32_t id,
                       oa_lnb_info *out)
{
    ssize_t index;
    if (!out)
        return OA_LNB_ERR_NOT_FOUND;
    index = oa_lnb_find_index(rows, count, id);
    if (index < 0)
        return OA_LNB_ERR_NOT_FOUND;
    *out = rows[index];
    return OA_LNB_ERR_OK;
}

size_t oa_lnb_count_with_satellite_id(const oa_lnb_info *rows,
                                      size_t count, int32_t satellite_id)
{
    size_t i, matched = 0;
    if (!rows)
        return 0;
    for (i = 0; i < count; i++) {
        if ((int32_t)rows[i].w[0x3c / 4] == satellite_id)
            matched++;
    }
    return matched;
}

size_t oa_lnb_collect_with_satellite_id(const oa_lnb_info *rows,
                                        size_t count, int32_t satellite_id,
                                        size_t *indexes, size_t cap)
{
    size_t i, matched = 0;
    if (!rows)
        return 0;
    for (i = 0; i < count; i++) {
        if ((int32_t)rows[i].w[0x3c / 4] == satellite_id) {
            if (indexes && matched < cap)
                indexes[matched] = i;
            matched++;
        }
    }
    return matched;
}

int oa_lnb_get_tuner_type(const oa_lnb_info *rows, size_t count, int32_t id,
                          uint32_t *out_tuner_type)
{
    oa_lnb_info lnb;
    if (!out_tuner_type)
        return OA_LNB_ERR_NOT_FOUND;
    oa_lnb_apply_defaults(1, &lnb);
    if (oa_lnb_get_with_id(rows, count, id, &lnb) != OA_LNB_ERR_OK)
        return OA_LNB_ERR_NOT_FOUND;
    *out_tuner_type = oa_lnb_word(&lnb, 0x50);
    return OA_LNB_ERR_OK;
}

int oa_lnb_get_with_satellite_index(const oa_lnb_info *rows, size_t count,
                                    const int32_t *satellite_ids,
                                    size_t satellite_count, size_t index,
                                    oa_lnb_info *out)
{
    int32_t lnb_id = -1;
    if (!out)
        return OA_LNB_ERR_NOT_FOUND;
    if (satellite_ids && index < satellite_count) {
        size_t indexes[1];
        if (oa_lnb_collect_with_satellite_id(rows, count,
                                             satellite_ids[index],
                                             indexes, 1) > 0)
            lnb_id = (int32_t)rows[indexes[0]].w[0x24 / 4];
    }
    return oa_lnb_get_with_id(rows, count, lnb_id, out);
}

int oa_lnb_band_for_frequency(int32_t frequency)
{
    uint32_t f = (uint32_t)frequency;
    if (f - 10700u < 2051u)
        return 1;
    if (f - 19700u < 501u)
        return 2;
    if (f - 3400u < 801u)
        return 0;
    return 3;
}

void oa_lnb_apply_defaults_for_satellite(const oa_satellite_info *sat,
                                         const oa_transponder_info *tx_rows,
                                         size_t tx_count,
                                         oa_lnb_info *out)
{
    oa_transponder_info tx;
    int32_t reference = -1;
    int32_t frequency = 0;
    if (!out)
        return;
    oa_transponder_apply_defaults(&tx);
    if (sat)
        reference = (int32_t)sat->w[OA_SAT_OFF_REFERENCE / 4];
    if (oa_transponder_get_with_id(tx_rows, tx_count, reference, &tx) ==
        OA_TX_ERR_OK)
        frequency = (int32_t)tx.w[OA_TX_OFF_FREQUENCY / 4];
    oa_lnb_apply_defaults(oa_lnb_band_for_frequency(frequency), out);
}

uint32_t oa_lnb_word(const oa_lnb_info *lnb, unsigned byte_offset)
{
    if (!lnb || byte_offset % 4u != 0 || byte_offset / 4u >= OA_LNB_WORDS)
        return 0;
    return lnb->w[byte_offset / 4u];
}

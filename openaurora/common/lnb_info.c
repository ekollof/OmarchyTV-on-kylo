/* NovoLNBInfo defaults; see lnb_info.h. */
#include "openaurora/lnb_info.h"

#include <math.h>
#include <stdlib.h>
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

int oa_lnb_orbital_is_valid_index(int32_t index, size_t satellite_count)
{
    return index != -1 && index != (int32_t)satellite_count;
}

int oa_lnb_orbital_contains(const oa_lnb_orbital_list *list, int32_t lnb_id,
                             int32_t orbital)
{
    size_t i;
    if (!list)
        return 0;
    for (i = 0; i < list->count; i++) {
        if (list->rows[i].lnb_id == lnb_id &&
            list->rows[i].orbital == orbital)
            return 1;
    }
    return 0;
}

int oa_lnb_orbital_add(oa_lnb_orbital_list *list, int32_t lnb_id,
                        int32_t orbital)
{
    if (!list || oa_lnb_orbital_contains(list, lnb_id, orbital))
        return 0;
    if (list->count == list->capacity) {
        size_t capacity = list->capacity ? list->capacity * 2 : 8;
        oa_lnb_orbital_entry *rows;
        if (capacity < list->capacity ||
            capacity > SIZE_MAX / sizeof *list->rows)
            return 0;
        rows = realloc(list->rows, capacity * sizeof *rows);
        if (!rows)
            return 0;
        list->rows = rows;
        list->capacity = capacity;
    }
    list->rows[list->count].lnb_id = lnb_id;
    list->rows[list->count].orbital = orbital;
    list->count++;
    return 1;
}

void oa_lnb_orbital_clear(oa_lnb_orbital_list *list)
{
    if (list)
        list->count = 0;
}

void oa_lnb_orbital_list_free(oa_lnb_orbital_list *list)
{
    if (!list)
        return;
    free(list->rows);
    memset(list, 0, sizeof *list);
}

int oa_lnb_orbital_set_from_index(oa_lnb_orbital_list *list,
                                  const oa_satellite_info *sat_rows,
                                  size_t sat_count,
                                  const oa_lnb_info *lnb_rows,
                                  size_t lnb_count, int32_t index)
{
    int32_t satellite_id = -1;
    int32_t orbital = 0;
    int32_t lnb_id = -1;
    size_t indexes[1];

    if (!list || !oa_lnb_orbital_is_valid_index(index, sat_count))
        return 0;
    if (sat_rows && index >= 0 && (size_t)index < sat_count) {
        satellite_id =
            (int32_t)sat_rows[index].w[OA_SAT_OFF_ID / 4];
        orbital = (int32_t)sat_rows[index].w[OA_SAT_OFF_ORBITAL / 4];
    }
    if (oa_lnb_collect_with_satellite_id(lnb_rows, lnb_count, satellite_id,
                                        indexes, 1) > 0)
        lnb_id = (int32_t)lnb_rows[indexes[0]].w[0x24 / 4];
    return oa_lnb_orbital_add(list, lnb_id, orbital);
}

int32_t oa_lnb_lookup_for_satellite(const oa_satellite_info *sat_rows,
                                    size_t sat_count,
                                    const oa_lnb_info *lnb_rows,
                                    size_t lnb_count, int32_t orbital,
                                    int32_t polarisation, int32_t frequency,
                                    int32_t symbol_rate,
                                    oa_lnb_lookup_check_fn check,
                                    oa_lnb_lookup_action_fn action,
                                    void *ud,
                                    oa_transponder_info *out_tx)
{
    size_t i;
    if (!sat_rows)
        return -1;
    for (i = 0; i < sat_count; i++) {
        oa_transponder_info tx;
        int32_t lnb_id = -1;
        size_t indexes[1];
        if ((int32_t)sat_rows[i].w[OA_SAT_OFF_ORBITAL / 4] != orbital)
            continue;
        if (oa_lnb_collect_with_satellite_id(
                lnb_rows, lnb_count,
                (int32_t)sat_rows[i].w[OA_SAT_OFF_ID / 4], indexes, 1) > 0)
            lnb_id = (int32_t)lnb_rows[indexes[0]].w[0x24 / 4];
        oa_transponder_apply_defaults(&tx);
        tx.w[OA_TX_OFF_ID / 4] = 0xffffffffu;
        tx.w[OA_TX_OFF_SATELLITE_ID / 4] = (uint32_t)i;
        tx.w[OA_TX_OFF_FREQUENCY / 4] = (uint32_t)(frequency / 1000);
        tx.w[OA_TX_OFF_POLARISATION / 4] = (uint32_t)polarisation;
        tx.w[OA_TX_OFF_SYMBOL_RATE / 4] = (uint32_t)symbol_rate;
        if (out_tx)
            *out_tx = tx;
        if ((!check || check(ud, &tx) == 0) && action)
            action(ud, &tx);
        if (lnb_id != -1)
            return lnb_id;
    }
    return -1;
}

int32_t oa_lnb_lookup_for_satellite_ca(const oa_satellite_info *sat_rows,
                                       size_t sat_count,
                                       const oa_lnb_info *lnb_rows,
                                       size_t lnb_count, int32_t orbital,
                                       int32_t polarisation,
                                       int32_t frequency,
                                       int32_t symbol_rate,
                                       oa_lnb_lookup_check_fn check,
                                       oa_lnb_lookup_action_fn action,
                                       uint32_t caller_id,
                                       oa_lnb_ca_available_fn available,
                                       oa_lnb_ca_return_fn return_id,
                                       void *ud,
                                       oa_transponder_info *out_tx)
{
    int32_t candidate = oa_lnb_lookup_for_satellite(
        sat_rows, sat_count, lnb_rows, lnb_count, orbital, polarisation,
        frequency, symbol_rate, check, action, ud, out_tx);
    if (available && available(ud) != 0 && return_id)
        return_id(ud, caller_id, candidate);
    return candidate;
}

static float float_from_bits(uint32_t bits)
{
    float value;
    memcpy(&value, &bits, sizeof value);
    return value;
}

int oa_usals_calculate(int32_t site_longitude10, int32_t latitude10,
                       int32_t satellite_longitude10, int32_t *out)
{
    const float deg2rad_f = float_from_bits(0x3c8efa35u);
    const float earth_r2 = float_from_bits(0x4c1b2d79u);
    const float earth_r = float_from_bits(0x45c75000u);
    const float geo_r = float_from_bits(0x4724b433u);
    const float geo_r2x2 = float_from_bits(0x4f53eec0u);
    const float rad2deg = float_from_bits(0x42652ee0u);
    const double deg2rad_d = 0.01745329238474369;
    float f11, f12, f13, f7, f8, f9, sd;
    double d;
    int32_t angle;

    if (!out)
        return 0;
    {
        int64_t a3 = satellite_longitude10;
        int64_t a1 = site_longitude10;
        int64_t a2 = latitude10;
        if (a3 < 0)
            a3 = -a3;
        if (a1 < 0)
            a1 = -a1;
        if (a2 < 0)
            a2 = -a2;
        if (!(a3 < 0x709 && a1 < 0x709 && a2 < 0x385))
            return 0;
    }
    f11 = fabsf((float)satellite_longitude10 / 10.0f -
                (float)site_longitude10 / 10.0f);
    if (180.0f < f11)
        f11 = -(360.0f - f11);
    if (!(fabsf(f11) <= 65.0f))
        return 0;

    f12 = (float)latitude10;
    f11 = f11 * deg2rad_f;
    d = sin((double)(f12 / 10.0f) * deg2rad_d);
    sd = (float)d;
    f13 = sd * earth_r * sd * earth_r;
    f7 = sqrtf(earth_r2 - f13);
    d = sin((double)f11);
    sd = (float)d;
    f8 = sqrtf(f13 + sd * f7 * sd * f7);
    f9 = sqrtf(earth_r2 - f8 * f8);
    f9 = geo_r - f9;
    f9 = sqrtf(f8 * f8 + f9 * f9);
    f12 = geo_r - f7;
    f12 = sqrtf(f13 + f12 * f12);
    f11 = cosf(f11);
    f11 = sqrtf(geo_r2x2 - f11 * geo_r2x2);
    f9 = acosf(((f12 * f12 + f9 * f9) - f11 * f11) / ((f9 + f9) * f12));
    if (!(f9 * rad2deg <= 65.0f))
        return 0;
    angle = (int32_t)(f9 * rad2deg * 10.0f + 0.5f);
    if (satellite_longitude10 < site_longitude10) {
        if (latitude10 < 1)
            angle = -angle;
    } else if (satellite_longitude10 <= site_longitude10 ||
               latitude10 > -1) {
        angle = -angle;
    }
    if (satellite_longitude10 < 900) {
        if (satellite_longitude10 < -899 && site_longitude10 > 899)
            angle = -angle;
    } else if (site_longitude10 < -899) {
        angle = -angle;
    }
    *out = angle;
    return 1;
}

uint32_t oa_lnb_word(const oa_lnb_info *lnb, unsigned byte_offset)
{
    if (!lnb || byte_offset % 4u != 0 || byte_offset / 4u >= OA_LNB_WORDS)
        return 0;
    return lnb->w[byte_offset / 4u];
}

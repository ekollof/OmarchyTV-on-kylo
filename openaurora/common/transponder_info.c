/* NovoTransponderInfo defaults/accessors; see transponder_info.h. */
#include "openaurora/transponder_info.h"

#include <string.h>

void oa_transponder_apply_defaults(oa_transponder_info *out)
{
    if (!out)
        return;
    memset(out, 0, sizeof *out);
    out->w[OA_TX_OFF_ID / 4] = 0xffffffffu;
    out->w[OA_TX_OFF_SATELLITE_ID / 4] = 0xffffffffu;
}

ssize_t oa_transponder_find_index(const oa_transponder_info *rows,
                                  size_t count, int32_t id)
{
    size_t i;
    if (!rows && count)
        return -1;
    for (i = 0; i < count; i++) {
        if ((int32_t)rows[i].w[OA_TX_OFF_ID / 4] == id)
            return (ssize_t)i;
    }
    return -1;
}

const char *oa_transponder_column_name(int index)
{
    static const char *const names[OA_TX_COLUMNS] = {
        "m_frequency",
        "m_id",
        "m_polarisation",
        "m_satellite_id",
        "m_symbol_rate",
    };
    if (index < 0 || index >= OA_TX_COLUMNS)
        return "";
    return names[index];
}

int oa_transponder_column_info_offset(int index)
{
    static const int offsets[OA_TX_COLUMNS] = {
        (int)OA_TX_OFF_FREQUENCY,
        (int)OA_TX_OFF_ID,
        (int)OA_TX_OFF_POLARISATION,
        (int)OA_TX_OFF_SATELLITE_ID,
        (int)OA_TX_OFF_SYMBOL_RATE,
    };
    if (index < 0 || index >= OA_TX_COLUMNS)
        return -1;
    return offsets[index];
}

int oa_transponder_already_exists(const oa_transponder_info *rows,
                                  size_t count,
                                  const oa_transponder_info *probe,
                                  int32_t *out_id)
{
    size_t i;
    if (!rows || !probe)
        return 0;
    for (i = 0; i < count; i++) {
        if (rows[i].w[1] == probe->w[1] && rows[i].w[2] == probe->w[2] &&
            rows[i].w[3] == probe->w[3] && rows[i].w[4] == probe->w[4]) {
            if (out_id)
                *out_id = (int32_t)rows[i].w[OA_TX_OFF_ID / 4];
            return 1;
        }
    }
    return 0;
}

ssize_t oa_transponder_oad_get_with_satellite_id(
    const oa_transponder_info *rows, size_t count, int32_t satellite_id,
    oa_transponder_info *out)
{
    size_t i;
    if (!rows || !out)
        return -1;
    for (i = 0; i < count; i++) {
        if ((int32_t)rows[i].w[OA_TX_OFF_SATELLITE_ID / 4] == satellite_id) {
            *out = rows[i];
            return (ssize_t)i;
        }
    }
    return -1;
}

size_t oa_transponder_count_with_satellite_id(
    const oa_transponder_info *rows, size_t count, int32_t satellite_id)
{
    size_t i, matched = 0;
    if (!rows)
        return 0;
    for (i = 0; i < count; i++) {
        if ((int32_t)rows[i].w[OA_TX_OFF_SATELLITE_ID / 4] == satellite_id)
            matched++;
    }
    return matched;
}

size_t oa_transponder_collect_with_satellite_id(
    const oa_transponder_info *rows, size_t count, int32_t satellite_id,
    size_t *indexes, size_t cap)
{
    size_t i, matched = 0;
    if (!rows)
        return 0;
    for (i = 0; i < count; i++) {
        if ((int32_t)rows[i].w[OA_TX_OFF_SATELLITE_ID / 4] == satellite_id) {
            if (indexes && matched < cap)
                indexes[matched] = i;
            matched++;
        }
    }
    return matched;
}

int oa_transponder_get_with_id(const oa_transponder_info *rows,
                               size_t count, int32_t id,
                               oa_transponder_info *out)
{
    ssize_t index;
    if (!out)
        return OA_TX_ERR_NOT_FOUND;
    index = oa_transponder_find_index(rows, count, id);
    if (index < 0)
        return OA_TX_ERR_NOT_FOUND;
    *out = rows[index];
    return OA_TX_ERR_OK;
}

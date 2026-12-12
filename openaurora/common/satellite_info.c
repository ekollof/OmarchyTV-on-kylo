/* NovoSatelliteInfo defaults/accessors; see satellite_info.h. */
#include "openaurora/satellite_info.h"

#include <string.h>

_Static_assert(sizeof(oa_satellite_info) == OA_SAT_OBJECT_SIZE,
               "NovoSatelliteInfo object is 0x6c bytes");

void oa_satellite_apply_defaults(oa_satellite_info *out)
{
    if (!out)
        return;
    memset(out, 0, sizeof *out);
    out->w[OA_SAT_OFF_ID / 4] = 0xffffffffu;
    out->w[OA_SAT_OFF_OAD / 4] = 0xffffffffu;
    out->w[OA_SAT_OFF_ORBITAL / 4] = 0;
    out->w[OA_SAT_OFF_REFERENCE / 4] = 0xffffffffu;
}

uint32_t oa_satellite_word(const oa_satellite_info *info,
                           unsigned byte_offset)
{
    if (!info || byte_offset % 4u != 0 ||
        byte_offset / 4u >= OA_SAT_OBJECT_SIZE / 4u)
        return 0;
    return ((const uint32_t *)info)[byte_offset / 4u];
}

const char *oa_satellite_column_name(int index)
{
    static const char *const names[OA_SAT_COLUMNS] = {
        "m_id",
        "m_oad_transponder_id",
        "m_orbital_position",
        "m_reference_transponder_id",
    };
    if (index < 0 || index >= OA_SAT_COLUMNS)
        return "";
    return names[index];
}

int oa_satellite_column_offset(int index)
{
    if (index < 0 || index >= OA_SAT_COLUMNS)
        return -1;
    return (int)OA_SAT_OFF_ID + 4 * index;
}

int oa_satellite_get_at_index(const oa_satellite_info *rows, size_t count,
                              int32_t index, oa_satellite_info *out)
{
    if (!rows || !out || index < 0 || (size_t)index >= count)
        return OA_SAT_ERR_BAD_INDEX;
    *out = rows[index];
    return OA_SAT_ERR_OK;
}

int32_t oa_satellite_id_at(const oa_satellite_info *rows, size_t count,
                           size_t index)
{
    if (!rows || index >= count)
        return -1;
    return (int32_t)rows[index].w[OA_SAT_OFF_ID / 4];
}

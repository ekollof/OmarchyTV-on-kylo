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

int32_t oa_satellite_selected_at(const int32_t *slots, size_t index)
{
    if (!slots || index >= OA_SAT_SELECTED_SLOTS)
        return -1;
    return slots[index];
}

void oa_satellite_selected_set(int32_t *slots, size_t index, int32_t value)
{
    if (!slots || index >= OA_SAT_SELECTED_SLOTS)
        return;
    slots[index] = value;
}

void oa_satellite_selected_adjust_after_remove(int32_t *slots,
                                               int32_t removed_index)
{
    size_t i;
    if (!slots)
        return;
    for (i = 0; i < OA_SAT_SELECTED_SLOTS; i++) {
        if (removed_index < slots[i])
            slots[i]--;
    }
}

void oa_satellite_selected_parse(const unsigned char *blob, size_t len,
                                 int32_t slots[OA_SAT_SELECTED_SLOTS])
{
    size_t i;
    if (!slots)
        return;
    for (i = 0; i < OA_SAT_SELECTED_SLOTS; i++) {
        size_t off = i * 4;
        if (!blob || off + 4 > len) {
            slots[i] = -1;
        } else {
            uint32_t v = (uint32_t)blob[off] |
                         ((uint32_t)blob[off + 1] << 8) |
                         ((uint32_t)blob[off + 2] << 16) |
                         ((uint32_t)blob[off + 3] << 24);
            slots[i] = (int32_t)v;
        }
    }
}

void oa_satellite_selected_serialize(
    const int32_t slots[OA_SAT_SELECTED_SLOTS],
    unsigned char out[OA_SAT_SELECTED_SLOTS * 4])
{
    size_t i;
    if (!slots || !out)
        return;
    for (i = 0; i < OA_SAT_SELECTED_SLOTS; i++) {
        uint32_t v = (uint32_t)slots[i];
        out[i * 4] = (unsigned char)(v & 0xffu);
        out[i * 4 + 1] = (unsigned char)((v >> 8) & 0xffu);
        out[i * 4 + 2] = (unsigned char)((v >> 16) & 0xffu);
        out[i * 4 + 3] = (unsigned char)((v >> 24) & 0xffu);
    }
}

ssize_t oa_satellite_find_index(const oa_satellite_info *rows,
                                size_t count, int32_t id)
{
    size_t i;
    if (!rows && count)
        return -1;
    for (i = 0; i < count; i++) {
        if ((int32_t)rows[i].w[OA_SAT_OFF_ID / 4] == id)
            return (ssize_t)i;
    }
    return -1;
}

int oa_satellite_get_with_id(const oa_satellite_info *rows, size_t count,
                             int32_t id, oa_satellite_info *out)
{
    ssize_t index;
    if (!out)
        return OA_SAT_ERR_NOT_FOUND;
    index = oa_satellite_find_index(rows, count, id);
    if (index < 0)
        return OA_SAT_ERR_NOT_FOUND;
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

static size_t sat_name_length(const oa_satellite_info *row)
{
    size_t n = 0;
    while (n < OA_SAT_NAME_SIZE && row->name[n])
        n++;
    return n;
}

ssize_t oa_satellite_index_for_name(const oa_satellite_info *rows,
                                    size_t count, const char *name)
{
    size_t i;
    if (!rows || !name)
        return -1;
    for (i = 0; i < count; i++) {
        char row_name[OA_SAT_NAME_SIZE + 1];
        size_t len = sat_name_length(&rows[i]);
        memcpy(row_name, rows[i].name, len);
        row_name[len] = '\0';
        if (!strcmp(row_name, name))
            return (ssize_t)i;
    }
    return -1;
}

int oa_satellite_apply_default_preferences(int32_t *slots, int32_t country,
                                           const oa_satellite_info *rows,
                                           size_t count)
{
    const char *name = NULL;
    size_t i;
    if (!slots)
        return 0;
    if (country == 44)
        name = "Turksat (42.0E)";
    else if (country == 9 || country == 29 || country == 42 ||
             country == 11)
        name = "Thor (0.8W)";
    else
        return 0;
    slots[0] = (int32_t)oa_satellite_index_for_name(rows, count, name);
    for (i = 1; i < OA_SAT_SELECTED_SLOTS; i++)
        slots[i] = -1;
    return 1;
}

int oa_satellite_fastscan_default_preferences(int32_t *selected,
                                              int32_t antenna_type,
                                              int32_t country,
                                              const char *language,
                                              const oa_satellite_info *rows,
                                              size_t count)
{
    static const char *const french_names[4] = {
        "Hotbird (13.0E)", "Astra 1 (19.2E)", "Astra 3 (23.5E)",
        "Astra 2 (28.2E)",
    };
    static const char *const in_set_names[4] = {
        "Astra 1 (19.2E)", "Astra 3 (23.5E)", "Eutelsat 9B (9.0E)",
        "Hotbird (13.0E)",
    };
    static const char *const other_names[4] = {
        "Astra 1 (19.2E)", "Astra 3 (23.5E)", "Astra 2 (28.2E)",
        "Hotbird (13.0E)",
    };
    const char *const *names;
    size_t i;

    if (!selected)
        return 0;
    if (antenna_type == 0) {
        selected[0] = (int32_t)oa_satellite_index_for_name(
            rows, count, "Astra 3 (23.5E)");
        return 1;
    }
    if (country == 5 && language &&
        (!strcmp(language, "fre") || !strcmp(language, "fra")))
        names = french_names;
    else if (country == 8 || country == 0x27 || country == 0xd)
        names = in_set_names;
    else
        names = other_names;
    for (i = 0; i < 4; i++)
        selected[i] = (int32_t)oa_satellite_index_for_name(rows, count,
                                                           names[i]);
    return 4;
}

int oa_satellite_fast_turn_on(int service_list_empty,
                              int current_service_type,
                              int userdata_flag48)
{
    if (service_list_empty)
        return 0;
    if (current_service_type == 2)
        return 1;
    return userdata_flag48 != 0;
}

int oa_satellite_exists_with_name(const oa_satellite_info *rows,
                                  size_t count, const char *name,
                                  int32_t *out_id)
{
    size_t i;
    if (!rows || !name)
        return 0;
    for (i = 0; i < count; i++) {
        char row_name[OA_SAT_NAME_SIZE + 1];
        size_t len = sat_name_length(&rows[i]);
        memcpy(row_name, rows[i].name, len);
        row_name[len] = '\0';
        if (len > 18) {
            if (strstr(row_name, name)) {
                if (out_id)
                    *out_id = (int32_t)rows[i].w[OA_SAT_OFF_ID / 4];
                return 1;
            }
        } else if (strstr(name, row_name)) {
            if (out_id)
                *out_id = (int32_t)rows[i].w[OA_SAT_OFF_ID / 4];
            return 1;
        }
    }
    return 0;
}

int32_t oa_satellite_id_from_name(const oa_satellite_info *rows,
                                  size_t count, const char *name)
{
    size_t i;
    if (!rows || !name)
        return -1;
    for (i = 0; i < count; i++) {
        char row_name[OA_SAT_NAME_SIZE + 1];
        size_t len = sat_name_length(&rows[i]);
        memcpy(row_name, rows[i].name, len);
        row_name[len] = '\0';
        if (!strcmp(row_name, name))
            return (int32_t)rows[i].w[OA_SAT_OFF_ID / 4];
    }
    return -1;
}

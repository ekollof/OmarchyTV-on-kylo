/* NovoSatelliteLnbConfiguration defaults + setters;
 * see satellite_lnb_config.h. */
#include "openaurora/satellite_lnb_config.h"

#include <stdint.h>
#include <stdlib.h>
#include <string.h>

void oa_satellite_lnb_config_apply_defaults(oa_satellite_lnb_config *out)
{
    if (!out)
        return;
    memset(out, 0, sizeof *out);
    out->w[9] = 1; /* +0x24 */
}

static int append_config(oa_satellite_lnb_config_list *list,
                         const oa_satellite_lnb_config *row)
{
    if (!list || !row)
        return 0;
    if (list->count == list->capacity) {
        size_t capacity = list->capacity ? list->capacity * 2 : 8;
        oa_satellite_lnb_config *rows;
        if (capacity < list->capacity ||
            capacity > SIZE_MAX / sizeof *list->rows)
            return 0;
        rows = realloc(list->rows, capacity * sizeof *rows);
        if (!rows)
            return 0;
        list->rows = rows;
        list->capacity = capacity;
    }
    list->rows[list->count++] = *row;
    return 1;
}

int oa_satellite_lnb_config_add_diseqc(oa_satellite_lnb_config_list *list,
                                       int32_t satellite_id,
                                       int32_t diseqc_switch_type,
                                       int32_t diseqc_version)
{
    oa_satellite_lnb_config row;
    oa_satellite_lnb_config_apply_defaults(&row);
    row.w[0] = (uint32_t)satellite_id;
    row.w[1] = (uint32_t)diseqc_switch_type;
    row.w[2] = (uint32_t)diseqc_version;
    return append_config(list, &row);
}

int oa_satellite_lnb_config_add_unicable(oa_satellite_lnb_config_list *list,
                                         int32_t unicable_standard,
                                         int32_t word0, int32_t word3,
                                         int32_t word4, int32_t word5,
                                         int32_t word6, int32_t word7)
{
    oa_satellite_lnb_config row;
    oa_satellite_lnb_config_apply_defaults(&row);
    row.w[0] = (uint32_t)word0;
    row.w[3] = (uint32_t)word3;
    row.w[4] = (uint32_t)word4;
    row.w[5] = (uint32_t)word5;
    row.w[6] = (uint32_t)word6;
    row.w[7] = (uint32_t)word7;
    row.w[8] = 4;
    row.w[9] = 0;
    row.w[10] = (uint32_t)unicable_standard;
    return append_config(list, &row);
}

void oa_satellite_lnb_config_clear(oa_satellite_lnb_config_list *list)
{
    if (list)
        list->count = 0;
}

void oa_satellite_lnb_config_list_free(oa_satellite_lnb_config_list *list)
{
    if (!list)
        return;
    free(list->rows);
    memset(list, 0, sizeof *list);
}

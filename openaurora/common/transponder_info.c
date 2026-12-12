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

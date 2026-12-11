/* SatcoDxDialog catalogue; see satcodx.h. */
#include "openaurora/satcodx.h"

#include <errno.h>

int oa_satcodx_resolve(int slot, oa_satcodx_row *out)
{
    static const oa_satcodx_row cat[] = {
        { 0xab, "UPLOAD_SATCODX" },
        { 0xac, "DOWNLOAD_SATCODX" },
    };
    if (!out || slot < 0 || slot >= OA_SATCODX_SLOTS)
        return -EINVAL;
    *out = cat[slot];
    return 0;
}

int oa_satcodx_action(int dialog_result, int satellite_ready)
{
    if (!satellite_ready)
        return OA_SATCODX_ACT_PROMPT;
    if (dialog_result == 0)
        return OA_SATCODX_ACT_UPLOAD;
    if (dialog_result == 1)
        return OA_SATCODX_ACT_DISPLAY_LIST;
    if (dialog_result == 0x29a)
        return OA_SATCODX_ACT_BACK_SETTINGS;
    return OA_SATCODX_ACT_NONE;
}

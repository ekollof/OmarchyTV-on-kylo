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

uint32_t oa_lnb_word(const oa_lnb_info *lnb, unsigned byte_offset)
{
    if (!lnb || byte_offset % 4u != 0 || byte_offset / 4u >= OA_LNB_WORDS)
        return 0;
    return lnb->w[byte_offset / 4u];
}

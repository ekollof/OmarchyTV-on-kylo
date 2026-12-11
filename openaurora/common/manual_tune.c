/* Manual-search tuning model; see manual_tune.h. */
#include "openaurora/manual_tune.h"

#include <stdint.h>
#include <string.h>

int oa_manual_string_to_frequency(const char *text)
{
    size_t len;
    int weight = 10, acc = 0, idx;
    if (!text)
        return 0;
    len = strlen(text);
    if (!(len < 11 && len > 4))
        return 0;
    for (idx = 5; idx >= 0; idx--) {
        if (idx != 3) {
            /* Vendor reads fixed offsets 5..0 regardless of len;
             * bytes past the NUL are padding in the vendor buffer.
             * Model short strings by treating missing bytes as 0,
             * which still differs from vendor padding reads —
             * documented approximation for len < 6. */
            int ch = idx < (int)len ? (int)(int8_t)text[idx] : 0;
            acc += weight * (ch - 0x30);
            weight *= 10;
        }
        if (idx == 0)
            break;
    }
    return acc;
}

const char *oa_manual_widget_label_key(int widget)
{
    static const char *const keys[OA_MANUAL_WIDGET_COUNT] = {
        "SEARCH_TYPE_STR",          /* searchTypeLabel */
        "SATELLITE_SEARCH",         /* satelliteTypeLabel */
        "TRANSPONDER_POLARISATION_LABEL",
        "",                         /* satelliteDiseqcButton */
        "BAND_STR",
        "TV_SYSTEM_STR",
        "CHANNEL_STR",
        "FREQUENCY_STR",
        "FINE_TUNE",
        "SEARCH_MODULATION_TYPE",
        "SYMBOL_RATE",
    };
    if (widget < 0 || widget >= OA_MANUAL_WIDGET_COUNT)
        return "";
    return keys[widget];
}

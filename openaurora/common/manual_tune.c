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

int oa_manual_terr_valid(int freq, int fullband, int flag35,
                         int lo1, int hi1, int lo2, int hi2, int lo3,
                         int hi3)
{
    int gate1 = (!fullband || freq < lo1 || hi1 < freq);
    int gate2 = (!flag35 || freq < lo2 || hi2 < freq);
    if (gate1 && gate2)
        return freq >= lo3 && freq <= hi3 ? 1 : 0;
    return fullband ? 1 : 0;
}

int oa_manual_analog_valid(int freq, int minf, int maxf)
{
    return freq >= minf && freq <= maxf ? 1 : 0;
}

int oa_manual_freq_outcome(uint32_t type, int freq, int fullband,
                           int flag35, int lo1, int hi1, int lo2, int hi2,
                           int lo3, int hi3, int analog_min, int analog_max)
{
    if (type & 0x11u)
        return oa_manual_terr_valid(freq, fullband, flag35, lo1, hi1, lo2,
                                    hi2, lo3, hi3)
                   ? OA_MANUAL_TUNE_OK
                   : OA_MANUAL_TUNE_RANGE_WARNING;
    if (type == 8u)
        return oa_manual_analog_valid(freq, analog_min, analog_max)
                   ? OA_MANUAL_TUNE_OK
                   : OA_MANUAL_TUNE_RANGE_WARNING;
    /* Cable/satellite frequency updates always fail in the vendor
     * function and sendTuneCommand falls through to tune with the
     * unchanged configuration. */
    return OA_MANUAL_TUNE_FALLTHROUGH;
}

int oa_manual_finetune_clamp(int value)
{
    if (value < OA_MANUAL_FINETUNE_MIN)
        return OA_MANUAL_FINETUNE_MIN;
    if (value > OA_MANUAL_FINETUNE_MAX)
        return OA_MANUAL_FINETUNE_MAX;
    return value;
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

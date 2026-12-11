/* Signal-information label builder; see signal_info.h. */
#include "openaurora/signal_info.h"

#include <stdio.h>
#include <string.h>

void oa_signal_freq_string(uint32_t freq_khz, char *out, size_t len)
{
    if (!out || len == 0)
        return;
    if ((uint32_t)(freq_khz - 40000u) > 860000u)
        snprintf(out, len, "000.00 MHz");
    else
        snprintf(out, len, "%03u.%02u MHz", freq_khz / 1000u,
                 (freq_khz % 1000u) / 10u);
}

static const char *lk(oa_signal_lookup lookup, void *ud, const char *key)
{
    const char *s = lookup ? lookup(ud, key) : NULL;
    return s ? s : "";
}

static void cat(char *out, size_t len, const char *s)
{
    size_t used = strlen(out);
    if (used < len)
        snprintf(out + used, len - used, "%s", s);
}

int oa_signal_ts_text(const oa_signal_ts *ts, oa_signal_lookup lookup,
                      void *ud, char *out, size_t len)
{
    char freq[24];
    if (!ts || !out || len == 0)
        return -1;
    out[0] = '\0';
    oa_signal_freq_string(ts->freq_khz, freq, sizeof freq);

    if (ts->type & 0x11u) {
        /* DVB-T / DVB-T2 terrestrial branch. */
        char chanpart[96];
        char typebuf[48];
        const char *letter = "";
        unsigned num;
        if (ts->type == OA_SIGNAL_TYPE_DVB_T2)
            snprintf(typebuf, sizeof typebuf, "%s",
                     lk(lookup, ud, "DVB_T2"));
        else
            snprintf(typebuf, sizeof typebuf, "%s ",
                     lk(lookup, ud, "DVB_T"));
        snprintf(chanpart, sizeof chanpart, "%s",
                 lk(lookup, ud, "CHAN_NUM"));
        if (ts->name && ts->name[0])
            cat(chanpart, sizeof chanpart, ts->name);
        else {
            char numbuf[16];
            num = ts->chan_num ? ts->chan_num : ts->chan_fallback;
            snprintf(numbuf, sizeof numbuf, "%u", num);
            cat(chanpart, sizeof chanpart, numbuf);
        }
        if (!ts->fullband) {
            if (ts->chan_suffix)
                cat(chanpart, sizeof chanpart, ts->chan_suffix);
        } else {
            switch (ts->band_letter) {
            case 0: letter = "D"; break;
            case 1: letter = "S"; break;
            case 2: letter = "K"; break;
            case 3: letter = "Z"; break;
            default: letter = ""; break;
            }
        }
        snprintf(out, len, "%s   %s  %s %s", typebuf, freq, chanpart,
                 letter);
        return 0;
    }
    if (ts->type == OA_SIGNAL_TYPE_DVB_C) {
        const char *mod = "";
        char freqfield[24];
        switch (ts->modulation) {
        case 5: mod = "16 QAM"; break;
        case 6: mod = "32 QAM"; break;
        case 7: mod = "64 QAM"; break;
        case 8: mod = "128 QAM"; break;
        case 9: mod = "256 QAM"; break;
        case 12: mod = "AUTO"; break;
        default: mod = ""; break;
        }
        snprintf(freqfield, sizeof freqfield, "%u ", ts->freq_khz);
        snprintf(out, len, "%s    %s  %s %s",
                 lk(lookup, ud, "DVB_C"), freq, freqfield, mod);
        return 0;
    }
    if (ts->type == OA_SIGNAL_TYPE_ANALOGUE) {
        const char *band1 = "";
        const char *band2;
        if (ts->analog_band == 0)
            band1 = lk(lookup, ud, "C_BAND_STR");
        else if (ts->analog_band == 1)
            band1 = lk(lookup, ud, "S_BAND_STR");
        switch (ts->analog_band) {
        case 2: band2 = lk(lookup, ud, "I_STR"); break;
        case 3: band2 = lk(lookup, ud, "DK_STR"); break;
        case 4: band2 = lk(lookup, ud, "LP_STR"); break;
        case 5: band2 = lk(lookup, ud, "L_STR"); break;
        default: band2 = lk(lookup, ud, "BG_STR"); break;
        }
        snprintf(out, len, "%s   %s  %s %s %s",
                 lk(lookup, ud, "ANALOGUE_STR"), freq, band1,
                 ts->name ? ts->name : "", band2);
        return 0;
    }
    if (ts->type & 0x22u) {
        const char *pol = "";
        char typebuf[48], freqfield[24];
        if (ts->type == OA_SIGNAL_TYPE_DVB_S2)
            snprintf(typebuf, sizeof typebuf, "%s",
                     lk(lookup, ud, "DVB_S2"));
        else
            snprintf(typebuf, sizeof typebuf, "%s ",
                     lk(lookup, ud, "DVB_S"));
        if (ts->polarization == 0)
            pol = lk(lookup, ud, ts->satellite_flag == 1
                                       ? "TRANSPONDER_HORIZONTAL_LABEL"
                                       : "TRANSPONDER_RIGHT_LABEL");
        else if (ts->polarization == 1)
            pol = lk(lookup, ud, ts->satellite_flag == 1
                                       ? "TRANSPONDER_VERTICAL_LABEL"
                                       : "TRANSPONDER_LEFT_LABEL");
        snprintf(freqfield, sizeof freqfield, "%u ", ts->freq_khz);
        snprintf(out, len, "%s   %d MHz  %s %s %s", typebuf,
                 (int)ts->freq_mhz, pol, freqfield,
                 ts->sat_name ? ts->sat_name : "");
        return 0;
    }
    return 0; /* unknown type: empty label (vendor fallthrough) */
}

/* TS-address converters; see ts_address.h. */
#include "openaurora/ts_address.h"

#include <errno.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

void oa_ts_format_channel_name(uint32_t rf_word2, char *out, size_t len)
{
    unsigned b2 = (rf_word2 >> 16) & 0xffu;
    unsigned b1 = (rf_word2 >> 8) & 0xffu;
    unsigned b0 = rf_word2 & 0xffu;
    if (!out || len == 0)
        return;
    if (b2 == 0) {
        if (b1 == 0)
            snprintf(out, len, "%c", (int)b0);
        else
            snprintf(out, len, "%c%c", (int)b1, (int)b0);
    } else {
        snprintf(out, len, "%c%c%c", (int)b2, (int)b1, (int)b0);
    }
}

static int band_from_letter(unsigned c, uint32_t *band)
{
    switch (c) {
    case 0x44: *band = 0; return 1; /* 'D' */
    case 0x53: *band = 1; return 1; /* 'S' */
    case 0x4b: *band = 2; return 1; /* 'K' */
    case 0x5a: *band = 3; return 1; /* 'Z' */
    default: return 0;
    }
}

int oa_ts_map_channel_and_band(uint32_t rf_word2, int *channel_out,
                               uint32_t *band_out)
{
    unsigned b3 = (rf_word2 >> 24) & 0xffu;
    unsigned b2 = (rf_word2 >> 16) & 0xffu;
    unsigned b1 = (rf_word2 >> 8) & 0xffu;
    int b0 = (int)(int8_t)(rf_word2 & 0xffu);
    if (!channel_out || !band_out)
        return 0;
    if (b3 == 0) {
        if (b2 == 0)
            return 0;
        (void)band_from_letter(b1, band_out);
        *channel_out = b0 - 0x30;
        return 1;
    }
    (void)band_from_letter(b2, band_out);
    *channel_out = ((int)b1 - 0x30) * 10 + (b0 - 0x30);
    return 1;
}

int oa_ts_from_rf_details_ex(const oa_rf_details *rf, uint32_t tv_system,
                             int country1, int fullband,
                             uint32_t freq_lo, uint32_t freq_hi,
                             oa_ts_address *out)
{
    int rc;
    if (!rf || !out)
        return -EINVAL;
    rc = oa_ts_from_rf_details(rf, tv_system, out);
    if (rc != 0 || !(rf->w[1] & 0x11u))
        return rc;
    /* Terrestrial name/channel/band paths. */
    if (country1) {
        if (rf->w[0] < freq_lo || freq_hi < rf->w[0])
            oa_ts_format_channel_name(rf->w[2], out->name,
                                      sizeof out->name);
        /* else: decimal freq name already set by the base converter */
    } else if (fullband) {
        int channel = 0;
        uint32_t band = 0xffffffffu;
        if (oa_ts_map_channel_and_band(rf->w[2], &channel, &band)) {
            out->band_type = band;
            out->channel_num = (uint32_t)channel;
            snprintf(out->name, sizeof out->name, "%d", channel);
        }
    }
    return 0;
}

int oa_ts_from_rf_details(const oa_rf_details *rf, uint32_t tv_system,
                          oa_ts_address *out)
{
    static const uint8_t cable_mod_table[12] = { 4, 1, 2, 3, 5, 6,
                                                 7, 8, 9, 10, 11, 12 };
    uint32_t type;
    if (!rf || !out)
        return -EINVAL;
    memset(out, 0, sizeof *out);
    type = rf->w[1];
    out->type = type;
    out->freq_khz = rf->w[0];
    if (type & 0x11u) {
        /* Terrestrial: w4 = rf[3]; name = decimal freq (default
         * path); band_type stays -1 sentinel in fullband branch. */
        out->w4 = rf->w[3];
        out->band_type = 0xffffffffu;
        snprintf(out->name, sizeof out->name, "%u", rf->w[0]);
    } else if (type == 4u) {
        uint32_t idx;
        out->w4 = rf->w[3];
        out->w5 = rf->w[6];
        idx = rf->w[9] - 1u;
        out->modulation = idx < 12u ? cable_mod_table[idx] : 0;
    } else if ((type & 0x22u) != 0) {
        out->w4 = rf->w[3] / 1000u;
        out->w5 = rf->w[6];
        out->pol = ((rf->w[7] & 0xffu) ^ 1u);
        /* Plain converter: word7 default -1; the LNB-aware
         * converter above performs the vendor fetch. */
        out->lnb_word = 0xffffffffu;
    } else if (type == 8u) {
        out->w4 = rf->w[3] ? rf->w[3] : rf->w[4];
        out->w9 = rf->w[10];
        out->w10 = rf->w[13];
        out->tv_system = tv_system;
        out->name[0] = '\0'; /* verbose name deferred */
    }
    return 0;
}

int oa_ts_from_rf_details_lnb(const oa_rf_details *rf, uint32_t tv_system,
                              const oa_lnb_info *lnb_rows, size_t lnb_count,
                              oa_ts_address *out)
{
    int rc = oa_ts_from_rf_details(rf, tv_system, out);
    if (rc != 0)
        return rc;
    if ((rf->w[1] & 0x22u) != 0) {
        oa_lnb_info lnb;
        oa_lnb_apply_defaults(1, &lnb);
        /* Vendor ignores the fetch result: a miss leaves the
         * band-type-1 template (word +0x3c = -1) untouched. */
        (void)oa_lnb_get_with_id(lnb_rows, lnb_count,
                                 (int32_t)rf->w[8], &lnb);
        out->lnb_word = oa_lnb_word(&lnb, 0x3c);
    }
    return 0;
}

int oa_ts_get_channel_configuration(const oa_rf_details *rf,
                                    uint32_t tv_system, int country1,
                                    int fullband, uint32_t freq_lo,
                                    uint32_t freq_hi,
                                    const oa_lnb_info *lnb_rows,
                                    size_t lnb_count,
                                    oa_ts_address *out)
{
    uint32_t type;
    if (!rf || !out)
        return -EINVAL;
    type = rf->w[1];
    if ((type & 0x11u) != 0)
        return oa_ts_from_rf_details_ex(rf, tv_system, country1, fullband,
                                        freq_lo, freq_hi, out);
    if (type == 4u)
        return oa_ts_from_rf_details(rf, tv_system, out);
    if ((type & 0x22u) != 0)
        return oa_ts_from_rf_details_lnb(rf, tv_system, lnb_rows,
                                         lnb_count, out);
    /* Analogue (type == 8) and unknown types: base converter
     * (analogue branch, or common fields only when unknown). */
    return oa_ts_from_rf_details(rf, tv_system, out);
}

int oa_ts_rf_from_address(const oa_ts_address *addr,
                          const oa_lnb_info *lnb_rows, size_t lnb_count,
                          oa_rf_details *out)
{
    static const char band_letters[4] = { 'D', 'S', 'K', 'Z' };
    static const uint8_t cable_mod_table[12] = { 4, 1, 2, 3, 5, 6,
                                                 7, 8, 9, 10, 11, 12 };
    uint32_t type;
    if (!addr || !out)
        return -EINVAL;
    memset(out, 0, sizeof *out);
    type = addr->type;
    out->w[0] = addr->freq_khz;
    out->w[1] = type;
    if ((type & 0x11u) != 0) {
        out->w[3] = addr->w4;
        if (addr->band_type < 4u && addr->channel_num < 100u) {
            out->w[2] = (1u << 24) |
                        ((uint32_t)(unsigned char)band_letters[addr->band_type] << 16) |
                        (((addr->channel_num / 10u) + '0') << 8) |
                        ((addr->channel_num % 10u) + '0');
        }
    } else if (type == 4u) {
        unsigned i;
        out->w[3] = addr->w4;
        out->w[6] = addr->w5;
        for (i = 0; i < 12; i++) {
            if (cable_mod_table[i] == addr->modulation) {
                out->w[9] = i + 1u;
                break;
            }
        }
    } else if ((type & 0x22u) != 0) {
        size_t indexes[1];
        out->w[3] = addr->w4 * 1000u;
        out->w[6] = addr->w5;
        out->w[7] = (addr->pol ^ 1u) & 0xffu;
        if (oa_lnb_collect_with_satellite_id(lnb_rows, lnb_count,
                                             (int32_t)addr->lnb_word,
                                             indexes, 1) > 0)
            out->w[8] = lnb_rows[indexes[0]].w[0x24 / 4];
        else
            out->w[8] = 0xffffffffu;
    } else if (type == 8u) {
        out->w[3] = addr->w4;
        out->w[10] = addr->w9;
        out->w[13] = addr->w10;
    }
    return 0;
}

int32_t oa_ts_get_lnb_config_id(const oa_ts_address *addr)
{
    if (!addr)
        return 0;
    return (int32_t)addr->pol;
}

uint32_t oa_ts_network_type(const oa_ts_address *addr)
{
    uint32_t type;
    if (!addr)
        return 0;
    type = addr->type;
    switch (type) {
    case 1u:
    case 2u:
    case 4u:
    case 8u:
    case 0x10u:
    case 0x11u:
    case 0x20u:
    case 0x22u:
    case 0x40u:
    case 0x100u:
        return type;
    default:
        return 0;
    }
}

int oa_ts_select_helper_kind(const oa_ts_address *addr)
{
    uint32_t type = oa_ts_network_type(addr);
    if (type & 0x19u)
        return OA_TS_HELPER_TERR_ANALOG;
    if (type & 0x22u)
        return OA_TS_HELPER_SATELLITE;
    if (type & 4u)
        return OA_TS_HELPER_CABLE;
    return OA_TS_HELPER_NONE;
}

uint32_t oa_ts_channel_number(const oa_ts_address *addr)
{
    return addr ? addr->channel_num : 0;
}

int oa_ts_list_parse(const char *config, oa_ts_address *out, unsigned max)
{
    unsigned n = 0;
    const char *p = config;
    if (!config || !out)
        return -EINVAL;
    while (*p && n < max) {
        const char *semi = strchr(p, ';');
        size_t len = semi ? (size_t)(semi - p) : strlen(p);
        char entry[96];
        char *save = NULL, *tok;
        oa_ts_address *e;
        if (len == 0 || len >= sizeof entry) {
            if (!semi)
                break;
            p = semi + 1;
            continue;
        }
        memcpy(entry, p, len);
        entry[len] = '\0';
        e = &out[n];
        memset(e, 0, sizeof *e);
        tok = strtok_r(entry, ":", &save);
        if (!tok)
            goto next;
        e->type = (uint32_t)strtoul(tok, NULL, 0);
        tok = strtok_r(NULL, ":", &save);
        if (!tok)
            goto next;
        e->freq_khz = (uint32_t)strtoul(tok, NULL, 0);
        tok = strtok_r(NULL, ":", &save);
        e->w4 = tok ? (uint32_t)strtoul(tok, NULL, 0) : 0;
        tok = strtok_r(NULL, ":", &save);
        e->w5 = tok ? (uint32_t)strtoul(tok, NULL, 0) : 0;
        tok = strtok_r(NULL, ":", &save);
        e->pol = tok ? (uint32_t)strtoul(tok, NULL, 0) : 0;
        tok = strtok_r(NULL, ":", &save);
        e->modulation = tok ? (uint32_t)strtoul(tok, NULL, 0) : 0;
        n++;
    next:
        if (!semi)
            break;
        p = semi + 1;
    }
    return (int)n;
}

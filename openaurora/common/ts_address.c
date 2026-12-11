/* TS-address converters; see ts_address.h. */
#include "openaurora/ts_address.h"

#include <errno.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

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
        out->lnb_word = 0; /* LNB fetch deferred */
    } else if (type == 8u) {
        out->w4 = rf->w[3] ? rf->w[3] : rf->w[4];
        out->w9 = rf->w[10];
        out->w10 = rf->w[13];
        out->tv_system = tv_system;
        out->name[0] = '\0'; /* verbose name deferred */
    }
    return 0;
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

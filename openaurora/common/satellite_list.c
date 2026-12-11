/* SatelliteListDialog row formatting; see satellite_list.h. */
#include "openaurora/satellite_list.h"

#include <errno.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

int oa_satellite_list_parse(const char *config, oa_satellite_entry *out,
                            unsigned max)
{
    unsigned n = 0;
    const char *p = config;
    if (!config || !out)
        return -EINVAL;
    while (*p && n < max) {
        const char *semi = strchr(p, ';');
        size_t entry_len = semi ? (size_t)(semi - p) : strlen(p);
        char entry[128];
        char *save = NULL, *tok;
        oa_satellite_entry *e;
        if (entry_len == 0 || entry_len >= sizeof entry) {
            if (!semi)
                break;
            p = semi + 1;
            continue;
        }
        memcpy(entry, p, entry_len);
        entry[entry_len] = '\0';
        e = &out[n];
        memset(e, 0, sizeof *e);
        tok = strtok_r(entry, ":", &save);
        if (!tok)
            goto next;
        snprintf(e->name, sizeof e->name, "%s", tok);
        tok = strtok_r(NULL, ":", &save);
        if (!tok)
            goto next;
        e->pos_tenths = atoi(tok);
        tok = strtok_r(NULL, ":", &save);
        if (!tok)
            goto next;
        e->freq_mhz = atoi(tok);
        tok = strtok_r(NULL, ":", &save);
        if (!tok)
            goto next;
        e->pol = atoi(tok);
        tok = strtok_r(NULL, ":", &save);
        e->symrate = tok ? atoi(tok) : 0;
        n++;
    next:
        if (!semi)
            break;
        p = semi + 1;
    }
    return (int)n;
}

static const char *lk(oa_satellite_lookup lookup, void *ud, const char *key)
{
    const char *s = lookup ? lookup(ud, key) : NULL;
    return s ? s : "";
}

void oa_satellite_position_string(int pos_tenths,
                                  oa_satellite_lookup lookup, void *ud,
                                  char *out, size_t len)
{
    unsigned a;
    const char *dir;
    if (!out || len == 0)
        return;
    a = pos_tenths < 0 ? (unsigned)-pos_tenths : (unsigned)pos_tenths;
    dir = lk(lookup, ud, pos_tenths < 0 ? "WEST" : "EAST");
    snprintf(out, len, "%u.%u%s", a / 10u, a % 10u, dir);
}

void oa_satellite_tp_string(const oa_satellite_entry *e, int satellite_flag,
                            oa_satellite_lookup lookup, void *ud,
                            char *out, size_t len)
{
    const char *pol = "";
    if (!out || len == 0)
        return;
    if (!e || e->freq_mhz == 0) {
        snprintf(out, len, "%s", lk(lookup, ud, "TRANSPONDER_NOT_DEFINED"));
        return;
    }
    if (e->pol == 0)
        pol = lk(lookup, ud, satellite_flag == 1
                                 ? "POLARISATION_HORIZONTAL"
                                 : "TRANSPONDER_RIGHT_SHORT");
    else if (e->pol == 1)
        pol = lk(lookup, ud, satellite_flag == 1
                                 ? "POLARISATION_VERTICAL"
                                 : "TRANSPONDER_LEFT_SHORT");
    snprintf(out, len, "%d/%s/%d", e->freq_mhz, pol, e->symrate);
}

void oa_satellite_row_text(const oa_satellite_entry *e, int satellite_flag,
                           oa_satellite_lookup lookup, void *ud,
                           char *out, size_t len)
{
    char pos[48], tp[64];
    if (!out || len == 0)
        return;
    if (!e) {
        out[0] = '\0';
        return;
    }
    oa_satellite_position_string(e->pos_tenths, lookup, ud, pos, sizeof pos);
    oa_satellite_tp_string(e, satellite_flag, lookup, ud, tp, sizeof tp);
    snprintf(out, len, "%s  %s  %s", e->name, pos, tp);
}

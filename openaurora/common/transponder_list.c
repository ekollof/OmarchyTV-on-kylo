/* Transponder list data; see transponder_list.h. */
#include "openaurora/transponder_list.h"

#include <errno.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

int oa_transponder_list_parse(const char *config, oa_transponder_entry *out,
                              unsigned max)
{
    unsigned n = 0;
    const char *p = config;
    if (!config || !out)
        return -EINVAL;
    while (*p && n < max) {
        const char *semi = strchr(p, ';');
        size_t len = semi ? (size_t)(semi - p) : strlen(p);
        char entry[64];
        char *save = NULL, *tok;
        oa_transponder_entry *e;
        if (len == 0 || len >= sizeof entry) {
            if (!semi)
                break;
            p = semi + 1;
            continue;
        }
        memcpy(entry, p, len);
        entry[len] = '\0';
        e = &out[n];
        tok = strtok_r(entry, ":", &save);
        if (tok) {
            e->freq_mhz = atoi(tok);
            tok = strtok_r(NULL, ":", &save);
            if (tok) {
                e->pol = atoi(tok);
                tok = strtok_r(NULL, ":", &save);
                e->symrate = tok ? atoi(tok) : 0;
                n++;
            }
        }
        if (!semi)
            break;
        p = semi + 1;
    }
    return (int)n;
}

void oa_transponder_row_text(const oa_transponder_entry *e,
                             int satellite_flag,
                             oa_transponder_lookup lookup, void *ud,
                             char *out, size_t len)
{
    const char *pol = "";
    if (!out || len == 0)
        return;
    if (!e) {
        out[0] = '\0';
        return;
    }
    if (lookup) {
        if (e->pol == 0)
            pol = lookup(ud, satellite_flag == 1
                                 ? "POLARISATION_HORIZONTAL"
                                 : "TRANSPONDER_RIGHT_SHORT");
        else if (e->pol == 1)
            pol = lookup(ud, satellite_flag == 1
                                 ? "POLARISATION_VERTICAL"
                                 : "TRANSPONDER_LEFT_SHORT");
        if (!pol)
            pol = "";
    }
    snprintf(out, len, "%d  %s  %d", e->freq_mhz, pol, e->symrate);
}

/* SatelliteAutoSearch progress text builders; see header. */
#include "openaurora/satellite_autosearch.h"

#include <stdio.h>
#include <string.h>

static const char *lk(oa_sat_autosearch_lookup lookup, void *ud,
                      const char *key)
{
    const char *s = lookup ? lookup(ud, key) : NULL;
    return s ? s : "";
}

void oa_sat_autosearch_welcome(int mirrored, oa_sat_autosearch_lookup lk_fn,
                               void *ud, char *out, size_t len)
{
    if (!out || len == 0)
        return;
    if (mirrored)
        snprintf(out, len, "%s - %s", lk(lk_fn, ud, "SATELLITE"),
                 lk(lk_fn, ud, "AUTO_SEARCH"));
    else
        snprintf(out, len, "%s - %s", lk(lk_fn, ud, "AUTO_SEARCH"),
                 lk(lk_fn, ud, "SATELLITE"));
}

int oa_sat_autosearch_percentage(int pct, int turkish, char *out,
                                 size_t len)
{
    if (!out || len == 0 || pct >= 101)
        return 0;
    if (turkish)
        snprintf(out, len, "%% %d", pct);
    else
        snprintf(out, len, "%d %%", pct);
    return 1;
}

const char *oa_sat_autosearch_pol_key(int field, int style1)
{
    if (field == 0)
        return style1 ? "POLARISATION_VERTICAL" : "TRANSPONDER_LEFT_SHORT";
    if (field == 1)
        return style1 ? "POLARISATION_HORIZONTAL"
                      : "TRANSPONDER_RIGHT_SHORT";
    return "";
}

void oa_sat_autosearch_scanning_text(const char *sat_name, int freq_khz,
                                    int pol_field, int style1,
                                    int mirrored,
                                    oa_sat_autosearch_lookup lk_fn, void *ud,
                                    char *out, size_t len)
{
    char freq[24], namepart[96];
    const char *base, *pol;
    if (!out || len == 0)
        return;
    base = lk(lk_fn, ud, "SCANNING_TRANSPONDER");
    pol = lk(lk_fn, ud, oa_sat_autosearch_pol_key(pol_field, style1));
    snprintf(freq, sizeof freq, "%d", freq_khz / 1000);
    namepart[0] = '\0';
    if (sat_name && sat_name[0])
        snprintf(namepart, sizeof namepart, " %s", sat_name);
    if (mirrored)
        snprintf(out, len, "%s%s%s%s", pol, freq, namepart, base);
    else
        snprintf(out, len, "%s%s%s%s", base, namepart, freq, pol);
}

void oa_sat_autosearch_found_entry(const char *network, const char *name,
                                   int have_name, int encrypted,
                                   int hidden, char *out, size_t len)
{
    if (!out || len == 0)
        return;
    if (!have_name) {
        snprintf(out, len, "No information");
        return;
    }
    snprintf(out, len, "%s: %s%s%s", network ? network : "",
             name ? name : "", encrypted ? " (ENCRYPTED)" : "",
             hidden ? " (hidden)" : "");
}

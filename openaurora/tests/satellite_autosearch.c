/* SatelliteAutoSearch progress texts (welcome/percentage/scanning/
 * found-entry builders from the subagent recovery). */
#include <assert.h>
#include <stdio.h>
#include <string.h>

#include "openaurora/satellite_autosearch.h"

static const char *fake_lookup(void *ud, const char *key)
{
    (void)ud;
    static const struct { const char *key, *val; } dict[] = {
        { "AUTO_SEARCH", "Auto Search" }, { "SATELLITE", "Satellite" },
        { "SCANNING_TRANSPONDER", "Scanning: " },
        { "POLARISATION_HORIZONTAL", "H" },
        { "POLARISATION_VERTICAL", "V" },
        { "TRANSPONDER_RIGHT_SHORT", "R" },
        { "TRANSPONDER_LEFT_SHORT", "L" },
    };
    for (unsigned i = 0; i < sizeof dict / sizeof dict[0]; i++)
        if (!strcmp(dict[i].key, key))
            return dict[i].val;
    return "";
}

int main(void)
{
    char buf[192];

    oa_sat_autosearch_welcome(0, fake_lookup, NULL, buf, sizeof buf);
    assert(!strcmp(buf, "Auto Search - Satellite"));
    oa_sat_autosearch_welcome(1, fake_lookup, NULL, buf, sizeof buf);
    assert(!strcmp(buf, "Satellite - Auto Search"));

    assert(oa_sat_autosearch_percentage(0, 0, buf, sizeof buf) == 1 &&
           !strcmp(buf, "0 %"));
    assert(oa_sat_autosearch_percentage(42, 0, buf, sizeof buf) == 1 &&
           !strcmp(buf, "42 %"));
    assert(oa_sat_autosearch_percentage(42, 1, buf, sizeof buf) == 1 &&
           !strcmp(buf, "% 42"));
    assert(oa_sat_autosearch_percentage(101, 0, buf, sizeof buf) == 0);
    assert(oa_sat_autosearch_percentage(-1, 0, buf, sizeof buf) == 1);

    assert(!strcmp(oa_sat_autosearch_pol_key(0, 1),
                   "POLARISATION_VERTICAL"));
    assert(!strcmp(oa_sat_autosearch_pol_key(0, 0),
                   "TRANSPONDER_LEFT_SHORT"));
    assert(!strcmp(oa_sat_autosearch_pol_key(1, 1),
                   "POLARISATION_HORIZONTAL"));
    assert(!strcmp(oa_sat_autosearch_pol_key(1, 0),
                   "TRANSPONDER_RIGHT_SHORT"));
    assert(oa_sat_autosearch_pol_key(9, 1)[0] == '\0');

    oa_sat_autosearch_scanning_text("Astra", 11494000, 0, 1, 0, fake_lookup,
                                    NULL, buf, sizeof buf);
    assert(!strcmp(buf, "Scanning:  Astra11494V"));
    oa_sat_autosearch_scanning_text("", 12597000, 1, 0, 0, fake_lookup,
                                    NULL, buf, sizeof buf);
    assert(!strcmp(buf, "Scanning: 12597R"));
    oa_sat_autosearch_scanning_text("Astra", 11494000, 0, 1, 1, fake_lookup,
                                    NULL, buf, sizeof buf);
    assert(!strcmp(buf, "V11494 AstraScanning: "));

    oa_sat_autosearch_found_entry("Net", "Chan", 0, 0, 0, buf, sizeof buf);
    assert(!strcmp(buf, "No information"));
    oa_sat_autosearch_found_entry("Net", "Chan", 1, 0, 0, buf, sizeof buf);
    assert(!strcmp(buf, "Net: Chan"));
    oa_sat_autosearch_found_entry("Net", "Chan", 1, 1, 1, buf, sizeof buf);
    assert(!strcmp(buf, "Net: Chan (ENCRYPTED) (hidden)"));

    puts("ok satellite autosearch: welcome, percentage, scanning, found entry");
    return 0;
}

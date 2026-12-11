/* AutoInstallationMenuDialog catalogue + SearchType dispatch.
 * Pins initialiseFields @0xe888f8 ordering/labels and the navigator
 * id->SearchType map @0xd25fbc. */
#include <assert.h>
#include <errno.h>
#include <stdio.h>
#include <string.h>

#include "openaurora/auto_search.h"

static void expect_rows(const oa_auto_search_flags *f, const int *ids,
                        const char *const *labels, int count)
{
    oa_auto_search_row rows[8];
    int n = oa_auto_search_resolve(f, rows, 8);
    assert(n == count);
    for (int i = 0; i < count; i++) {
        assert(rows[i].id == ids[i]);
        assert(!strcmp(rows[i].label, labels[i]));
    }
}

int main(void)
{
    oa_auto_search_flags f;
    oa_auto_search_row rows[8];

    assert(oa_auto_search_flags_default(&f) == 0);
    assert(oa_auto_search_flags_default(NULL) == -EINVAL);
    assert(oa_auto_search_resolve(NULL, rows, 8) == -EINVAL);

    /* Defaults: all features, normal order [terr, cable, analogue, sat]. */
    {
        const int ids[] = { 0x56, 0x59, 0x57, 0x5d };
        const char *const labels[] = { "SEARCH_TYPE_TERRESTRIAL",
                                       "SEARCH_TYPE_CABLE", "ANALOGUE_STR",
                                       "SATELLITE_SEARCH" };
        expect_rows(&f, ids, labels, 4);
    }
    /* Country 0x1b reorders cable/analogue first. */
    f.country = 0x1b;
    {
        const int ids[] = { 0x59, 0x57, 0x56, 0x5d };
        const char *const labels[] = { "SEARCH_TYPE_CABLE", "ANALOGUE_STR",
                                       "SEARCH_TYPE_TERRESTRIAL",
                                       "SATELLITE_SEARCH" };
        expect_rows(&f, ids, labels, 4);
    }
    /* UPC country + preferred 0xc also reorders. */
    f.country = 0;
    f.upc_country = 1;
    f.preferred_dvbc = 0xc;
    {
        const int ids[] = { 0x59, 0x57, 0x56, 0x5d };
        const char *const labels[] = { "SEARCH_TYPE_CABLE", "ANALOGUE_STR",
                                       "SEARCH_TYPE_TERRESTRIAL",
                                       "SATELLITE_SEARCH" };
        expect_rows(&f, ids, labels, 4);
    }
    f.upc_country = 0;
    f.preferred_dvbc = 0;

    /* No feature flags: DIGITAL_STR item only. */
    f.f_cable = 0;
    f.f_satellite = 0;
    f.f_analogue = 0;
    {
        const int ids[] = { 0x56 };
        const char *const labels[] = { "DIGITAL_STR" };
        expect_rows(&f, ids, labels, 1);
    }
    /* Satellite flag alone keeps the terrestrial lookup label. */
    f.f_satellite = 1;
    {
        const int ids[] = { 0x56, 0x5d };
        const char *const labels[] = { "SEARCH_TYPE_TERRESTRIAL",
                                       "SATELLITE_SEARCH" };
        expect_rows(&f, ids, labels, 2);
    }
    /* DIXONS-eng literal overrides. */
    f.f_cable = 1;
    f.dixons_eng = 1;
    {
        const int ids[] = { 0x56, 0x59, 0x5d };
        const char *const labels[] = { "Digital Aerial", "Digital Cable",
                                       "SATELLITE_SEARCH" };
        expect_rows(&f, ids, labels, 3);
        assert(oa_auto_search_resolve(&f, rows, 8) == 3 &&
               rows[0].is_literal && rows[1].is_literal);
    }

    /* SearchType dispatch. */
    assert(oa_auto_search_type_for_id(0x56, 0, 0, 0) == 0);
    assert(oa_auto_search_type_for_id(0x57, 0, 0, 0) == 1);
    assert(oa_auto_search_type_for_id(0x58, 0, 0, 0) == 2);
    assert(oa_auto_search_type_for_id(0x59, 0, 0, 0) == 3);
    assert(oa_auto_search_type_for_id(0x59, 1, 0, 0) == 6);
    assert(oa_auto_search_type_for_id(0x59, 0, 0x1b, 1) == 6);
    assert(oa_auto_search_type_for_id(0x59, 0, 0x1b, 0) == 3);
    assert(oa_auto_search_type_for_id(0x5d, 0, 0, 0) == 7);
    assert(oa_auto_search_type_for_id(0x60, 0, 0, 0) == -1);

    puts("ok auto search catalogue: ordered rows, dixons literals, type dispatch");
    return 0;
}

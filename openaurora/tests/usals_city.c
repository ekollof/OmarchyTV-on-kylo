/* USALS city table: full 29-entry pin against the recovered
 * createCityLocationTable contents, lookup semantics, and the
 * customLocation stub. */
#include <assert.h>
#include <stdio.h>
#include <string.h>

#include "openaurora/usals_city.h"

static const oa_usals_city_entry expected[] = {
    { "Custom",        0,    0 },
    { "Berlin",        134,  524 },
    { "M\xc3\xbcnchen", 116,  481 },
    { "Frankfurt",     87,   500 },
    { "K\xc3\xb6ln",   69,   508 },
    { "Hannover",      97,   524 },
    { "Hamburg",       99,   534 },
    { "Paris",         23,   487 },
    { "Lyon",          48,   457 },
    { "Starsbourg",    76,   485 },
    { "Bordeaux",      -5,   448 },
    { "Marseille",     54,   432 },
    { "Nantes",        -15,  471 },
    { "Ankara",        326,  398 },
    { "Istanbul",      290,  409 },
    { "Izmir",         272,  383 },
    { "Adana",         354,  369 },
    { "Samsun",        364,  412 },
    { "Gaziantep",     373,  370 },
    { "London",        -1,   514 },
    { "Birmingham",    -18,  524 },
    { "Leeds",         -14,  537 },
    { "Manchester",    -22,  534 },
    { "Edinburg",      -31,  559 },
    { "Belfast",       -61,  545 },
    { "Madrid",        37,   404 },
    { "Moscow",        376,  558 },
    { "New York",      -740, 407 },
    { "Santiago",      -707, -335 },
};

int main(void)
{
    size_t i;
    size_t count = oa_usals_city_count();

    assert(count == sizeof expected / sizeof expected[0]);
    for (i = 0; i < count; i++) {
        const oa_usals_city_entry *e = oa_usals_city_entry_at(i);
        assert(e != NULL);
        assert(strcmp(e->name, expected[i].name) == 0);
        assert(e->longitude10 == expected[i].longitude10);
        assert(e->latitude10 == expected[i].latitude10);
        assert(oa_usals_city_lookup(e->longitude10, e->latitude10) ==
               (int)i);
    }
    /* Out-of-range entry access is refused (stock is unchecked). */
    assert(oa_usals_city_entry_at(count) == NULL);
    assert(oa_usals_city_entry_at((size_t)-1) == NULL);

    /* Misses and half-matches return -1. */
    assert(oa_usals_city_lookup(1, 0) == -1);
    assert(oa_usals_city_lookup(0, 1) == -1);
    assert(oa_usals_city_lookup(134, 525) == -1);
    assert(oa_usals_city_lookup(-37, 404) == -1); /* Madrid quirk */

    /* Vendor stub: always false. */
    assert(oa_usals_city_custom_location() == 0);

    puts("ok usals city: 29 entries pinned, lookup hit/miss, stub");
    return 0;
}

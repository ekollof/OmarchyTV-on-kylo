/* USALS preset city-location table; see usals_city.h. */
#include "openaurora/usals_city.h"

static const oa_usals_city_entry city_table[] = {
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

size_t oa_usals_city_count(void)
{
    return sizeof city_table / sizeof city_table[0];
}

const oa_usals_city_entry *oa_usals_city_entry_at(size_t index)
{
    if (index >= oa_usals_city_count())
        return NULL;
    return &city_table[index];
}

int oa_usals_city_lookup(int32_t longitude10, int32_t latitude10)
{
    size_t i;
    for (i = 0; i < oa_usals_city_count(); i++) {
        if (city_table[i].longitude10 == longitude10 &&
            city_table[i].latitude10 == latitude10)
            return (int)i;
    }
    return -1;
}

int oa_usals_city_custom_location(void)
{
    return 0;
}

/* SatelliteListDialog formatters + config parse (orbitalPosition-
 * ToString @0xda641c, transponderInfoToString @0xda61a8,
 * onRefreshContents @0xda64f8). */
#include <assert.h>
#include <errno.h>
#include <stdio.h>
#include <string.h>

#include "openaurora/satellite_list.h"

static const char *fake_lookup(void *ud, const char *key)
{
    (void)ud;
    static const struct { const char *key, *val; } dict[] = {
        { "WEST", "West" }, { "EAST", "East" },
        { "POLARISATION_HORIZONTAL", "H" },
        { "POLARISATION_VERTICAL", "V" },
        { "TRANSPONDER_RIGHT_SHORT", "R" },
        { "TRANSPONDER_LEFT_SHORT", "L" },
        { "TRANSPONDER_NOT_DEFINED", "Not defined" },
    };
    for (unsigned i = 0; i < sizeof dict / sizeof dict[0]; i++)
        if (!strcmp(dict[i].key, key))
            return dict[i].val;
    return "";
}

int main(void)
{
    oa_satellite_entry out[4];
    oa_satellite_entry e;
    char buf[128];

    assert(oa_satellite_list_parse(NULL, out, 4) == -EINVAL);
    assert(oa_satellite_list_parse("", out, 4) == 0);
    assert(oa_satellite_list_parse(
               "Astra 19.2E:192:11494:0:27500;"
               "Hotbird:-130:12597:1:29900;"
               "Broken:xx;;NoTp:50:0:0:0",
               out, 4) == 3);
    assert(!strcmp(out[0].name, "Astra 19.2E") && out[0].pos_tenths == 192 &&
           out[0].freq_mhz == 11494 && out[0].pol == 0 &&
           out[0].symrate == 27500);
    assert(out[1].pos_tenths == -130 && out[1].pol == 1);
    assert(!strcmp(out[2].name, "NoTp") && out[2].freq_mhz == 0);

    memset(&e, 0, sizeof e);
    e.pos_tenths = 192;
    oa_satellite_position_string(e.pos_tenths, fake_lookup, NULL, buf,
                                 sizeof buf);
    assert(!strcmp(buf, "19.2East"));
    e.pos_tenths = -130;
    oa_satellite_position_string(e.pos_tenths, fake_lookup, NULL, buf,
                                 sizeof buf);
    assert(!strcmp(buf, "13.0West"));
    e.pos_tenths = 0;
    oa_satellite_position_string(e.pos_tenths, fake_lookup, NULL, buf,
                                 sizeof buf);
    assert(!strcmp(buf, "0.0East"));

    memset(&e, 0, sizeof e);
    e.freq_mhz = 11494;
    e.pol = 0;
    e.symrate = 27500;
    oa_satellite_tp_string(&e, 1, fake_lookup, NULL, buf, sizeof buf);
    assert(!strcmp(buf, "11494/H/27500"));
    oa_satellite_tp_string(&e, 0, fake_lookup, NULL, buf, sizeof buf);
    assert(!strcmp(buf, "11494/R/27500"));
    e.pol = 1;
    oa_satellite_tp_string(&e, 1, fake_lookup, NULL, buf, sizeof buf);
    assert(!strcmp(buf, "11494/V/27500"));
    oa_satellite_tp_string(&e, 0, fake_lookup, NULL, buf, sizeof buf);
    assert(!strcmp(buf, "11494/L/27500"));
    e.pol = 7;
    oa_satellite_tp_string(&e, 1, fake_lookup, NULL, buf, sizeof buf);
    assert(!strcmp(buf, "11494//27500"));
    e.freq_mhz = 0;
    oa_satellite_tp_string(&e, 1, fake_lookup, NULL, buf, sizeof buf);
    assert(!strcmp(buf, "Not defined"));

    strcpy(e.name, "Astra");
    e.pos_tenths = 192;
    e.freq_mhz = 11494;
    e.pol = 0;
    e.symrate = 27500;
    oa_satellite_row_text(&e, 1, fake_lookup, NULL, buf, sizeof buf);
    assert(!strcmp(buf, "Astra  19.2East  11494/H/27500"));

    puts("ok satellite list: config parse, orbital/tp formatters, row text");
    return 0;
}

/* Transponder list parse + row text (Polsat home transponders,
 * TransponderListEditDialog). */
#include <assert.h>
#include <errno.h>
#include <stdio.h>
#include <string.h>

#include "openaurora/transponder_list.h"

static const char *fake_lookup(void *ud, const char *key)
{
    (void)ud;
    static const struct { const char *key, *val; } dict[] = {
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
    oa_transponder_entry out[4];
    char buf[128];

    assert(oa_transponder_list_parse(NULL, out, 4) == -EINVAL);
    assert(oa_transponder_list_parse("", out, 4) == 0);
    assert(oa_transponder_list_parse("11494:0:27500;12597:1:29900;;bad",
                                     out, 4) == 2);
    assert(out[0].freq_mhz == 11494 && out[0].pol == 0 &&
           out[0].symrate == 27500);
    assert(out[1].freq_mhz == 12597 && out[1].pol == 1);

    oa_transponder_row_text(&out[0], 1, fake_lookup, NULL, buf, sizeof buf);
    assert(!strcmp(buf, "11494  H  27500"));
    oa_transponder_row_text(&out[0], 0, fake_lookup, NULL, buf, sizeof buf);
    assert(!strcmp(buf, "11494  R  27500"));
    oa_transponder_row_text(&out[1], 1, fake_lookup, NULL, buf, sizeof buf);
    assert(!strcmp(buf, "12597  V  29900"));
    oa_transponder_row_text(NULL, 1, fake_lookup, NULL, buf, sizeof buf);
    assert(buf[0] == '\0');

    puts("ok transponder list: config parse, row text pol variants");
    return 0;
}

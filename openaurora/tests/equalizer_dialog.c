/* Equalizer dialog catalogue: initialiseFields @0xec3555 slots,
 * mode values, band ranges and display-value rules. Pure host test. */
#include <assert.h>
#include <errno.h>
#include <stdio.h>
#include <string.h>

#include "openaurora/equalizer_dialog.h"

int main(void)
{
    oa_eq_row r;
    assert(oa_eq_resolve(0, NULL) == -EINVAL);
    assert(oa_eq_resolve(-1, &r) == -EINVAL);
    assert(oa_eq_resolve(OA_EQ_SLOTS, &r) == -EINVAL);

    assert(oa_eq_resolve(0, &r) == 0);
    assert(r.id == 0 && r.type == OA_EQ_TYPE_SELECTION &&
           !strcmp(r.label, "MODE") && r.value_count == 6);
    assert(r.values[0].value == 0 && !strcmp(r.values[0].label, "MUSIC"));
    assert(r.values[1].value == 1 && !strcmp(r.values[1].label, "MOVIE"));
    assert(r.values[2].value == 2 && !strcmp(r.values[2].label, "SPEECH"));
    assert(r.values[3].value == 3 && !strcmp(r.values[3].label, "FLAT_EQ"));
    assert(r.values[4].value == 4 && !strcmp(r.values[4].label, "CLASSIC"));
    assert(r.values[5].value == 5 && !strcmp(r.values[5].label, "USER"));

    static const char *const bands[5] = {
        "120Hz", "500Hz", "1.5KHz", "5.0KHz", "10.0KHz"
    };
    for (int i = 0; i < 5; i++) {
        assert(oa_eq_resolve(i + 1, &r) == 0);
        assert(r.id == i + 1 && r.type == OA_EQ_TYPE_INDICATOR &&
               !strcmp(r.label, bands[i]));
        assert(r.slider_min == -12 && r.slider_max == 12);
        assert(r.value_count == 0);
    }

    const int user[5] = { -3, 0, 2, 5, -12 };
    assert(oa_eq_band_display(OA_EQ_MODE_USER, user, 0) == -3);
    assert(oa_eq_band_display(OA_EQ_MODE_USER, user, 4) == -12);
    assert(oa_eq_band_display(OA_EQ_MODE_FLAT, user, 2) == 0);
    /* hwprofile presets: Music 6,3,-3,4,6 / Movie, Speech, Classic. */
    assert(oa_eq_band_display(0, user, 0) == 6);
    assert(oa_eq_band_display(0, user, 2) == -3);
    assert(oa_eq_band_display(1, user, 3) == -4);
    assert(oa_eq_band_display(2, user, 0) == -5);
    assert(oa_eq_band_display(2, user, 4) == 5);
    assert(oa_eq_band_display(4, user, 1) == 2);
    assert(oa_eq_band_display(9, user, 1) == 0);
    assert(oa_eq_band_display(OA_EQ_MODE_USER, NULL, 2) == 0);
    assert(oa_eq_band_display(OA_EQ_MODE_USER, user, 5) == 0);
    assert(oa_eq_band_display(OA_EQ_MODE_USER, user, -1) == 0);

    puts("ok equalizer catalogue: MODE + 5 bands, ranges, display rules");
    return 0;
}

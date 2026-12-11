/* AdvancedSoundSettingsDialog catalogue: initialiseFields @0xe0ea24
 * slot ids/types/labels/values, slider ranges and the gate resolver.
 * Pure host test. */
#include <assert.h>
#include <errno.h>
#include <stdio.h>
#include <string.h>

#include "openaurora/advanced_sound.h"

static void expect_row(int slot, const oa_adv_flags *f, int id, int type,
                       const char *label, unsigned nvalues)
{
    oa_adv_row r;
    assert(oa_adv_resolve(slot, f, &r) == 0);
    assert(r.id == id && r.type == type && !strcmp(r.label, label));
    assert(r.value_count == nvalues);
}

static void expect_value(const oa_adv_row *r, unsigned i, int value,
                         const char *label)
{
    assert(i < r->value_count);
    assert(r->values[i].value == value && !strcmp(r->values[i].label, label));
}

int main(void)
{
    oa_adv_flags f;
    oa_adv_row r;
    assert(oa_adv_flags_default(&f) == 0);
    assert(oa_adv_flags_default(NULL) == -EINVAL);
    assert(oa_adv_resolve(0, NULL, &r) == -EINVAL);
    assert(oa_adv_resolve(-1, &f, &r) == -EINVAL);
    assert(oa_adv_resolve(OA_ADV_SLOTS, &f, &r) == -EINVAL);

    /* Defaults: 9 visible (DTS_DRC hidden while surround_alt is off). */
    assert(oa_adv_visible_count(&f) == 9);
    assert(oa_adv_visible_count(NULL) == -EINVAL);
    assert(oa_adv_visible_slot(&f, 0) == 0);
    assert(oa_adv_visible_slot(&f, 8) == 9);
    assert(oa_adv_visible_slot(&f, 9) == -1);
    assert(oa_adv_resolve(3, &f, &r) == -ENOENT);

    expect_row(0, &f, 0, 4, "EQUALIZER", 0);
    expect_row(1, &f, 1, 2, "DYNAMIC_BASS", 2);
    assert(oa_adv_resolve(1, &f, &r) == 0);
    expect_value(&r, 0, 0, "OFF");
    expect_value(&r, 1, 1, "ON");
    expect_row(2, &f, 2, 10, "BASS_GAIN", 0);
    assert(oa_adv_resolve(2, &f, &r) == 0 &&
           r.slider_min == -6 && r.slider_max == 6);
    expect_row(4, &f, 4, 2, "SOUND_MODE", 3);
    assert(oa_adv_resolve(4, &f, &r) == 0);
    expect_value(&r, 0, 1, "STEREO");
    expect_value(&r, 1, 2, "DUAL_I");
    expect_value(&r, 2, 3, "DUAL_II");
    expect_row(5, &f, 5, 2, "DIGITAL_OUT", 3);
    assert(oa_adv_resolve(5, &f, &r) == 0);
    expect_value(&r, 0, 0, "PCM");
    expect_value(&r, 1, 1, "AUTO");
    expect_value(&r, 2, 2, "PASSTHROUGH");
    expect_row(6, &f, 6, 2, "HEADPHONE_LINEOUT", 2);
    assert(oa_adv_resolve(6, &f, &r) == 0);
    expect_value(&r, 0, 0, "HEADPHONE_LINEOUT");
    expect_value(&r, 1, 1, "LINEOUT");
    expect_row(7, &f, 7, 9, "HEADPHONE", 0);
    assert(oa_adv_resolve(7, &f, &r) == 0 &&
           r.slider_min == 0 && r.slider_max == 100);
    expect_row(8, &f, 8, 10, "BALANCE", 0);
    assert(oa_adv_resolve(8, &f, &r) == 0 &&
           r.slider_min == -50 && r.slider_max == 50);
    expect_row(9, &f, 9, 4, "RESET", 0);

    /* DTS_DRC alternate appears with surround_alt. */
    f.surround_alt = 1;
    expect_row(3, &f, 3, 2, "DTS_DRC", 2);
    assert(oa_adv_visible_count(&f) == 10);
    f.surround_alt = 0;

    /* SOUND_MODE per-flag list (firmware else branch). */
    f.f_soundmode_all = 1;
    expect_row(4, &f, 4, 2, "SOUND_MODE", 4);
    assert(oa_adv_resolve(4, &f, &r) == 0);
    expect_value(&r, 0, 0, "MONO");
    expect_value(&r, 3, 3, "DUAL_II");
    f.f_mono = 0;
    f.f_stereo = 0;
    f.f_dual = 0;
    assert(oa_adv_resolve(4, &f, &r) == 0 && r.value_count == 1);
    expect_value(&r, 0, 0, "MONO"); /* firmware fallback when list empty */
    f.f_mono = f.f_stereo = f.f_dual = 1;
    f.f_soundmode_all = 0;

    /* Gates drop rows individually. */
    f.f_equalizer = 0;
    assert(oa_adv_resolve(0, &f, &r) == -ENOENT);
    f.f_equalizer = 1;
    f.f_lineoutrow_alt = 0;
    assert(oa_adv_resolve(6, &f, &r) == -ENOENT);

    puts("ok advanced sound catalogue: 10 slots, types/labels/ranges, resolver");
    return 0;
}

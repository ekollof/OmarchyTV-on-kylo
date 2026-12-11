/* Geluid (SoundSettingsDialog) catalogue: initialiseFields @0xe1a2f0
 * slot ids/types/labels/values and the feature-gate resolver. Pure host
 * test. */
#include <assert.h>
#include <errno.h>
#include <stdio.h>
#include <string.h>

#include "openaurora/geluid_dialog.h"

static void expect_row(int slot, const oa_geluid_flags *f, int id, int type,
                       const char *label, unsigned nvalues)
{
    oa_geluid_row r;
    assert(oa_geluid_resolve(slot, f, &r) == 0);
    assert(r.id == id && r.type == type && !strcmp(r.label, label));
    assert(r.value_count == nvalues);
}

static void expect_value(const oa_geluid_row *r, unsigned i, int value,
                         const char *label)
{
    assert(i < r->value_count);
    assert(r->values[i].value == value && !strcmp(r->values[i].label, label));
}

int main(void)
{
    oa_geluid_flags f;
    oa_geluid_row r;
    assert(oa_geluid_flags_default(&f) == 0);
    assert(oa_geluid_flags_default(NULL) == -EINVAL);
    assert(oa_geluid_resolve(0, NULL, &r) == -EINVAL);
    assert(oa_geluid_resolve(-1, &f, &r) == -EINVAL);
    assert(oa_geluid_resolve(OA_GELUID_SLOTS, &f, &r) == -EINVAL);

    /* Default flags: 12 visible (alternates: slot 4 surround, slot 7 AVL). */
    assert(oa_geluid_visible_count(&f) == 12);
    assert(oa_geluid_visible_count(NULL) == -EINVAL);
    assert(oa_geluid_visible_slot(&f, 0) == 0);
    assert(oa_geluid_visible_slot(&f, 11) == 13);
    assert(oa_geluid_visible_slot(&f, 12) == -1);
    assert(oa_geluid_resolve(3, &f, &r) == -ENOENT);
    assert(oa_geluid_resolve(8, &f, &r) == -ENOENT);

    /* Slot catalogue under default flags. */
    expect_row(0, &f, 0, 2, "Dolby Atmos", 3);
    assert(oa_geluid_resolve(0, &f, &r) == 0);
    expect_value(&r, 0, 0, "OFF");
    expect_value(&r, 1, 1, "ON");
    expect_value(&r, 2, 2, "AUTO");

    expect_row(1, &f, 1, 2, "MODE", 5);
    assert(oa_geluid_resolve(1, &f, &r) == 0);
    expect_value(&r, 1, 1, "SMART");
    expect_value(&r, 2, 2, "MOVIE");
    expect_value(&r, 3, 3, "MUSIC");
    expect_value(&r, 4, 4, "GENRE_CODE_NEWS");
    f.f_dolby_atmos = 0;
    expect_row(1, &f, 1, 2, "Dolby Audio", 5);
    assert(oa_geluid_resolve(0, &f, &r) == -ENOENT);
    f.f_dolby_atmos = 1;

    expect_row(2, &f, 2, 2, "DTS Virtual:X", 4);
    assert(oa_geluid_resolve(2, &f, &r) == 0);
    /* Firmware vector order keeps int values 0,2,1,3. */
    expect_value(&r, 0, 0, "OFF");
    expect_value(&r, 1, 2, "MUSIC");
    expect_value(&r, 2, 1, "SPORT");
    expect_value(&r, 3, 3, "CINEMA");

    expect_row(4, &f, 4, 2, "Surround Sound", 2);
    expect_row(5, &f, 5, 4, "BT_AUDIO_LINK", 0);
    f.bt_naming = 1;
    expect_row(5, &f, 5, 4, "BT_BLUETOOTH", 0);
    f.bt_naming = 0;
    f.bt_present = 0;
    assert(oa_geluid_resolve(5, &f, &r) == -ENOENT);
    f.bt_present = 1;

    expect_row(6, &f, 6, 2, "SOUND_OUTPUT", 5);
    assert(oa_geluid_resolve(6, &f, &r) == 0);
    expect_value(&r, 0, 0, "DISPLAY");
    expect_value(&r, 1, 1, "SPDIF");
    expect_value(&r, 2, 2, "HDMI_ARC");
    expect_value(&r, 3, 3, "HEADPHONE_ONLY");
    expect_value(&r, 4, 4, "LINEOUT");
    f.tv_label = 1;
    f.arc_present = 0;
    assert(oa_geluid_resolve(6, &f, &r) == 0 && r.value_count == 4);
    expect_value(&r, 0, 0, "TV");
    expect_value(&r, 2, 3, "HEADPHONE_ONLY");
    f.tv_label = 0;
    f.arc_present = 1;

    expect_row(7, &f, 7, 2, "AVL", 4);
    assert(oa_geluid_resolve(7, &f, &r) == 0);
    expect_value(&r, 1, 1, "NORMAL");
    expect_value(&r, 2, 2, "NIGHT");
    expect_value(&r, 3, 3, "AUTO");
    expect_row(9, &f, 9, 2, "SUBWOOFER", 2);
    expect_row(10, &f, 10, 2, "DOLBY_DIGITAL_PREFER", 2);
    expect_row(11, &f, 11, 9, "AUDIO_DELAY", 0);
    assert(oa_geluid_resolve(11, &f, &r) == 0 && r.slider_max == 0xfa);
    expect_row(12, &f, 12, 2, "DIGITAL_AUDIO_OUTPUT", 2);
    assert(oa_geluid_resolve(12, &f, &r) == 0);
    expect_value(&r, 0, 0, "LPCM");
    expect_value(&r, 1, 1, "DOLBY_D");
    expect_row(13, &f, 111, 4, "ADVANCE_SETTINGS", 0);

    /* Alternate halves flip with their predicates. */
    f.surround_alt = 1;
    f.f_dtsvtx = 0;
    expect_row(3, &f, 3, 2, "STR_SRS", 2);
    assert(oa_geluid_resolve(4, &f, &r) == -ENOENT);
    /* Slot 3 requires !f_dtsvtx, so slot 2 (DTS Virtual:X) drops out. */
    assert(oa_geluid_visible_count(&f) == 11);
    f.surround_alt = 0;
    f.f_dtsvtx = 1;
    assert(oa_geluid_resolve(3, &f, &r) == -ENOENT);

    f.dolby_mode_nonzero = 0;
    expect_row(8, &f, 8, 2, "AVL", 2);
    assert(oa_geluid_resolve(7, &f, &r) == -ENOENT);
    f.dolby_mode_nonzero = 1;
    f.f_dolby = 0;
    expect_row(8, &f, 8, 2, "AVL", 2);
    assert(oa_geluid_resolve(1, &f, &r) == -ENOENT);
    assert(oa_geluid_resolve(7, &f, &r) == -ENOENT);

    puts("ok geluid catalogue: 14 slots, types/labels/values, gate resolver");
    return 0;
}

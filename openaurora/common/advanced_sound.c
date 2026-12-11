/* AdvancedSoundSettingsDialog catalogue, transcribed from
 * initialiseFields @0xe0ea24 (see advanced_sound.h). Slot order is the
 * firmware loop order; slot 0 is the switch default (id 0). */
#include <errno.h>
#include <string.h>

#include "openaurora/advanced_sound.h"

static int present(const oa_adv_flags *f, int slot)
{
    switch (slot) {
    case 0:
        return f->f_equalizer != 0;
    case 1:
        return f->f_dynbass != 0;
    case 2:
        return f->f_bassgain != 0;
    case 3:
        return f->f_dtsdrc != 0 && f->surround_alt != 0;
    case 4:
        return f->f_soundmode != 0 && f->soundmode_pred != 0;
    case 5:
        return f->f_digitalout != 0;
    case 6:
        return f->f_lineoutrow != 0 && f->f_lineoutrow_alt != 0;
    case 7:
        return f->f_headphone != 0;
    case 8:
        return 1; /* BALANCE is unconditional */
    case 9:
        return 1; /* RESET is unconditional */
    default:
        return 0;
    }
}

static void put_values(oa_adv_row *r, const oa_adv_value *vals, unsigned n)
{
    for (unsigned i = 0; i < n; i++)
        r->values[i] = vals[i];
    r->value_count = n;
}

int oa_adv_flags_default(oa_adv_flags *out)
{
    if (!out)
        return -EINVAL;
    memset(out, 0, sizeof *out);
    out->f_equalizer = 1;
    out->f_dynbass = 1;
    out->f_bassgain = 1;
    out->f_dtsdrc = 1;
    out->f_soundmode = 1;
    out->f_soundmode_all = 0;
    out->f_mono = 1;
    out->f_stereo = 1;
    out->f_dual = 1;
    out->f_digitalout = 1;
    out->f_lineoutrow = 1;
    out->f_lineoutrow_alt = 1;
    out->f_headphone = 1;
    out->surround_alt = 0;
    out->soundmode_pred = 1;
    return 0;
}

int oa_adv_resolve(int slot, const oa_adv_flags *flags, oa_adv_row *out)
{
    static const oa_adv_value off_on[] = {
        { 0, "OFF" }, { 1, "ON" }
    };
    if (!flags || !out || slot < 0 || slot >= OA_ADV_SLOTS)
        return -EINVAL;
    if (!present(flags, slot))
        return -ENOENT;
    memset(out, 0, sizeof *out);
    switch (slot) {
    case 0:
        out->id = 0;
        out->type = OA_ADV_TYPE_BUTTON;
        out->label = "EQUALIZER";
        break;
    case 1:
        out->id = 1;
        out->type = OA_ADV_TYPE_SELECTION;
        out->label = "DYNAMIC_BASS";
        put_values(out, off_on, 2);
        break;
    case 2:
        out->id = 2;
        out->type = OA_ADV_TYPE_INDICATOR;
        out->label = "BASS_GAIN";
        out->slider_min = -6;
        out->slider_max = 6;
        break;
    case 3:
        out->id = 3;
        out->type = OA_ADV_TYPE_SELECTION;
        out->label = "DTS_DRC";
        put_values(out, off_on, 2);
        break;
    case 4: {
        unsigned n = 0;
        out->id = 4;
        out->type = OA_ADV_TYPE_SELECTION;
        out->label = "SOUND_MODE";
        if (!flags->f_soundmode_all) {
            /* Fixed list in the firmware's ==0 branch. */
            put_values(out, (const oa_adv_value[]) {
                { 1, "STEREO" }, { 2, "DUAL_I" }, { 3, "DUAL_II" }
            }, 3);
            break;
        }
        if (flags->f_mono)
            out->values[n++] = (oa_adv_value) { 0, "MONO" };
        if (flags->f_stereo)
            out->values[n++] = (oa_adv_value) { 1, "STEREO" };
        if (flags->f_dual) {
            out->values[n++] = (oa_adv_value) { 2, "DUAL_I" };
            out->values[n++] = (oa_adv_value) { 3, "DUAL_II" };
        }
        if (n == 0)
            out->values[n++] = (oa_adv_value) { 0, "MONO" };
        out->value_count = n;
        break;
    }
    case 5:
        out->id = 5;
        out->type = OA_ADV_TYPE_SELECTION;
        out->label = "DIGITAL_OUT";
        put_values(out, (const oa_adv_value[]) {
            { 0, "PCM" }, { 1, "AUTO" }, { 2, "PASSTHROUGH" }
        }, 3);
        break;
    case 6:
        out->id = 6;
        out->type = OA_ADV_TYPE_SELECTION;
        /* Firmware label is lookup(HEADPHONE_LINEOUT) + lookup(LINEOUT)
         * concatenated; the resolved display text is modeled in the
         * painter, the catalogue keeps the first component key. */
        out->label = "HEADPHONE_LINEOUT";
        put_values(out, (const oa_adv_value[]) {
            { 0, "HEADPHONE_LINEOUT" }, { 1, "LINEOUT" }
        }, 2);
        break;
    case 7:
        out->id = 7;
        out->type = OA_ADV_TYPE_SLIDER;
        out->label = "HEADPHONE";
        out->slider_min = 0;
        out->slider_max = 100;
        break;
    case 8:
        out->id = 8;
        out->type = OA_ADV_TYPE_INDICATOR;
        out->label = "BALANCE";
        out->slider_min = -50;
        out->slider_max = 50;
        break;
    case 9:
        out->id = 9;
        out->type = OA_ADV_TYPE_BUTTON;
        out->label = "RESET";
        break;
    }
    return 0;
}

int oa_adv_visible_count(const oa_adv_flags *flags)
{
    int n = 0;
    if (!flags)
        return -EINVAL;
    for (int slot = 0; slot < OA_ADV_SLOTS; slot++)
        if (present(flags, slot))
            n++;
    return n;
}

int oa_adv_visible_slot(const oa_adv_flags *flags, unsigned visible_index)
{
    if (!flags)
        return -1;
    for (int slot = 0; slot < OA_ADV_SLOTS; slot++) {
        if (!present(flags, slot))
            continue;
        if (visible_index == 0)
            return slot;
        visible_index--;
    }
    return -1;
}

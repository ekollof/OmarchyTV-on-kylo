/* SoundSettingsDialog catalogue, transcribed from initialiseFields
 * @0xe1a2f0 (see geluid_dialog.h). Slot order is the firmware loop order;
 * slot 0 is the switch default (id 0). */
#include <errno.h>
#include <string.h>

#include "openaurora/geluid_dialog.h"

static int present(const oa_geluid_flags *f, int slot)
{
    switch (slot) {
    case 0:
        return f->f_dolby_atmos != 0;
    case 1:
        return f->f_dolby != 0;
    case 2:
        return f->f_dtsvtx != 0;
    case 3:
        return f->f_strsrs != 0 && f->surround_alt != 0 && !f->f_dtsvtx;
    case 4:
        return f->f_surround != 0 && !f->surround_alt;
    case 5:
        return f->f_bt != 0 && f->bt_present != 0;
    case 6:
        return f->f_sound_output != 0;
    case 7:
        return f->f_avl != 0 && f->f_dolby != 0 && f->dolby_mode_nonzero != 0;
    case 8:
        return f->f_avl != 0 && (!f->f_dolby || !f->dolby_mode_nonzero);
    case 9:
        return f->f_subwoofer != 0;
    case 10:
        return f->f_ddprefer != 0;
    case 11:
        return f->f_audio_delay != 0;
    case 12:
        return f->f_digital_out != 0;
    case 13:
        return 1; /* ADVANCE_SETTINGS button is unconditional */
    default:
        return 0;
    }
}

static void put_values(oa_geluid_row *r, const oa_geluid_value *vals,
                       unsigned n)
{
    for (unsigned i = 0; i < n; i++)
        r->values[i] = vals[i];
    r->value_count = n;
}

int oa_geluid_flags_default(oa_geluid_flags *out)
{
    if (!out)
        return -EINVAL;
    memset(out, 0, sizeof *out);
    out->f_dolby_atmos = 1;
    out->f_dolby = 1;
    out->f_dtsvtx = 1;
    out->f_strsrs = 1;
    out->f_avl = 1;
    out->f_bt = 1;
    out->f_surround = 1;
    out->f_subwoofer = 1;
    out->f_ddprefer = 1;
    out->f_audio_delay = 1;
    out->f_digital_out = 1;
    out->f_sound_output = 1;
    out->surround_alt = 0;
    out->dolby_mode_nonzero = 1;
    out->bt_present = 1;
    out->bt_naming = 0;
    out->arc_present = 1;
    out->tv_label = 0;
    return 0;
}

int oa_geluid_resolve(int slot, const oa_geluid_flags *flags,
                      oa_geluid_row *out)
{
    static const oa_geluid_value off_on_auto[] = {
        { 0, "OFF" }, { 1, "ON" }, { 2, "AUTO" }
    };
    static const oa_geluid_value off_on[] = {
        { 0, "OFF" }, { 1, "ON" }
    };
    if (!flags || !out || slot < 0 || slot >= OA_GELUID_SLOTS)
        return -EINVAL;
    if (!present(flags, slot))
        return -ENOENT;
    memset(out, 0, sizeof *out);
    switch (slot) {
    case 0:
        out->id = 0;
        out->type = OA_GELUID_TYPE_SELECTION;
        out->label = "Dolby Atmos";
        put_values(out, off_on_auto, 3);
        break;
    case 1:
        out->id = 1;
        out->type = OA_GELUID_TYPE_SELECTION;
        out->label = flags->f_dolby_atmos ? "MODE" : "Dolby Audio";
        put_values(out, (const oa_geluid_value[]) {
            { 0, "OFF" }, { 1, "SMART" }, { 2, "MOVIE" },
            { 3, "MUSIC" }, { 4, "GENRE_CODE_NEWS" }
        }, 5);
        break;
    case 2:
        out->id = 2;
        out->type = OA_GELUID_TYPE_SELECTION;
        out->label = "DTS Virtual:X";
        /* Firmware vector order: OFF(0), MUSIC(2), SPORT(1), CINEMA(3). */
        put_values(out, (const oa_geluid_value[]) {
            { 0, "OFF" }, { 2, "MUSIC" }, { 1, "SPORT" }, { 3, "CINEMA" }
        }, 4);
        break;
    case 3:
        out->id = 3;
        out->type = OA_GELUID_TYPE_SELECTION;
        out->label = "STR_SRS";
        put_values(out, off_on, 2);
        break;
    case 4:
        out->id = 4;
        out->type = OA_GELUID_TYPE_SELECTION;
        out->label = "Surround Sound";
        put_values(out, off_on, 2);
        break;
    case 5:
        out->id = 5;
        out->type = OA_GELUID_TYPE_BUTTON;
        out->label = flags->bt_naming ? "BT_BLUETOOTH" : "BT_AUDIO_LINK";
        break;
    case 6: {
        unsigned n = 0;
        out->id = 6;
        out->type = OA_GELUID_TYPE_SELECTION;
        out->label = "SOUND_OUTPUT";
        out->values[n++] = (oa_geluid_value) {
            0, flags->tv_label ? "TV" : "DISPLAY"
        };
        out->values[n++] = (oa_geluid_value) { 1, "SPDIF" };
        if (flags->arc_present)
            out->values[n++] = (oa_geluid_value) { 2, "HDMI_ARC" };
        out->values[n++] = (oa_geluid_value) { 3, "HEADPHONE_ONLY" };
        out->values[n++] = (oa_geluid_value) { 4, "LINEOUT" };
        out->value_count = n;
        break;
    }
    case 7:
        out->id = 7;
        out->type = OA_GELUID_TYPE_SELECTION;
        out->label = "AVL";
        put_values(out, (const oa_geluid_value[]) {
            { 0, "OFF" }, { 1, "NORMAL" }, { 2, "NIGHT" }, { 3, "AUTO" }
        }, 4);
        break;
    case 8:
        out->id = 8;
        out->type = OA_GELUID_TYPE_SELECTION;
        out->label = "AVL";
        put_values(out, off_on, 2);
        break;
    case 9:
        out->id = 9;
        out->type = OA_GELUID_TYPE_SELECTION;
        out->label = "SUBWOOFER";
        put_values(out, off_on, 2);
        break;
    case 10:
        out->id = 10;
        out->type = OA_GELUID_TYPE_SELECTION;
        out->label = "DOLBY_DIGITAL_PREFER";
        put_values(out, off_on, 2);
        break;
    case 11:
        out->id = 11;
        out->type = OA_GELUID_TYPE_SLIDER;
        out->label = "AUDIO_DELAY";
        out->slider_max = 0xfa;
        break;
    case 12:
        out->id = 12;
        out->type = OA_GELUID_TYPE_SELECTION;
        out->label = "DIGITAL_AUDIO_OUTPUT";
        put_values(out, (const oa_geluid_value[]) {
            { 0, "LPCM" }, { 1, "DOLBY_D" }
        }, 2);
        break;
    case 13:
        out->id = 111;
        out->type = OA_GELUID_TYPE_BUTTON;
        out->label = "ADVANCE_SETTINGS";
        break;
    }
    return 0;
}

int oa_geluid_visible_count(const oa_geluid_flags *flags)
{
    int n = 0;
    if (!flags)
        return -EINVAL;
    for (int slot = 0; slot < OA_GELUID_SLOTS; slot++)
        if (present(flags, slot))
            n++;
    return n;
}

int oa_geluid_visible_slot(const oa_geluid_flags *flags,
                           unsigned visible_index)
{
    if (!flags)
        return -1;
    for (int slot = 0; slot < OA_GELUID_SLOTS; slot++) {
        if (!present(flags, slot))
            continue;
        if (visible_index == 0)
            return slot;
        visible_index--;
    }
    return -1;
}

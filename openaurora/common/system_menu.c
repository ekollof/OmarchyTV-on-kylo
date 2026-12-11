/* SettingsListMenuDialog catalogue, transcribed from initialiseFields
 * @0xeacde5 (see system_menu.h). Slot order is the firmware loop order;
 * slot 0 is the switch default (id 0xb1). All items are type-4 buttons
 * with no values. */
#include <errno.h>
#include <string.h>

#include "openaurora/system_menu.h"

static int present(const oa_system_menu_flags *f, int slot)
{
    switch (slot) {
    case 0:
        return f->f_condacc != 0;
    case 1:
        return 1; /* LANGUAGE is unconditional */
    case 2:
        return f->f_privacy != 0;
    case 3:
        return f->f_parental_base != 0 && !f->rc_type_20;
    case 4:
        return f->f_datetime != 0;
    case 5:
        return f->f_sources != 0;
    case 6:
        return f->f_accessibility != 0;
    case 7:
        return f->f_netflix != 0;
    case 8:
        return f->f_samba != 0;
    case 9:
        return f->device_settings != 0;
    case 10:
        return f->f_voice != 0;
    case 11:
        return f->f_parental_base != 0;
    default:
        return 0;
    }
}

int oa_system_menu_flags_default(oa_system_menu_flags *out)
{
    if (!out)
        return -EINVAL;
    memset(out, 0, sizeof *out);
    out->f_condacc = 1;
    out->f_privacy = 1;
    out->f_parental_base = 1;
    out->f_datetime = 1;
    out->f_sources = 1;
    out->f_accessibility = 1;
    out->f_netflix = 1;
    out->f_samba = 1;
    out->f_voice = 1;
    out->device_settings = 1;
    out->rc_type_20 = 0;
    return 0;
}

int oa_system_menu_resolve(int slot, const oa_system_menu_flags *flags,
                           oa_system_menu_row *out)
{
    static const struct { int id; const char *label; } cat[OA_SYSTEM_MENU_SLOTS] = {
        { 0xb1, "CONDITIONAL_ACCESS" }, /* slot 0 (switch default) */
        { 0x4f, "LANGUAGE" },
        { 0xf0, "PRIVACY" },
        { 0xa2, "PARENTAL_SETTINGS" },
        { 0xa3, "DATE_TIME_SETTINGS" },
        { 0xa4, "SOURCES" },
        { 0xad, "ACCESSIBILITY" },
        { 0xae, "Netflix" },
        { 0xaf, "PRIVACY_SETTINGS_SAMBA_ACR" },
        { 0x121, "DEVICE_SETTINGS" },
        { 0x129, "VOICE_ASSISTANT" },
        { 0xb0, "MORE_STR" },
    };
    if (!flags || !out || slot < 0 || slot >= OA_SYSTEM_MENU_SLOTS)
        return -EINVAL;
    if (!present(flags, slot))
        return -ENOENT;
    out->id = cat[slot].id;
    out->type = OA_SYSTEM_MENU_TYPE_BUTTON;
    out->label = cat[slot].label;
    return 0;
}

int oa_system_menu_visible_count(const oa_system_menu_flags *flags)
{
    int n = 0;
    if (!flags)
        return -EINVAL;
    for (int slot = 0; slot < OA_SYSTEM_MENU_SLOTS; slot++)
        if (present(flags, slot))
            n++;
    return n;
}

int oa_system_menu_visible_slot(const oa_system_menu_flags *flags,
                                unsigned visible_index)
{
    if (!flags)
        return -1;
    for (int slot = 0; slot < OA_SYSTEM_MENU_SLOTS; slot++) {
        if (!present(flags, slot))
            continue;
        if (visible_index == 0)
            return slot;
        visible_index--;
    }
    return -1;
}

/* InstallationSettingsListDialog catalogue, transcribed from
 * initialiseFields @0xd2a5cd (see installation_menu.h). Slots 0..14 are
 * the firmware loop cases; slot 15 is the unconditional appended
 * FIRST_TIME_INSTALLATION item. All items are type-4 buttons. */
#include <errno.h>
#include <string.h>

#include "openaurora/installation_menu.h"

static int present(const oa_installation_menu_flags *f, int slot)
{
    if (slot == 15)
        return 1; /* appended unconditionally after the gated loop */
    if (!f->list_enabled)
        return 0;
    switch (slot) {
    case 0: return f->f_slot0 != 0;
    case 1: return f->f_slot1 != 0;
    case 2: return 1;
    case 3: return 1;
    case 4: return f->f_slot4 != 0;
    case 5: return f->f_slot5 != 0;
    case 6: return f->f_slot6 != 0;
    case 7: return f->f_slot7 != 0;
    case 8: return f->f_slot8 != 0;
    case 9: return f->f_slot9 != 0;
    case 10: return f->f_slot10 != 0;
    case 11: return f->f_slot11_12 != 0;
    case 12: return f->f_slot11_12 != 0;
    case 13: return f->f_slot13 != 0;
    case 14: return f->f_slot14 != 0;
    default: return 0;
    }
}

int oa_installation_menu_flags_default(oa_installation_menu_flags *out)
{
    if (!out)
        return -EINVAL;
    memset(out, 0, sizeof *out);
    out->list_enabled = 1;
    out->f_slot0 = 1;
    out->f_slot1 = 1;
    out->f_slot4 = 1;
    out->f_slot5 = 1;
    out->f_slot6 = 1;
    out->f_slot7 = 1;
    out->f_slot8 = 1;
    out->f_slot9 = 1;
    out->f_slot10 = 1;
    out->f_slot11_12 = 1;
    out->f_slot13 = 1;
    out->f_slot14 = 1;
    return 0;
}

int oa_installation_menu_resolve(int slot,
                                 const oa_installation_menu_flags *flags,
                                 oa_installation_menu_row *out)
{
    static const struct { int id; const char *label; } cat[OA_INSTALLATION_MENU_SLOTS] = {
        { 0xd2, "TKGS_SETTINGS_TITLE" },
        { 0xd4, "FRANSAT" },
        { 0x55, "AUTO_SEARCH" },
        { 0x5f, "MANUAL_SEARCH" },
        { 0x5a, "NETWORK_SEARCH" },
        { 0x62, "ANALOGUE_FINE_TUNE" },
        { 0xa6, "SATELLITE_SETTINGS" },
        { 0x61, "INSTALLATION_SETTINGS" },
        { 99, "CLEAR_SERVICE_LIST" },
        { 0xe6, "CHANGE_PIN_CODE" },
        { 0xa1, "NETWORK_LIST" },
        { 0x8e, "EXPORT_CHANNEL_LIST_TO_USB" },
        { 0x8f, "IMPORT_CHANNEL_LIST_FROM_USB" },
        { 100, "POLSAT_HOME_TRANSPONDER" },
        { 0x60, "SIGNAL_INFORMATION" },
        { 0x50, "FIRST_TIME_INSTALLATION" },
    };
    if (!flags || !out || slot < 0 || slot >= OA_INSTALLATION_MENU_SLOTS)
        return -EINVAL;
    if (!present(flags, slot))
        return -ENOENT;
    out->id = cat[slot].id;
    out->type = OA_INSTALLATION_MENU_TYPE_BUTTON;
    out->label = cat[slot].label;
    return 0;
}

int oa_installation_menu_visible_count(
    const oa_installation_menu_flags *flags)
{
    int n = 0;
    if (!flags)
        return -EINVAL;
    for (int slot = 0; slot < OA_INSTALLATION_MENU_SLOTS; slot++)
        if (present(flags, slot))
            n++;
    return n;
}

int oa_installation_menu_visible_slot(const oa_installation_menu_flags *flags,
                                      unsigned visible_index)
{
    if (!flags)
        return -1;
    for (int slot = 0; slot < OA_INSTALLATION_MENU_SLOTS; slot++) {
        if (!present(flags, slot))
            continue;
        if (visible_index == 0)
            return slot;
        visible_index--;
    }
    return -1;
}

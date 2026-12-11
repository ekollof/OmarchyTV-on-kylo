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

int oa_installation_menu_action(int item_id, int flag_4d, int flag_4f,
                                int recording_status, int usb_present,
                                oa_installation_action *out)
{
    if (!out)
        return -EINVAL;
    out->kind = OA_INST_ACT_NONE;
    out->navmsg = 0;
    out->log_code = 0;
    switch (item_id) {
    case 0x55:
        out->kind = OA_INST_ACT_AUTO_SEARCH;
        out->log_code = 0x18;
        break;
    case 0x50:
        out->kind = OA_INST_ACT_FIRST_TIME;
        out->log_code = 0x1e;
        break;
    case 0x5a:
        out->kind = OA_INST_ACT_NETWORK_SEARCH;
        out->log_code = 0x1a;
        break;
    case 0x5f:
        out->kind = OA_INST_ACT_MANUAL_SEARCH;
        out->log_code = 0x19;
        break;
    case 0x60:
        out->kind = OA_INST_ACT_SIGNAL_INFO;
        out->log_code = 0x1d;
        break;
    case 0x61:
        out->kind = OA_INST_ACT_INSTALL_SETTINGS;
        out->log_code = 0x1c;
        break;
    case 0x62:
        out->kind = OA_INST_ACT_FINE_TUNE;
        out->log_code = 0x1b;
        break;
    case 0xd2:
        out->kind = OA_INST_ACT_TKGS;
        break;
    case 0xd4:
        out->kind = OA_INST_ACT_FRANSAT;
        break;
    case 0xe6:
        out->kind = OA_INST_ACT_PIN_CHANGE;
        break;
    case 99:
        out->kind = OA_INST_ACT_CLEAR_SERVICES;
        out->navmsg = 0x4e;
        break;
    case 100:
        if (flag_4d) {
            out->kind = OA_INST_ACT_POLSAT;
            out->navmsg = 0x87;
        }
        break;
    case 0xa1:
        out->kind = OA_INST_ACT_NETWORK_LIST;
        out->navmsg = 0x24;
        break;
    case 0xa6:
        if (flag_4d) {
            if (flag_4f && (recording_status == 1 || recording_status == 4)) {
                out->kind = OA_INST_ACT_PROMPT_BUSY;
            } else {
                out->kind = OA_INST_ACT_SAT_SETTINGS;
                out->navmsg = 0x3d;
            }
        }
        break;
    case 0xa7:
        if (flag_4d) {
            out->kind = OA_INST_ACT_SAT_CARRIER;
            out->navmsg = 0x3b;
        }
        break;
    case 0xa8:
        if (flag_4d) {
            out->kind = OA_INST_ACT_SAT_LINKS;
            out->navmsg = 0x3c;
        }
        break;
    case 0xa9:
        if (flag_4d) {
            out->kind = OA_INST_ACT_SAT_EXTRA;
            out->navmsg = 0x3e;
        }
        break;
    case 0x8e:
    case 0x8f:
        if (usb_present)
            out->kind = OA_INST_ACT_USB_OP;
        break;
    default:
        break;
    }
    return 0;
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

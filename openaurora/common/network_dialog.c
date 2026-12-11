/* IPMultipleDeviceSettingsDialog catalogue, transcribed from
 * initialiseFields @0xe738cc (see network_dialog.h). Slot order is the
 * firmware loop order; slot 0 is the switch default (id 0). */
#include <errno.h>
#include <string.h>

#include "openaurora/network_dialog.h"

static int present(const oa_network_flags *f, int slot)
{
    switch (slot) {
    case 0:
        return 1; /* NETWORK_TYPE always built */
    case 1:
        return f->state == 1 && !f->fti_incomplete;
    case 2:
        return f->any_profile_saved && !f->fti_incomplete;
    case 3:
        return f->state == 1 && f->wps_available != 0;
    case 4:
        return f->state != 3;
    case 5:
        return f->state != 3;
    case 6:
        return f->customer_tpvision != 0;
    case 7:
        return f->state != 3 && f->wake_enabled != 0;
    default:
        return 0;
    }
}

int oa_network_flags_default(oa_network_flags *out)
{
    if (!out)
        return -EINVAL;
    memset(out, 0, sizeof *out);
    out->state = 1;
    out->fti_incomplete = 0;
    out->any_profile_saved = 0;
    out->wps_available = 0;
    out->customer_tpvision = 0;
    out->wake_enabled = 0;
    out->wake_on = 0;
    out->devices[0] = 1;
    out->device_count = 1;
    return 0;
}

int oa_network_resolve(int slot, const oa_network_flags *flags,
                       oa_network_row *out)
{
    static const char *const type_labels[3] = {
        "IP_WIRED_DEVICE", "IP_WIRELESS_DEVICE", "WIFI_DIRECT"
    };
    if (!flags || !out || slot < 0 || slot >= OA_NETWORK_SLOTS)
        return -EINVAL;
    if (!present(flags, slot))
        return -ENOENT;
    memset(out, 0, sizeof *out);
    switch (slot) {
    case 0: {
        unsigned n = 0;
        out->id = 0;
        out->type = OA_NETWORK_TYPE_SELECTION;
        out->label = "NETWORK_TYPE";
        for (unsigned i = 0; i < flags->device_count && n < 16; i++) {
            int t = flags->devices[i];
            if (t < 0 || t > 2)
                continue;
            out->values[n].value = t;
            out->values[n].label = type_labels[t];
            n++;
        }
        out->values[n].value = 3;
        out->values[n].label = "DISABLED";
        out->value_count = n + 1;
        break;
    }
    case 1:
        out->id = 1;
        out->type = OA_NETWORK_TYPE_BUTTON;
        out->label = "SCAN_WIRELESS_NETWORKS";
        break;
    case 2:
        out->id = 2;
        out->type = OA_NETWORK_TYPE_BUTTON;
        out->label = "DISCONNECT";
        break;
    case 3:
        out->id = 3;
        out->type = OA_NETWORK_TYPE_BUTTON;
        out->label = "WPS_EASY_SETUP";
        break;
    case 4:
        out->id = 4;
        out->type = OA_NETWORK_TYPE_BUTTON;
        out->label = "INTERNET_SPEED_TEST";
        break;
    case 5:
        out->id = 0x5c;
        out->type = OA_NETWORK_TYPE_BUTTON;
        out->label = "ADVANCE_SETTINGS";
        break;
    case 6:
        out->id = 6;
        out->type = OA_NETWORK_TYPE_BUTTON;
        out->label = "MAIN_CLEAR_APPS_MEMORY";
        break;
    case 7:
        out->id = 7;
        out->type = OA_NETWORK_TYPE_SELECTION;
        out->label = "WAKE_ON";
        out->values[0].value = 0;
        out->values[0].label = "OFF";
        out->values[1].value = 1;
        out->values[1].label = "ON";
        out->value_count = 2;
        break;
    }
    return 0;
}

int oa_network_visible_count(const oa_network_flags *flags)
{
    int n = 0;
    if (!flags)
        return -EINVAL;
    for (int slot = 0; slot < OA_NETWORK_SLOTS; slot++)
        if (present(flags, slot))
            n++;
    return n;
}

int oa_network_visible_slot(const oa_network_flags *flags,
                            unsigned visible_index)
{
    if (!flags)
        return -1;
    for (int slot = 0; slot < OA_NETWORK_SLOTS; slot++) {
        if (!present(flags, slot))
            continue;
        if (visible_index == 0)
            return slot;
        visible_index--;
    }
    return -1;
}

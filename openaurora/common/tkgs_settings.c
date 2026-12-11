/* TkgsSettingsMenuDialog catalogue; see tkgs_settings.h. */
#include "openaurora/tkgs_settings.h"

#include <errno.h>
#include <string.h>

int oa_tkgs_resolve(int slot, int downloaded, oa_tkgs_row *out)
{
    static const oa_tkgs_row cat[] = {
        { 0, "TKGS_START_UPDATE", OA_TKGS_TYPE_BUTTON, { 0, 0, 0 }, 0, 1 },
        { 1, "TKGS_OPERATING_MODE", OA_TKGS_TYPE_CHOICE,
          { "TKGS_AUTOMOTIC", "TKGS_CUSTOMIZABLE", "TKGS_OFF" }, 3, 1 },
        { 2, "TKGS_UPDATE_FREQ", OA_TKGS_TYPE_BUTTON, { 0, 0, 0 }, 0, 1 },
        { 3, "TKGS_PREFERRED_LIST", OA_TKGS_TYPE_BUTTON, { 0, 0, 0 }, 0, 0 },
        { 4, "TKGS_RESET_LIST_VERSION", OA_TKGS_TYPE_BUTTON, { 0, 0, 0 }, 0, 1 },
    };
    if (!out || slot < 0 || slot >= OA_TKGS_SLOTS)
        return -EINVAL;
    *out = cat[slot];
    if (slot == 3)
        out->selectable = downloaded != 0;
    return 0;
}

int oa_tkgs_select_action(int item_id, int scan_in_progress)
{
    if (scan_in_progress)
        return OA_TKGS_ACT_NONE;
    switch (item_id) {
    case 0:
        return OA_TKGS_ACT_NAVMSG_2F;
    case 2:
        return OA_TKGS_ACT_NAVMSG_30;
    case 3:
        return OA_TKGS_ACT_NAVMSG_31;
    case 4:
        return OA_TKGS_ACT_RESET_VERSION;
    default:
        return OA_TKGS_ACT_NONE;
    }
}

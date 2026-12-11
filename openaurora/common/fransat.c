/* FransatMenuDialog catalogue; see fransat.h. */
#include "openaurora/fransat.h"

#include <errno.h>

int oa_fransat_resolve(int slot, oa_fransat_row *out)
{
    static const oa_fransat_row cat[] = {
        { 0xd5, "PARENTAL_CONTROL" },
        { 0xd6, "SYSTEM_INFORMATION" },
        { 0xd7, "RECEPTION_INFORMATION" },
        { 0xd8, "CAS_MODULE" },
        { 0xd9, "UPGRADE" },
    };
    if (!out || slot < 0 || slot >= OA_FRANSAT_SLOTS)
        return -EINVAL;
    *out = cat[slot];
    return 0;
}

int oa_fransat_action(int item_id)
{
    switch (item_id) {
    case 0xd5:
        return OA_FRANSAT_ACT_PARENTAL;
    case 0xd6:
        return OA_FRANSAT_ACT_SYSTEM_INFO;
    case 0xd7:
        return OA_FRANSAT_ACT_CHANNEL_LIST;
    case 0xd8:
        return OA_FRANSAT_ACT_CAS;
    case 0xd9:
        return OA_FRANSAT_ACT_UPGRADE;
    default:
        return OA_FRANSAT_ACT_NONE;
    }
}

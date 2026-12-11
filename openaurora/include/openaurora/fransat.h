/* FransatMenuDialog catalogue + dispatch.
 * Recovered from initialiseFields @0xdb2ae8 and
 * doNavigateFransatMenu @0xd26d18 (aurora MD5
 * 64c252340d3af6c5d66072611b7bad7a). Five ungated type-4 items:
 *   0xd5 PARENTAL_CONTROL      -> parental control menu (true)
 *   0xd6 SYSTEM_INFORMATION    -> system information menu (true)
 *   0xd7 RECEPTION_INFORMATION -> channel list menu (true)
 *   0xd8 CAS_MODULE            -> conditional access menu (false)
 *   0xd9 UPGRADE               -> UpgradeOptionsDialog modal
 * The navigator bails while recording (menu id 0x2f). */
#ifndef OPENAURORA_FRANSAT_H
#define OPENAURORA_FRANSAT_H

#include <stddef.h>

#define OA_FRANSAT_SLOTS 5

typedef struct {
    int id;
    const char *label;
} oa_fransat_row;

enum {
    OA_FRANSAT_ACT_NONE = 0,
    OA_FRANSAT_ACT_PARENTAL,
    OA_FRANSAT_ACT_SYSTEM_INFO,
    OA_FRANSAT_ACT_CHANNEL_LIST,
    OA_FRANSAT_ACT_CAS,
    OA_FRANSAT_ACT_UPGRADE,
};

int oa_fransat_resolve(int slot, oa_fransat_row *out);
int oa_fransat_action(int item_id);

#endif /* OPENAURORA_FRANSAT_H */

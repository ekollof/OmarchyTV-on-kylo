/* TkgsSettingsMenuDialog catalogue + Select dispatch.
 * Recovered from initialiseFields @0xdaea00 and onSelectPress
 * @0xdae8b8 (aurora MD5 64c252340d3af6c5d66072611b7bad7a). Five
 * slots, no gates:
 *   0 TKGS_START_UPDATE (button)         -> navmsg 0x2f
 *   1 TKGS_OPERATING_MODE (type 2; values TKGS_AUTOMOTIC=0,
 *     TKGS_CUSTOMIZABLE=1, TKGS_OFF=2; current from
 *     getTkgsOperatingMode())
 *   2 TKGS_UPDATE_FREQ (button)          -> navmsg 0x30
 *   3 TKGS_PREFERRED_LIST (button; value = preferred service list
 *     name; selectable iff a list is downloaded) -> navmsg 0x31
 *   4 TKGS_RESET_LIST_VERSION (button; value = list version text)
 *     -> resetServiceListVersion, button text becomes "0"
 * Select is ignored while a TKGS scan is in progress. */
#ifndef OPENAURORA_TKGS_SETTINGS_H
#define OPENAURORA_TKGS_SETTINGS_H

#include <stddef.h>

#define OA_TKGS_SLOTS 5
#define OA_TKGS_TYPE_BUTTON 4
#define OA_TKGS_TYPE_CHOICE 2

typedef struct {
    int id;
    const char *label;
    int type;              /* OA_TKGS_TYPE_* */
    const char *values[3]; /* choice labels (slot 1 only) */
    int value_count;
    int selectable;
} oa_tkgs_row;

enum {
    OA_TKGS_ACT_NONE = 0,
    OA_TKGS_ACT_NAVMSG_2F,
    OA_TKGS_ACT_NAVMSG_30,
    OA_TKGS_ACT_NAVMSG_31,
    OA_TKGS_ACT_RESET_VERSION,
};

int oa_tkgs_resolve(int slot, int downloaded, oa_tkgs_row *out);
int oa_tkgs_select_action(int item_id, int scan_in_progress);

#endif /* OPENAURORA_TKGS_SETTINGS_H */

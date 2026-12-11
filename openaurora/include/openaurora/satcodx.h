/* SatcoDxDialog catalogue + navigator dispatch.
 * Recovered from initialiseFields @0xda38b4, onSelectPress
 * @0xda37d4 and doNavigateSatcoDXDialog @0xd1a0d8 (aurora MD5
 * 64c252340d3af6c5d66072611b7bad7a). Two ungated type-4 items:
 *   index 0 / id 0xab UPLOAD_SATCODX   -> dialog result 0 ->
 *     SatcoDXHelper::uploadSatcoDXData(false)
 *   index 1 / id 0xac DOWNLOAD_SATCODX -> dialog result 1 ->
 *     SatcoDXHelper::displaySatcodxList()
 * onSelectPress ends the dialog with the selected INDEX (not id)
 * and records menu 0x39 state. Navigator: when the (this+0x28)
 * vt+0x50 ready check fails it closes tab dialogs and shows an
 * AutoMessagePrompt instead; result 0x29a returns to
 * SatelliteSettingsDialog (menu 0x39 item 2); other results
 * reset menu item 0x3c and close tab dialogs. */
#ifndef OPENAURORA_SATCODX_H
#define OPENAURORA_SATCODX_H

#include <stddef.h>

#define OA_SATCODX_SLOTS 2

typedef struct {
    int id;
    const char *label;
} oa_satcodx_row;

enum {
    OA_SATCODX_ACT_NONE = 0,
    OA_SATCODX_ACT_UPLOAD, /* SatcoDXHelper::uploadSatcoDXData(false) */
    OA_SATCODX_ACT_DISPLAY_LIST,
    OA_SATCODX_ACT_PROMPT, /* not ready: AutoMessagePrompt path */
    OA_SATCODX_ACT_BACK_SETTINGS,
};

int oa_satcodx_resolve(int slot, oa_satcodx_row *out);
/* Navigator dispatch for a dialog result (already an index 0/1
 * for Select; 0x29a back). satellite_ready models vt+0x50. */
int oa_satcodx_action(int dialog_result, int satellite_ready);

#endif /* OPENAURORA_SATCODX_H */

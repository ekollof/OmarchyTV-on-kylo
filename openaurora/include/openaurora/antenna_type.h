/* InstallationAntennaTypeDialog catalogue + navigator dispatch.
 * Recovered from initialiseFields @0xda2360 and
 * doNavigateAntennaInstallationDialog @0xd199b0 (aurora MD5
 * 64c252340d3af6c5d66072611b7bad7a). Two type-2 rows:
 *   0 ANTENNA_TYPE: ANTENNA_TYPE_DIRECT(0), ANTENNA_TYPE_UNICABLE(1,
 *     gated by a parental-object byte), ANTENNA_TYPE_DISEQC_SWITCH(2);
 *     current at this+0xb08.
 *   1 VERSION: DISEQC_VERSION_1_0(0), DISEQC_VERSION_1_1(1); whole
 *     row gated by (this+0xb0c) vt+0x5c; current at this+0xb18.
 * Navigator dispatch on the current antenna type word
 * ((this+0x28) vt+0x54): 0 -> AntennaSettingsDirectDialog,
 * 1 -> AntennaSettingsUnicableDialog, 2 ->
 * AntennaSettingsDiseqcSwitchDialog, anything else (incl. 3) ->
 * SatelliteAutoSearchDialog with operator-profile exit/select
 * around it. Post-dialog fixups (network-type/channel-list-mode
 * writes on result -10) are deferred. */
#ifndef OPENAURORA_ANTENNA_TYPE_H
#define OPENAURORA_ANTENNA_TYPE_H

#include <stddef.h>

#define OA_ANTENNA_SLOTS 2
#define OA_ANTENNA_TYPE_DIRECT 0
#define OA_ANTENNA_TYPE_UNICABLE 1
#define OA_ANTENNA_TYPE_DISEQC 2

typedef struct {
    int id;
    const char *label;
    const char *values[3];
    int value_ids[3]; /* vendor SettingValue ids (not renumbered) */
    int value_count;
    int current; /* selected index into values[] */
} oa_antenna_type_row;

typedef struct {
    int unicable_available; /* middle value gate (parental byte) */
    int version_available;  /* slot-1 gate (vt+0x5c) */
    int current_type;       /* this+0xb08 */
    int current_version;    /* this+0xb18 */
} oa_antenna_type_flags;

enum {
    OA_ANTENNA_DIALOG_NONE = 0,
    OA_ANTENNA_DIALOG_DIRECT,
    OA_ANTENNA_DIALOG_UNICABLE,
    OA_ANTENNA_DIALOG_DISEQC,
    OA_ANTENNA_DIALOG_AUTOSEARCH,
};

int oa_antenna_type_flags_default(oa_antenna_type_flags *out);
int oa_antenna_type_resolve(int slot, const oa_antenna_type_flags *flags,
                            oa_antenna_type_row *out);
int oa_antenna_type_visible_count(const oa_antenna_type_flags *flags);
int oa_antenna_type_dialog_for(int antenna_type);

#endif /* OPENAURORA_ANTENNA_TYPE_H */

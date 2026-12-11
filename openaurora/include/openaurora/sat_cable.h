/* InstallationDualSatelliteCableSelectionDialog flow.
 * Recovered from init @0xda3438, onSelectPress @0xda3190,
 * updateInformationText @0xda30fc and
 * doNavigateSatCableInstallationDialog @0xd13d8c (aurora MD5
 * 64c252340d3af6c5d66072611b7bad7a):
 *  - Entry is a silent no-op unless multi-tuner is supported.
 *  - Title: SATELLITE_TUNER_CONFIGURATION, or
 *    FIRST_TIME_INSTALLATION when the (demo+0x328) vt+0x15c
 *    check passes.
 *  - Selection box: SINGLE(0) / DUAL(1), seeded from
 *    getDualSatelliteCableInstalled; info text follows the
 *    selection (ONE_RECORDING_AT_A_TIME / TWO_RECORDINGS_ALLOWED).
 *  - Select: DUAL enables tuner network type 0x22 on the last
 *    valid secondary tuner, SINGLE disables it; persists the pref
 *    + writeToNVRAM; dialog result 0.
 *  - Navigator result 0: if the pre-dialog changed-possible flag
 *    (vt+0x50 ready && vt+0x54 == 1 && !dual-selected-before) and
 *    dual is now selected -> navmsg 0x3c; else navmsg 2 or 0x10
 *    by the vt+0x8c check. Result 0x29a with param replays the
 *    parent-menu key (menu 0x38 item 3). */
#ifndef OPENAURORA_SAT_CABLE_H
#define OPENAURORA_SAT_CABLE_H

enum {
    OA_SATCABLE_ACT_NONE = 0,
    OA_SATCABLE_ACT_NAVMSG_3C,
    OA_SATCABLE_ACT_NAVMSG_2,
    OA_SATCABLE_ACT_NAVMSG_10,
    OA_SATCABLE_ACT_PARENT_REPLAY,
};

/* Title key: vt15c_nonzero != 0 selects FIRST_TIME_INSTALLATION. */
const char *oa_sat_cable_title_key(int vt15c_nonzero);
/* Entry gate: multi-tuner support required. */
int oa_sat_cable_entry_allowed(int multi_tuner_supported);
/* Info text key for selection 0 (single) / 1 (dual). */
const char *oa_sat_cable_info_key(int selection);
/* Tuner network-type action on Select: 1 enable (dual), 0 disable. */
int oa_sat_cable_enable_network_type(int selection);
/* Navigator result-0 dispatch. */
int oa_sat_cable_result_action(int result, int from_param,
                               int changed_possible, int dual_now,
                               int vt8c_nonzero);

#endif /* OPENAURORA_SAT_CABLE_H */

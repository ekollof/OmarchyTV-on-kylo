/* SatelliteSettingsDialog catalogue + dispatch.
 * Recovered from initialiseFields @0xda7adc,
 * doNavigateSatelliteSettingsDialog @0xd19358 and
 * DialogNavigator::handleInstallationMenuResult @0xd124f4
 * (aurora MD5 64c252340d3af6c5d66072611b7bad7a). Entry chain:
 * Installation SATELLITE_SETTINGS (0xa6) -> navmsg 0x3d -> this
 * dialog (seeded with getLastSelectedSatelliteSettingsMeuItem).
 * Four type-4 rows:
 *   0xa7 SATELLITE_LIST               -> navmsg 0x3b
 *   0xa8 ANTENNA_INSTALLATION         -> navmsg 0x3c when the
 *     (this+0x28) vt+0x50 satellite check passes, else the inline
 *     InstallationAntennaTypeDialog flow (deferred here)
 *   0xaa SATCODX                      -> navmsg 0x3f (gate flag
 *     this+0x11b)
 *   0xa9 SATELLITE_TUNER_CONFIGURATION -> navmsg 0x3e (gate
 *     NovoTunerConfiguration::isMultiTunerSupported())
 * The Installation-level 0xa6 arm itself is gated by navigator
 * flag byte 0x4d and, when flag 0x4f is set, by tuner recording
 * status (busy prompt) — see installation_menu action resolver. */
#ifndef OPENAURORA_SATELLITE_SETTINGS_H
#define OPENAURORA_SATELLITE_SETTINGS_H

#include <stddef.h>

#define OA_SATELLITE_SLOTS 4

typedef struct {
    int id;
    const char *label;
} oa_satellite_settings_row;

typedef struct {
    int f_11b;        /* this+0x11b gate for SATCODX (0xaa) */
    int multi_tuner;  /* isMultiTunerSupported gate for 0xa9 */
} oa_satellite_settings_flags;

enum {
    OA_SAT_ACT_NONE = 0,
    OA_SAT_ACT_NAVMSG_3B, /* 0xa7 satellite list */
    OA_SAT_ACT_NAVMSG_3C, /* 0xa8 antenna installation (ready) */
    OA_SAT_ACT_ANTENNA_INLINE, /* 0xa8 (not ready) deferred flow */
    OA_SAT_ACT_NAVMSG_3E, /* 0xa9 tuner configuration */
    OA_SAT_ACT_NAVMSG_3F, /* 0xaa SATCODX */
};

int oa_satellite_settings_flags_default(oa_satellite_settings_flags *out);
int oa_satellite_settings_resolve(int slot,
                                  const oa_satellite_settings_flags *flags,
                                  oa_satellite_settings_row *out);
int oa_satellite_settings_visible_count(
    const oa_satellite_settings_flags *flags);
int oa_satellite_settings_visible_slot(
    const oa_satellite_settings_flags *flags, unsigned visible_index);

/* satellite_ready models the (this+0x28) vt+0x50 check. */
int oa_satellite_settings_action(int item_id, int satellite_ready);

#endif /* OPENAURORA_SATELLITE_SETTINGS_H */

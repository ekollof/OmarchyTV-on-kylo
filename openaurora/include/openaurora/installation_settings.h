/* InstallationSettingsMenuDialog catalogue.
 * Recovered from initialiseFields @0xd297e0 (aurora MD5
 * 64c252340d3af6c5d66072611b7bad7a): a two-slot loop building
 * type-2 SettingItems with binary values:
 *   slot 0: STANDBY_SEARCH_STR, values OFF(0)/ON(1); gate: DemoApp
 *     predicate (vt+0xd8 on the this+0x4a0 object) && this+0x4b7.
 *     Persisted by updateStandbySearch @0xd296b8 via vt+0x80.
 *   slot 1: DYNAMIC_CHANNEL_UPDATE_STR, values DISABLED(0)/
 *     ENABLED(1); gate: this+0x4c8. Persisted by
 *     updateDynamicChannelUpdateSetting @0xd29724 via vt+0x1cc.
 * Both setters also cache the value into item+0x20. The vendor DB
 * key names behind the vt setters are not recovered; consumers may
 * persist under their own keys. */
#ifndef OPENAURORA_INSTALLATION_SETTINGS_H
#define OPENAURORA_INSTALLATION_SETTINGS_H

#include <stddef.h>

typedef struct {
    int id;                    /* 0 standby search, 1 dynamic update */
    const char *label;         /* lookup key */
    const char *value0;        /* lookup key for value 0 */
    const char *value1;        /* lookup key for value 1 */
    int current;               /* current value slot (this+0x4ca/0x4c9) */
    const char *persist_key;   /* consumer persistence key */
} oa_installation_settings_row;

typedef struct {
    int demo_predicate; /* DemoApp vt+0xd8 gate for slot 0 */
    int f_4b7;          /* this+0x4b7 gate for slot 0 */
    int f_4c8;          /* this+0x4c8 gate for slot 1 */
} oa_installation_settings_flags;

#define OA_INSTALLATION_SETTINGS_SLOTS 2

/* Defaults: documented assumption that all gates present (2 rows). */
int oa_installation_settings_flags_default(
    oa_installation_settings_flags *out);

/* Resolve slot 0/1. -ENOENT when its gate fails. */
int oa_installation_settings_resolve(
    int slot, const oa_installation_settings_flags *flags,
    int current0, int current1, oa_installation_settings_row *out);

int oa_installation_settings_visible_count(
    const oa_installation_settings_flags *flags);

int oa_installation_settings_visible_slot(
    const oa_installation_settings_flags *flags, unsigned visible_index);

#endif /* OPENAURORA_INSTALLATION_SETTINGS_H */

#ifndef OPENAURORA_SYSTEM_MENU_H
#define OPENAURORA_SYSTEM_MENU_H

#include <stddef.h>

#ifdef __cplusplus
extern "C" {
#endif

/*
 * Stock system-tab menu, recovered from
 * SettingsListMenuDialog::initialiseFields @0xeacde5 (loop over slots
 * 0..11 building type-4 button SettingItems; slot 0 is the switch
 * default). TabDialog::showSubMenu @0xd6f140 maps tab 4 (System) to
 * this dialog. Labels are the firmware string-pool literals/keys.
 * No I/O.
 */
typedef struct {
    int id;
    int type; /* always 4 (button) in this catalogue */
    const char *label;
} oa_system_menu_row;

/* Feature gates of initialiseFields, as explicit inputs. */
typedef struct {
    int f_condacc;        /* this+0x4ae (slot 0) */
    int f_privacy;        /* this+0x4b2 (slot 2) */
    int f_parental_base;  /* this+0x4ab == 0 (slots 3 and 11) */
    int f_datetime;       /* this+0x4ac (slot 4) */
    int f_sources;        /* this+0x4bc (slot 5) */
    int f_accessibility;  /* this+0x4ad (slot 6) */
    int f_netflix;        /* this+0x4af (slot 7) */
    int f_samba;          /* this+0x4b0 (slot 8) */
    int f_voice;          /* this+0x4b1 (slot 10) */
    int device_settings;  /* isDeviceSettingsAvailable() (slot 9) */
    int rc_type_20;       /* remote type == 0x14 hides slot 3 */
} oa_system_menu_flags;

#define OA_SYSTEM_MENU_SLOTS 12
#define OA_SYSTEM_MENU_TYPE_BUTTON 4

/* Documented assumptions pending on-TV verification: every feature gate
 * present except f_parental_base (this+0x4ab == 0 so slots 3 and 11
 * show), device settings available, remote type not 0x14.
 * -EINVAL for NULL. */
int oa_system_menu_flags_default(oa_system_menu_flags *out);

/* Resolve one catalogue slot (0..11 in firmware loop order; slot 0 is
 * the switch default). 0 ok, -EINVAL for bad arguments, -ENOENT when
 * the gate fails. */
int oa_system_menu_resolve(int slot, const oa_system_menu_flags *flags,
                           oa_system_menu_row *out);

/* Number of visible slots under the flags, or -EINVAL for NULL. */
int oa_system_menu_visible_count(const oa_system_menu_flags *flags);

/* Catalogue slot of the n-th visible row (0-based), or -1. */
int oa_system_menu_visible_slot(const oa_system_menu_flags *flags,
                                unsigned visible_index);

#ifdef __cplusplus
}
#endif

#endif

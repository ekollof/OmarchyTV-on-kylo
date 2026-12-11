#ifndef OPENAURORA_INSTALLATION_MENU_H
#define OPENAURORA_INSTALLATION_MENU_H

#include <stddef.h>

#ifdef __cplusplus
extern "C" {
#endif

/*
 * Stock installation-tab menu, recovered from
 * InstallationSettingsListDialog::initialiseFields @0xd2a5cd (loop over
 * slots 0..14 building type-4 button SettingItems, then an unconditional
 * FIRST_TIME_INSTALLATION item appended after the loop). The whole loop
 * is gated by a DemoApp predicate (vt+0x260+0xd8); slots 2/3 are
 * unconditional inside it. TabDialog::showSubMenu @0xd6f140 maps tab 3
 * to this dialog. Labels are firmware string-pool literals/keys. No I/O.
 */
typedef struct {
    int id;
    int type; /* always 4 (button) in this catalogue */
    const char *label;
} oa_installation_menu_row;

typedef struct {
    int list_enabled;       /* outer DemoApp predicate */
    int f_slot0;            /* this+0x4b1 */
    int f_slot1;            /* this+0x4b7 */
    int f_slot4;            /* this+0x4ce */
    int f_slot5;            /* this+0x117 */
    int f_slot6;            /* this+0x115 */
    int f_slot7;            /* this+0x4cd */
    int f_slot8;            /* this+0x4cf */
    int f_slot9;            /* this+0x4b5 */
    int f_slot10;           /* this+0x4bd */
    int f_slot11_12;        /* this+0x4cc */
    int f_slot13;           /* this+0x4be */
    int f_slot14;           /* this+0x4d0 */
} oa_installation_menu_flags;

#define OA_INSTALLATION_MENU_SLOTS 16
#define OA_INSTALLATION_MENU_TYPE_BUTTON 4

/* Documented assumptions pending on-TV verification: outer predicate
 * true and every slot gate present (16 visible). -EINVAL for NULL. */
int oa_installation_menu_flags_default(oa_installation_menu_flags *out);

/* Resolve one catalogue slot (0..14 loop slots, 15 = appended
 * FIRST_TIME_INSTALLATION). 0 ok, -EINVAL for bad arguments, -ENOENT
 * when a gate fails. */
int oa_installation_menu_resolve(int slot,
                                 const oa_installation_menu_flags *flags,
                                 oa_installation_menu_row *out);

/* Number of visible slots under the flags, or -EINVAL for NULL. */
int oa_installation_menu_visible_count(
    const oa_installation_menu_flags *flags);

/* Catalogue slot of the n-th visible row (0-based), or -1. */
int oa_installation_menu_visible_slot(const oa_installation_menu_flags *flags,
                                      unsigned visible_index);

#ifdef __cplusplus
}
#endif

#endif

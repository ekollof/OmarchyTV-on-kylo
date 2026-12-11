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

/*
 * Select routing recovered from DialogNavigator::
 * handleInstallationMenuResult @0xd124f4 (called by
 * DemoApp::handleInstallationMenuResult @0xccc8a0 from
 * InstallationSettingsListDialog::onSelectPress @0xd2a40c). Every
 * selection also logs item 0x14 up front; the navigate arms log
 * 0x18..0x1e. DialogNavigator flag bytes gate the satellite family:
 * this+0x4d gates POLSAT (0x64) and 0xa6..0xa9; this+0x4f selects the
 * recording-status check for 0xa6. USB export/import (0x8e/0x8f) runs
 * doChannelListUsbOperations only when the vt+0x10 probe on the
 * (this+8)+0x314 object reports a device (local_285c != 0).
 */
typedef enum {
    OA_INST_ACT_NONE = 0,
    OA_INST_ACT_AUTO_SEARCH,        /* 0x55 doNavigateAutoInstallationMenu */
    OA_INST_ACT_FIRST_TIME,         /* 0x50 doNavigateFirstTimeInstallationDialog */
    OA_INST_ACT_NETWORK_SEARCH,     /* 0x5a doNavigateNetworkSearchDialog */
    OA_INST_ACT_MANUAL_SEARCH,      /* 0x5f doNavigateManualSearchMenu(false,false) */
    OA_INST_ACT_SIGNAL_INFO,        /* 0x60 doNavigateSignalInformationMenu */
    OA_INST_ACT_INSTALL_SETTINGS,   /* 0x61 doNavigateInstallationSettingsMenu */
    OA_INST_ACT_FINE_TUNE,          /* 0x62 doNavigateFineTuneMenu */
    OA_INST_ACT_TKGS,               /* 0xd2 doNavigateTkgsSettingsMenu */
    OA_INST_ACT_FRANSAT,            /* 0xd4 doNavigateFransatMenu */
    OA_INST_ACT_PIN_CHANGE,         /* 0xe6 doCGVPasswordChange */
    OA_INST_ACT_CLEAR_SERVICES,     /* 99 navmsg 0x4e */
    OA_INST_ACT_POLSAT,             /* 100 navmsg 0x87 (gated 0x4d) */
    OA_INST_ACT_NETWORK_LIST,       /* 0xa1 navmsg 0x24 */
    OA_INST_ACT_SAT_CARRIER,        /* 0xa7 navmsg 0x3b (gated 0x4d) */
    OA_INST_ACT_SAT_LINKS,          /* 0xa8 navmsg 0x3c (gated 0x4d) */
    OA_INST_ACT_SAT_SETTINGS,       /* 0xa6 navmsg 0x3d (gated 0x4d) */
    OA_INST_ACT_SAT_EXTRA,          /* 0xa9 navmsg 0x3e (gated 0x4d) */
    OA_INST_ACT_USB_OP,             /* 0x8e/0x8f doChannelListUsbOperations */
    OA_INST_ACT_PROMPT_BUSY,        /* 0xa6 while recording (modal prompt) */
} oa_installation_action_kind;

typedef struct {
    int kind;      /* oa_installation_action_kind */
    int navmsg;    /* DialogNavigationMessage id, or 0 */
    int log_code;  /* vendor logSelectedItem code for navigate arms, or 0 */
} oa_installation_action;

/* recording_status: NovoTunerConfiguration::getTunersRecordingStatus
 * (1 or 4 = busy). usb_present: the export/import device probe.
 * Unknown ids and gated-off satellite ids resolve to NONE. */
int oa_installation_menu_action(int item_id, int flag_4d, int flag_4f,
                                int recording_status, int usb_present,
                                oa_installation_action *out);

/* Catalogue slot of the n-th visible row (0-based), or -1. */
int oa_installation_menu_visible_slot(const oa_installation_menu_flags *flags,
                                      unsigned visible_index);

#ifdef __cplusplus
}
#endif

#endif

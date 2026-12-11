#ifndef OPENAURORA_NETWORK_DIALOG_H
#define OPENAURORA_NETWORK_DIALOG_H

#include <stddef.h>

#ifdef __cplusplus
extern "C" {
#endif

/*
 * Stock Netwerk tab dialog, recovered from
 * IPMultipleDeviceSettingsDialog::initialiseFields @0xe738cc (loop over
 * slots 0..7). TabDialog::showSubMenu @0xd6f140 creates it only when
 * NovoConnectivityConfiguration::getWifiAvailability() is nonzero.
 * State is the connectivity object's network-type enum (vt+0x20):
 * 0 wired, 1 wireless, 2 wifi-direct, 3 disabled. Slot 0 values are
 * built from the device list (per-device predicates already applied
 * by the provider) plus a trailing (3, DISABLED). Labels are firmware
 * string-pool literals/keys. No I/O.
 */
typedef struct {
    int value;
    const char *label;
} oa_network_value;

typedef struct {
    int id;
    int type; /* 2 selection, 4 button */
    const char *label;
    oa_network_value values[17];
    unsigned value_count;
} oa_network_row;

typedef struct {
    int state;              /* connectivity vt+0x20 */
    int fti_incomplete;     /* !getFTICompleted (dialog this+0xca08) */
    int any_profile_saved;  /* isAnyWiFiProfileSaved() */
    int wps_available;      /* connectivity vt+0x8c != 0 */
    int customer_tpvision;  /* customer name == "TPVISION" */
    int wake_enabled;       /* isWakeOnEnabled() */
    int wake_on;            /* getWakeOnNetworkSettings() */
    int devices[16];        /* included device types (0/1/2) */
    unsigned device_count;
} oa_network_flags;

#define OA_NETWORK_SLOTS 8
#define OA_NETWORK_TYPE_SELECTION 2
#define OA_NETWORK_TYPE_BUTTON 4

/* Documented assumptions pending on-TV verification: wireless state,
 * FTI completed, no saved profile, WPS unavailable, non-TPVISION
 * customer, wake-on disabled, one wireless device present.
 * -EINVAL for NULL. */
int oa_network_flags_default(oa_network_flags *out);

/* Resolve one catalogue slot (0..7 in firmware loop order; slot 0 is
 * the switch default). 0 ok, -EINVAL for bad arguments, -ENOENT when
 * the gate fails. */
int oa_network_resolve(int slot, const oa_network_flags *flags,
                       oa_network_row *out);

/* Number of visible slots under the flags, or -EINVAL for NULL. */
int oa_network_visible_count(const oa_network_flags *flags);

/* Catalogue slot of the n-th visible row (0-based), or -1. */
int oa_network_visible_slot(const oa_network_flags *flags,
                            unsigned visible_index);

#ifdef __cplusplus
}
#endif

#endif

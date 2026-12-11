/* Paired-device persistence in the vendor XML format.
 * Recovered from BluetoothPairedDeviceDB::writeBluetoothPairedDevice-
 * DBToXml @0x9ce27c / readBluetoothPairedDeviceDBFromXml @0x9ce8a0
 * (aurora MD5 64c252340d3af6c5d66072611b7bad7a), file
 * /conf/BTPairedDevicesDB.xml:
 *   <?xml version="1.0" encoding="UTF-8" standalone="yes"?>
 *   <bt_devices><device value="N">
 *     <bd_addr>%02X:x6</bd_addr><device_name>..</device_name>
 *     <class_of_device>%02X:%02X:%02X</class_of_device>  (struct bytes
 *     0xff,0x100,0x101; our entry cod[0..2] in the same order)
 *     <available_services>0x%08X</available_services>
 *     <trusted_services>0x%08X</trusted_services>
 *     <is_default_hs>%d</is_default_hs><stored>%d</stored>
 *     <link_key_present>%d</link_key_present>
 *     <link_key>13 x %02X</link_key>  (vendor format has 13 slots)
 *     <key_type>%d</key_type><io_cap>%d</io_cap>
 *     <pid>0x%04X</pid><vid>0x%04X</vid><version>0x%04X</version>
 *     <features>8 x %02X</features><lmp_version>%d</lmp_version>
 *   </device></bt_devices>
 * Fields this tree cannot know (link key, services, identifiers) are
 * written as zeros, which the vendor reader parses fine. The reader
 * matches tags by name (vendor reads positionally; same element
 * order is emitted, so files are interchangeable).
 *
 * Mode split mirrors BluetoothController::getPairedDevicesDB
 * @0x9d2b2c: an entry matches param P when P == 0xfc, or
 * (cod[2] & 0xfc) == P, or (cod[1] & 0x1f) == P. The dialog passes
 * 0 (audio) / 0x8c (remote). */
#ifndef OPENAURORA_BLUETOOTH_DB_H
#define OPENAURORA_BLUETOOTH_DB_H

#include <stddef.h>
#include <stdint.h>

#define OA_BT_DB_MAX 16
#define OA_BT_NAME_MAX 32

typedef struct {
    uint8_t addr[6];
    char name[OA_BT_NAME_MAX];
    uint8_t cod[3];
} oa_bt_db_entry;

/* 1 when the entry belongs to mode param (0 audio / 0x8c remote). */
int oa_bt_db_matches_mode(const uint8_t cod[3], int param);

/* Load entries from path. Returns entry count (>=0); a missing file
 * yields 0. Malformed known fields are skipped per-device. */
int oa_bt_db_load(const char *path, oa_bt_db_entry *out, unsigned max);

/* Save entries in vendor format, atomically via "<path>.tmp" + rename
 * in the same directory. 0 on success, negative errno otherwise. */
int oa_bt_db_save(const char *path, const oa_bt_db_entry *entries,
                  unsigned count);

#endif /* OPENAURORA_BLUETOOTH_DB_H */

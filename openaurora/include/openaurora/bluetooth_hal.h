/* Bluetooth HAL client over the vendor Broadcom BSA stack (libbsa.so).
 * Recovered from aurora.elf ICE layer (MD5 64c252340d3af6c5d66072611b7bad7a):
 * ICE_BluetoothStartDiscovery (@0x7c8314) fills a BSA_DiscStart param via
 * BSA_DiscStartInit, then word0=mode, word1=bluetooth_discovey_callback
 * (@0x7c77ec), word2=0x14, and calls BSA_DiscStart. The BSA callback
 * receives (status, record): status 0 = device record follows (addr
 * bytes0..5, COD bytes6..8, name at +9, u32 +0x104, u32 +0x108, byte
 * +0x10c, u16s +0x10e..+0x116, name2 +0x116), status 1 = discovery
 * complete. ICE layer filters: COD rule (b6&0x08 && b7&0x04 &&
 * ((b8&0x24)==0x24 || (b8&0x3c)==0x3c)) skipped, empty name skipped.
 * ICE_BluetoothSecBond (@0x7c899c): BSA_SecBondInit + bdcpy(addr) +
 * BSA_SecBond. ICE_BluetoothAVOpen (@0x7cca4c): BSA_AvOpenInit +
 * addr at +0, byte +6 = device type byte, byte +7 = 0, BSA_AvOpen.
 * ICE_BluetoothHIDConnect (@0x7cb06c): BSA_HhOpenInit + addr +0,
 * byte +6 = param, byte +7 = subtype flags (0,0x12,0x36,1,0x37 by
 * class 0..4), BSA_HhOpen. ICE_BluetoothStopDiscovery (@0x7c872c):
 * BSA_DiscAbortInit + BSA_DiscAbort. Server bring-up
 * (ice_bluetooth_start_ops @0x7cfe34): BSA_OpsEnableInit, byte2=0x7f,
 * string at +3 "Object Push Server Service", word +0x98 = ops callback,
 * BSA_OpsEnable.
 *
 * Param structs are opaque to this client: buffers are zeroed, the
 * vendor *Init function fills defaults, and only the fields the ICE
 * layer writes are set afterwards. Symbols resolve via dlopen("libbsa.so")
 * then dlsym(RTLD_DEFAULT), so host tests inject a fake libbsa.
 * Returns are 0 on success or negative errno. BSA status codes are not
 * propagated beyond success/failure of the synchronous call. */
#ifndef OPENAURORA_BLUETOOTH_HAL_H
#define OPENAURORA_BLUETOOTH_HAL_H

#include <stddef.h>
#include <stdint.h>

typedef struct oa_bluetooth_hal oa_bluetooth_hal;

/* Parsed discovery record (ICE layer view of the BSA record). */
typedef struct {
    uint8_t addr[6];
    uint8_t cod[3];
    char name[64];
    uint32_t word104;
    uint32_t word108;
} oa_bt_device;

/* status 0: dev valid. status 1: discovery complete (dev NULL). */
typedef void (*oa_bt_disc_cb)(int status, const oa_bt_device *dev,
                              void *ud);

/* Loads libbsa and runs the vendor ops-enable bring-up. libpath may be
 * NULL (dlopen("libbsa.so") then RTLD_DEFAULT). -ENODEV when the
 * library or a required symbol is missing. */
int oa_bluetooth_hal_open(oa_bluetooth_hal **out, const char *libpath);
void oa_bluetooth_hal_close(oa_bluetooth_hal *hal);

/* Vendor COD/name filter, exposed for tests. Returns 1 to accept. */
int oa_bluetooth_hal_accept_record(const uint8_t *record);

/* BSA_DiscStart(mode, cb) with the vendor param layout (word2 = 20).
 * On failure returns the negated raw BSA status (diagnostic). */
int oa_bluetooth_hal_start_discovery(oa_bluetooth_hal *hal, int mode,
                                     oa_bt_disc_cb cb, void *ud);
/* BSA_DiscAbort. */
int oa_bluetooth_hal_stop_discovery(oa_bluetooth_hal *hal);

/* BSA_SecBond(addr) — pairing. */
int oa_bluetooth_hal_sec_bond(oa_bluetooth_hal *hal, const uint8_t addr[6]);
/* BSA_AvOpen(addr, type_byte at +6, 0 at +7). */
int oa_bluetooth_hal_av_open(oa_bluetooth_hal *hal, const uint8_t addr[6],
                             uint8_t type_byte);
/* BSA_HhOpen(addr, param at +6, subtype flags at +7). */
int oa_bluetooth_hal_hh_open(oa_bluetooth_hal *hal, const uint8_t addr[6],
                             uint8_t param, int subtype_class);

/* BSA_AvClose(type_byte at +0) — ICE_BluetoothAVClose @0x7ccd04.
 * Retries status 0x2be up to 11 tries, 100 ms apart (vendor loop;
 * blocking). The type byte is the same entry byte AvOpen put at +6. */
int oa_bluetooth_hal_av_close(oa_bluetooth_hal *hal, uint8_t type_byte);
/* BSA_HhClose(param byte at +0) then BSA_SecRemoveDevice(addr)
 * unconditionally — ICE_BluetoothHIDDisconnect @0x7cb1c8. */
int oa_bluetooth_hal_hh_close(oa_bluetooth_hal *hal, const uint8_t addr[6],
                              uint8_t param_byte);
/* BSA_SecRemoveDevice(addr) then BSA_HhRemoveDev(addr)
 * — ICE_BluetoothDeviceRemove @0x7cb2f8. */
int oa_bluetooth_hal_remove_device(oa_bluetooth_hal *hal,
                                   const uint8_t addr[6]);

#endif /* OPENAURORA_BLUETOOTH_HAL_H */

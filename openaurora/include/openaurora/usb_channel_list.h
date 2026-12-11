/* Channel-list USB export/import flow.
 * Recovered from DemoApp::doChannelListUsbOperations @0xcfd678
 * (aurora MD5 64c252340d3af6c5d66072611b7bad7a), reached from
 * handleInstallationMenuResult for ids 0x8e (export) / 0x8f
 * (import) behind a removable-device probe:
 *  Export gate: DVR module status == 0 or removable devices > 0,
 *    else LOADING_MEDIA_BROWSER_NO_DRIVE prompt.
 *  Empty service list -> NO_CHAN_AVAILABLE prompt.
 *  Else DVR_PLEASE_WAIT prompt while writing via the XML service
 *    list writer to "<mount>/channelTable.xml", or on PHILIPS
 *    "<mount>/channelTable-%05d.xml" with the next free index
 *    (existing files scanned as /mnt/hd0a/channelTable-*.xml,
 *    index parsed by strtok("-") then strtok(".") atoi, +1;
 *    none -> 1). Nonzero write result runs system("sync").
 *    Then EXPORT_SUCCESS prompt.
 *  Import: (this+0x2e4) vt+0x48 == 0 -> flag byte set,
 *    importChannelListFromUSB(false); on success a
 *    FTI_RESET_TV_MSG[_NO_TUNER] prompt (args 2,1,0x57) then
 *    systemReset. vt != 0 -> import only. */
#ifndef OPENAURORA_USB_CHANNEL_LIST_H
#define OPENAURORA_USB_CHANNEL_LIST_H

#include <stddef.h>

enum {
    OA_USB_EXPORT_OK = 0,
    OA_USB_EXPORT_NO_DRIVE,
    OA_USB_EXPORT_NO_CHANNELS,
};

enum {
    OA_USB_IMPORT_ONLY = 0,
    OA_USB_IMPORT_THEN_RESET,
};

/* Export gate mirroring the vendor checks in order. */
int oa_usb_export_gate(int dvr_status_zero, int removable_count,
                       int service_count);

/* Next Philips channelTable index from existing filenames
 * (vendor strtok("-")/strtok(".") atoi parse; first match wins
 * per file, max taken; none -> 1). Mirrors: scan finds files in
 * arbitrary order and keeps incrementing from each parsed index
 * +1 — result is max+1. */
int oa_usb_next_channel_table_index(const char *const *names,
                                    unsigned count);

/* Build the export filename suffix: "/channelTable.xml" for
 * non-Philips, "channelTable-%05d.xml" for Philips. */
void oa_usb_export_filename(int is_philips, int index, char *out,
                            size_t len);

/* Import dispatch: vt48_zero models the (this+0x2e4) vt+0x48==0
 * branch; import_result nonzero = success. */
int oa_usb_import_action(int vt48_zero, int import_result);

#endif /* OPENAURORA_USB_CHANNEL_LIST_H */

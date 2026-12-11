/* Channel-list USB flow (doChannelListUsbOperations @0xcfd678):
 * export gate, Philips filename indexing, import dispatch. */
#include <assert.h>
#include <errno.h>
#include <stdio.h>
#include <string.h>

#include "openaurora/usb_channel_list.h"

int main(void)
{
    char name[64];
    const char *existing[] = { "channelTable-00003.xml",
                               "channelTable-00007.xml", "other.txt",
                               "channelTable-00002.xml", NULL };

    /* Export gate order: drive, then channels. */
    assert(oa_usb_export_gate(1, 0, 0) == OA_USB_EXPORT_NO_CHANNELS);
    assert(oa_usb_export_gate(1, 0, 5) == OA_USB_EXPORT_OK);
    assert(oa_usb_export_gate(0, 0, 5) == OA_USB_EXPORT_NO_DRIVE);
    assert(oa_usb_export_gate(0, 2, 0) == OA_USB_EXPORT_NO_CHANNELS);
    assert(oa_usb_export_gate(1, 0, 0) == OA_USB_EXPORT_NO_CHANNELS);

    /* Next index: max parsed + 1; none -> 1. */
    assert(oa_usb_next_channel_table_index(existing, 4) == 8);
    assert(oa_usb_next_channel_table_index(NULL, 0) == 1);
    assert(oa_usb_next_channel_table_index(existing, 0) == 1);
    {
        const char *weird[] = { "channelTable-ABC.xml", "nohyphen", NULL };
        assert(oa_usb_next_channel_table_index(weird, 2) == 1);
    }

    oa_usb_export_filename(1, 8, name, sizeof name);
    assert(!strcmp(name, "channelTable-00008.xml"));
    oa_usb_export_filename(0, 8, name, sizeof name);
    assert(!strcmp(name, "/channelTable.xml"));

    /* Import dispatch. */
    assert(oa_usb_import_action(1, 1) == OA_USB_IMPORT_THEN_RESET);
    assert(oa_usb_import_action(1, 0) == OA_USB_IMPORT_ONLY);
    assert(oa_usb_import_action(0, 1) == OA_USB_IMPORT_ONLY);
    assert(oa_usb_import_action(0, 0) == OA_USB_IMPORT_ONLY);

    puts("ok usb channel list: gate, philips indexing, import dispatch");
    return 0;
}

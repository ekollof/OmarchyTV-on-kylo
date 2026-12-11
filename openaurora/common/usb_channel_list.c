/* Channel-list USB flow; see usb_channel_list.h. */
#include "openaurora/usb_channel_list.h"

#include <errno.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

int oa_usb_export_gate(int dvr_status_zero, int removable_count,
                       int service_count)
{
    if (!dvr_status_zero && removable_count <= 0)
        return OA_USB_EXPORT_NO_DRIVE;
    if (service_count == 0)
        return OA_USB_EXPORT_NO_CHANNELS;
    return OA_USB_EXPORT_OK;
}

int oa_usb_next_channel_table_index(const char *const *names,
                                    unsigned count)
{
    int best = 0;
    unsigned i;
    if (!names)
        return 1;
    for (i = 0; i < count; i++) {
        char buf[128];
        char *save = NULL, *tok;
        int v;
        if (!names[i])
            continue;
        snprintf(buf, sizeof buf, "%s", names[i]);
        tok = strtok_r(buf, "-", &save);
        if (!tok)
            continue;
        tok = strtok_r(NULL, ".", &save);
        if (!tok)
            continue;
        v = atoi(tok);
        if (v > best)
            best = v;
    }
    return best + 1;
}

void oa_usb_export_filename(int is_philips, int index, char *out,
                            size_t len)
{
    if (!out || len == 0)
        return;
    if (is_philips)
        snprintf(out, len, "channelTable-%05d.xml", index);
    else
        snprintf(out, len, "/channelTable.xml");
}

int oa_usb_import_action(int vt48_zero, int import_result)
{
    if (!vt48_zero)
        return OA_USB_IMPORT_ONLY;
    return import_result ? OA_USB_IMPORT_THEN_RESET : OA_USB_IMPORT_ONLY;
}

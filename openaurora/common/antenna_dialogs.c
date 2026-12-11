/* Antenna settings dialogs structure; see antenna_dialogs.h. */
#include "openaurora/antenna_dialogs.h"

#include <stdio.h>
#include <string.h>

int oa_ant_direct_offer_all(unsigned tuner_index)
{
    /* Vendor: index < 0x12 and bit set in mask 0x2b022. */
    if (tuner_index >= 0x12u)
        return 0;
    return (0x2b022u >> (tuner_index & 0xffu)) & 1u;
}

void oa_ant_diseqc_port_label(const char *base, int port_index, char *out,
                              size_t len)
{
    if (!out || len == 0)
        return;
    snprintf(out, len, "%s%d)", base ? base : "", port_index + 1);
}

const char *oa_ant_unicable_slot_label(int slot)
{
    switch (slot) {
    case 1:
        return "SATELLITE_POSITION_1";
    case 2:
        return "SATELLITE_POSITION_2";
    case 3:
        return "USER_BAND";
    case 4:
        return "BAND_FREQ";
    case 6:
        return "STANDARD";
    default:
        return "";
    }
}

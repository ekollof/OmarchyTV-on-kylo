/* AntennaSettings Direct/Unicable/Diseqc dialog structure
 * (initialiseFields @0xd9ad68/@0xda022c/@0xd9cb94). */
#include <assert.h>
#include <stdio.h>
#include <string.h>

#include "openaurora/antenna_dialogs.h"

int main(void)
{
    char label[64];

    /* Direct mask 0x2b022, index < 18. */
    assert(oa_ant_direct_offer_all(1) == 1);  /* bit1 of 0x2b022 */
    assert(oa_ant_direct_offer_all(17) == 1); /* bit17 */
    assert(oa_ant_direct_offer_all(0) == 0);
    assert(oa_ant_direct_offer_all(2) == 0);
    assert(oa_ant_direct_offer_all(18) == 0);
    assert(oa_ant_direct_offer_all(99) == 0);

    /* Diseqc port labels: base + (n+1) + ')'. */
    oa_ant_diseqc_port_label("DiSEqC", 0, label, sizeof label);
    assert(!strcmp(label, "DiSEqC1)"));
    oa_ant_diseqc_port_label("DiSEqC", 3, label, sizeof label);
    assert(!strcmp(label, "DiSEqC4)"));
    oa_ant_diseqc_port_label("", 0, label, sizeof label);
    assert(!strcmp(label, "1)"));

    /* Unicable slot labels in case order. */
    assert(!strcmp(oa_ant_unicable_slot_label(1), "SATELLITE_POSITION_1"));
    assert(!strcmp(oa_ant_unicable_slot_label(2), "SATELLITE_POSITION_2"));
    assert(!strcmp(oa_ant_unicable_slot_label(3), "USER_BAND"));
    assert(!strcmp(oa_ant_unicable_slot_label(4), "BAND_FREQ"));
    assert(!strcmp(oa_ant_unicable_slot_label(6), "STANDARD"));
    assert(oa_ant_unicable_slot_label(0)[0] == '\0');
    assert(oa_ant_unicable_slot_label(5)[0] == '\0');
    assert(oa_ant_unicable_slot_label(9)[0] == '\0');

    puts("ok antenna dialogs: direct mask, diseqc labels, unicable slots");
    return 0;
}

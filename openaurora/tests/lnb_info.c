/* NovoLNBInfo defaults (applyDefaultSettings @0xfdef84). */
#include <assert.h>
#include <stdio.h>

#include "openaurora/lnb_info.h"

int main(void)
{
    oa_lnb_info lnb;

    /* Band type 1 (universal): 10600 / 9750 / 9550. */
    oa_lnb_apply_defaults(1, &lnb);
    assert(oa_lnb_word(&lnb, 0x04) == 1);
    assert(oa_lnb_word(&lnb, 0x1c) == 10600);
    assert(oa_lnb_word(&lnb, 0x30) == 9750);
    assert(oa_lnb_word(&lnb, 0x38) == 9550);
    assert(oa_lnb_word(&lnb, 0x24) == 0xffffffffu);
    assert(oa_lnb_word(&lnb, 0x3c) == 0xffffffffu);
    assert(oa_lnb_word(&lnb, 0x28) == 1 && oa_lnb_word(&lnb, 0x2c) == 1);
    assert(oa_lnb_word(&lnb, 0x4c) == 2 && oa_lnb_word(&lnb, 0x08) == 1);
    assert(oa_lnb_word(&lnb, 0x40) == 0);

    /* Band type 0: +0x30 = 5150, others zero. */
    oa_lnb_apply_defaults(0, &lnb);
    assert(oa_lnb_word(&lnb, 0x1c) == 0);
    assert(oa_lnb_word(&lnb, 0x30) == 5150);
    assert(oa_lnb_word(&lnb, 0x38) == 0);
    assert(oa_lnb_word(&lnb, 0x04) == 0);

    /* Band type 2: +0x30 = 21200. */
    oa_lnb_apply_defaults(2, &lnb);
    assert(oa_lnb_word(&lnb, 0x30) == 21200);
    assert(oa_lnb_word(&lnb, 0x38) == 0);

    /* Other band types: freq words zero, band word recorded. */
    oa_lnb_apply_defaults(9, &lnb);
    assert(oa_lnb_word(&lnb, 0x04) == 9);
    assert(oa_lnb_word(&lnb, 0x1c) == 0 && oa_lnb_word(&lnb, 0x30) == 0);

    /* Out-of-range / misaligned reads. */
    assert(oa_lnb_word(&lnb, 0x60) == 0);
    assert(oa_lnb_word(&lnb, 0x03) == 0);
    assert(oa_lnb_word(NULL, 0x04) == 0);
    oa_lnb_apply_defaults(1, NULL);

    puts("ok lnb info: band-type defaults, sentinel words, accessor");
    return 0;
}

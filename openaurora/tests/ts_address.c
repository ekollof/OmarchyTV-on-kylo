/* TS-address converters (getChannelConfiguration branch logic)
 * + config parse. */
#include <assert.h>
#include <errno.h>
#include <stdio.h>
#include <string.h>

#include "openaurora/ts_address.h"

int main(void)
{
    oa_rf_details rf;
    oa_ts_address out;
    oa_ts_address list[4];

    memset(&rf, 0, sizeof rf);

    /* Terrestrial (type 0x11): w0/w1/w4, name=decimal freq. */
    rf.w[0] = 474000;
    rf.w[1] = 0x11;
    rf.w[3] = 8000000;
    assert(oa_ts_from_rf_details(&rf, 0, &out) == 0);
    assert(out.type == 0x11 && out.freq_khz == 474000 && out.w4 == 8000000 &&
           !strcmp(out.name, "474000") && out.band_type == 0xffffffffu);

    /* Cable (type 4): modulation table {4,1,2,3,5,...}[(rf9)-1]. */
    memset(&rf, 0, sizeof rf);
    rf.w[0] = 402000;
    rf.w[1] = 4;
    rf.w[3] = 123;
    rf.w[6] = 6875;
    rf.w[9] = 10; /* idx 9 -> table[9]=10 */
    assert(oa_ts_from_rf_details(&rf, 0, &out) == 0);
    assert(out.w4 == 123 && out.w5 == 6875 && out.modulation == 10);
    rf.w[9] = 1; /* idx 0 -> 4 */
    assert(oa_ts_from_rf_details(&rf, 0, &out) == 0 &&
           out.modulation == 4);
    rf.w[9] = 99; /* out of range -> 0 */
    assert(oa_ts_from_rf_details(&rf, 0, &out) == 0 &&
           out.modulation == 0);

    /* Satellite (type 0x22): w4 = rf[3]/1000, pol = byte^1. */
    memset(&rf, 0, sizeof rf);
    rf.w[0] = 11494000;
    rf.w[1] = 0x22;
    rf.w[3] = 11494000;
    rf.w[6] = 27500;
    rf.w[7] = 1;
    assert(oa_ts_from_rf_details(&rf, 0, &out) == 0);
    assert(out.w4 == 11494 && out.w5 == 27500 && out.pol == 0);

    /* Analogue (type 8): w4 fallback rf[4] when rf[3]==0. */
    memset(&rf, 0, sizeof rf);
    rf.w[0] = 599250;
    rf.w[1] = 8;
    rf.w[3] = 0;
    rf.w[4] = 777;
    rf.w[10] = 55;
    rf.w[13] = 66;
    assert(oa_ts_from_rf_details(&rf, 3, &out) == 0);
    assert(out.w4 == 777 && out.w9 == 55 && out.w10 == 66 &&
           out.tv_system == 3);

    /* Unknown type: common fields only. */
    memset(&rf, 0, sizeof rf);
    rf.w[0] = 1000;
    rf.w[1] = 0x40;
    assert(oa_ts_from_rf_details(&rf, 0, &out) == 0 &&
           out.w4 == 0 && out.name[0] == '\0');
    assert(oa_ts_from_rf_details(NULL, 0, &out) == -EINVAL);
    assert(oa_ts_from_rf_details(&rf, 0, NULL) == -EINVAL);

    /* Config parse. */
    assert(oa_ts_list_parse("17:474000:8000000:0:0:0;34:11494000:11494:27500:1:0",
                            list, 4) == 2);
    assert(list[0].type == 17 && list[0].freq_khz == 474000 &&
           list[0].w4 == 8000000);
    assert(list[1].type == 34 && list[1].w4 == 11494 && list[1].w5 == 27500 &&
           list[1].pol == 1);
    assert(oa_ts_list_parse(NULL, list, 4) == -EINVAL);
    assert(oa_ts_list_parse("", list, 4) == 0);

    puts("ok ts address: converters per delivery, cable mod table, config parse");
    return 0;
}

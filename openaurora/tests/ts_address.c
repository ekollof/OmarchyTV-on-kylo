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
    assert(out.lnb_word == 0xffffffffu); /* plain converter default */

    /* LNB-aware satellite fetch by RF word +0x20 (w[8], signed):
     * hit stores LNB+0x3c; miss keeps the -1 template default. */
    {
        oa_lnb_info rows[3];
        oa_lnb_apply_defaults(1, &rows[0]);
        rows[0].w[0x24 / 4] = 0;
        rows[0].w[0x3c / 4] = 26;
        oa_lnb_apply_defaults(1, &rows[1]);
        rows[1].w[0x24 / 4] = 1;
        rows[1].w[0x3c / 4] = 19;
        oa_lnb_apply_defaults(1, &rows[2]);
        rows[2].w[0x24 / 4] = 0xffffffffu;
        rows[2].w[0x3c / 4] = 77;

        rf.w[8] = 1;
        assert(oa_ts_from_rf_details_lnb(&rf, 0, rows, 3, &out) == 0);
        assert(out.lnb_word == 19 && out.w4 == 11494 && out.pol == 0);
        rf.w[8] = 0xffffffffu; /* signed -1 */
        assert(oa_ts_from_rf_details_lnb(&rf, 0, rows, 3, &out) == 0);
        assert(out.lnb_word == 77);
        rf.w[8] = 99; /* miss: template default */
        assert(oa_ts_from_rf_details_lnb(&rf, 0, rows, 3, &out) == 0);
        assert(out.lnb_word == 0xffffffffu);
        assert(oa_ts_from_rf_details_lnb(&rf, 0, NULL, 0, &out) == 0);
        assert(out.lnb_word == 0xffffffffu);
        assert(oa_ts_from_rf_details_lnb(NULL, 0, rows, 3, &out) ==
               -EINVAL);
        assert(oa_ts_from_rf_details_lnb(&rf, 0, rows, 3, NULL) ==
               -EINVAL);

        /* Non-satellite deliveries never fetch. */
        memset(&rf, 0, sizeof rf);
        rf.w[0] = 474000;
        rf.w[1] = 0x11;
        rf.w[8] = 1;
        assert(oa_ts_from_rf_details_lnb(&rf, 0, rows, 3, &out) == 0);
        assert(out.lnb_word == 0);
    }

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

    /* Packed channel designation formatting (RF word2 bytes). */
    {
        char nbuf[16];
        oa_ts_format_channel_name(0x00000035, nbuf, sizeof nbuf);
        assert(!strcmp(nbuf, "5"));               /* b2=b1=0 -> %c */
        oa_ts_format_channel_name(0x00004b35, nbuf, sizeof nbuf);
        assert(!strcmp(nbuf, "K5"));              /* b1='K' */
        oa_ts_format_channel_name(0x004b3535, nbuf, sizeof nbuf);
        assert(!strcmp(nbuf, "K55"));             /* b2='K' */
    }
    /* Channel+band extraction: D/K/S/Z letters, 1- and 2-digit. */
    {
        int ch = -99;
        uint32_t band = 77;
        /* b3==0 && b2==0: vendor leaves outputs untouched. */
        assert(oa_ts_map_channel_and_band(0x00004b35, &ch, &band) == 0 &&
               ch == -99 && band == 77);
        /* b3==0, b2!=0: band from b1, channel = b0-'0'. */
        assert(oa_ts_map_channel_and_band(0x004b4535, &ch, &band) == 1 &&
               ch == 5 && band == 77); /* b1='E' unknown -> untouched */
        assert(oa_ts_map_channel_and_band(0x004b4b35, &ch, &band) == 1 &&
               ch == 5 && band == 2); /* b1='K' -> 2 */
        /* b3 set: band from b2, channel=(b1-'0')*10+(b0-'0'). */
        assert(oa_ts_map_channel_and_band(0x01533435, &ch, &band) == 1 &&
               ch == 45 && band == 1); /* b2='S' -> 1, '4','5' -> 45 */
        /* unknown letter: band untouched, channel still set. */
        band = 77;
        assert(oa_ts_map_channel_and_band(0x01584435, &ch, &band) == 1 &&
               band == 77);
        /* all-zero word: nothing set. */
        ch = -99;
        band = 77;
        assert(oa_ts_map_channel_and_band(0, &ch, &band) == 0 &&
               ch == -99 && band == 77);
    }
    /* Extended converter: fullband name/channel from RF word2. */
    {
        oa_ts_address o2;
        memset(&rf, 0, sizeof rf);
        rf.w[0] = 474000;
        rf.w[1] = 0x11;
        rf.w[3] = 8000000;
        rf.w[2] = 0x01533435; /* b3=1,b2='S',b1='4',b0='5' -> ch45/band1 */
        assert(oa_ts_from_rf_details_ex(&rf, 0, 0, 1, 0, 0, &o2) == 0);
        assert(o2.channel_num == 45 && o2.band_type == 1 &&
               !strcmp(o2.name, "45"));
        /* UK path: freq outside range -> packed name "S45". */
        assert(oa_ts_from_rf_details_ex(&rf, 0, 1, 0, 500000, 600000,
                                        &o2) == 0);
        assert(!strcmp(o2.name, "S45"));
        /* UK in-range: decimal freq name preserved. */
        assert(oa_ts_from_rf_details_ex(&rf, 0, 1, 0, 400000, 500000,
                                        &o2) == 0);
        assert(!strcmp(o2.name, "474000"));
        assert(oa_ts_from_rf_details_ex(NULL, 0, 0, 0, 0, 0, &o2) ==
               -EINVAL);
    }

    /* Dispatcher (@0xf0e888 order): terrestrial > cable ==
     * > satellite > analogue/unknown, with LNB fetch only on
     * the satellite branch. */
    {
        oa_lnb_info rows[1];
        oa_ts_address d;
        oa_lnb_apply_defaults(1, &rows[0]);
        rows[0].w[0x24 / 4] = 1;
        rows[0].w[0x3c / 4] = 19;

        /* 0x11|0x22 -> terrestrial wins, no LNB fetch. */
        memset(&rf, 0, sizeof rf);
        rf.w[0] = 474000;
        rf.w[1] = 0x33;
        rf.w[2] = 0x01533435;
        rf.w[8] = 1;
        assert(oa_ts_get_channel_configuration(&rf, 0, 0, 1, 0, 0,
                                               rows, 1, &d) == 0);
        assert(d.lnb_word == 0 && d.channel_num == 45 &&
               !strcmp(d.name, "45"));

        /* 0x04|0x22 (type != 4) -> satellite branch + fetch. */
        memset(&rf, 0, sizeof rf);
        rf.w[0] = 11494000;
        rf.w[1] = 0x26;
        rf.w[3] = 11494000;
        rf.w[6] = 27500;
        rf.w[7] = 1;
        rf.w[8] = 1;
        assert(oa_ts_get_channel_configuration(&rf, 0, 0, 0, 0, 0,
                                               rows, 1, &d) == 0);
        assert(d.w4 == 11494 && d.pol == 0 && d.lnb_word == 19);

        /* 0x22|0x08 -> satellite, not analogue. */
        rf.w[1] = 0x2a;
        assert(oa_ts_get_channel_configuration(&rf, 0, 0, 0, 0, 0,
                                               rows, 1, &d) == 0);
        assert(d.lnb_word == 19 && d.tv_system == 0);

        /* Exact cable type 4 -> cable; type 8 -> analogue. */
        memset(&rf, 0, sizeof rf);
        rf.w[0] = 402000;
        rf.w[1] = 4;
        rf.w[9] = 10;
        assert(oa_ts_get_channel_configuration(&rf, 0, 0, 0, 0, 0,
                                               rows, 1, &d) == 0);
        assert(d.modulation == 10 && d.lnb_word == 0);
        rf.w[0] = 599250;
        rf.w[1] = 8;
        rf.w[4] = 777;
        assert(oa_ts_get_channel_configuration(&rf, 3, 0, 0, 0, 0,
                                               rows, 1, &d) == 0);
        assert(d.w4 == 777 && d.tv_system == 3);

        /* Unknown type: common fields only. */
        rf.w[1] = 0x40;
        assert(oa_ts_get_channel_configuration(&rf, 0, 0, 0, 0, 0,
                                               rows, 1, &d) == 0);
        assert(d.w4 == 0 && d.lnb_word == 0 && d.name[0] == '\0');
        assert(oa_ts_get_channel_configuration(NULL, 0, 0, 0, 0, 0,
                                               rows, 1, &d) == -EINVAL);
        assert(oa_ts_get_channel_configuration(&rf, 0, 0, 0, 0, 0,
                                               rows, 1, NULL) == -EINVAL);
    }

    /* Inverse producer: TS -> RF roundtrips per delivery. */
    {
        oa_lnb_info rows[2];
        oa_ts_address ts;
        oa_rf_details back;
        oa_lnb_apply_defaults(1, &rows[0]);
        rows[0].w[0x24 / 4] = 0;
        rows[0].w[0x3c / 4] = 26;
        oa_lnb_apply_defaults(1, &rows[1]);
        rows[1].w[0x24 / 4] = 1;
        rows[1].w[0x3c / 4] = 19;

        /* Terrestrial fullband: packed w2 roundtrips. */
        memset(&rf, 0, sizeof rf);
        rf.w[0] = 474000;
        rf.w[1] = 0x11;
        rf.w[2] = 0x01533435;
        rf.w[3] = 8000000;
        assert(oa_ts_get_channel_configuration(&rf, 0, 0, 1, 0, 0,
                                               rows, 2, &ts) == 0);
        assert(oa_ts_rf_from_address(&ts, rows, 2, &back) == 0);
        assert(back.w[0] == 474000 && back.w[1] == 0x11 &&
               back.w[2] == 0x01533435u && back.w[3] == 8000000);

        /* Cable: modulation inverse index roundtrips. */
        memset(&rf, 0, sizeof rf);
        rf.w[0] = 402000;
        rf.w[1] = 4;
        rf.w[3] = 123;
        rf.w[6] = 6875;
        rf.w[9] = 10;
        assert(oa_ts_get_channel_configuration(&rf, 0, 0, 0, 0, 0,
                                               rows, 2, &ts) == 0);
        assert(oa_ts_rf_from_address(&ts, rows, 2, &back) == 0);
        assert(back.w[3] == 123 && back.w[6] == 6875 && back.w[9] == 10);

        /* Satellite: LNB id recovered from the satellite id. */
        memset(&rf, 0, sizeof rf);
        rf.w[0] = 11494000;
        rf.w[1] = 0x22;
        rf.w[3] = 11494000;
        rf.w[6] = 27500;
        rf.w[7] = 1;
        rf.w[8] = 1;
        assert(oa_ts_get_channel_configuration(&rf, 0, 0, 0, 0, 0,
                                               rows, 2, &ts) == 0);
        assert(ts.lnb_word == 19);
        assert(oa_ts_rf_from_address(&ts, rows, 2, &back) == 0);
        assert(back.w[3] == 11494000 && back.w[6] == 27500 &&
               (back.w[7] & 0xffu) == 1 && back.w[8] == 1);
        /* No LNB for the satellite id -> w8 = -1. */
        ts.lnb_word = 55;
        assert(oa_ts_rf_from_address(&ts, rows, 2, &back) == 0);
        assert(back.w[8] == 0xffffffffu);

        /* Analogue: w4 lands in rf[3] (nonzero query path). */
        memset(&rf, 0, sizeof rf);
        rf.w[0] = 599250;
        rf.w[1] = 8;
        rf.w[4] = 777;
        rf.w[10] = 55;
        rf.w[13] = 66;
        assert(oa_ts_get_channel_configuration(&rf, 3, 0, 0, 0, 0,
                                               rows, 2, &ts) == 0);
        assert(oa_ts_rf_from_address(&ts, rows, 2, &back) == 0);
        assert(back.w[3] == 777 && back.w[10] == 55 && back.w[13] == 66);

        assert(oa_ts_rf_from_address(NULL, rows, 2, &back) == -EINVAL);
        assert(oa_ts_rf_from_address(&ts, rows, 2, NULL) == -EINVAL);
    }

    /* Network-type validation + helper selection masks. */
    {
        oa_ts_address a;
        memset(&a, 0, sizeof a);
        a.type = 0x11;
        assert(oa_ts_network_type(&a) == 0x11);
        assert(oa_ts_select_helper_kind(&a) == OA_TS_HELPER_TERR_ANALOG);
        a.type = 0x22;
        assert(oa_ts_select_helper_kind(&a) == OA_TS_HELPER_SATELLITE);
        a.type = 4;
        assert(oa_ts_select_helper_kind(&a) == OA_TS_HELPER_CABLE);
        a.type = 8;
        assert(oa_ts_select_helper_kind(&a) == OA_TS_HELPER_TERR_ANALOG);
        a.type = 0x40;
        assert(oa_ts_network_type(&a) == 0x40);
        assert(oa_ts_select_helper_kind(&a) == OA_TS_HELPER_NONE);
        a.type = 0x100;
        assert(oa_ts_network_type(&a) == 0x100);
        assert(oa_ts_select_helper_kind(&a) == OA_TS_HELPER_NONE);
        a.type = 0x33; /* not in the validated set */
        assert(oa_ts_network_type(&a) == 0);
        assert(oa_ts_select_helper_kind(&a) == OA_TS_HELPER_NONE);
        a.type = 3;
        assert(oa_ts_network_type(&a) == 0);
        assert(oa_ts_network_type(NULL) == 0);
        assert(oa_ts_select_helper_kind(NULL) == OA_TS_HELPER_NONE);
    }

    /* channelNumber: fullband channel field, else 0. */
    {
        oa_ts_address a;
        memset(&a, 0, sizeof a);
        assert(oa_ts_channel_number(&a) == 0);
        a.channel_num = 45;
        assert(oa_ts_channel_number(&a) == 45);
        assert(oa_ts_channel_number(NULL) == 0);
    }

    puts("ok ts address: converters per delivery, cable mod table, config parse");
    return 0;
}

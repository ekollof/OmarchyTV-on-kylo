/* NovoLNBInfo defaults (applyDefaultSettings @0xfdef84). */
#include <assert.h>
#include <stdio.h>
#include <string.h>

#include "openaurora/lnb_info.h"

static int lookup_checks;
static int lookup_actions;
static int lookup_check(void *ud, const oa_transponder_info *tx)
{
    (void)ud;
    (void)tx;
    lookup_checks++;
    return 0; /* pass: action may run */
}
static void lookup_action(void *ud, const oa_transponder_info *tx)
{
    (void)ud;
    (void)tx;
    lookup_actions++;
}

struct ca_recorder {
    int available_calls;
    int available_result;
    int return_calls;
    uint32_t caller_id;
    int32_t candidate;
};

static int ca_available(void *ud)
{
    struct ca_recorder *rec = ud;
    rec->available_calls++;
    return rec->available_result;
}

static void ca_return(void *ud, uint32_t caller_id, int32_t candidate)
{
    struct ca_recorder *rec = ud;
    rec->return_calls++;
    rec->caller_id = caller_id;
    rec->candidate = candidate;
}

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

    /* Column mapping (lnb_info_struct ctor): 23 columns, field
     * offsets step 4 from +0x04; m_satellite_id is column 14. */
    assert(oa_lnb_column_offset(0) == 0x04);
    assert(oa_lnb_column_offset(14) == 0x3c);
    assert(oa_lnb_column_offset(22) == 0x5c);
    assert(oa_lnb_column_offset(23) == -1);
    assert(oa_lnb_column_offset(-1) == -1);
    assert(!strcmp(oa_lnb_column_name(0), "m_band_type"));
    assert(!strcmp(oa_lnb_column_name(14), "m_satellite_id"));
    assert(!strcmp(oa_lnb_column_name(20), "m_unicable_standart"));
    assert(!strcmp(oa_lnb_column_name(22), "m_user_band_frequency"));
    assert(oa_lnb_column_name(23)[0] == '\0');

    /* ApplicationLNBConfiguration lookup: first m_id match wins,
     * miss reports 6 and leaves the output untouched. */
    {
        oa_lnb_info rows[3];
        oa_lnb_info out;
        oa_lnb_apply_defaults(1, &rows[0]);
        rows[0].w[0x24 / 4] = 7;
        rows[0].w[0x3c / 4] = 26;
        oa_lnb_apply_defaults(1, &rows[1]);
        rows[1].w[0x24 / 4] = (uint32_t)-3;
        rows[1].w[0x3c / 4] = 19;
        oa_lnb_apply_defaults(1, &rows[2]);
        rows[2].w[0x24 / 4] = 7;
        rows[2].w[0x3c / 4] = 99;

        assert(oa_lnb_find_index(rows, 3, 7) == 0);
        assert(oa_lnb_find_index(rows, 3, -3) == 1);
        assert(oa_lnb_find_index(rows, 3, 8) == -1);
        assert(oa_lnb_find_index(rows, 0, 7) == -1);
        assert(oa_lnb_find_index(NULL, 0, 7) == -1);
        assert(oa_lnb_find_index(NULL, 3, 7) == -1);

        memset(&out, 0xa5, sizeof out);
        assert(oa_lnb_get_with_id(rows, 3, 7, &out) == OA_LNB_ERR_OK);
        assert(oa_lnb_word(&out, 0x3c) == 26);
        assert(oa_lnb_get_with_id(rows, 3, -3, &out) == OA_LNB_ERR_OK);
        assert(oa_lnb_word(&out, 0x3c) == 19);

        memset(&out, 0xa5, sizeof out);
        assert(oa_lnb_get_with_id(rows, 3, 8, &out) ==
               OA_LNB_ERR_NOT_FOUND);
        assert(out.w[0] == 0xa5a5a5a5u);
        assert(oa_lnb_get_with_id(rows, 3, 7, NULL) ==
               OA_LNB_ERR_NOT_FOUND);
        assert(oa_lnb_get_with_id(NULL, 3, 7, &out) ==
               OA_LNB_ERR_NOT_FOUND);
        assert(out.w[0] == 0xa5a5a5a5u);
    }

    /* Satellite-id queries + tuner type + satellite-index fetch. */
    {
        oa_lnb_info rows[4];
        oa_lnb_info out;
        uint32_t tuner = 0xa5a5a5a5u;
        size_t indexes[4];
        static const int32_t satellites[3] = { 26, 19, 55 };

        oa_lnb_apply_defaults(1, &rows[0]);
        rows[0].w[0x24 / 4] = 0;
        rows[0].w[0x3c / 4] = 26;
        rows[0].w[0x50 / 4] = 7;
        oa_lnb_apply_defaults(1, &rows[1]);
        rows[1].w[0x24 / 4] = 1;
        rows[1].w[0x3c / 4] = 19;
        rows[1].w[0x50 / 4] = 8;
        oa_lnb_apply_defaults(1, &rows[2]);
        rows[2].w[0x24 / 4] = 2;
        rows[2].w[0x3c / 4] = 26;
        rows[2].w[0x50 / 4] = 9;
        oa_lnb_apply_defaults(1, &rows[3]);
        rows[3].w[0x24 / 4] = 0xffffffffu;
        rows[3].w[0x3c / 4] = 99;
        rows[3].w[0x50 / 4] = 10;

        assert(oa_lnb_count_with_satellite_id(rows, 4, 26) == 2);
        assert(oa_lnb_count_with_satellite_id(rows, 4, 77) == 0);
        assert(oa_lnb_count_with_satellite_id(NULL, 4, 26) == 0);
        assert(oa_lnb_collect_with_satellite_id(rows, 4, 26,
                                                indexes, 4) == 2);
        assert(indexes[0] == 0 && indexes[1] == 2);
        assert(oa_lnb_collect_with_satellite_id(rows, 4, 26,
                                                indexes, 1) == 2);
        assert(indexes[0] == 0);
        assert(oa_lnb_collect_with_satellite_id(rows, 4, 26,
                                                NULL, 0) == 2);

        assert(oa_lnb_get_tuner_type(rows, 4, 2, &tuner) ==
               OA_LNB_ERR_OK);
        assert(tuner == 9);
        tuner = 0xa5a5a5a5u;
        assert(oa_lnb_get_tuner_type(rows, 4, 99, &tuner) ==
               OA_LNB_ERR_NOT_FOUND);
        assert(tuner == 0xa5a5a5a5u);
        assert(oa_lnb_get_tuner_type(rows, 4, 2, NULL) ==
               OA_LNB_ERR_NOT_FOUND);

        /* Index 0 -> satellite 26 -> first LNB id 0 (tuner 7). */
        assert(oa_lnb_get_with_satellite_index(rows, 4, satellites, 3,
                                               0, &out) == OA_LNB_ERR_OK);
        assert(oa_lnb_word(&out, 0x24) == 0);
        assert(oa_lnb_word(&out, 0x50) == 7);
        /* Index 1 -> satellite 19 -> LNB id 1. */
        assert(oa_lnb_get_with_satellite_index(rows, 4, satellites, 3,
                                               1, &out) == OA_LNB_ERR_OK);
        assert(oa_lnb_word(&out, 0x24) == 1);
        /* Index 2 -> satellite 55: no LNB, id falls back to -1,
         * which fetches the m_id==-1 row (vendor quirk). */
        assert(oa_lnb_get_with_satellite_index(rows, 4, satellites, 3,
                                               2, &out) == OA_LNB_ERR_OK);
        assert(oa_lnb_word(&out, 0x3c) == 99);
        /* Without an m_id==-1 row the fallback misses untouched. */
        memset(&out, 0xa5, sizeof out);
        assert(oa_lnb_get_with_satellite_index(rows, 3, satellites, 3,
                                               2, &out) ==
               OA_LNB_ERR_NOT_FOUND);
        assert(out.w[0] == 0xa5a5a5a5u);
        /* Out-of-range index with no -1 row also misses. */
        assert(oa_lnb_get_with_satellite_index(rows, 3, satellites, 3,
                                               9, &out) ==
               OA_LNB_ERR_NOT_FOUND);
        assert(out.w[0] == 0xa5a5a5a5u);
        assert(oa_lnb_get_with_satellite_index(rows, 4, satellites, 3,
                                               0, NULL) ==
               OA_LNB_ERR_NOT_FOUND);
    }

    /* getBand ranges + defaults-for-satellite (helper @0xfe4398). */
    {
        oa_transponder_info tx[2];
        oa_satellite_info sat;
        oa_lnb_info out_lnb;

        assert(oa_lnb_band_for_frequency(10700) == 1);
        assert(oa_lnb_band_for_frequency(12750) == 1);
        assert(oa_lnb_band_for_frequency(10699) == 3);
        assert(oa_lnb_band_for_frequency(12751) == 3);
        assert(oa_lnb_band_for_frequency(19700) == 2);
        assert(oa_lnb_band_for_frequency(20200) == 2);
        assert(oa_lnb_band_for_frequency(20201) == 3);
        assert(oa_lnb_band_for_frequency(3400) == 0);
        assert(oa_lnb_band_for_frequency(4200) == 0);
        assert(oa_lnb_band_for_frequency(4201) == 3);
        assert(oa_lnb_band_for_frequency(0) == 3);
        assert(oa_lnb_band_for_frequency(-1) == 3);

        oa_transponder_apply_defaults(&tx[0]);
        tx[0].w[OA_TX_OFF_ID / 4] = 43;
        tx[0].w[OA_TX_OFF_FREQUENCY / 4] = 10714;
        oa_transponder_apply_defaults(&tx[1]);
        tx[1].w[OA_TX_OFF_ID / 4] = 44;
        tx[1].w[OA_TX_OFF_FREQUENCY / 4] = 3600;

        oa_satellite_apply_defaults(&sat);
        sat.w[OA_SAT_OFF_REFERENCE / 4] = 43;
        oa_lnb_apply_defaults_for_satellite(&sat, tx, 2, &out_lnb);
        assert(oa_lnb_word(&out_lnb, 0x04) == 1); /* Ku band type */
        assert(oa_lnb_word(&out_lnb, 0x30) == 9750);

        sat.w[OA_SAT_OFF_REFERENCE / 4] = 44;
        oa_lnb_apply_defaults_for_satellite(&sat, tx, 2, &out_lnb);
        assert(oa_lnb_word(&out_lnb, 0x04) == 0); /* C band type */
        assert(oa_lnb_word(&out_lnb, 0x30) == 5150);

        sat.w[OA_SAT_OFF_REFERENCE / 4] = 99; /* miss -> freq 0 -> band 3 */
        oa_lnb_apply_defaults_for_satellite(&sat, tx, 2, &out_lnb);
        assert(oa_lnb_word(&out_lnb, 0x04) == 3);
        assert(oa_lnb_word(&out_lnb, 0x30) == 0);

        oa_lnb_apply_defaults_for_satellite(NULL, tx, 2, &out_lnb);
        assert(oa_lnb_word(&out_lnb, 0x04) == 3);
        oa_lnb_apply_defaults_for_satellite(&sat, tx, 2, NULL);
    }

    /* Orbital-position pair list (@0xfe5e6c composition). */
    {
        oa_lnb_orbital_list list = { 0 };
        oa_satellite_info sats[2];
        oa_lnb_info lnbs[2];

        assert(oa_lnb_orbital_is_valid_index(0, 2) == 1);
        assert(oa_lnb_orbital_is_valid_index(-1, 2) == 0);
        assert(oa_lnb_orbital_is_valid_index(2, 2) == 0);
        assert(oa_lnb_orbital_is_valid_index(9, 2) == 1); /* quirk */

        oa_satellite_apply_defaults(&sats[0]);
        sats[0].w[OA_SAT_OFF_ID / 4] = 26;
        sats[0].w[OA_SAT_OFF_ORBITAL / 4] = 192;
        oa_satellite_apply_defaults(&sats[1]);
        sats[1].w[OA_SAT_OFF_ID / 4] = 19;
        sats[1].w[OA_SAT_OFF_ORBITAL / 4] = 282;
        oa_lnb_apply_defaults(1, &lnbs[0]);
        lnbs[0].w[0x24 / 4] = 5;
        lnbs[0].w[0x3c / 4] = 26;
        oa_lnb_apply_defaults(1, &lnbs[1]);
        lnbs[1].w[0x24 / 4] = 6;
        lnbs[1].w[0x3c / 4] = 19;

        assert(oa_lnb_orbital_set_from_index(&list, sats, 2, lnbs, 2, 0) == 1);
        assert(list.count == 1);
        assert(list.rows[0].lnb_id == 5 && list.rows[0].orbital == 192);
        /* Duplicate exact pair is deduplicated. */
        assert(oa_lnb_orbital_set_from_index(&list, sats, 2, lnbs, 2, 0) == 0);
        assert(list.count == 1);
        assert(oa_lnb_orbital_set_from_index(&list, sats, 2, lnbs, 2, 1) == 1);
        assert(list.rows[1].lnb_id == 6 && list.rows[1].orbital == 282);
        /* Gate failures append nothing. */
        assert(oa_lnb_orbital_set_from_index(&list, sats, 2, lnbs, 2, -1) == 0);
        assert(oa_lnb_orbital_set_from_index(&list, sats, 2, lnbs, 2, 2) == 0);
        assert(list.count == 2);
        /* Index beyond count still passes the gate: satellite id
         * falls back to -1, orbital to temp 0; no LNB matches. */
        assert(oa_lnb_orbital_set_from_index(&list, sats, 2, lnbs, 2, 9) == 1);
        assert(list.rows[2].lnb_id == -1 && list.rows[2].orbital == 0);
        assert(oa_lnb_orbital_contains(&list, -1, 0) == 1);
        assert(oa_lnb_orbital_contains(&list, 5, 999) == 0);
        oa_lnb_orbital_clear(&list);
        assert(list.count == 0);
        assert(oa_lnb_orbital_set_from_index(NULL, sats, 2, lnbs, 2, 0) == 0);
        oa_lnb_orbital_clear(NULL);
        oa_lnb_orbital_list_free(&list);
        assert(!list.rows && list.count == 0);
    }

    /* lookupLNBForSatellite pure core (@0xfe48d4). */
    {
        oa_satellite_info sats[3];
        oa_lnb_info lnbs[2];
        oa_transponder_info txout;
        oa_satellite_apply_defaults(&sats[0]);
        sats[0].w[OA_SAT_OFF_ID / 4] = 26;
        sats[0].w[OA_SAT_OFF_ORBITAL / 4] = 192;
        oa_satellite_apply_defaults(&sats[1]);
        sats[1].w[OA_SAT_OFF_ID / 4] = 19;
        sats[1].w[OA_SAT_OFF_ORBITAL / 4] = 282;
        oa_satellite_apply_defaults(&sats[2]);
        sats[2].w[OA_SAT_OFF_ID / 4] = 26;
        sats[2].w[OA_SAT_OFF_ORBITAL / 4] = 192;
        oa_lnb_apply_defaults(1, &lnbs[0]);
        lnbs[0].w[0x24 / 4] = 5;
        lnbs[0].w[0x3c / 4] = 26;
        oa_lnb_apply_defaults(1, &lnbs[1]);
        lnbs[1].w[0x24 / 4] = 6;
        lnbs[1].w[0x3c / 4] = 19;

        /* Orbital 192 -> first candidate satellite 26 -> LNB 5;
         * transponder temp carries index 0 and freq/1000. */
        lookup_checks = 0;
        lookup_actions = 0;
        assert(oa_lnb_lookup_for_satellite(sats, 3, lnbs, 2, 192, 1,
                                           11494000, 27500, lookup_check,
                                           lookup_action, NULL,
                                           &txout) == 5);
        assert(lookup_checks == 1 && lookup_actions == 1);
        assert(txout.w[OA_TX_OFF_ID / 4] == 0xffffffffu);
        assert(txout.w[OA_TX_OFF_SATELLITE_ID / 4] == 0);
        assert(txout.w[OA_TX_OFF_FREQUENCY / 4] == 11494);
        assert(txout.w[OA_TX_OFF_POLARISATION / 4] == 1);
        assert(txout.w[OA_TX_OFF_SYMBOL_RATE / 4] == 27500);
        /* No orbital match. */
        assert(oa_lnb_lookup_for_satellite(sats, 3, lnbs, 2, 999, 1,
                                           10714, 22000, NULL, NULL,
                                           NULL, NULL) == -1);
        /* Orbital matches but no LNB for that satellite: the
         * loop continues past the candidate (lnb_id -1). */
        sats[2].w[OA_SAT_OFF_ID / 4] = 77;
        sats[2].w[OA_SAT_OFF_ORBITAL / 4] = 500;
        assert(oa_lnb_lookup_for_satellite(sats, 3, lnbs, 2, 500, 0,
                                           3400000, 2000, NULL, NULL,
                                           NULL, &txout) == -1);
        assert(txout.w[OA_TX_OFF_SATELLITE_ID / 4] == 2);
        assert(txout.w[OA_TX_OFF_FREQUENCY / 4] == 3400);
        assert(oa_lnb_lookup_for_satellite(NULL, 3, lnbs, 2, 192, 1,
                                           11494000, 27500, NULL, NULL,
                                           NULL, NULL) == -1);

        /* CA leg (@0xfe48d4 tail): conditionalAccess gates
         * returnLNBConfigId(caller_id, candidate); the message
         * is posted on hit AND on exhausted-loop miss (-1). */
        {
            struct ca_recorder rec = { 0 };
            rec.available_result = 1;
            assert(oa_lnb_lookup_for_satellite_ca(
                       sats, 3, lnbs, 2, 192, 1, 11494000, 27500,
                       NULL, NULL, 4242u, ca_available, ca_return,
                       &rec, NULL) == 5);
            assert(rec.available_calls == 1 && rec.return_calls == 1);
            assert(rec.caller_id == 4242u && rec.candidate == 5);

            /* Absent interface: no return call, candidate kept. */
            memset(&rec, 0, sizeof rec);
            assert(oa_lnb_lookup_for_satellite_ca(
                       sats, 3, lnbs, 2, 192, 1, 11494000, 27500,
                       NULL, NULL, 4242u, ca_available, ca_return,
                       &rec, NULL) == 5);
            assert(rec.available_calls == 1 && rec.return_calls == 0);

            /* Exhausted loop still posts candidate -1. */
            memset(&rec, 0, sizeof rec);
            rec.available_result = 1;
            assert(oa_lnb_lookup_for_satellite_ca(
                       sats, 3, lnbs, 2, 999, 1, 10714, 22000,
                       NULL, NULL, 77u, ca_available, ca_return,
                       &rec, NULL) == -1);
            assert(rec.return_calls == 1 && rec.candidate == -1);
            assert(rec.caller_id == 77u);

            /* NULL available hook = absent interface. */
            memset(&rec, 0, sizeof rec);
            assert(oa_lnb_lookup_for_satellite_ca(
                       sats, 3, lnbs, 2, 192, 1, 11494000, 27500,
                       NULL, NULL, 4242u, NULL, ca_return, &rec,
                       NULL) == 5);
            assert(rec.return_calls == 0);

            /* Available but NULL return hook: no call, no crash. */
            memset(&rec, 0, sizeof rec);
            rec.available_result = 1;
            assert(oa_lnb_lookup_for_satellite_ca(
                       sats, 3, lnbs, 2, 192, 1, 11494000, 27500,
                       NULL, NULL, 4242u, ca_available, NULL, &rec,
                       NULL) == 5);
            assert(rec.available_calls == 1);
        }
    }

    /* USALS angle (@0x112ca48): sign rules + range gates. */
    {
        int32_t angle = -77;
        assert(oa_usals_calculate(130, 520, 192, &angle) == 1);
        assert(angle == -68);
        assert(oa_usals_calculate(192, 520, 130, &angle) == 1);
        assert(angle == 68);
        assert(oa_usals_calculate(0, 0, 0, &angle) == 1);
        assert(angle == 0);
        /* Wrap: dlon 340 -> -20 before the angle; flip applies. */
        assert(oa_usals_calculate(-1700, 520, 1700, &angle) == 1);
        assert(angle == 218);
        /* dlon 102 degrees after wrap exceeds the 65 gate. */
        angle = -77;
        assert(oa_usals_calculate(130, 520, 1150, &angle) == 0);
        assert(angle == -77);
        /* Input range gates: |lon| < 1801, |lat| < 901. */
        assert(oa_usals_calculate(1801, 520, 192, &angle) == 0);
        assert(oa_usals_calculate(130, 901, 192, &angle) == 0);
        assert(angle == -77);
        assert(oa_usals_calculate(130, 520, 192, NULL) == 0);
    }

    puts("ok lnb info: band-type defaults, sentinel words, accessor");
    return 0;
}

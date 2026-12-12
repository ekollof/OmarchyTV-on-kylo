/* FastScan useDefaultServiceDetails decisions: flags, name
 * generation, polsat skip rule, mapType/isFastScanNetwork. */
#include <assert.h>
#include <stdio.h>
#include <string.h>

#include "openaurora/fastscan_defaults.h"

static int hook_calls;

static int counting_sdts_hook(void *ud)
{
    (void)ud;
    hook_calls++;
    return 1;
}

static int linkage_ts_hook(void *ud, uint32_t onid, uint32_t tsid,
                           int32_t *out_word, char *out_name,
                           size_t name_cap)
{
    (void)ud;
    if (onid == 1 && tsid == 10) {
        *out_word = 0x1234;
        if (name_cap > 0)
            snprintf(out_name, name_cap, "%s", "Custom Name");
        return 1;
    }
    if (onid == 1 && tsid == 11)
        return -1; /* setCurrent failure: entry skipped */
    return 0;      /* TSEntry miss: word 0, default name */
}

static int fransat_ts_hook(void *ud, uint32_t onid, uint32_t tsid,
                           int32_t *out_word)
{
    (void)ud;
    if (onid == 1 && tsid == 11) {
        *out_word = 0x1234;
        return 1;
    }
    return 0;
}

static oa_fastscan_service_entry entry(uint32_t id, uint8_t type,
                                       int32_t w10, uint8_t f14,
                                       uint8_t f16, int32_t w18,
                                       uint32_t polsat_id,
                                       uint8_t polsat_locked)
{
    oa_fastscan_service_entry e;
    memset(&e, 0, sizeof e);
    e.service_id = id;
    e.type_word = type;
    e.word10 = w10;
    e.flag14 = f14;
    e.flag16 = f16;
    e.word18 = w18;
    e.polsat_id = polsat_id;
    e.polsat_locked = polsat_locked;
    return e;
}

int main(void)
{
    oa_fastscan_default_ctx ctx;
    oa_fastscan_default_service out[4];
    oa_fastscan_service_entry entries[3];
    size_t produced;

    /* isFastScanNetwork: ids {2,3,15,19,20,26} (mask
     * 0x18800c bits within <=20, plus the ==26 special). */
    assert(oa_fastscan_is_fastscan_network(2) == 1);
    assert(oa_fastscan_is_fastscan_network(3) == 1);
    assert(oa_fastscan_is_fastscan_network(15) == 1);
    assert(oa_fastscan_is_fastscan_network(19) == 1);
    assert(oa_fastscan_is_fastscan_network(20) == 1);
    assert(oa_fastscan_is_fastscan_network(26) == 1);
    assert(oa_fastscan_is_fastscan_network(0) == 0);
    assert(oa_fastscan_is_fastscan_network(1) == 0);
    assert(oa_fastscan_is_fastscan_network(14) == 0);
    assert(oa_fastscan_is_fastscan_network(21) == 0);
    assert(oa_fastscan_is_fastscan_network(0x16) == 0);
    assert(oa_fastscan_is_fastscan_network(-1) == 0);

    /* mapType identity set (asm-verified boundaries). */
    assert(oa_service_map_type(0) == 0);
    assert(oa_service_map_type(1) == 1);
    assert(oa_service_map_type(6) == 6);
    assert(oa_service_map_type(7) == 0);
    assert(oa_service_map_type(9) == 0);
    assert(oa_service_map_type(10) == 10);
    assert(oa_service_map_type(12) == 12);
    assert(oa_service_map_type(13) == 0);
    assert(oa_service_map_type(15) == 0);
    assert(oa_service_map_type(16) == 16);
    assert(oa_service_map_type(17) == 17);
    assert(oa_service_map_type(18) == 0);
    assert(oa_service_map_type(22) == 22);
    assert(oa_service_map_type(28) == 28);
    assert(oa_service_map_type(29) == 0);
    assert(oa_service_map_type(31) == 31);
    assert(oa_service_map_type(32) == 32);
    assert(oa_service_map_type(33) == 0);
    assert(oa_service_map_type(128) == 0);
    assert(oa_service_map_type(129) == 129);
    assert(oa_service_map_type(130) == 130);
    assert(oa_service_map_type(131) == 0);
    assert(oa_service_map_type(211) == 211);
    assert(oa_service_map_type(212) == 0);
    assert(oa_service_map_type(254) == 254);
    assert(oa_service_map_type(255) == 255);

    /* Non-fastscan defaults. */
    memset(&ctx, 0, sizeof ctx);
    ctx.enabled = 1;
    ctx.word48 = 111;
    ctx.word4c = 222;
    ctx.network_id = 333;
    ctx.network_type = 4;
    entries[0] = entry(100, 1, 10, 0, 0, 0, 0, 0);
    entries[1] = entry(101, 27, 20, 1, 1, 5, 0, 0);
    entries[2] = entry(102, 7, 30, 1, 0, -3, 0, 0);
    produced = oa_fastscan_use_default_details(entries, 3, &ctx, out, 4);
    assert(produced == 3);
    assert(strcmp(out[0].name, "New program") == 0);
    assert(out[0].flags == 5 && out[0].mapped_type == 1);
    assert(out[0].service_id == 100 && out[0].word48 == 111 &&
           out[0].word4c == 222 && out[0].network_id == 333 &&
           out[0].network_type == 4);
    assert(out[0].fastscan_branch == 0 && out[0].polsat_service == 0);
    /* flag14 -> 7 base; word18>0 -> +0x10; flag16 -> +0x20. */
    assert(out[1].flags == (7 | 0x10 | 0x20));
    assert(out[1].mapped_type == 27);
    /* word18 <= 0: no extra bits even with flag16 clear. */
    assert(out[2].flags == 7 && out[2].mapped_type == 0);

    /* Polsat mode: sprintf name, skip id 0xffff, copy id/locked. */
    ctx.polsat_mode = 1;
    entries[0] = entry(100, 1, 10, 0, 0, 0, 77, 1);
    entries[1] = entry(101, 1, 20, 0, 0, 0, 0xffff, 1);
    entries[2] = entry(102, 1, 30, 0, 0, 0, 0, 0);
    produced = oa_fastscan_use_default_details(entries, 3, &ctx, out, 4);
    assert(produced == 2);
    assert(strcmp(out[0].name, "100.111.222") == 0);
    assert(out[0].polsat_service == 1 && out[0].polsat_id == 77 &&
           out[0].polsat_locked == 1);
    assert(strcmp(out[1].name, "102.111.222") == 0);
    assert(out[1].polsat_service == 1 && out[1].polsat_id == 0 &&
           out[1].polsat_locked == 0);

    /* Fastscan branch: param2 0x100 flag, flag14 -> +2, name
     * still sprintf in polsat mode, polsat skip NOT applied. */
    ctx.fastscan_network = 1;
    ctx.param2 = 1;
    entries[0] = entry(100, 1, 10, 1, 1, 5, 0xffff, 1);
    produced = oa_fastscan_use_default_details(entries, 1, &ctx, out, 4);
    assert(produced == 1);
    assert(out[0].fastscan_branch == 1);
    assert(out[0].flags == (0x100 | 5 | 2));
    assert(strcmp(out[0].name, "100.111.222") == 0);
    assert(out[0].polsat_service == 0);
    ctx.param2 = 0;
    ctx.polsat_mode = 0;
    produced = oa_fastscan_use_default_details(entries, 1, &ctx, out, 4);
    assert(produced == 1 && out[0].flags == (5 | 2));
    assert(strcmp(out[0].name, "New program") == 0);

    /* Disabled gate and NULL safety. */
    ctx.enabled = 0;
    assert(oa_fastscan_use_default_details(entries, 1, &ctx, out, 4) == 0);
    ctx.enabled = 1;
    assert(oa_fastscan_use_default_details(NULL, 1, &ctx, out, 4) == 0);
    assert(oa_fastscan_use_default_details(entries, 1, NULL, out, 4) == 0);
    assert(oa_fastscan_use_default_details(entries, 1, &ctx, NULL, 4) == 0);

    /* Fransat variant (@0xaa281c). */
    {
        static const oa_fransat_ecn_entry fentries[3] = {
            { 1, 10, 100, 55, 0 },
            { 1, 11, 101, 56, 0 },
            { 2, 12, 102, 57, 0 },
        };
        oa_fransat_default_ctx fctx;
        oa_fastscan_default_service fout[3];

        memset(&fctx, 0, sizeof fctx);
        fctx.enabled = 1;
        fctx.network_type = 9;

        /* NULL hook: ts_word 0 everywhere (stock failure). */
        produced = oa_fransat_use_default_details(
            fentries, 3, &fctx, NULL, NULL, fout, 3);
        assert(produced == 3);
        assert(strcmp(fout[0].name, "New program") == 0);
        assert(fout[0].service_id == 100 && fout[0].ecn == 55);
        assert(fout[0].onid == 1 && fout[0].tsid == 10);
        assert(fout[0].ts_word == 0 && fout[0].mapped_type == 1);
        assert(fout[0].flags == 7 && fout[0].fransat_service == 1);
        assert(fout[0].network_type == 9);
        assert(fout[2].service_id == 102 && fout[2].ecn == 57);

        /* Hook resolves only (onid=1, tsid=11) -> word 0x1234. */
        produced = oa_fransat_use_default_details(
            fentries, 3, &fctx, fransat_ts_hook, NULL, fout, 3);
        assert(produced == 3);
        assert(fout[0].ts_word == 0);
        assert(fout[1].ts_word == 0x1234);
        assert(fout[2].ts_word == 0);

        /* Disabled gate and NULL safety. */
        fctx.enabled = 0;
        assert(oa_fransat_use_default_details(
                   fentries, 3, &fctx, NULL, NULL, fout, 3) == 0);
        fctx.enabled = 1;
        assert(oa_fransat_use_default_details(
                   NULL, 3, &fctx, NULL, NULL, fout, 3) == 0);
        assert(oa_fransat_use_default_details(
                   fentries, 3, NULL, NULL, NULL, fout, 3) == 0);
        assert(oa_fransat_use_default_details(
                   fentries, 3, &fctx, NULL, NULL, NULL, 3) == 0);
    }

    /* SatelliteServiceInfoEntry ctors + incomplete model. */
    {
        oa_fastscan_service_entry e;
        oa_fastscan_service_entry list[4];
        oa_fastscan_service_entry inc[4];
        int32_t completed = 0;

        /* Default ctor (@0xa9f1ec). */
        oa_fastscan_service_entry_default(&e);
        assert(e.service_id == 0 && e.word04 == 0 && e.word08 == 0 &&
               e.type_word == 0);
        assert(e.word10 == -1 && e.flag14 == 1 && e.complete == 0 &&
               e.flag16 == 0 && e.word18 == -1 && e.polsat_id == 0 &&
               e.polsat_locked == 0);
        oa_fastscan_service_entry_default(NULL);

        /* Param ctor (@0xa9f23c): words + type, defaults kept. */
        oa_fastscan_service_entry_init(&e, 4242, 77, 88, 0x1a);
        assert(e.service_id == 4242 && e.word04 == 77 && e.word08 == 88);
        assert(e.type_word == 0x1a);
        assert(e.word10 == -1 && e.flag14 == 1 && e.complete == 0 &&
               e.word18 == -1);
        oa_fastscan_service_entry_init(NULL, 1, 2, 3, 4);

        /* markServiceComplete: first incomplete match only. */
        oa_fastscan_service_entry_init(&list[0], 10, 0, 0, 1);
        oa_fastscan_service_entry_init(&list[1], 20, 0, 0, 1);
        oa_fastscan_service_entry_init(&list[2], 10, 0, 0, 1);
        oa_fastscan_service_entry_init(&list[3], 30, 0, 0, 1);
        assert(oa_fastscan_mark_service_complete(list, 4, 10,
                                                 &completed) == 1);
        assert(list[0].complete == 1 && list[2].complete == 0);
        assert(completed == 1);
        /* Second mark for same id hits the next incomplete. */
        assert(oa_fastscan_mark_service_complete(list, 4, 10,
                                                 &completed) == 1);
        assert(list[2].complete == 1 && completed == 2);
        /* Miss: no change. */
        assert(oa_fastscan_mark_service_complete(list, 4, 999,
                                                 &completed) == 0);
        assert(completed == 2);
        assert(oa_fastscan_mark_service_complete(NULL, 4, 20, NULL) == 0);

        /* getIncompleteServiceEntries: incomplete in order. */
        assert(oa_fastscan_get_incomplete(list, 4, inc, 4) == 2);
        assert(inc[0].service_id == 20 && inc[1].service_id == 30);
        assert(oa_fastscan_get_incomplete(list, 4, inc, 1) == 1);
        assert(inc[0].service_id == 20);
        assert(oa_fastscan_get_incomplete(NULL, 4, inc, 4) == 0);
        assert(oa_fastscan_get_incomplete(list, 4, NULL, 4) == 0);

        /* Integration: fresh-init entries flow into the
         * useDefault transform with ctor defaults (flags 7). */
        {
            oa_fastscan_default_ctx dctx;
            oa_fastscan_default_service dout[4];
            memset(&dctx, 0, sizeof dctx);
            dctx.enabled = 1;
            oa_fastscan_service_entry_init(&list[0], 55, 0, 0, 2);
            list[0].word18 = 3;
            assert(oa_fastscan_use_default_details(
                       list, 1, &dctx, dout, 4) == 1);
            assert(dout[0].flags == (7 | 0x10));
            assert(dout[0].mapped_type == 2);
        }
    }

    /* TSEntry update ops. */
    {
        oa_fastscan_service_entry list[4];
        oa_fastscan_service_entry got;
        oa_fastscan_service_entry_init(&list[0], 10, 100, 200, 1);
        oa_fastscan_service_entry_init(&list[1], 10, 101, 201, 2);
        oa_fastscan_service_entry_init(&list[2], 20, 102, 202, 25);
        oa_fastscan_service_entry_init(&list[3], 30, 103, 203, 2);
        list[0].word10 = 555;
        list[1].word10 = 555;
        list[2].word10 = 777;
        list[3].word10 = 777;

        /* Type class pins (asm cmp chain). */
        assert(oa_fastscan_service_type_class(1) == 1);
        assert(oa_fastscan_service_type_class(2) == 2);
        assert(oa_fastscan_service_type_class(10) == 2);
        assert(oa_fastscan_service_type_class(17) == 1);
        assert(oa_fastscan_service_type_class(22) == 1);
        assert(oa_fastscan_service_type_class(25) == 1);
        assert(oa_fastscan_service_type_class(31) == 1);
        assert(oa_fastscan_service_type_class(32) == 1);
        assert(oa_fastscan_service_type_class(33) == 0);
        assert(oa_fastscan_service_type_class(130) == 2);
        assert(oa_fastscan_service_type_class(131) == 0);
        assert(oa_fastscan_service_type_class(211) == 1);
        assert(oa_fastscan_service_type_class(212) == 0);
        assert(oa_fastscan_service_type_class(255) == 1);
        assert(oa_fastscan_service_type_class(254) == 0);
        assert(oa_fastscan_service_type_class(0) == 0);

        /* updateService: first id match only. */
        assert(oa_fastscan_update_service(list, 4, 10, 999, 0) == 1);
        assert(list[0].word10 == 999 && list[0].flag14 == 0);
        assert(list[1].word10 == 555 && list[1].flag14 == 1);
        assert(oa_fastscan_update_service(list, 4, 999, 1, 1) == 0);

        /* updateServiceType: full word at +0xc. */
        assert(oa_fastscan_update_service_type(list, 4, 20, 0x1ff) == 1);
        assert(list[2].type_word == 0x1ff);
        assert(oa_fastscan_update_service_type(list, 4, 999, 1) == 0);

        /* findAndUpdateWithPosition: position 777, class of
         * list[2] type 0x1ff is 0 -> wanted 0 marks byte+0x20. */
        assert(oa_fastscan_find_and_update_with_position(
                   list, 4, 777, 0) == 1);
        assert(list[2].polsat_locked == 1 && list[3].polsat_locked == 0);
        /* wanted class 2 at position 777: list[3] type 2. */
        assert(oa_fastscan_find_and_update_with_position(
                   list, 4, 777, 2) == 1);
        assert(list[3].polsat_locked == 1);
        /* No entry at position 424242. */
        assert(oa_fastscan_find_and_update_with_position(
                   list, 4, 424242, 0) == 0);

        /* updatePolsatService: word10 + polsat_id + flag14=1. */
        list[1].flag14 = 0;
        assert(oa_fastscan_update_polsat_service(list, 4, 10, 4711,
                                                 3141) == 1);
        assert(list[0].polsat_id == 4711 && list[0].word10 == 3141 &&
               list[0].flag14 == 1);
        assert(oa_fastscan_update_polsat_service(list, 4, 999, 1, 1) == 0);

        /* isPolsatServicePreviouslyUpdated: word10 -1 match is
         * skipped over; later updated match returns 1. */
        assert(oa_fastscan_is_polsat_previously_updated(
                   list, 4, 10, 4711) == 1);
        list[0].word10 = -1;
        assert(oa_fastscan_is_polsat_previously_updated(
                   list, 4, 10, 4711) == 0);
        assert(oa_fastscan_update_polsat_service(list, 4, 10, 4711,
                                                 2222) == 1);
        assert(oa_fastscan_is_polsat_previously_updated(
                   list, 4, 10, 4711) == 1);
        assert(oa_fastscan_is_polsat_previously_updated(
                   list, 4, 10, 9999) == 0);

        /* HD simulcast LCN: word18 + flag16. */
        assert(oa_fastscan_update_service_hd_simulcast_lcn(
                   list, 4, 30, 60606, 1) == 1);
        assert(list[3].word18 == 60606 && list[3].flag16 == 1);
        assert(oa_fastscan_update_service_hd_simulcast_lcn(
                   list, 4, 999, 1, 1) == 0);

        /* getService crossing: arg2 matches word08, arg3 word04. */
        assert(oa_fastscan_get_service(list, 4, 20, 202, 102, &got) == 1);
        assert(got.service_id == 20 && got.word04 == 102);
        assert(oa_fastscan_get_service(list, 4, 20, 102, 202, &got) == 0);
        assert(oa_fastscan_get_service(list, 4, 999, 0, 0, &got) == 0);
        assert(oa_fastscan_get_service(list, 4, 20, 202, 102, NULL) == 0);

        /* NULL safety on mutators. */
        assert(oa_fastscan_update_service(NULL, 4, 10, 1, 1) == 0);
        assert(oa_fastscan_update_service_type(NULL, 4, 10, 1) == 0);
        assert(oa_fastscan_find_and_update_with_position(
                   NULL, 4, 777, 0) == 0);
        assert(oa_fastscan_update_polsat_service(NULL, 4, 10, 1, 1) == 0);
        assert(oa_fastscan_is_polsat_previously_updated(
                   NULL, 4, 10, 1) == 0);
        assert(oa_fastscan_update_service_hd_simulcast_lcn(
                   NULL, 4, 10, 1, 1) == 0);
    }

    /* processNIT cores + getPolsatServiceRequired + Tivibu. */
    {
        static const int32_t lnb_list[3] = { 5, -1, 9 };
        oa_fastscan_service_entry list[3];
        oa_fastscan_service_entry got;
        oa_tivibu_lcn_entry dst[3];
        static const oa_tivibu_lcn_entry src[3] = {
            { { 1, 2, 3 } }, { { 4, 5, 6 } }, { { 7, 8, 9 } },
        };
        int32_t out_lnb = -77;
        size_t i;

        /* getPolsatServiceRequired: match_index selects the
         * nth (sid,onid,tsid) match; args crossed as in stock
         * (onid -> word08, tsid -> word04). */
        oa_fastscan_service_entry_init(&list[0], 55, 1000, 2000, 1);
        oa_fastscan_service_entry_init(&list[1], 55, 1000, 2000, 2);
        oa_fastscan_service_entry_init(&list[2], 55, 1001, 2000, 3);
        list[0].word10 = 111;
        list[1].word10 = 222;
        assert(oa_fastscan_get_polsat_service_required(
                   list, 3, 0, 55, 2000, 1000, &got) == 1);
        assert(got.word10 == 111);
        assert(oa_fastscan_get_polsat_service_required(
                   list, 3, 1, 55, 2000, 1000, &got) == 1);
        assert(got.word10 == 222);
        assert(oa_fastscan_get_polsat_service_required(
                   list, 3, 2, 55, 2000, 1000, &got) == 0);
        /* Crossing matters: swapped onid/tsid misses. */
        assert(oa_fastscan_get_polsat_service_required(
                   list, 3, 0, 55, 1000, 2000, &got) == 0);
        assert(oa_fastscan_get_polsat_service_required(
                   list, 3, 0, 55, 2000, 1000, NULL) == 0);

        /* LNB gate: polsat/fastscan list membership. */
        assert(oa_fastscan_nit_lnb_gate(0x16, 0, 5, lnb_list, 3, 9,
                                        &out_lnb) == 1);
        assert(out_lnb == 5);
        assert(oa_fastscan_nit_lnb_gate(0x16, 0, -1, lnb_list, 3, 9,
                                        &out_lnb) == 0);
        assert(oa_fastscan_nit_lnb_gate(0x16, 0, 7, lnb_list, 3, 9,
                                        &out_lnb) == 0);
        assert(oa_fastscan_nit_lnb_gate(3, 1, 9, lnb_list, 3, 5,
                                        &out_lnb) == 1);
        assert(out_lnb == 9);
        /* Word 0x19: first list element wins. */
        assert(oa_fastscan_nit_lnb_gate(0x19, 0, 123, lnb_list, 3, 9,
                                        &out_lnb) == 1);
        assert(out_lnb == 5);
        assert(oa_fastscan_nit_lnb_gate(0x19, 0, 123, lnb_list, 0, 9,
                                        &out_lnb) == 0);
        /* Default: configured LNB only. */
        assert(oa_fastscan_nit_lnb_gate(4, 0, 9, lnb_list, 3, 9,
                                        &out_lnb) == 1);
        assert(oa_fastscan_nit_lnb_gate(4, 0, 5, lnb_list, 3, 9,
                                        &out_lnb) == 0);
        assert(oa_fastscan_nit_lnb_gate(4, 0, -1, lnb_list, 3, -1,
                                        &out_lnb) == 0);
        assert(oa_fastscan_nit_lnb_gate(0x16, 0, 5, NULL, 3, 9,
                                        &out_lnb) == 0);
        assert(oa_fastscan_nit_lnb_gate(4, 0, 9, lnb_list, 3, 9,
                                        NULL) == 1);

        /* Frequency substitution window [3001,6999] + pol. */
        assert(oa_fastscan_nit_frequency(10000, 13000, 0, 1) == 10000);
        assert(oa_fastscan_nit_frequency(10000, 13001, 0, 1) == 13001);
        assert(oa_fastscan_nit_frequency(10000, 16999, 0, 1) == 16999);
        assert(oa_fastscan_nit_frequency(10000, 17000, 0, 1) == 10000);
        assert(oa_fastscan_nit_frequency(10000, 7000, 0, 1) == 10000);
        assert(oa_fastscan_nit_frequency(10000, 6999, 0, 1) == 6999);
        /* Pol mismatch (desc 0 vs vertical current): desc wins. */
        assert(oa_fastscan_nit_frequency(10000, 14000, 0, 0) == 10000);
        assert(oa_fastscan_nit_frequency(10000, 14000, 1, 0) == 14000);
        assert(oa_fastscan_nit_frequency(10000, 14000, 1, 1) == 10000);

        /* Modulation code. */
        assert(oa_fastscan_nit_modulation_code(1) == 0x20);
        assert(oa_fastscan_nit_modulation_code(0) == 0x22);

        /* Tivibu replace-copy. */
        for (i = 0; i < 3; i++) {
            dst[i].w[0] = 999;
            dst[i].w[1] = 999;
            dst[i].w[2] = 999;
        }
        assert(oa_tivibu_replace_lcn_entries(dst, 3, src, 3) == 3);
        assert(dst[0].w[0] == 1 && dst[1].w[1] == 5 && dst[2].w[2] == 9);
        assert(oa_tivibu_replace_lcn_entries(dst, 2, src, 3) == 2);
        assert(dst[1].w[0] == 4);
        assert(oa_tivibu_replace_lcn_entries(NULL, 3, src, 3) == 0);
        assert(oa_tivibu_replace_lcn_entries(dst, 3, NULL, 3) == 0);
    }

    /* processNIT polsat channel step + LCN application. */
    {
        oa_fastscan_service_entry list[3];
        oa_fastscan_service_entry out_entry;
        oa_fastscan_service_entry_init(&list[0], 55, 1000, 2000, 1);
        oa_fastscan_service_entry_init(&list[1], 56, 1000, 2000, 2);
        oa_fastscan_service_entry_init(&list[2], 57, 1000, 2000, 3);
        int flag = -1;

        /* Not previously updated + not required (onid/tsid
         * miss): fresh entry produced; TSEntry entry updated. */
        assert(oa_fastscan_nit_polsat_channel_step(
                   list, 3, 9999, 8888, 55, 777, 4242, &out_entry,
                   &flag) == 1);
        assert(flag == 0);
        assert(out_entry.service_id == 55 && out_entry.word04 == 9999 &&
               out_entry.word08 == 8888 && out_entry.type_word == 0);
        assert(out_entry.word10 == -1 && out_entry.flag14 == 1 &&
               out_entry.word18 == -1 && out_entry.polsat_id == 0);
        assert(list[0].word10 == 4242 && list[0].polsat_id == 777 &&
               list[0].flag14 == 1);

        /* Now previously updated (word10 set): required copy
         * produced with channel/cp overwritten, flag set. */
        flag = -1;
        assert(oa_fastscan_nit_polsat_channel_step(
                   list, 3, 1000, 2000, 55, 777, 9999, &out_entry,
                   &flag) == 1);
        assert(flag == 1);
        assert(out_entry.word10 == 9999 && out_entry.polsat_id == 777);
        assert(out_entry.word18 == -1 && out_entry.flag14 == 1 &&
               out_entry.complete == 0 && out_entry.flag16 == 0);
        assert(out_entry.type_word == 1);
        /* TSEntry itself not re-updated in this branch. */
        assert(list[0].word10 == 4242);

        /* Not previously updated + required exists (sid/onid/
         * tsid match, polsat_id differs): no fresh entry, but
         * updatePolsatService still applied. */
        list[1].polsat_id = 31337;
        list[1].word10 = -1;
        flag = -1;
        assert(oa_fastscan_nit_polsat_channel_step(
                   list, 3, 1000, 2000, 56, 888, 1111, &out_entry,
                   &flag) == 0);
        assert(flag == 0);
        assert(list[1].word10 == 1111 && list[1].polsat_id == 888);

        /* Unknown service: not-prev, not-required -> fresh
         * entry produced even with no TSEntry match. */
        assert(oa_fastscan_nit_polsat_channel_step(
                   list, 3, 1000, 2000, 999, 5, 66, &out_entry,
                   &flag) == 1);
        assert(out_entry.service_id == 999);
        assert(oa_fastscan_nit_polsat_channel_step(
                   NULL, 3, 1000, 2000, 55, 777, 1, &out_entry, &flag) == 0);
        assert(oa_fastscan_nit_polsat_channel_step(
                   list, 3, 1000, 2000, 55, 777, 1, NULL, &flag) == 0);

        /* Tail push condition: service entries or polsat
         * fresh entries only (prev copies do not count). */
        assert(oa_fastscan_nit_tsentry_push_condition(0, 0) == 0);
        assert(oa_fastscan_nit_tsentry_push_condition(1, 0) == 1);
        assert(oa_fastscan_nit_tsentry_push_condition(0, 1) == 1);
        assert(oa_fastscan_nit_tsentry_push_condition(3, 2) == 1);

        /* LCN application loops. */
        {
            static const oa_fastscan_lcn_update lcns[3] = {
                { 55, 101, 1 }, { 57, 103, 0 }, { 999, 104, 1 },
            };
            assert(oa_fastscan_apply_lcn_updates(list, 3, lcns, 3) == 2);
            assert(list[0].word10 == 101 && list[0].flag14 == 1);
            assert(list[2].word10 == 103 && list[2].flag14 == 0);
            assert(oa_fastscan_apply_lcn_updates(NULL, 3, lcns, 3) == 0);
            assert(oa_fastscan_apply_lcn_updates(list, 3, NULL, 3) == 0);

            assert(oa_fastscan_apply_hd_lcn_updates(list, 3, lcns, 3) == 2);
            assert(list[0].word18 == 101 && list[0].flag16 == 1);
            assert(list[2].word18 == 103 && list[2].flag16 == 0);
            assert(oa_fastscan_apply_hd_lcn_updates(NULL, 3, lcns, 3) == 0);
        }
    }

    /* LCN fallback selection + nordig country gate. */
    {
        /* Each attempt wins only when all earlier miss. */
        assert(oa_fastscan_nit_select_lcn(1, 1, 1, 1, 1) ==
               OA_FASTSCAN_LCN_LOGICAL_PLAIN);
        assert(oa_fastscan_nit_select_lcn(0, 1, 1, 1, 1) ==
               OA_FASTSCAN_LCN_NORDIG_PLAIN);
        assert(oa_fastscan_nit_select_lcn(0, 0, 1, 1, 1) ==
               OA_FASTSCAN_LCN_NORDIG_REQUIRED);
        assert(oa_fastscan_nit_select_lcn(0, 0, 0, 1, 1) ==
               OA_FASTSCAN_LCN_LOGICAL_PLAIN);
        assert(oa_fastscan_nit_select_lcn(0, 0, 0, 0, 1) ==
               OA_FASTSCAN_LCN_LOGICAL_FASTSCAN_ARG);
        assert(oa_fastscan_nit_select_lcn(0, 0, 0, 0, 0) ==
               OA_FASTSCAN_LCN_NONE);
        /* Any nonzero counts as present. */
        assert(oa_fastscan_nit_select_lcn(-3, 0, 0, 0, 0) ==
               OA_FASTSCAN_LCN_LOGICAL_PLAIN);

        /* Country gate: descriptor side lowercased, 3 chars. */
        assert(oa_fastscan_nordig_country_matches("nor", "nor") == 1);
        assert(oa_fastscan_nordig_country_matches("nor", "NOR") == 1);
        assert(oa_fastscan_nordig_country_matches("nor", "NoR") == 1);
        assert(oa_fastscan_nordig_country_matches("NOR", "nor") == 0);
        assert(oa_fastscan_nordig_country_matches("norway", "NOR") == 1);
        assert(oa_fastscan_nordig_country_matches("nor", "norge") == 1);
        assert(oa_fastscan_nordig_country_matches("nor", "nox") == 0);
        assert(oa_fastscan_nordig_country_matches("nor", "mor") == 0);
        assert(oa_fastscan_nordig_country_matches("nor", "no") == 0);
        assert(oa_fastscan_nordig_country_matches("nor", "") == 0);
        assert(oa_fastscan_nordig_country_matches("", "") == 1);
        assert(oa_fastscan_nordig_country_matches(NULL, "nor") == 0);
        assert(oa_fastscan_nordig_country_matches("nor", NULL) == 0);
    }

    /* Finder state surface. */
    {
        oa_fastscan_finder_state st;
        static const int32_t tid42[1] = { 0x42 };
        static const int32_t tid41[1] = { 0x41 };
        static const int32_t two[2] = { 0x42, 0x42 };
        int dummy = 0;

        memset(&st, 0, sizeof st);
        oa_fastscan_state_set_country(&st, 44);
        assert(st.country_1a0 == 44);
        oa_fastscan_state_set_country(NULL, 1);

        st.word_34 = 77;
        st.word_5c = 88;
        oa_fastscan_state_set_in_scanning(&st, 0);
        assert(st.in_scanning_1f0 == 0 && st.word_34 == 77 &&
               st.word_5c == 88);
        oa_fastscan_state_set_in_scanning(&st, 1);
        assert(st.in_scanning_1f0 == 1 && st.word_34 == 0 &&
               st.word_5c == 0);
        oa_fastscan_state_set_in_scanning(NULL, 1);

        /* checkSdtsComplete predicate. */
        assert(oa_fastscan_check_sdts_complete(tid42, 1) == 1);
        assert(oa_fastscan_check_sdts_complete(tid41, 1) == 0);
        assert(oa_fastscan_check_sdts_complete(two, 2) == 0);
        assert(oa_fastscan_check_sdts_complete(tid42, 0) == 0);
        assert(oa_fastscan_check_sdts_complete(NULL, 1) == 0);

        /* checkSiComplete: gate from NIT ptr, sticky SDT flag
         * (hook consulted only while flag clear). */
        hook_calls = 0;
        assert(oa_fastscan_state_check_si_complete(
                   &st, NULL, counting_sdts_hook, &dummy) == 0);
        assert(st.nit_present_gate_19a == 0);
        assert(st.sdts_complete_199 == 1);
        assert(hook_calls == 1);
        assert(oa_fastscan_state_check_si_complete(
                   &st, &dummy, counting_sdts_hook, &dummy) == 1);
        assert(st.nit_present_gate_19a == 1);
        assert(hook_calls == 1); /* sticky: not re-consulted */
        assert(oa_fastscan_state_check_si_complete(
                   NULL, &dummy, counting_sdts_hook, &dummy) == 0);

        /* setSDTVersion stub always returns 1. */
        assert(oa_fastscan_set_sdt_version(0, 0, 0) == 1);
        assert(oa_fastscan_set_sdt_version(99, 88, 77) == 1);
    }

    /* TSEntry::addService append semantics. */
    {
        oa_fastscan_service_entry list[2];
        oa_fastscan_service_entry e;
        size_t count = 0;

        oa_fastscan_service_entry_init(&e, 4242, 1, 2, 3);
        assert(oa_fastscan_tsentry_add_service(list, &count, 2, &e) == 1);
        assert(count == 1 && list[0].service_id == 4242);
        /* Stored copy is independent of the source. */
        e.service_id = 9999;
        assert(list[0].service_id == 4242);
        /* Duplicate append allowed (no dedup in stock). */
        oa_fastscan_service_entry_init(&e, 4242, 1, 2, 3);
        assert(oa_fastscan_tsentry_add_service(list, &count, 2, &e) == 1);
        assert(count == 2);
        /* Full / NULL safety. */
        assert(oa_fastscan_tsentry_add_service(list, &count, 2, &e) == 0);
        assert(count == 2);
        assert(oa_fastscan_tsentry_add_service(NULL, &count, 2, &e) == 0);
        assert(oa_fastscan_tsentry_add_service(list, NULL, 2, &e) == 0);
        assert(oa_fastscan_tsentry_add_service(list, &count, 2, NULL) == 0);
        assert(count == 2);
    }

    /* threadMain dispatch decisions. */
    {
        /* Message-type classification (asm cmp chain). */
        assert(oa_fastscan_thread_dispatch(0x12) == OA_FINDER_THREAD_SDT);
        assert(oa_fastscan_thread_dispatch(0x11) ==
               OA_FINDER_THREAD_TS_STATUS);
        assert(oa_fastscan_thread_dispatch(0x13) == OA_FINDER_THREAD_BAT);
        assert(oa_fastscan_thread_dispatch(0x14) == OA_FINDER_THREAD_NIT);
        assert(oa_fastscan_thread_dispatch(0x2f) == OA_FINDER_THREAD_FST);
        assert(oa_fastscan_thread_dispatch(0xc) == OA_FINDER_THREAD_IGNORE);
        assert(oa_fastscan_thread_dispatch(0) == OA_FINDER_THREAD_IGNORE);
        assert(oa_fastscan_thread_dispatch(0x99) ==
               OA_FINDER_THREAD_IGNORE);
        assert(oa_fastscan_thread_dispatch(-1) == OA_FINDER_THREAD_IGNORE);

        /* TS gate: network_type & 0x22, word not 0x11/0. */
        assert(oa_fastscan_thread_ts_gate(0x22, 3) == 1);
        assert(oa_fastscan_thread_ts_gate(0x20, 3) == 1);
        assert(oa_fastscan_thread_ts_gate(0x02, 3) == 1);
        assert(oa_fastscan_thread_ts_gate(0x01, 3) == 0);
        assert(oa_fastscan_thread_ts_gate(0x22, 0x11) == 0);
        assert(oa_fastscan_thread_ts_gate(0x22, 0) == 0);
        assert(oa_fastscan_thread_ts_gate(0x22, 0x16) == 1);

        /* TS status actions. */
        assert(oa_fastscan_thread_ts_action(1, 1) == OA_FINDER_TS_LOCK_FAIL);
        assert(oa_fastscan_thread_ts_action(1, 0) == OA_FINDER_TS_NONE);
        assert(oa_fastscan_thread_ts_action(0, 1) == OA_FINDER_TS_LOCKED);
        assert(oa_fastscan_thread_ts_action(0, 0) == OA_FINDER_TS_NONE);
        assert(oa_fastscan_thread_ts_action(2, 0) == OA_FINDER_TS_STOP);
        assert(oa_fastscan_thread_ts_action(2, 1) == OA_FINDER_TS_STOP);
        assert(oa_fastscan_thread_ts_action(3, 1) == OA_FINDER_TS_NONE);
        assert(oa_fastscan_thread_ts_action(-1, 1) == OA_FINDER_TS_NONE);

        /* BAT/FST and SDT gates. */
        assert(oa_fastscan_thread_bat_fst_accepted(1, 1) == 1);
        assert(oa_fastscan_thread_bat_fst_accepted(1, 0) == 0);
        assert(oa_fastscan_thread_bat_fst_accepted(0, 1) == 0);
        assert(oa_fastscan_thread_sdt_should_process(1, 1) == 1);
        assert(oa_fastscan_thread_sdt_should_process(0, 1) == 0);
        assert(oa_fastscan_thread_sdt_should_process(1, 0) == 0);
        assert(oa_fastscan_thread_sdt_should_check_si(1) == 1);
        assert(oa_fastscan_thread_sdt_should_check_si(0) == 0);

        /* NIT acceptance per finder word. */
        assert(oa_fastscan_thread_nit_accept(0xbc, 4, 0, 0, 0) == 1);
        assert(oa_fastscan_thread_nit_accept(0x40, 5, 0, 0, 1) == 1);
        assert(oa_fastscan_thread_nit_accept(0x40, 5, 0, 0, 0) == 0);
        assert(oa_fastscan_thread_nit_accept(0x40, 0x16, 1, 0, 0) == 1);
        assert(oa_fastscan_thread_nit_accept(0x40, 0x16, 0, 0x71, 0) == 1);
        assert(oa_fastscan_thread_nit_accept(0x40, 0x16, 0, 0x70, 0) == 0);
        assert(oa_fastscan_thread_nit_accept(0x40, 0xd, 0, 0, 0) == 1);
        assert(oa_fastscan_thread_nit_accept(0x40, 0x19, 1, 0, 0) == 1);
        assert(oa_fastscan_thread_nit_accept(0x40, 0x19, 0, 0, 0) == 0);
        assert(oa_fastscan_thread_nit_accept(0x40, 4, 1, 0x71, 1) == 0);

        /* Thread exit after NIT: only non-fastscan + unlocked. */
        assert(oa_fastscan_thread_nit_exits(0, 0) == 1);
        assert(oa_fastscan_thread_nit_exits(0, 1) == 0);
        assert(oa_fastscan_thread_nit_exits(1, 0) == 0);
        assert(oa_fastscan_thread_nit_exits(1, 1) == 0);
    }

    /* threadMain timeout selector + SDT version decision. */
    {
        oa_fastscan_timeout_decision d;
        oa_fastscan_sdt_decision s;

        /* Not timed out: reset or completion by local_3e4,
         * timeout stays the remaining budget. */
        d = oa_fastscan_thread_timeout_decision(0, 0, 1, 0, 0xd, 0, 0, 0, 0, 1);
        assert(d.reset_locals && !d.completion && !d.timeout_minus_one);
        d = oa_fastscan_thread_timeout_decision(0, 1, 0, 0, 0xd, 0, 0, 0, 0, 0);
        assert(d.completion && !d.reset_locals && !d.timeout_minus_one);

        /* Timed out, not armed (3e4=0), unlocked: reset only. */
        d = oa_fastscan_thread_timeout_decision(1, 0, 0, 0, 4, 0, 0, 0, 0, 0);
        assert(d.reset_locals && !d.completion && !d.normal_update &&
               !d.linkage_update && d.timeout_minus_one);
        /* Timed out, not armed, locked, word 0xd: linkage+reset. */
        d = oa_fastscan_thread_timeout_decision(1, 0, 0, 1, 0xd, 0, 0, 0, 0, 1);
        assert(d.linkage_update && d.reset_locals && !d.completion &&
               d.timeout_minus_one);
        /* Timed out, not armed, locked, word other: reset. */
        d = oa_fastscan_thread_timeout_decision(1, 0, 0, 0, 4, 0, 0, 0, 0, 1);
        assert(d.reset_locals && !d.linkage_update && d.timeout_minus_one);

        /* Armed, ordinary word, locked: NORMAL + COMPLETION. */
        d = oa_fastscan_thread_timeout_decision(1, 1, 1, 0, 4, 0, 0, 0, 0, 1);
        assert(d.normal_update && d.completion && !d.linkage_update &&
               d.timeout_minus_one);
        /* Armed, ordinary word, unlocked: NORMAL + RESET. */
        d = oa_fastscan_thread_timeout_decision(1, 1, 1, 0, 4, 0, 0, 0, 0, 0);
        assert(d.normal_update && d.reset_locals && !d.completion);
        /* Armed, word 0x19 no byte conds: COMPLETION only. */
        d = oa_fastscan_thread_timeout_decision(1, 1, 1, 0, 0x19, 0, 0, 0, 0, 1);
        assert(d.completion && !d.normal_update && !d.linkage_update &&
               d.timeout_minus_one);
        /* Armed, word 0x19 with byte45 cond: NORMAL path. */
        d = oa_fastscan_thread_timeout_decision(1, 1, 1, 0, 0x19, 1, 0, 0, 0, 1);
        assert(d.normal_update && d.completion && !d.linkage_update);
        /* Armed, word 0xd, no conds, locked: LINKAGE+COMPLETION. */
        d = oa_fastscan_thread_timeout_decision(1, 1, 1, 0, 0xd, 0, 0, 0, 0, 1);
        assert(d.linkage_update && d.completion && !d.normal_update &&
               d.timeout_minus_one);
        /* Armed, word 0xd, no conds, unlocked: COMPLETION only. */
        d = oa_fastscan_thread_timeout_decision(1, 1, 1, 0, 0xd, 0, 0, 0, 0, 0);
        assert(d.completion && !d.linkage_update && !d.normal_update);
        /* Armed, word 0xd, byte1a5 cond, locked: NORMAL+LINKAGE+COMPLETION. */
        d = oa_fastscan_thread_timeout_decision(1, 1, 1, 0, 0xd, 0, 0, 1, 0, 1);
        assert(d.normal_update && d.linkage_update && d.completion);
        /* Not armed because 3f8 set, locked, word 0xd: LINKAGE+COMPLETION
         * via LAB_00aa4f64 (3e4 set here). */
        d = oa_fastscan_thread_timeout_decision(1, 1, 1, 1, 0xd, 0, 0, 0, 0, 1);
        assert(d.linkage_update && d.completion && !d.normal_update);

        /* SDT version decision. */
        s = oa_fastscan_thread_sdt_decision(4, 0, 0, 0, 0, 0, 0, 0, 0, 0);
        assert(s.mode == OA_FASTSCAN_SDT_PLAIN_UPDATE && !s.reset_flags);
        s = oa_fastscan_thread_sdt_decision(0x19, 0, 0, 1, 0, 0, 0, 0, 1, 1);
        assert(s.mode == OA_FASTSCAN_SDT_NONE);
        s = oa_fastscan_thread_sdt_decision(0x19, 1, 1, 1, 0, 0, 0, 0, 1, 1);
        assert(s.mode == OA_FASTSCAN_SDT_PLAIN_UPDATE);
        s = oa_fastscan_thread_sdt_decision(0xd, 1, 0, 1, 0, 0, 0, 0, 1, 1);
        assert(s.mode == OA_FASTSCAN_SDT_VERSION_UPDATE && s.reset_flags);
        s = oa_fastscan_thread_sdt_decision(0xd, 1, 0, 1, 1, 0, 0, 0, 1, 1);
        assert(s.mode == OA_FASTSCAN_SDT_VERSION_UPDATE && !s.reset_flags);
        s = oa_fastscan_thread_sdt_decision(0xd, 1, 0, 0, 0, 0, 0, 0, 1, 1);
        assert(s.mode == OA_FASTSCAN_SDT_NONE);
        s = oa_fastscan_thread_sdt_decision(0xd, 1, 0, 0, 0, 0, 1, 0, 1, 0);
        assert(s.mode == OA_FASTSCAN_SDT_VERSION_UPDATE && !s.reset_flags);
        s = oa_fastscan_thread_sdt_decision(0x19, 1, 0, 1, 0, 0, 0, 0, 0, 1);
        assert(s.mode == OA_FASTSCAN_SDT_VERSION_UPDATE && !s.reset_flags);
        s = oa_fastscan_thread_sdt_decision(0x19, 1, 0, 1, 0, 0, 0, 0, 1, 0);
        assert(s.mode == OA_FASTSCAN_SDT_VERSION_UPDATE && !s.reset_flags);
    }

    /* Completion predicates + markAll + client updates + linkage. */
    {
        static const int flags_all[2] = { 1, 1 };
        static const int flags_mixed[3] = { 1, 0, 0 };
        oa_fransat_ecn_entry fentries[3] = {
            { 1, 10, 100, 55, 0 },
            { 1, 11, 101, 56, 1 },
            { 2, 12, 102, 57, 0 },
        };
        oa_fastscan_default_service lrows[3];
        oa_finder_incomplete_input in;
        oa_finder_incomplete_decision d;
        int32_t counter = 7;
        size_t produced;

        assert(oa_fastscan_tsentry_all_complete(3, 3) == 1);
        assert(oa_fastscan_tsentry_all_complete(2, 3) == 0);
        assert(oa_fransat_all_complete(3, 3) == 1);
        assert(oa_fransat_all_complete(3, 2) == 0);
        assert(oa_fastscan_tivibu_all_complete(5, 5) == 1);
        assert(oa_fastscan_tivibu_all_complete(5, 4) == 0);

        oa_fransat_mark_all_complete(fentries, 3, &counter);
        assert(counter == 3);
        assert(fentries[0].complete == 1 && fentries[1].complete == 1 &&
               fentries[2].complete == 1);
        oa_fransat_mark_all_complete(NULL, 3, &counter);
        oa_fransat_mark_all_complete(fentries, 3, NULL);

        /* Gate off: nothing. */
        memset(&in, 0, sizeof in);
        d = oa_finder_update_clients_from_incomplete(&in);
        assert(!d.broadcast && !d.run_fransat_defaults && d.defaults_runs == 0);
        d = oa_finder_update_clients_from_incomplete(NULL);
        assert(!d.broadcast && d.final_counter == 0);

        /* Fransat branch. */
        in.gate_19a = 1;
        in.finder_word = 0xd;
        in.byte_1f0 = 0;
        in.all_fransat_complete = 1;
        in.fransat_incomplete_nonzero = 0;
        in.v84_result = 0;
        d = oa_finder_update_clients_from_incomplete(&in);
        assert(d.run_fransat_defaults && d.broadcast && d.set_byte214);
        in.byte_1f0 = 1;
        d = oa_finder_update_clients_from_incomplete(&in);
        assert(!d.run_fransat_defaults && d.broadcast);
        in.fransat_incomplete_nonzero = 1;
        d = oa_finder_update_clients_from_incomplete(&in);
        assert(!d.broadcast && !d.set_byte214);
        in.fransat_incomplete_nonzero = 0;
        in.v84_result = 1;
        d = oa_finder_update_clients_from_incomplete(&in);
        assert(!d.broadcast);

        /* Tivibu branch. */
        memset(&in, 0, sizeof in);
        in.gate_19a = 1;
        in.finder_word = 0x19;
        in.all_tivibu_complete = 1;
        d = oa_finder_update_clients_from_incomplete(&in);
        assert(d.broadcast && d.clear_tivibu_lcn && d.set_byte214);
        in.v84_result = 1;
        d = oa_finder_update_clients_from_incomplete(&in);
        assert(!d.broadcast && !d.clear_tivibu_lcn);

        /* Generic branch: per-entry defaults + counter. */
        memset(&in, 0, sizeof in);
        in.gate_19a = 1;
        in.finder_word = 4;
        in.tsentry_flags = flags_mixed;
        in.tsentry_count = 3;
        in.initial_counter = 1;
        d = oa_finder_update_clients_from_incomplete(&in);
        assert(d.defaults_runs == 2 && d.final_counter == 3);
        assert(d.reached_total && d.broadcast && d.set_byte214);
        /* Same but v84 blocks broadcast; reached_total still set. */
        in.v84_result = 1;
        d = oa_finder_update_clients_from_incomplete(&in);
        assert(d.reached_total && !d.broadcast);
        /* All complete already: no runs, counter==total broadcasts. */
        in.v84_result = 0;
        in.tsentry_flags = flags_all;
        in.tsentry_count = 2;
        in.initial_counter = 2;
        d = oa_finder_update_clients_from_incomplete(&in);
        assert(d.defaults_runs == 0 && d.final_counter == 2 && d.broadcast);
        /* Zero entries: no broadcast (stock early path). */
        in.tsentry_count = 0;
        in.initial_counter = 0;
        d = oa_finder_update_clients_from_incomplete(&in);
        assert(!d.broadcast && d.defaults_runs == 0);

        /* Linkage rows: hook found / miss / setcurrent-fail. */
        fentries[0].complete = 0;
        fentries[1].complete = 0;
        fentries[2].complete = 0;
        produced = oa_finder_linkage_rows(fentries, 3, linkage_ts_hook,
                                           NULL, lrows, 3);
        assert(produced == 2); /* middle entry (tsid 11) skipped */
        assert(lrows[0].service_id == 100 && lrows[0].ts_word == 0x1234);
        assert(strcmp(lrows[0].name, "Custom Name") == 0);
        assert(lrows[0].word10 == 5000 && lrows[0].mapped_type == 1 &&
               lrows[0].flags == 5 && lrows[0].network_type == 0x22 &&
               lrows[0].fransat_service == 1);
        assert(lrows[1].service_id == 102 && lrows[1].ts_word == 0);
        assert(strcmp(lrows[1].name, "New program") == 0);
        /* NULL hook: all rows with word 0. */
        produced = oa_finder_linkage_rows(fentries, 3, NULL, NULL, lrows, 3);
        assert(produced == 3 && lrows[1].ts_word == 0);
        assert(oa_finder_linkage_rows(NULL, 3, NULL, NULL, lrows, 3) == 0);
        assert(oa_finder_linkage_rows(fentries, 3, NULL, NULL, NULL, 3) == 0);
    }

    /* Completion sub-legs + FST/SDT client updates. */
    {
        oa_finder_completion_decision c;
        oa_finder_fst_input fin;
        oa_finder_fst_decision fd;
        oa_finder_sdt_input sin;
        oa_finder_sdt_decision sd;
        static const int was_mixed[3] = { 1, 0, 0 };
        static const int now_mixed[3] = { 1, 1, 0 };
        static const uint32_t tsids[3] = { 10, 11, 12 };
        static const uint32_t onids[3] = { 20, 21, 22 };

        /* Completion: equal counter shortcut. */
        c = oa_fastscan_thread_completion_decision(0xd, 1, 1, 0, 0, 1, 0, 1);
        assert(c.local_3f8 == 1 && c.mark_all_fransat && c.broadcast &&
               c.set_byte214 && !c.timer_reset);
        /* Once-only byte20c already set: no sub-legs. */
        c = oa_fastscan_thread_completion_decision(0xd, 1, 1, 1, 0, 1, 0, 0);
        assert(!c.mark_all_fransat && !c.broadcast && !c.local_3f8 &&
               c.timer_reset);
        /* v84 blocks broadcast but mark-all still runs. */
        c = oa_fastscan_thread_completion_decision(0xd, 1, 1, 0, 1, 1, 1, 0);
        assert(c.mark_all_fransat && !c.broadcast && !c.timer_reset);
        /* Non-Fransat word: no mark-all. */
        c = oa_fastscan_thread_completion_decision(4, 1, 1, 0, 0, 1, 0, 0);
        assert(!c.mark_all_fransat && c.broadcast && c.timer_reset);
        /* byte1a4 clear: no once-only leg. */
        c = oa_fastscan_thread_completion_decision(0xd, 1, 0, 0, 0, 1, 0, 0);
        assert(!c.mark_all_fransat && !c.broadcast);

        /* FST: gate/count early returns. */
        memset(&fin, 0, sizeof fin);
        fd = oa_finder_update_clients_from_fst(&fin);
        assert(fd.early_return && fd.parse_runs == 0);
        fin.gate_19a = 1;
        fd = oa_finder_update_clients_from_fst(&fin);
        assert(fd.early_return); /* zero TSEntries */
        /* Fastscan version range [1,30]. */
        fin.is_fastscan = 1;
        fin.tsentry_count = 3;
        fin.was_complete_flags = was_mixed;
        fin.now_complete_flags = now_mixed;
        fin.fst_version = 0;
        fd = oa_finder_update_clients_from_fst(&fin);
        assert(fd.early_return);
        fin.fst_version = 32;
        fd = oa_finder_update_clients_from_fst(&fin);
        assert(fd.early_return);
        fin.fst_version = 31;
        fd = oa_finder_update_clients_from_fst(&fin);
        assert(!fd.early_return);
        fin.fst_version = 30;
        fin.byte_204_publisher = 1;
        fin.prev_version_200 = 29;
        fin.byte_1f0 = 1;
        fin.initial_counter = 1;
        fd = oa_finder_update_clients_from_fst(&fin);
        assert(!fd.early_return && fd.publish_search_state &&
               fd.store_version);
        assert(fd.parse_runs == 3 && fd.final_counter == 2);
        assert(!fd.reached_total_1a7 && fd.broadcast_events == 0);
        /* Counter reaches total on entry2 (index1): broadcast
         * fires that iteration and again on the next one. */
        fin.initial_counter = 2;
        fd = oa_finder_update_clients_from_fst(&fin);
        assert(fd.reached_total_1a7 && fd.final_counter == 3);
        assert(fd.broadcast_events == 2 && fd.set_byte214);
        /* v84 blocks broadcasts. */
        fin.v84_result = 1;
        fd = oa_finder_update_clients_from_fst(&fin);
        assert(fd.broadcast_events == 0 && !fd.set_byte214);
        /* Non-fastscan: version unchecked, no publish/store. */
        fin.is_fastscan = 0;
        fin.v84_result = 0;
        fin.fst_version = 999;
        fd = oa_finder_update_clients_from_fst(&fin);
        assert(!fd.early_return && !fd.publish_search_state &&
               !fd.store_version && fd.parse_runs == 3);
        fd = oa_finder_update_clients_from_fst(NULL);
        assert(fd.early_return == 0 && fd.parse_runs == 0);

        /* SDT: gate off. */
        memset(&sin, 0, sizeof sin);
        sd = oa_finder_update_clients_from_sdt(&sin);
        assert(sd.return_value == 0 && !sd.do_parse_generic);
        /* Fransat branch. */
        sin.gate_19a = 1;
        sin.finder_word = 0xd;
        sin.parse_result = 0;
        sd = oa_finder_update_clients_from_sdt(&sin);
        assert(sd.do_parse_fransat && sd.return_value == 0);
        sin.parse_result = 1;
        sin.all_fransat_complete = 1;
        sin.byte1a4 = 1;
        sd = oa_finder_update_clients_from_sdt(&sin);
        assert(sd.return_value == 1 && sd.broadcast && sd.set_byte20c &&
               sd.set_byte46 && sd.set_byte214);
        sin.byte20c_in = 1;
        sd = oa_finder_update_clients_from_sdt(&sin);
        assert(!sd.set_byte20c && sd.broadcast);
        sin.fransat_linkage_nonzero = 1;
        sd = oa_finder_update_clients_from_sdt(&sin);
        assert(!sd.broadcast && sd.return_value == 1);
        /* Tivibu branch. */
        memset(&sin, 0, sizeof sin);
        sin.gate_19a = 1;
        sin.finder_word = 0x19;
        sin.parse_result = 1;
        sin.all_tivibu_complete = 1;
        sd = oa_finder_update_clients_from_sdt(&sin);
        assert(sd.do_parse_tivibu && sd.broadcast && sd.clear_tivibu &&
               sd.set_byte46 && sd.set_byte1a6 && sd.set_byte214);
        sin.byte46_in = 1;
        sin.byte1a6_in = 1;
        sd = oa_finder_update_clients_from_sdt(&sin);
        assert(!sd.set_byte46 && !sd.set_byte1a6 && sd.broadcast);
        /* Generic branch: match on (tsid,onid), parse always,
         * counter only on incomplete->complete. */
        memset(&sin, 0, sizeof sin);
        sin.gate_19a = 1;
        sin.finder_word = 4;
        sin.sdt_tsid = 11;
        sin.sdt_onid = 21;
        sin.entry_tsids = tsids;
        sin.entry_onids = onids;
        sin.was_complete_flags = was_mixed;
        sin.now_complete_flags = now_mixed;
        sin.tsentry_count = 3;
        sin.initial_counter = 2;
        sd = oa_finder_update_clients_from_sdt(&sin);
        assert(sd.return_value == 1 && sd.do_parse_generic &&
               sd.parse_runs == 1 && sd.final_counter == 3);
        assert(sd.broadcast && sd.set_byte214);
        /* Polsat word: parse only when was-incomplete. */
        sin.finder_word = 0x16;
        sin.initial_counter = 1;
        sd = oa_finder_update_clients_from_sdt(&sin);
        assert(sd.do_parse_polsat && sd.parse_runs == 1 &&
               sd.final_counter == 2 && !sd.broadcast);
        /* Polsat was-complete match: no parse, broadcast check
         * still runs (counter already total). */
        sin.tsentry_count = 1;
        sin.sdt_tsid = 10;
        sin.sdt_onid = 20;
        sin.initial_counter = 1;
        sd = oa_finder_update_clients_from_sdt(&sin);
        assert(!sd.do_parse_polsat && sd.parse_runs == 0 && sd.broadcast);
        /* NULL safety. */
        sd = oa_finder_update_clients_from_sdt(NULL);
        assert(sd.return_value == 0);
    }

    /* parseServiceDetailsFromSDT / FromFST transforms. */
    {
        oa_fastscan_service_entry entries[3];
        oa_fastscan_default_service rows[4];
        oa_fastscan_parse_outcome outcome;
        size_t produced;
        static const oa_fastscan_parse_service_input svcs[4] = {
            /* sid, onid, tsid, name, provider, type, hevc, cavail, ccode */
            { 55, 2000, 1000, "Chan A", "Prov A", 1, 1, 1, 44 },
            { 56, 2000, 1000, "Chan B", "Prov B", 7, 0, 0, 0 },
            { 57, 2000, 1000, "Chan C", "Free to air", 27, 0, 1, 33 },
            { 999, 2000, 1000, "Ghost", "Prov G", 1, 0, 0, 0 },
        };

        oa_fastscan_service_entry_init(&entries[0], 55, 1000, 2000, 2);
        entries[0].word10 = 111;
        entries[0].word18 = 222;
        entries[0].flag14 = 0; /* word14==0: accessor type path */
        oa_fastscan_service_entry_init(&entries[1], 56, 1000, 2000, 2);
        entries[1].word10 = 333;
        entries[1].word18 = 444;
        /* flag14 defaults 1: word14!=0 path */
        oa_fastscan_service_entry_init(&entries[2], 57, 1000, 2000, 2);
        entries[2].word10 = 555;
        entries[2].word18 = 666;
        entries[2].flag14 = 0;
        entries[2].flag16 = 1; /* word14 != 0 via flag16 */

        /* Gate off: nothing, no broadcast. */
        produced = oa_fastscan_parse_from_sdt(
            entries, 3, svcs, 4, 0, 9000, 4, rows, 4, &outcome);
        assert(produced == 0 && outcome.broadcast_first_arg == -1 &&
               outcome.rows_produced == 0);

        /* SDT parse. */
        produced = oa_fastscan_parse_from_sdt(
            entries, 3, svcs, 4, 1, 9000, 4, rows, 4, &outcome);
        assert(produced == 3 && outcome.broadcast_first_arg == 0);
        /* Entry0: word14==0 -> mapped accessor (1), stored back. */
        assert(rows[0].mapped_type == 1 && rows[0].word10 == 111 &&
               rows[0].word18 == 222 && rows[0].flags == 5);
        assert(rows[0].country_code == 44 && rows[0].hevc_uhd == 1);
        assert(rows[0].network_id == 9000 && rows[0].network_type == 4);
        assert(entries[0].type_word == 1 && entries[0].complete == 1);
        /* Entry1: flag14=1 -> mapped = mapType(1)=1, flags 7. */
        assert(rows[1].mapped_type == 1 && rows[1].flags == 7);
        assert(rows[1].word10 == 333 && rows[1].word18 == 444);
        assert(entries[1].complete == 1);
        /* Entry2: word14!=0 via flag16 (low byte 0) -> mapType(0)=0. */
        assert(rows[2].mapped_type == 0 && rows[2].flags == 5);
        assert(rows[2].country_code == 33);
        /* Ghost service (999) skipped silently in count. */

        /* Empty result with gate on: empty broadcast (4). */
        produced = oa_fastscan_parse_from_sdt(
            entries, 3, svcs + 3, 1, 1, 9000, 4, rows, 4, &outcome);
        assert(produced == 0 && outcome.broadcast_first_arg == 4);

        /* FST parse on fresh entries. */
        oa_fastscan_service_entry_init(&entries[0], 55, 1000, 2000, 2);
        entries[0].word10 = 111;
        entries[0].flag14 = 0;
        oa_fastscan_service_entry_init(&entries[1], 56, 1000, 2000, 2);
        entries[1].word10 = 333;
        oa_fastscan_service_entry_init(&entries[2], 57, 1000, 2000, 2);
        entries[2].word10 = 555;
        entries[2].flag14 = 0;
        entries[2].flag16 = 1;
        produced = oa_fastscan_parse_from_fst(
            entries, 3, svcs, 4, 1, 9000, 4, rows, 4, &outcome);
        assert(produced == 3 && outcome.broadcast_first_arg == 0);
        /* Provider != "Free to air" -> +8 flag bit. */
        assert(rows[0].flags == (5 | 8) && rows[0].word18 == -1);
        assert(rows[0].mapped_type == 1 && rows[0].word10 == 111);
        /* flag14=1 entry: 7|8. */
        assert(rows[1].flags == (7 | 8));
        /* Free-to-air provider: no +8. */
        assert(rows[2].flags == 5 && rows[2].word10 == 555);
        produced = oa_fastscan_parse_from_fst(
            entries, 3, svcs + 3, 1, 1, 9000, 4, rows, 4, &outcome);
        assert(produced == 0 && outcome.broadcast_first_arg == 4);
        produced = oa_fastscan_parse_from_fst(
            entries, 3, svcs, 4, 0, 9000, 4, rows, 4, &outcome);
        assert(produced == 0 && outcome.broadcast_first_arg == -1);
        assert(oa_fastscan_parse_from_fst(
                   entries, 3, svcs, 4, 1, 9000, 4, rows, 4, NULL) == 3);
    }

    /* Polsat parse + operator (Fransat/Tivibu) row builders. */
    {
        oa_fastscan_service_entry entries[3];
        oa_fastscan_default_service rows[4];
        oa_fastscan_parse_outcome outcome;
        oa_fastscan_operator_row_input oin;
        size_t produced;
        static const oa_fastscan_polsat_parse_input psvc[1] = {
            { 55, 2000, 1000, "Polsat Chan", "Prov P", 27, 1, 1, 1, 33, 1 },
        };

        /* Scrambled/event flags helper. */
        assert(oa_fastscan_sdt_scrambled_flags(0, 0, 0) == 7);
        assert(oa_fastscan_sdt_scrambled_flags(1, 0, 0) == 0xf);
        assert(oa_fastscan_sdt_scrambled_flags(0, 1, 0) == 0xf);
        assert(oa_fastscan_sdt_scrambled_flags(0, 0, 1) == (7 | 0x2000));
        assert(oa_fastscan_sdt_scrambled_flags(1, 1, 1) == (0xf | 0x2000));

        /* Two required entries for sid 55 (duplicate match):
         * idx0 polsat_id 0xffff (skipped row), idx1 normal. */
        oa_fastscan_service_entry_init(&entries[0], 55, 1000, 2000, 2);
        entries[0].word10 = 111;
        entries[0].word18 = 222;
        entries[0].polsat_id = 0xffff;
        oa_fastscan_service_entry_init(&entries[1], 55, 1000, 2000, 2);
        entries[1].word10 = 333;
        entries[1].word18 = -5;
        entries[1].polsat_id = 777;
        entries[1].polsat_locked = 1;
        entries[1].flag14 = 0;
        entries[1].flag16 = 0;
        oa_fastscan_service_entry_init(&entries[2], 56, 1000, 2000, 2);

        /* Finder flag 1a9 set: both matches visited; first
         * skipped (0xffff), second produced. */
        produced = oa_fastscan_parse_polsat_from_sdt(
            entries, 3, psvc, 1, 1, 1, 9000, 4, rows, 4, &outcome);
        assert(produced == 1 && outcome.broadcast_first_arg == 0);
        assert(rows[0].service_id == 55 && rows[0].word10 == 333 &&
               rows[0].word18 == -5);
        /* flags: flag14=0 -> 5; word18<=0 no bits; scrambled +8;
         * EIT +0x2000. */
        assert(rows[0].flags == (5 | 8 | 0x2000));
        assert(rows[0].mapped_type == 27);
        assert(rows[0].polsat_service == 1 && rows[0].polsat_id == 777 &&
               rows[0].polsat_locked == 1);
        assert(rows[0].country_code == 33 && rows[0].hevc_uhd == 1);
        /* Both entries marked complete by the walk. */
        assert(entries[0].complete == 1 && entries[1].complete == 1);

        /* Finder flag clear: do-while stops after first probe
         * (idx0 skipped row -> zero produced, empty broadcast). */
        oa_fastscan_service_entry_init(&entries[0], 55, 1000, 2000, 2);
        entries[0].polsat_id = 0xffff;
        oa_fastscan_service_entry_init(&entries[1], 55, 1000, 2000, 2);
        entries[1].polsat_id = 777;
        produced = oa_fastscan_parse_polsat_from_sdt(
            entries, 3, psvc, 1, 1, 0, 9000, 4, rows, 4, &outcome);
        assert(produced == 0 && outcome.broadcast_first_arg == 4);
        assert(entries[0].complete == 1 && entries[1].complete == 0);

        /* Gate off: nothing. */
        produced = oa_fastscan_parse_polsat_from_sdt(
            entries, 3, psvc, 1, 0, 1, 9000, 4, rows, 4, &outcome);
        assert(produced == 0 && outcome.broadcast_first_arg == -1);

        /* Fransat row builder. */
        memset(&oin, 0, sizeof oin);
        oin.name = "F Chan";
        oin.provider = "Prov F";
        oin.service_id = 700;
        oin.word10_value = 5000;
        oin.onid = 1;
        oin.tsid = 2;
        oin.ts_word = 0x1234;
        oin.network_id = 9000;
        oin.network_type = 4;
        oin.accessor_type = 27;
        oin.scrambled = 0;
        oin.desc53_present = 1;
        oin.eit_present_following = 1;
        oin.country_available = 1;
        oin.country_code = 33;
        oin.hevc_uhd = 1;
        assert(oa_fastscan_fransat_row(&oin, &rows[0]) == 1);
        assert(rows[0].word10 == 5000 && rows[0].mapped_type == 27);
        assert(rows[0].flags == (0xf | 0x2000));
        assert(rows[0].fransat_service == 1 && rows[0].tivibu_service == 0);
        assert(rows[0].country_code == 33 && rows[0].ts_word == 0x1234);
        assert(rows[0].word18 == -1);

        /* Tivibu row builder: word10 = lcn. */
        oin.word10_value = 101;
        oin.scrambled = 0;
        oin.desc53_present = 0;
        oin.eit_present_following = 0;
        assert(oa_fastscan_tivibu_row(&oin, &rows[0]) == 1);
        assert(rows[0].word10 == 101 && rows[0].flags == 7);
        assert(rows[0].tivibu_service == 1 && rows[0].fransat_service == 0);
        assert(oa_fastscan_fransat_row(NULL, &rows[0]) == 0);
        assert(oa_fastscan_tivibu_row(&oin, NULL) == 0);

        /* Tail reset helper matrix. */
        assert(oa_fastscan_parse_tail_reset(1, 0, 0, 0, 0) == 1);
        assert(oa_fastscan_parse_tail_reset(1, 0, 0, 1, 0) == 1);
        assert(oa_fastscan_parse_tail_reset(1, 0, 0, 1, 1) == 0);
        assert(oa_fastscan_parse_tail_reset(0, 0, 0, 0, 0) == 0);
        assert(oa_fastscan_parse_tail_reset(1, 1, 0, 0, 0) == 0);
        assert(oa_fastscan_parse_tail_reset(1, 0, 1, 0, 0) == 0);
    }

    /* markFransat/TivibuServiceComplete + linkage + initialise. */
    {
        oa_fransat_ecn_entry fentries[3] = {
            { 1, 10, 100, 55, 0 },
            { 1, 10, 100, 56, 0 },
            { 1, 11, 100, 57, 0 },
        };
        oa_tivibu_lcn_entry lcn_entries[3];
        oa_fastscan_service_entry app;
        oa_fastscan_default_service row;
        int32_t counter = 0;
        int32_t word5c = 40;

        /* Fransat mark: first incomplete triple match only. */
        assert(oa_fransat_mark_service_complete(fentries, 3, 100, 1, 10,
                                                &counter) == 1);
        assert(fentries[0].complete == 1 && counter == 1);
        assert(oa_fransat_mark_service_complete(fentries, 3, 100, 1, 10,
                                                &counter) == 1);
        assert(fentries[1].complete == 1 && counter == 2);
        assert(oa_fransat_mark_service_complete(fentries, 3, 100, 1, 10,
                                                &counter) == 0);
        assert(counter == 2);
        assert(oa_fransat_mark_service_complete(fentries, 3, 100, 1, 11,
                                                NULL) == 1);
        assert(oa_fransat_mark_service_complete(NULL, 3, 100, 1, 10,
                                                &counter) == 0);

        /* Tivibu LCN layout + mark. */
        oa_tivibu_lcn_entry_init(&lcn_entries[0], 200, 101);
        oa_tivibu_lcn_entry_init(&lcn_entries[1], 200, 102);
        oa_tivibu_lcn_entry_init(&lcn_entries[2], 201, 101);
        assert(lcn_entries[0].w[0] == 200 && lcn_entries[0].w[1] == 101 &&
               !oa_tivibu_lcn_is_complete(&lcn_entries[0]));
        oa_tivibu_lcn_entry_init(NULL, 1, 2);
        assert(!oa_tivibu_lcn_is_complete(NULL));
        assert(oa_tivibu_mark_service_complete(lcn_entries, 3, 200, 101,
                                               &word5c) == 1);
        assert(word5c == 41 && oa_tivibu_lcn_is_complete(&lcn_entries[0]));
        assert(oa_tivibu_mark_service_complete(lcn_entries, 3, 200, 101,
                                               &word5c) == 0);
        assert(oa_tivibu_mark_service_complete(lcn_entries, 3, 201, 101,
                                               &word5c) == 1);
        assert(lcn_entries[2].w[2] == 1 && word5c == 42);
        assert(oa_tivibu_mark_service_complete(NULL, 3, 200, 102,
                                               &word5c) == 0);

        /* Linkage append entry: word04=onid, word08=tsid, type 1. */
        oa_fransat_linkage_append_entry(&app, 777, 42, 43);
        assert(app.service_id == 777 && app.word04 == 42 &&
               app.word08 == 43 && app.type_word == 1);
        assert(app.word10 == -1 && app.flag14 == 1 && app.complete == 0 &&
               app.word18 == -1 && app.polsat_id == 0);

        /* Linkage row: constants + name override. */
        assert(oa_fransat_linkage_row(777, 42, 43, 0x1234, NULL, &row) == 1);
        assert(strcmp(row.name, "New program") == 0);
        assert(row.service_id == 777 && row.word10 == 5000 &&
               row.word18 == -1 && row.ts_word == 0x1234);
        assert(row.onid == 42 && row.tsid == 43);
        assert(row.mapped_type == 1 && row.network_type == 0x22 &&
               row.flags == 5 && row.fransat_service == 1);
        assert(oa_fransat_linkage_row(777, 42, 43, 0, "Linked Chan",
                                      &row) == 1);
        assert(strcmp(row.name, "Linked Chan") == 0 && row.ts_word == 0);
        assert(oa_fransat_linkage_row(777, 42, 43, 0, NULL, NULL) == 0);

        /* Initialise chain short-circuit AND. */
        assert(oa_fastscan_initialise_chain(1, 1, 1) == 1);
        assert(oa_fastscan_initialise_chain(0, 1, 1) == 0);
        assert(oa_fastscan_initialise_chain(1, 0, 1) == 0);
        assert(oa_fastscan_initialise_chain(1, 1, 0) == 0);
        assert(oa_fastscan_initialise_chain(0, 0, 0) == 0);
    }

    /* Finder constructor defaults (@0xaa144c). */
    {
        oa_fastscan_finder_state st;
        memset(&st, 0xff, sizeof st);
        oa_fastscan_finder_state_init(&st);
        assert(st.sdts_complete_199 == 0 && st.nit_present_gate_19a == 0);
        assert(st.polsat_found_1a9 == 1 && st.in_scanning_1f0 == 0);
        assert(st.country_1a0 == -1);
        assert(st.word_34 == 0 && st.word_5c == 0);
        assert(st.byte_198 == 0 && st.byte_1a8 == 1 &&
               st.byte_204 == 0 && st.byte_20c == 0 && st.byte_214 == 0);
        assert(st.finder_word_1ec == 0);
        assert(st.word_200 == -1 && st.word_1b4 == -1);
        assert(st.word_1ac == 1000 && st.word_1b0 == 1000);
        oa_fastscan_finder_state_init(NULL);
    }

    /* BAT builders/clears (Fransat + Tivibu processors). */
    {
        oa_fransat_bat_state fstate;
        oa_tivibu_bat_state tstate;
        oa_fransat_ecn_descriptor descs[3];
        oa_fransat_ecn_descriptor dout[3];
        oa_fransat_ecn_entry parsed[2] = {
            { 1, 10, 100, 55, 1 },
            { 2, 11, 101, 56, 1 },
        };
        oa_fransat_ecn_entry eout[2];
        oa_tivibu_lcn_entry lout[6];
        size_t fcount = 3, tcount = 3, i;
        static const oa_tivibu_lcn_entry logical_a[2] = {
            { { 201, 101, 0 } }, { { 202, 102, 0 } },
        };
        static const oa_tivibu_lcn_entry nordig_a[1] = {
            { { 203, 103, 0 } },
        };
        static const oa_tivibu_lcn_entry nordig_b[2] = {
            { { 204, 104, 0 } }, { { 205, 105, 0 } },
        };
        static const oa_tivibu_subtable_lcns subs[2] = {
            { logical_a, 2, nordig_a, 1 },
            { NULL, 0, nordig_b, 2 },
        };

        for (i = 0; i < 3; i++) {
            memset(&descs[i], 0, sizeof descs[i]);
            descs[i].w[0] = 1000 + (uint32_t)i;
        }
        /* Fransat clear: count only (id/version retained). */
        fstate.bouquet_id = 77;
        fstate.version = 9;
        oa_fransat_bat_clear(&fcount);
        assert(fcount == 0 && fstate.bouquet_id == 77 && fstate.version == 9);
        oa_fransat_bat_clear(NULL);

        /* ECN array build: complete forced 0. */
        assert(oa_fransat_build_ecn_array(eout, 2, parsed, 2) == 2);
        assert(eout[0].complete == 0 && eout[1].complete == 0);
        assert(eout[0].sid == 100 && eout[1].ecn == 56);
        assert(oa_fransat_build_ecn_array(eout, 1, parsed, 2) == 1);
        assert(oa_fransat_build_ecn_array(NULL, 2, parsed, 2) == 0);
        assert(oa_fransat_build_ecn_array(eout, 2, NULL, 2) == 0);

        /* Fransat BAT build stores id/version, copies descs. */
        assert(oa_fransat_bat_build(&fstate, dout, 3, 4242, 7, descs, 3) == 3);
        assert(fstate.bouquet_id == 4242 && fstate.version == 7);
        assert(dout[2].w[0] == 1002);
        assert(oa_fransat_bat_build(&fstate, dout, 2, 1, 1, descs, 3) == 2);
        assert(oa_fransat_bat_build(NULL, dout, 3, 1, 1, descs, 3) == 0);

        /* Tivibu clear: id/version/name/count all reset. */
        tstate.bouquet_id = 55;
        tstate.version = 6;
        snprintf(tstate.name, sizeof tstate.name, "%s", "Old");
        oa_tivibu_bat_clear(&tstate, &tcount);
        assert(tstate.bouquet_id == 0 && tstate.version == 0 &&
               tstate.name[0] == '\0' && tcount == 0);
        oa_tivibu_bat_clear(NULL, NULL);

        /* Tivibu build: per-subtable logical then nordig. */
        assert(oa_tivibu_bat_build(&tstate, lout, 6, 88, 3, "Tivibu Bouquet",
                                   subs, 2) == 5);
        assert(tstate.bouquet_id == 88 && tstate.version == 3);
        assert(strcmp(tstate.name, "Tivibu Bouquet") == 0);
        assert(lout[0].w[0] == 201 && lout[1].w[0] == 202 &&
               lout[2].w[0] == 203 && lout[3].w[0] == 204 &&
               lout[4].w[0] == 205);
        assert(lout[2].w[1] == 103 && lout[4].w[1] == 105);
        assert(oa_tivibu_bat_build(&tstate, lout, 2, 1, 1, NULL, subs, 2) == 2);
        assert(strcmp(tstate.name, "") == 0);
        assert(oa_tivibu_bat_build(NULL, lout, 6, 1, 1, NULL, subs, 2) == 0);
        assert(oa_tivibu_bat_build(&tstate, NULL, 6, 1, 1, NULL, subs, 2) == 0);
    }

    /* ECN descriptor accessors + Fransat/Tivibu searches. */
    {
        /* body: 2 header bytes (skipped), then 8-byte BE
         * entries: onid,tsid,sid,ecn12+flags4. */
        static const uint8_t body[18] = {
            0x83, 16,
            0x00, 0x01, 0x02, 0x03, 0x04, 0x05, 0xab, 0xc0,
            0x00, 0x07, 0x00, 0x08, 0x00, 0x09, 0x12, 0x30,
        };
        oa_fransat_ecn_entry e;
        oa_fransat_ecn_entry pool[3] = {
            { 1, 10, 100, 55, 0 },
            { 1, 10, 100, 56, 1 },
            { 2, 11, 101, 57, 0 },
        };
        oa_fransat_ecn_entry hits[3];
        oa_tivibu_lcn_entry lcn_pool[3];
        oa_tivibu_lcn_entry lout[3];

        assert(oa_fransat_ecn_count(0) == 0);
        assert(oa_fransat_ecn_count(1) == 0);
        assert(oa_fransat_ecn_count(2) == 0);
        assert(oa_fransat_ecn_count(9) == 0);
        assert(oa_fransat_ecn_count(10) == 1);
        assert(oa_fransat_ecn_count(17) == 1);
        assert(oa_fransat_ecn_count(18) == 2);
        assert(oa_fransat_ecn_count(26) == 3);

        assert(oa_fransat_ecn_entry_at(body, 18, 0, &e) == 1);
        assert(e.onid == 1 && e.tsid == 0x0203 && e.sid == 0x0405);
        assert(e.ecn == 0xabc && e.complete == 0);
        assert(oa_fransat_ecn_entry_at(body, 18, 1, &e) == 1);
        assert(e.onid == 7 && e.tsid == 8 && e.sid == 9 && e.ecn == 0x123);
        assert(oa_fransat_ecn_entry_at(body, 18, 2, &e) == 0);
        assert(oa_fransat_ecn_entry_at(body, 10, 1, &e) == 0);
        assert(oa_fransat_ecn_entry_at(NULL, 18, 0, &e) == 0);
        assert(oa_fransat_ecn_entry_at(body, 18, 0, NULL) == 0);

        /* getFransatService collects all triple matches. */
        assert(oa_fransat_get_service(pool, 3, 100, 1, 10, hits, 3) == 2);
        assert(hits[0].ecn == 55 && hits[1].ecn == 56);
        assert(oa_fransat_get_service(pool, 3, 100, 1, 11, hits, 3) == 0);
        assert(oa_fransat_get_service(pool, 3, 100, 1, 10, hits, 1) == 1);
        /* getIncompleteFransatServiceEntries. */
        assert(oa_fransat_get_incomplete(pool, 3, hits, 3) == 2);
        assert(hits[0].ecn == 55 && hits[1].ecn == 57);
        assert(oa_fransat_get_incomplete(NULL, 3, hits, 3) == 0);

        /* getTivibuService collects sid matches. */
        oa_tivibu_lcn_entry_init(&lcn_pool[0], 200, 101);
        oa_tivibu_lcn_entry_init(&lcn_pool[1], 201, 102);
        oa_tivibu_lcn_entry_init(&lcn_pool[2], 200, 103);
        assert(oa_tivibu_get_service(lcn_pool, 3, 200, lout, 3) == 2);
        assert((int32_t)lout[0].w[1] == 101 && (int32_t)lout[1].w[1] == 103);
        assert(oa_tivibu_get_service(lcn_pool, 3, 999, lout, 3) == 0);
        assert(oa_tivibu_get_service(NULL, 3, 200, lout, 3) == 0);
    }

    /* Home-frequency predicates + bouquet name query. */
    {
        static const int32_t polsat_mhz[2] = { 10714, 11494 };
        char namebuf[128];

        /* Polsat: |mhz*1000 - freq| < 1000. */
        assert(oa_fastscan_is_polsat_home_frequency(polsat_mhz, 2,
                                                    10714000) == 1);
        assert(oa_fastscan_is_polsat_home_frequency(polsat_mhz, 2,
                                                    10714999) == 1);
        assert(oa_fastscan_is_polsat_home_frequency(polsat_mhz, 2,
                                                    10715000) == 0);
        assert(oa_fastscan_is_polsat_home_frequency(polsat_mhz, 2,
                                                    10713001) == 1);
        assert(oa_fastscan_is_polsat_home_frequency(polsat_mhz, 2,
                                                    10713000) == 0);
        assert(oa_fastscan_is_polsat_home_frequency(polsat_mhz, 2,
                                                    11494000) == 1);
        assert(oa_fastscan_is_polsat_home_frequency(polsat_mhz, 2,
                                                    12000000) == 0);
        assert(oa_fastscan_is_polsat_home_frequency(NULL, 2, 10714000) == 0);
        assert(oa_fastscan_is_polsat_home_frequency(polsat_mhz, 0,
                                                    10714000) == 0);

        /* Tivibu hardcoded table {11853,11880,12196,11793}. */
        assert(oa_fastscan_is_tivibu_home_frequency(11853000) == 1);
        assert(oa_fastscan_is_tivibu_home_frequency(11853999) == 1);
        assert(oa_fastscan_is_tivibu_home_frequency(11854000) == 0);
        assert(oa_fastscan_is_tivibu_home_frequency(11880000) == 1);
        assert(oa_fastscan_is_tivibu_home_frequency(12196000) == 1);
        assert(oa_fastscan_is_tivibu_home_frequency(11793000) == 1);
        assert(oa_fastscan_is_tivibu_home_frequency(10714000) == 0);
        assert(oa_fastscan_is_tivibu_home_frequency(0) == 0);

        /* Bouquet name: absent leaves out untouched. */
        snprintf(namebuf, sizeof namebuf, "%s", "keepme");
        assert(oa_fastscan_query_bouquet_name(0, "Fransat", namebuf,
                                              sizeof namebuf) == 0);
        assert(strcmp(namebuf, "keepme") == 0);
        assert(oa_fastscan_query_bouquet_name(1, "Fransat", namebuf,
                                              sizeof namebuf) == 1);
        assert(strcmp(namebuf, "Fransat") == 0);
        assert(oa_fastscan_query_bouquet_name(1, NULL, namebuf,
                                              sizeof namebuf) == 0);
        assert(oa_fastscan_query_bouquet_name(1, "X", NULL, 8) == 0);
        assert(oa_fastscan_query_bouquet_name(1, "LongNameBouquet", namebuf,
                                              5) == 1);
        assert(strcmp(namebuf, "Long") == 0);
    }

    /* processFransatNIT gate/modulation/TSEntry build. */
    {
        static const int32_t flist[3] = { -1, 5, 9 };
        oa_fransat_nit_tsentry te;

        assert(oa_fransat_nit_gate(5, flist, 3) == 1);
        assert(oa_fransat_nit_gate(9, flist, 3) == 1);
        assert(oa_fransat_nit_gate(-1, flist, 3) == 0);
        assert(oa_fransat_nit_gate(7, flist, 3) == 0);
        assert(oa_fransat_nit_gate(5, flist, 0) == 0);
        assert(oa_fransat_nit_gate(5, NULL, 3) == 0);

        assert(oa_fransat_nit_modulation_code(1) == 0x20);
        assert(oa_fransat_nit_modulation_code(0) == 2);
        /* Contrast with processNIT's generic code. */
        assert(oa_fastscan_nit_modulation_code(0) == 0x22);

        assert(oa_fransat_nit_build_tsentry(
                   &te, 101, 202, 303, 11494000, 1, 27500, 5, 3, 1, 0,
                   0, NULL) == 1);
        assert(te.tsid == 101 && te.onid == 202 && te.network_id == 303);
        assert(te.frequency == 11494000 && te.polarisation == 1 &&
               te.symbol_rate == 27500 && te.lnb_id == 5);
        assert(te.fec == 3 && te.modulation == 1);
        assert(te.modulation_code == 2 && te.name[0] == '\0');
        assert(oa_fransat_nit_build_tsentry(
                   &te, 101, 202, 303, 11494000, 0, 22000, 9, 0, 2, 1,
                   1, "FransatNet") == 1);
        assert(te.modulation_code == 0x20);
        assert(strcmp(te.name, "FransatNet") == 0);
        /* Present flag set but NULL name: stays empty. */
        assert(oa_fransat_nit_build_tsentry(
                   &te, 1, 2, 3, 4, 0, 5, 6, 0, 0, 0, 1, NULL) == 1);
        assert(te.name[0] == '\0');
        assert(oa_fransat_nit_build_tsentry(
                   NULL, 1, 2, 3, 4, 0, 5, 6, 0, 0, 0, 0, NULL) == 0);
    }

    /* Orbital->LNB lookup + HEVC-UHD predicate. */
    {
        static const int32_t pairs[6] = { 7, 192, 9, -70, 7, 130 };
        static const oa_fastscan_component_info hevc9_t4[1] = { { 9, 0, 4 } };
        static const oa_fastscan_component_info hevc9_t3[1] = { { 9, 0, 3 } };
        static const oa_fastscan_component_info hevc9_ext[1] = { { 9, 1, 4 } };
        static const oa_fastscan_component_info hevc11_t5[1] = { { 11, 15, 5 } };
        static const oa_fastscan_component_info hevc11_t4[1] = { { 11, 15, 4 } };
        static const oa_fastscan_component_info hevc11_t3[1] = { { 11, 15, 3 } };
        static const oa_fastscan_component_info hevc_mix[2] = {
            { 7, 0, 1 }, { 11, 15, 5 },
        };

        assert(oa_fastscan_lnb_id_for_orbital(192, 1, pairs, 3) == 7);
        assert(oa_fastscan_lnb_id_for_orbital(70, 0, pairs, 3) == 9);
        assert(oa_fastscan_lnb_id_for_orbital(70, 1, pairs, 3) == -1);
        assert(oa_fastscan_lnb_id_for_orbital(130, 1, pairs, 3) == 7);
        assert(oa_fastscan_lnb_id_for_orbital(192, 1, NULL, 3) == -1);
        assert(oa_fastscan_lnb_id_for_orbital(192, 1, pairs, 0) == -1);

        /* Only service types 0x1f/0x20 proceed. */
        assert(oa_fastscan_is_video_hevc_uhd(hevc9_t4, 1, 1) == 0);
        assert(oa_fastscan_is_video_hevc_uhd(hevc9_t4, 1, 0x1d) == 0);
        assert(oa_fastscan_is_video_hevc_uhd(NULL, 0, 0x1f) == 0);
        /* Content 9 / ext 0. */
        assert(oa_fastscan_is_video_hevc_uhd(hevc9_t4, 1, 0x1f) == 1);
        assert(oa_fastscan_is_video_hevc_uhd(hevc9_t3, 1, 0x1f) == 0);
        assert(oa_fastscan_is_video_hevc_uhd(hevc9_t3, 1, 0x20) == 1);
        assert(oa_fastscan_is_video_hevc_uhd(hevc9_ext, 1, 0x1f) == 0);
        assert(oa_fastscan_is_video_hevc_uhd(hevc9_ext, 1, 0x20) == 0);
        /* Content 11 / ext 15. */
        assert(oa_fastscan_is_video_hevc_uhd(hevc11_t4, 1, 0x1f) == 1);
        assert(oa_fastscan_is_video_hevc_uhd(hevc11_t4, 1, 0x20) == 0);
        assert(oa_fastscan_is_video_hevc_uhd(hevc11_t5, 1, 0x1f) == 1);
        assert(oa_fastscan_is_video_hevc_uhd(hevc11_t5, 1, 0x20) == 1);
        assert(oa_fastscan_is_video_hevc_uhd(hevc11_t3, 1, 0x1f) == 0);
        /* Scan continues past non-matching components. */
        assert(oa_fastscan_is_video_hevc_uhd(hevc_mix, 2, 0x20) == 1);
        assert(oa_fastscan_is_video_hevc_uhd(hevc_mix, 1, 0x20) == 0);
    }

    /* TSEntry-object lookup (getTSEntry/setCurrent). */
    {
        oa_fastscan_tsentry_obj objs[3];
        oa_fastscan_tsentry_obj out;
        oa_fastscan_tsentry_obj cur;

        memset(objs, 0, sizeof objs);
        objs[0].tsid = 10;
        objs[0].onid = 20;
        objs[0].word_50 = 111;
        snprintf(objs[0].name, sizeof objs[0].name, "%s", "Alpha");
        objs[0].completed_counter = 1;
        objs[1].tsid = 11;
        objs[1].onid = 21;
        objs[1].word_50 = 222;
        snprintf(objs[1].name, sizeof objs[1].name, "%s", "Beta");
        objs[1].completed_counter = 2;
        objs[2].tsid = 10;
        objs[2].onid = 20;
        objs[2].word_50 = 333;
        snprintf(objs[2].name, sizeof objs[2].name, "%s", "AlphaDup");
        objs[2].completed_counter = 3;

        /* First match wins; full copy. */
        assert(oa_fastscan_get_tsentry(objs, 3, 20, 10, &out) == 1);
        assert(out.word_50 == 111 && out.completed_counter == 1);
        assert(strcmp(out.name, "Alpha") == 0);
        /* Crossed args miss (onid/tsid not interchangeable). */
        assert(oa_fastscan_get_tsentry(objs, 3, 10, 20, &out) == 0);
        /* Miss leaves out untouched. */
        out.word_50 = -77;
        assert(oa_fastscan_get_tsentry(objs, 3, 99, 99, &out) == 0);
        assert(out.word_50 == -77);
        /* Copy independence. */
        assert(oa_fastscan_get_tsentry(objs, 3, 21, 11, &out) == 1);
        out.word_50 = 0;
        assert(objs[1].word_50 == 222);
        assert(oa_fastscan_get_tsentry(objs, 3, 20, 10, NULL) == 0);
        assert(oa_fastscan_get_tsentry(NULL, 3, 20, 10, &out) == 0);

        /* setCurrent: hit copies identity, miss untouched. */
        memset(&cur, 0, sizeof cur);
        cur.word_50 = -55;
        assert(oa_fastscan_set_current_tsaddr(objs, 3, 99, 99, &cur) == 0);
        assert(cur.word_50 == -55);
        assert(oa_fastscan_set_current_tsaddr(objs, 3, 21, 11, &cur) == 1);
        assert(cur.word_50 == 222 && cur.tsid == 11 && cur.onid == 21);
        assert(strcmp(cur.name, "Beta") == 0);
        assert(oa_fastscan_set_current_tsaddr(objs, 3, 20, 10, NULL) == 0);
        assert(oa_fastscan_set_current_tsaddr(NULL, 3, 20, 10, &cur) == 0);
    }

    /* Remaining small finder surface. */
    {
        oa_fastscan_finder_state st;
        oa_fastscan_tsentry_obj tobj;
        oa_finder_lock_decision ld;

        oa_fastscan_finder_state_init(&st);
        oa_fastscan_state_set_searched_lnb_id(&st, 4242);
        assert(st.searched_lnb_id_1e8 == 4242);
        oa_fastscan_state_set_searched_lnb_id(NULL, 1);

        assert(oa_fastscan_state_get_current_fst_version(&st) == -1);
        oa_fastscan_state_set_current_fst_version(&st, 7);
        assert(oa_fastscan_state_get_current_fst_version(&st) == 7);
        assert(st.word_200 == 7);
        oa_fastscan_state_set_current_fst_version(NULL, 1);
        assert(oa_fastscan_state_get_current_fst_version(NULL) == 0);

        oa_fastscan_state_set_version_control_required(&st, 5);
        assert(st.byte_204 == 1);
        oa_fastscan_state_set_version_control_required(&st, 0);
        assert(st.byte_204 == 0);
        oa_fastscan_state_set_version_control_required(NULL, 1);

        st.byte_214 = 1;
        oa_fastscan_state_clear_nit_version_list(&st);
        assert(st.byte_214 == 0);
        oa_fastscan_state_clear_nit_version_list(NULL);

        /* Stub predicates/accessors. */
        assert(oa_fastscan_is_premium_lcn_found() == 0);
        assert(oa_fastscan_set_installation_type(0) == 1);
        assert(oa_fastscan_set_installation_type(99) == 1);

        /* Lock-event decisions. */
        ld = oa_fastscan_lock_event_decision(OA_FINDER_LOCK_SUCCEEDED);
        assert(ld.copy_slot_80 && ld.copy_slot_c8 && ld.copy_slot_110 &&
               ld.start_looking && !ld.stop_looking && !ld.broadcast);
        ld = oa_fastscan_lock_event_decision(OA_FINDER_LOCK_FAIL);
        assert(ld.copy_slot_80 && ld.copy_slot_c8 && !ld.copy_slot_110 &&
               !ld.start_looking && ld.broadcast && !ld.stop_looking);
        ld = oa_fastscan_lock_event_decision(OA_FINDER_LOCK_LOST);
        assert(!ld.copy_slot_80 && !ld.copy_slot_c8 && !ld.copy_slot_110 &&
               ld.stop_looking && !ld.broadcast && !ld.start_looking);
        ld = oa_fastscan_lock_event_decision(99);
        assert(!ld.copy_slot_80 && !ld.stop_looking && !ld.broadcast);

        /* TSEntry object ctors. */
        memset(&tobj, 0xff, sizeof tobj);
        oa_fastscan_tsentry_obj_init(&tobj, 10, 20, 30, "Chan");
        assert(tobj.tsid == 10 && tobj.onid == 20 && tobj.word_50 == 30);
        assert(strcmp(tobj.name, "Chan") == 0);
        assert(tobj.completed_counter == 0);
        oa_fastscan_tsentry_obj_init(&tobj, 1, 2, 3, NULL);
        assert(tobj.name[0] == '\0' && tobj.tsid == 1);
        oa_fastscan_tsentry_obj_default(&tobj);
        assert(tobj.tsid == 0 && tobj.onid == 0 && tobj.word_50 == 0 &&
               tobj.name[0] == '\0' && tobj.completed_counter == 0);
        oa_fastscan_tsentry_obj_init(NULL, 1, 2, 3, "x");
        oa_fastscan_tsentry_obj_default(NULL);
    }

    /* threadMain bouquet branch decision. */
    {
        oa_finder_bouquet_decision b;

        /* Already processed: nothing. */
        b = oa_fastscan_thread_bouquet_decision(1, 0xd, 1, 1);
        assert(!b.do_fransat && !b.do_tivibu && !b.set_byte1f1 &&
               !b.keeper_process);
        /* Fransat locked+nonempty: process + mark. */
        b = oa_fastscan_thread_bouquet_decision(0, 0xd, 1, 1);
        assert(b.do_fransat && b.keeper_process && b.set_byte198 &&
               b.set_byte1f1 && !b.do_tivibu);
        /* Fransat unlocked: only the processed flag flips. */
        b = oa_fastscan_thread_bouquet_decision(0, 0xd, 0, 1);
        assert(!b.do_fransat && !b.keeper_process && !b.set_byte198 &&
               b.set_byte1f1);
        /* Fransat empty bouquet: flag flips, no processing. */
        b = oa_fastscan_thread_bouquet_decision(0, 0xd, 1, 0);
        assert(!b.do_fransat && b.set_byte1f1 && !b.set_byte198);
        /* Tivibu locked+nonempty. */
        b = oa_fastscan_thread_bouquet_decision(0, 0x19, 1, 1);
        assert(b.do_tivibu && b.keeper_process && b.set_byte198 &&
               b.set_byte1f1 && !b.do_fransat);
        /* Tivibu unlocked: whole branch skipped (flag stays). */
        b = oa_fastscan_thread_bouquet_decision(0, 0x19, 0, 1);
        assert(!b.do_tivibu && !b.set_byte1f1 && !b.keeper_process);
        /* Tivibu empty bouquet: flag flips, no processing. */
        b = oa_fastscan_thread_bouquet_decision(0, 0x19, 1, 0);
        assert(!b.do_tivibu && b.set_byte1f1 && !b.set_byte198);
        /* Other words: nothing. */
        b = oa_fastscan_thread_bouquet_decision(0, 4, 1, 1);
        assert(!b.do_fransat && !b.do_tivibu && !b.set_byte1f1);
        b = oa_fastscan_thread_bouquet_decision(0, 0x16, 1, 1);
        assert(!b.do_fransat && !b.do_tivibu && !b.set_byte1f1);
    }

    /* Fransat PMT-match leg. */
    {
        static const oa_fransat_ecn_entry inc[3] = {
            { 0x55f, 11, 700, 9001, 0 },
            { 1, 12, 701, 9002, 0 },
            { 0x55f, 11, 700, 9003, 0 },
        };
        static const uint32_t pmts[3] = { 701, 700, 999 };
        oa_fastscan_default_service rows[3];
        size_t produced;
        int aborted = -1;

        /* PMT 701: sid match but onid!=0x55f/tsid mismatch none;
         * PMT 700: first entry matches (sid700,tsid11,onid55f);
         * PMT 999: no match. One row, ts_word resolved. */
        produced = oa_finder_fransat_pmt_rows(
            inc, 3, pmts, 3, 11, 1, fransat_ts_hook, NULL, 4, rows, 3,
            &aborted);
        assert(produced == 1 && aborted == 0);
        assert(rows[0].service_id == 700 && rows[0].word10 == 9001);
        assert(rows[0].onid == 0x55f && rows[0].tsid == 11);
        assert(rows[0].mapped_type == 1 && rows[0].flags == 7 &&
               rows[0].fransat_service == 1);
        assert(rows[0].network_type == 4);
        assert(strcmp(rows[0].name, "New program") == 0);
        /* fransat_ts_hook resolves (onid=1,tsid=11) only, so
         * ts_word stays 0 here. */
        assert(rows[0].ts_word == 0);

        /* Gate off at first hit: abort, nothing produced. */
        aborted = -1;
        produced = oa_finder_fransat_pmt_rows(
            inc, 3, pmts, 3, 11, 0, fransat_ts_hook, NULL, 4, rows, 3,
            &aborted);
        assert(produced == 0 && aborted == 1);

        /* No PMT matches: no abort even with gate off. */
        aborted = -1;
        produced = oa_finder_fransat_pmt_rows(
            inc, 3, pmts + 2, 1, 11, 0, fransat_ts_hook, NULL, 4, rows, 3,
            &aborted);
        assert(produced == 0 && aborted == 0);

        /* Wrong hub tsid: no matches. */
        produced = oa_finder_fransat_pmt_rows(
            inc, 3, pmts, 3, 99, 1, fransat_ts_hook, NULL, 4, rows, 3,
            &aborted);
        assert(produced == 0);

        /* NULL safety. */
        assert(oa_finder_fransat_pmt_rows(NULL, 3, pmts, 3, 11, 1, NULL,
                                          NULL, 4, rows, 3, &aborted) == 0);
        assert(oa_finder_fransat_pmt_rows(inc, 3, NULL, 3, 11, 1, NULL,
                                          NULL, 4, rows, 3, &aborted) == 0);
        assert(oa_finder_fransat_pmt_rows(inc, 3, pmts, 3, 11, 1, NULL,
                                          NULL, 4, NULL, 3, &aborted) == 0);
    }

    /* processFransatBAT flatten. */
    {
        static const oa_fransat_ecn_entry flat[3] = {
            { 1, 10, 100, 55, 0 },
            { 1, 11, 101, 56, 1 },
            { 2, 12, 102, 57, 0 },
        };
        oa_fransat_ecn_entry out[3];
        int32_t counter = 77;

        assert(oa_fransat_flatten_bat_entries(out, 3, flat, 3,
                                              &counter) == 3);
        assert(counter == 0);
        assert(out[0].sid == 100 && out[1].complete == 1 &&
               out[2].ecn == 57);
        /* Cap limits appends; counter still reset. */
        counter = 55;
        assert(oa_fransat_flatten_bat_entries(out, 2, flat, 3,
                                              &counter) == 2);
        assert(counter == 0 && out[1].sid == 101);
        assert(oa_fransat_flatten_bat_entries(out, 3, flat, 3, NULL) == 3);
        assert(oa_fransat_flatten_bat_entries(NULL, 3, flat, 3,
                                              &counter) == 0);
        assert(counter == 0);
        assert(oa_fransat_flatten_bat_entries(out, 3, NULL, 3,
                                              &counter) == 0);
    }

    /* Bouquet selection predicates + Tivibu update decision. */
    {
        int32_t selected = -77;
        oa_tivibu_update_plan td;

        /* Fransat mode 10: [0x70,0x7e], 0x71 side effect. */
        assert(oa_fransat_is_bouquet(10, 0x70, 5, &selected) == 1);
        assert(selected == -77);
        assert(oa_fransat_is_bouquet(10, 0x71, 5, &selected) == 1);
        assert(selected == 5);
        assert(oa_fransat_is_bouquet(10, 0x7e, 5, &selected) == 1);
        assert(oa_fransat_is_bouquet(10, 0x6f, 5, &selected) == 0);
        assert(oa_fransat_is_bouquet(10, 0x7f, 5, &selected) == 0);
        assert(oa_fransat_is_bouquet(10, 0x130, 5, &selected) == 0);
        /* Mode 11: three ranges. */
        assert(oa_fransat_is_bouquet(11, 0x75, 5, &selected) == 1);
        assert(oa_fransat_is_bouquet(11, 0x130, 5, &selected) == 1);
        assert(oa_fransat_is_bouquet(11, 0x13e, 5, &selected) == 1);
        assert(oa_fransat_is_bouquet(11, 0x13f, 5, &selected) == 0);
        assert(oa_fransat_is_bouquet(11, 0x550, 5, &selected) == 1);
        assert(oa_fransat_is_bouquet(11, 0x55e, 5, &selected) == 1);
        assert(oa_fransat_is_bouquet(11, 0x55f, 5, &selected) == 0);
        assert(oa_fransat_is_bouquet(11, 0x200, 5, &selected) == 0);
        /* Other modes rejected; NULL index io tolerated. */
        assert(oa_fransat_is_bouquet(9, 0x71, 5, &selected) == 0);
        assert(oa_fransat_is_bouquet(10, 0x71, 5, NULL) == 1);

        /* Selected-index accessors. */
        oa_fransat_set_selected_bouquet_index(&selected, 3);
        assert(oa_fransat_get_selected_bouquet_index(&selected) == 3);
        oa_fransat_set_selected_bouquet_index(NULL, 1);
        assert(oa_fransat_get_selected_bouquet_index(NULL) == 0);

        /* Tivibu: word 0x14 gate + 4K-dependent id. */
        assert(oa_tivibu_is_bouquet(0x14, 0x59, 1) == 1);
        assert(oa_tivibu_is_bouquet(0x14, 0x58, 1) == 0);
        assert(oa_tivibu_is_bouquet(0x14, 0x58, 0) == 1);
        assert(oa_tivibu_is_bouquet(0x14, 0x59, 0) == 0);
        assert(oa_tivibu_is_bouquet(0x13, 0x59, 1) == 0);
        assert(oa_tivibu_is_bouquet(0, 0x58, 0) == 0);

        /* Tivibu update decision. */
        td = oa_tivibu_update_decision(1, 1);
        assert(td.release_first && td.do_build && td.do_found_notify);
        td = oa_tivibu_update_decision(1, 0);
        assert(!td.release_first && td.do_build && td.do_found_notify);
        td = oa_tivibu_update_decision(0, 1);
        assert(!td.release_first && !td.do_build && !td.do_found_notify);
    }

    /* queryNameInBouquetEntries + selected-name resolution. */
    {
        char name[64];

        /* In-range index: per-bouquet name. */
        assert(oa_fransat_query_name_in_bouquet(
                   3, 1, "Bouquet B", "Selected", name, sizeof name) == 1);
        assert(strcmp(name, "Bouquet B") == 0);
        /* Boundary indices. */
        assert(oa_fransat_query_name_in_bouquet(
                   3, 0, "Bouquet A", "Selected", name, sizeof name) == 1);
        assert(strcmp(name, "Bouquet A") == 0);
        assert(oa_fransat_query_name_in_bouquet(
                   3, 2, "Bouquet C", "Selected", name, sizeof name) == 1);
        /* Out of range / negative / empty: selected fallback. */
        assert(oa_fransat_query_name_in_bouquet(
                   3, 3, "Bouquet D", "Selected", name, sizeof name) == 0);
        assert(strcmp(name, "Selected") == 0);
        assert(oa_fransat_query_name_in_bouquet(
                   3, -1, "Bouquet D", "Selected", name, sizeof name) == 0);
        assert(strcmp(name, "Selected") == 0);
        assert(oa_fransat_query_name_in_bouquet(
                   0, 0, "Bouquet D", "Selected", name, sizeof name) == 0);
        /* NULL names treated as empty; NULL out rejected. */
        assert(oa_fransat_query_name_in_bouquet(
                   3, 0, NULL, "Selected", name, sizeof name) == 1);
        assert(name[0] == '\0');
        assert(oa_fransat_query_name_in_bouquet(
                   3, 9, "Bouquet D", NULL, name, sizeof name) == 0);
        assert(name[0] == '\0');
        assert(oa_fransat_query_name_in_bouquet(
                   3, 0, "X", "Y", NULL, 8) == -1);
        assert(oa_fransat_query_name_in_bouquet(
                   3, 0, "X", "Y", name, 0) == -1);

        /* Selected name: eclipse wins when nonempty. */
        assert(strcmp(oa_fransat_selected_bouquet_name("BoxName", ""),
                      "BoxName") == 0);
        assert(strcmp(oa_fransat_selected_bouquet_name("", "StaticDef"),
                      "StaticDef") == 0);
        assert(strcmp(oa_fransat_selected_bouquet_name(NULL, "StaticDef"),
                      "StaticDef") == 0);
        assert(oa_fransat_selected_bouquet_name("", "")[0] == '\0');
    }

    puts("ok fastscan defaults: flags, polsat skip, mapType, network");
    return 0;
}

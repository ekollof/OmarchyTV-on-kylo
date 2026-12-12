/* FastScan useDefaultServiceDetails decisions: flags, name
 * generation, polsat skip rule, mapType/isFastScanNetwork. */
#include <assert.h>
#include <stdio.h>
#include <string.h>

#include "openaurora/fastscan_defaults.h"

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
    e.type_byte = type;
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

    puts("ok fastscan defaults: flags, polsat skip, mapType, network");
    return 0;
}

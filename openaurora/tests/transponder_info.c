/* NovoTransponderInfo defaults + getTransponderWithId (error 4). */
#include <assert.h>
#include <stdio.h>
#include <string.h>

#include "openaurora/transponder_info.h"

int main(void)
{
    oa_transponder_info tx, out;
    oa_transponder_info rows[2];

    oa_transponder_apply_defaults(&tx);
    assert(tx.w[0] == 0xffffffffu && tx.w[1] == 0xffffffffu);
    assert(tx.w[2] == 0 && tx.w[3] == 0 && tx.w[4] == 0);
    oa_transponder_apply_defaults(NULL);

    oa_transponder_apply_defaults(&rows[0]);
    rows[0].w[OA_TX_OFF_ID / 4] = 43;
    rows[0].w[OA_TX_OFF_SATELLITE_ID / 4] = 0;
    rows[0].w[OA_TX_OFF_FREQUENCY / 4] = 10714;
    oa_transponder_apply_defaults(&rows[1]);
    rows[1].w[OA_TX_OFF_ID / 4] = 44;
    rows[1].w[OA_TX_OFF_FREQUENCY / 4] = 3400;

    assert(oa_transponder_find_index(rows, 2, 44) == 1);
    assert(oa_transponder_find_index(rows, 2, 99) == -1);
    assert(oa_transponder_get_with_id(rows, 2, 43, &out) == OA_TX_ERR_OK);
    assert(out.w[OA_TX_OFF_FREQUENCY / 4] == 10714);
    memset(&out, 0xa5, sizeof out);
    assert(oa_transponder_get_with_id(rows, 2, 99, &out) ==
           OA_TX_ERR_NOT_FOUND);
    assert(out.w[0] == 0xa5a5a5a5u);
    assert(oa_transponder_get_with_id(rows, 2, 43, NULL) ==
           OA_TX_ERR_NOT_FOUND);

    /* DB column order -> info offsets (record conversion). */
    assert(!strcmp(oa_transponder_column_name(0), "m_frequency"));
    assert(!strcmp(oa_transponder_column_name(1), "m_id"));
    assert(!strcmp(oa_transponder_column_name(4), "m_symbol_rate"));
    assert(!strcmp(oa_transponder_column_name(5), ""));
    assert(oa_transponder_column_info_offset(0) == (int)OA_TX_OFF_FREQUENCY);
    assert(oa_transponder_column_info_offset(1) == (int)OA_TX_OFF_ID);
    assert(oa_transponder_column_info_offset(3) ==
           (int)OA_TX_OFF_SATELLITE_ID);
    assert(oa_transponder_column_info_offset(5) == -1);

    /* already-exists: words +4..+0x10 all equal -> existing id. */
    {
        oa_transponder_info probe;
        int32_t found = -77;
        oa_transponder_apply_defaults(&probe);
        probe.w[OA_TX_OFF_SATELLITE_ID / 4] = 0;
        probe.w[OA_TX_OFF_FREQUENCY / 4] = 10714;
        probe.w[4] = 22000;
        assert(oa_transponder_already_exists(rows, 2, &probe, &found) == 0);
        assert(found == -77);
        probe.w[OA_TX_OFF_FREQUENCY / 4] = 10714;
        rows[0].w[OA_TX_OFF_POLARISATION / 4] = 0;
        probe.w[OA_TX_OFF_POLARISATION / 4] = 0;
        probe.w[OA_TX_OFF_SATELLITE_ID / 4] = 0;
        rows[0].w[OA_TX_OFF_SATELLITE_ID / 4] = 0;
        rows[0].w[OA_TX_OFF_SYMBOL_RATE / 4] = 22000;
        assert(oa_transponder_already_exists(rows, 2, &probe, &found) == 1);
        assert(found == 43);
        assert(oa_transponder_already_exists(NULL, 2, &probe, &found) == 0);
        assert(oa_transponder_already_exists(rows, 2, NULL, &found) == 0);
    }

    /* OAD satellite-id fetch: first match index, miss -1. */
    {
        oa_transponder_info oad[3], oout;
        oa_transponder_apply_defaults(&oad[0]);
        oad[0].w[OA_TX_OFF_ID / 4] = 9;
        oad[0].w[OA_TX_OFF_SATELLITE_ID / 4] = 5;
        oa_transponder_apply_defaults(&oad[1]);
        oad[1].w[OA_TX_OFF_ID / 4] = 10;
        oad[1].w[OA_TX_OFF_SATELLITE_ID / 4] = 7;
        oa_transponder_apply_defaults(&oad[2]);
        oad[2].w[OA_TX_OFF_ID / 4] = 11;
        oad[2].w[OA_TX_OFF_SATELLITE_ID / 4] = 7;
        assert(oa_transponder_oad_get_with_satellite_id(oad, 3, 7,
                                                        &oout) == 1);
        assert(oout.w[OA_TX_OFF_ID / 4] == 10);
        memset(&oout, 0xa5, sizeof oout);
        assert(oa_transponder_oad_get_with_satellite_id(oad, 3, 99,
                                                        &oout) == -1);
        assert(oout.w[0] == 0xa5a5a5a5u);
        assert(oa_transponder_oad_get_with_satellite_id(oad, 3, 7,
                                                        NULL) == -1);
    }

    /* Satellite-id collect (@0xfeb03c): row order, total + cap. */
    {
        oa_transponder_info grows[3];
        size_t indexes[3];
        oa_transponder_apply_defaults(&grows[0]);
        grows[0].w[OA_TX_OFF_SATELLITE_ID / 4] = 7;
        oa_transponder_apply_defaults(&grows[1]);
        grows[1].w[OA_TX_OFF_SATELLITE_ID / 4] = 9;
        oa_transponder_apply_defaults(&grows[2]);
        grows[2].w[OA_TX_OFF_SATELLITE_ID / 4] = 7;
        assert(oa_transponder_count_with_satellite_id(grows, 3, 7) == 2);
        assert(oa_transponder_count_with_satellite_id(grows, 3, 99) == 0);
        assert(oa_transponder_count_with_satellite_id(NULL, 3, 7) == 0);
        assert(oa_transponder_collect_with_satellite_id(grows, 3, 7,
                                                       indexes, 3) == 2);
        assert(indexes[0] == 0 && indexes[1] == 2);
        assert(oa_transponder_collect_with_satellite_id(grows, 3, 7,
                                                       indexes, 1) == 2);
        assert(indexes[0] == 0);
    }

    puts("ok transponder info: defaults, find/get-with-id error 4");
    return 0;
}

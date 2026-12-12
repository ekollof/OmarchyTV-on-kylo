/* NovoSatelliteInfo defaults/columns/at-index (satellite_info_struct
 * @0xf52970, ctor @0xfe692c, getSatelliteAtIndex @0xfe9240). */
#include <assert.h>
#include <stdio.h>
#include <string.h>

#include "openaurora/satellite_info.h"

int main(void)
{
    oa_satellite_info sat, out;
    oa_satellite_info rows[2];

    oa_satellite_apply_defaults(&sat);
    assert(oa_satellite_word(&sat, 0x04) == 0xffffffffu); /* id */
    assert(oa_satellite_word(&sat, 0x08) == 0xffffffffu); /* oad */
    assert(oa_satellite_word(&sat, 0x0c) == 0);           /* orbital */
    assert(oa_satellite_word(&sat, 0x10) == 0xffffffffu); /* reference */
    assert(sat.name[0] == '\0');
    oa_satellite_apply_defaults(NULL);
    assert(oa_satellite_word(NULL, 0x04) == 0);
    assert(oa_satellite_word(&sat, 0x03) == 0);
    assert(oa_satellite_word(&sat, 0x6c) == 0);

    assert(oa_satellite_column_offset(0) == 0x04);
    assert(oa_satellite_column_offset(3) == 0x10);
    assert(oa_satellite_column_offset(4) == -1);
    assert(!strcmp(oa_satellite_column_name(0), "m_id"));
    assert(!strcmp(oa_satellite_column_name(1), "m_oad_transponder_id"));
    assert(!strcmp(oa_satellite_column_name(2), "m_orbital_position"));
    assert(!strcmp(oa_satellite_column_name(3),
                   "m_reference_transponder_id"));
    assert(!strcmp(OA_SAT_NAME_COLUMN, "m_name_serialized"));

    oa_satellite_apply_defaults(&rows[0]);
    rows[0].w[1] = 26;
    rows[0].w[3] = 192;
    oa_satellite_apply_defaults(&rows[1]);
    rows[1].w[1] = 19;
    rows[1].w[3] = 282;

    assert(oa_satellite_get_at_index(rows, 2, 1, &out) == OA_SAT_ERR_OK);
    assert(oa_satellite_word(&out, 0x04) == 19);
    memset(&out, 0xa5, sizeof out);
    assert(oa_satellite_get_at_index(rows, 2, 2, &out) ==
           OA_SAT_ERR_BAD_INDEX);
    assert(oa_satellite_get_at_index(rows, 2, -1, &out) ==
           OA_SAT_ERR_BAD_INDEX);
    assert(oa_satellite_get_at_index(NULL, 2, 0, &out) ==
           OA_SAT_ERR_BAD_INDEX);
    assert(out.w[0] == 0xa5a5a5a5u);

    assert(oa_satellite_id_at(rows, 2, 0) == 26);
    assert(oa_satellite_id_at(rows, 2, 1) == 19);
    assert(oa_satellite_id_at(rows, 2, 2) == -1);
    assert(oa_satellite_id_at(NULL, 2, 0) == -1);

    /* With-id fetch (error 5) and name queries. */
    {
        oa_satellite_info named[3];
        int32_t found_id = -77;

        oa_satellite_apply_defaults(&named[0]);
        named[0].w[OA_SAT_OFF_ID / 4] = 26;
        memcpy(named[0].name, "Astra 1 (19.2E)", 16);
        oa_satellite_apply_defaults(&named[1]);
        named[1].w[OA_SAT_OFF_ID / 4] = 19;
        memcpy(named[1].name, "Astra 2 (28.2E) Wide", 21);
        oa_satellite_apply_defaults(&named[2]);
        named[2].w[OA_SAT_OFF_ID / 4] = 7;
        memcpy(named[2].name, "Hotbird", 8);

        assert(oa_satellite_find_index(named, 3, 19) == 1);
        assert(oa_satellite_find_index(named, 3, 99) == -1);
        assert(oa_satellite_get_with_id(named, 3, 26, &out) ==
               OA_SAT_ERR_OK);
        assert(!strcmp(out.name, "Astra 1 (19.2E)"));
        memset(&out, 0xa5, sizeof out);
        assert(oa_satellite_get_with_id(named, 3, 99, &out) ==
               OA_SAT_ERR_NOT_FOUND);
        assert(out.w[0] == 0xa5a5a5a5u);

        /* Long row names (>18): row contains query -> match. */
        assert(oa_satellite_exists_with_name(named, 3, "Astra 2",
                                             &found_id) == 1);
        assert(found_id == 19);
        /* Short row names: query contains row -> match. */
        assert(oa_satellite_exists_with_name(named, 3,
                                             "Hotbird 13E extra",
                                             &found_id) == 1);
        assert(found_id == 7);
        /* Short-row asymmetry: bare prefix does NOT match. */
        found_id = -77;
        assert(oa_satellite_exists_with_name(named, 3, "Hotb",
                                             &found_id) == 0);
        assert(found_id == -77);
        assert(oa_satellite_exists_with_name(named, 3, "Nope",
                                             &found_id) == 0);

        assert(oa_satellite_id_from_name(named, 3,
                                         "Astra 1 (19.2E)") == 26);
        assert(oa_satellite_id_from_name(named, 3, "Astra") == -1);
        assert(oa_satellite_id_from_name(named, 3, NULL) == -1);
        assert(oa_satellite_id_from_name(NULL, 3, "Hotbird") == -1);
    }

    /* With-id find/fetch (miss error 5, output untouched). */
    {
        oa_satellite_info grows[2];
        oa_satellite_apply_defaults(&grows[0]);
        grows[0].w[OA_SAT_OFF_ID / 4] = 26;
        grows[0].w[OA_SAT_OFF_ORBITAL / 4] = 192;
        oa_satellite_apply_defaults(&grows[1]);
        grows[1].w[OA_SAT_OFF_ID / 4] = 19;
        grows[1].w[OA_SAT_OFF_ORBITAL / 4] = 282;

        assert(oa_satellite_find_index(grows, 2, 19) == 1);
        assert(oa_satellite_find_index(grows, 2, 99) == -1);
        assert(oa_satellite_get_with_id(grows, 2, 26, &out) ==
               OA_SAT_ERR_OK);
        assert(oa_satellite_word(&out, 0x0c) == 192);
        memset(&out, 0xa5, sizeof out);
        assert(oa_satellite_get_with_id(grows, 2, 99, &out) ==
               OA_SAT_ERR_NOT_FOUND);
        assert(out.w[0] == 0xa5a5a5a5u);
        assert(oa_satellite_get_with_id(grows, 2, 26, NULL) ==
               OA_SAT_ERR_NOT_FOUND);
    }

    /* Selected-satellite slots: blob parse/serialize + adjust. */
    {
        int32_t slots[OA_SAT_SELECTED_SLOTS];
        unsigned char blob[64];
        unsigned char out_blob[64];
        int i;
        for (i = 0; i < OA_SAT_SELECTED_SLOTS; i++)
            slots[i] = -1;
        slots[0] = 26;
        slots[1] = 19;
        oa_satellite_selected_serialize(slots, blob);
        assert(blob[0] == 26 && blob[4] == 19 && blob[8] == 0xff);

        {
            int32_t parsed[OA_SAT_SELECTED_SLOTS];
            oa_satellite_selected_parse(blob, sizeof blob, parsed);
            assert(parsed[0] == 26 && parsed[1] == 19 &&
                   parsed[2] == -1 && parsed[15] == -1);
            oa_satellite_selected_serialize(parsed, out_blob);
            assert(!memcmp(blob, out_blob, sizeof blob));
            /* Short blob: missing tail reads -1. */
            oa_satellite_selected_parse(blob, 8, parsed);
            assert(parsed[1] == 19 && parsed[2] == -1);
            oa_satellite_selected_parse(NULL, 0, parsed);
            assert(parsed[0] == -1);
        }

        assert(oa_satellite_selected_at(slots, 0) == 26);
        assert(oa_satellite_selected_at(slots, 16) == -1);
        assert(oa_satellite_selected_at(NULL, 0) == -1);
        oa_satellite_selected_set(slots, 2, 7);
        assert(slots[2] == 7);
        oa_satellite_selected_set(slots, 16, 7); /* no-op, no crash */
        oa_satellite_selected_set(NULL, 0, 7);

        /* Remove-adjust: slots greater than removed index --. */
        oa_satellite_selected_adjust_after_remove(slots, 0);
        assert(slots[0] == 25 && slots[1] == 18 && slots[2] == 6);
        assert(slots[3] == -1);
        oa_satellite_selected_adjust_after_remove(slots, 25);
        assert(slots[0] == 25); /* 25 > 25 false: unchanged */
        oa_satellite_selected_adjust_after_remove(NULL, 0);
    }

    /* Index-by-name + default preferences + fast-turn-on. */
    {
        oa_satellite_info named[3];
        int32_t slots[OA_SAT_SELECTED_SLOTS];
        int i;
        oa_satellite_apply_defaults(&named[0]);
        memcpy(named[0].name, "Astra 1 (19.2E)", 16);
        oa_satellite_apply_defaults(&named[1]);
        memcpy(named[1].name, "Turksat (42.0E)", 16);
        oa_satellite_apply_defaults(&named[2]);
        memcpy(named[2].name, "Thor (0.8W)", 12);

        assert(oa_satellite_index_for_name(named, 3,
                                           "Turksat (42.0E)") == 1);
        assert(oa_satellite_index_for_name(named, 3, "Thor") == -1);
        assert(oa_satellite_index_for_name(NULL, 3, "Thor (0.8W)") == -1);

        for (i = 0; i < OA_SAT_SELECTED_SLOTS; i++)
            slots[i] = 99;
        assert(oa_satellite_apply_default_preferences(slots, 44, named,
                                                      3) == 1);
        assert(slots[0] == 1 && slots[1] == -1 && slots[15] == -1);
        for (i = 0; i < OA_SAT_SELECTED_SLOTS; i++)
            slots[i] = 99;
        assert(oa_satellite_apply_default_preferences(slots, 29, named,
                                                      3) == 1);
        assert(slots[0] == 2 && slots[1] == -1);
        /* Unmatched country: slots untouched. */
        for (i = 0; i < OA_SAT_SELECTED_SLOTS; i++)
            slots[i] = 99;
        assert(oa_satellite_apply_default_preferences(slots, 1, named,
                                                      3) == 0);
        assert(slots[0] == 99);
        /* Missing name still writes slot0 = -1 and clears rest. */
        assert(oa_satellite_apply_default_preferences(slots, 44, named,
                                                      1) == 1);
        assert(slots[0] == -1 && slots[1] == -1);
        assert(oa_satellite_apply_default_preferences(NULL, 44, named,
                                                      3) == 0);

        assert(oa_satellite_fast_turn_on(1, 2, 1) == 0);
        assert(oa_satellite_fast_turn_on(0, 2, 0) == 1);
        assert(oa_satellite_fast_turn_on(0, 1, 1) == 1);
        assert(oa_satellite_fast_turn_on(0, 1, 0) == 0);
    }

    /* FastScan default preferences (@0xfebe00). */
    {
        static const char *const names[5] = {
            "Astra 1 (19.2E)", "Astra 2 (28.2E)", "Astra 3 (23.5E)",
            "Hotbird (13.0E)", "Eutelsat 9B (9.0E)",
        };
        oa_satellite_info rows[5];
        int32_t sel[4];
        int i;
        for (i = 0; i < 5; i++) {
            oa_satellite_apply_defaults(&rows[i]);
            memcpy(rows[i].name, names[i], strlen(names[i]) + 1);
        }
        /* Antenna type 0: only slot0 (Astra 3 = index 2). */
        sel[0] = sel[1] = sel[2] = sel[3] = 99;
        assert(oa_satellite_fastscan_default_preferences(
                   sel, 0, 44, "eng", rows, 5) == 1);
        assert(sel[0] == 2 && sel[1] == 99);
        /* Country 5 + French: [Hotbird, Astra1, Astra3, Astra2]. */
        assert(oa_satellite_fastscan_default_preferences(
                   sel, 1, 5, "fre", rows, 5) == 4);
        assert(sel[0] == 3 && sel[1] == 0 && sel[2] == 2 && sel[3] == 1);
        assert(oa_satellite_fastscan_default_preferences(
                   sel, 1, 5, "fra", rows, 5) == 4);
        assert(sel[0] == 3 && sel[1] == 0 && sel[2] == 2 && sel[3] == 1);
        /* Country 5 + other language: default branch. */
        assert(oa_satellite_fastscan_default_preferences(
                   sel, 1, 5, "eng", rows, 5) == 4);
        assert(sel[0] == 0 && sel[1] == 2 && sel[2] == 1 && sel[3] == 3);
        /* Countries 8/39/13: slot2 = Eutelsat 9B (index 4). */
        assert(oa_satellite_fastscan_default_preferences(
                   sel, 1, 8, NULL, rows, 5) == 4);
        assert(sel[0] == 0 && sel[1] == 2 && sel[2] == 4 && sel[3] == 3);
        assert(oa_satellite_fastscan_default_preferences(
                   sel, 1, 0x27, NULL, rows, 5) == 4);
        assert(sel[2] == 4);
        assert(oa_satellite_fastscan_default_preferences(
                   sel, 1, 0xd, NULL, rows, 5) == 4);
        assert(sel[2] == 4);
        /* Other country: default branch; missing names -> -1. */
        assert(oa_satellite_fastscan_default_preferences(
                   sel, 2, 44, NULL, rows, 2) == 4);
        assert(sel[0] == 0 && sel[1] == -1 && sel[2] == 1 && sel[3] == -1);
        /* NULL selected. */
        assert(oa_satellite_fastscan_default_preferences(
                   NULL, 0, 5, "fre", rows, 5) == 0);
    }

    puts("ok satellite info: defaults, columns, at-index/id-at");
    return 0;
}

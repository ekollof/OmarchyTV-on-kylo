/* AntennaSettings Direct/Unicable/Diseqc dialog structure
 * (initialiseFields @0xd9ad68/@0xda022c/@0xd9cb94). */
#include <assert.h>
#include <errno.h>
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

    /* Diseqc mask 0x2ab022 bits {1,5,12,13,15,17,19,21}, < 0x16. */
    assert(oa_ant_diseqc_offer_all(1) == 1);
    assert(oa_ant_diseqc_offer_all(19) == 1);
    assert(oa_ant_diseqc_offer_all(21) == 1);
    assert(oa_ant_diseqc_offer_all(0) == 0);
    assert(oa_ant_diseqc_offer_all(22) == 0);

    /* Deferred-save branch (mask 0x66002 bits {1,13,14,17,18}). */
    assert(oa_ant_save_branch(0) == OA_ANT_SAVE_MAIN);
    assert(oa_ant_save_branch(2) == OA_ANT_SAVE_MAIN);
    assert(oa_ant_save_branch(0xf) == OA_ANT_SAVE_KEY_211);
    assert(oa_ant_save_branch(0x10) == OA_ANT_SAVE_KEY_211);
    assert(oa_ant_save_branch(1) == OA_ANT_SAVE_KEY_212);
    assert(oa_ant_save_branch(13) == OA_ANT_SAVE_KEY_212);
    assert(oa_ant_save_branch(0x13) == OA_ANT_SAVE_KEY_212);
    assert(oa_ant_save_branch(99) == OA_ANT_SAVE_KEY_212);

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

    /* Unicable full model: masks 0x22b022 / 0x2b022 / 0x95409, S set. */
    {
        oa_unicable_slot u;
        assert(oa_ant_unicable_offer_all(1) == 1);
        assert(oa_ant_unicable_offer_all(21) == 1);
        assert(oa_ant_unicable_offer_all(0) == 0);
        assert(oa_ant_unicable_offer_all(22) == 0);
        assert(oa_ant_unicable_case5_offer_all(17) == 1);
        assert(oa_ant_unicable_case5_offer_all(21) == 0);
        assert(oa_ant_unicable_fetch_current(2) == 1);  /* bit0 of 0x95409 */
        assert(oa_ant_unicable_fetch_current(5) == 1);  /* bit3 */
        assert(oa_ant_unicable_fetch_current(3) == 0);
        assert(oa_ant_unicable_fetch_current(1) == 0);
        assert(oa_ant_unicable_in_s(1) && oa_ant_unicable_in_s(13) &&
               oa_ant_unicable_in_s(15) && oa_ant_unicable_in_s(17));
        assert(!oa_ant_unicable_in_s(0) && !oa_ant_unicable_in_s(2));

        assert(oa_ant_unicable_resolve(0, 1, 1, 0, &u) == 0 &&
               u.id == 0 && u.type == 2 &&
               u.values_kind == OA_UNI_VALUES_VERSION12);
        assert(oa_ant_unicable_resolve(1, 1, 1, 1, &u) == 0 &&
               u.values_kind == OA_UNI_VALUES_MULTI_SATS);
        assert(oa_ant_unicable_resolve(1, 1, 1, 0, &u) == 0 &&
               u.values_kind == OA_UNI_VALUES_SINGLE);
        assert(oa_ant_unicable_resolve(3, 1, 1, 5, &u) == 0 &&
               u.values_kind == OA_UNI_VALUES_BANDS);
        assert(oa_ant_unicable_resolve(4, 1, 1, 0, &u) == 0 &&
               u.type == 13 && u.values_kind == OA_UNI_VALUES_NONE);
        /* Slots 5/6 need multi && dual. */
        assert(oa_ant_unicable_resolve(5, 0, 1, 0, &u) == -ENOENT);
        assert(oa_ant_unicable_resolve(6, 1, 0, 0, &u) == -ENOENT);
        assert(oa_ant_unicable_resolve(5, 1, 1, 1, &u) == 0 &&
               u.values_kind == OA_UNI_VALUES_BANDS);
        assert(oa_ant_unicable_resolve(7, 1, 1, 0, &u) == -EINVAL);
        assert(oa_ant_unicable_resolve(0, 1, 1, 0, NULL) == -EINVAL);
    }

    /* Unicable apply semantics (updateSettings @0xd9fec0). */
    {
        oa_unicable_state st;
        memset(&st, 0, sizeof st);
        st.pos_sel = 1;
        /* slot0: standard normalized to boolean. */
        assert(oa_ant_unicable_apply(&st, 0, 7, 1, 4) == 0 &&
               st.standard == 1);
        assert(oa_ant_unicable_apply(&st, 0, 0, 1, 4) == 0 &&
               st.standard == 0);
        /* slot1: NONE sentinel (sat_count) hands current to pos2. */
        st.pos2 = 2;
        assert(oa_ant_unicable_apply(&st, 1, 4, 1, 4) == 0 &&
               st.pos1 == 4 && st.current_sat == 2 && st.pos_sel == 2);
        /* slot2: normal sat sets current + posSel 2. */
        assert(oa_ant_unicable_apply(&st, 2, 3, 1, 4) == 0 &&
               st.pos2 == 3 && st.current_sat == 3 && st.pos_sel == 2);
        /* slot3 band clamp when standard==0: >8 -> 32?8:1. */
        st.standard = 0;
        assert(oa_ant_unicable_apply(&st, 3, 20, 1, 4) == 0 &&
               st.band1 == 1);
        assert(oa_ant_unicable_apply(&st, 3, 32, 1, 4) == 0 &&
               st.band1 == 8);
        /* freq refresh from default table when not dirty + offer-all. */
        st.freq1 = 0;
        st.freq1_dirty = 0;
        assert(oa_ant_unicable_apply(&st, 3, 5, 1, 4) == 0 &&
               st.band1 == 5 && st.freq1 == 985);
        /* slot4 numeric writes only under offer-all gate; sets dirty. */
        assert(oa_ant_unicable_apply(&st, 4, 2000, 0, 4) == 0 &&
               st.freq1 == 985 && st.freq1_dirty == 0);
        assert(oa_ant_unicable_apply(&st, 4, 2000, 1, 4) == 0 &&
               st.freq1 == 2000 && st.freq1_dirty == 1);
        /* dirty blocks table refresh. */
        assert(oa_ant_unicable_apply(&st, 3, 6, 1, 4) == 0 &&
               st.band1 == 6 && st.freq1 == 2000);
        /* slot6 numeric under same gate, no dirty flag. */
        assert(oa_ant_unicable_apply(&st, 6, 3000, 1, 4) == 0 &&
               st.freq2 == 3000);
        assert(oa_ant_unicable_apply(&st, 7, 1, 1, 4) == -1);
        assert(oa_ant_unicable_apply(NULL, 0, 1, 1, 4) == -1);
        /* default freq table edges. */
        assert(oa_ant_unicable_default_freq(0) == 0);
        assert(oa_ant_unicable_default_freq(1) == 1210);
        assert(oa_ant_unicable_default_freq(32) == 2148);
        assert(oa_ant_unicable_default_freq(33) == 0);
    }

    /* Init-dialog dispatch on the antenna-type word. */
    assert(oa_ant_init_dispatch(0) == OA_ANT_INIT_DIRECT);
    assert(oa_ant_init_dispatch(1) == OA_ANT_INIT_UNICABLE);
    assert(oa_ant_init_dispatch(2) == OA_ANT_INIT_DISEQC);
    assert(oa_ant_init_dispatch(3) == OA_ANT_INIT_NONE);
    assert(oa_ant_init_dispatch(-1) == OA_ANT_INIT_NONE);
    assert(oa_ant_init_dispatch(5) == OA_ANT_INIT_NONE);

    /* SVGTextEntryBox numeric semantics. */
    assert(oa_ant_numeric_parse("27500", 0) == 27500);
    assert(oa_ant_numeric_parse("11494", 0) == 11494);
    assert(oa_ant_numeric_parse("12a34", 0) == 1234); /* 'a' skipped, weight holds */
    assert(oa_ant_numeric_parse("", 0) == 0);
    assert(oa_ant_numeric_parse("ff", 7) == 255);
    assert(oa_ant_numeric_parse("1A", 7) == 26);
    assert(oa_ant_numeric_parse(NULL, 0) == 0);
    assert(oa_ant_numeric_clamp(2000, 0, 999) == 999);
    assert(oa_ant_numeric_clamp(-5, 0, 999) == 0);
    assert(oa_ant_numeric_clamp(50, -1, -1) == 50);
    {
        char nbuf[32];
        oa_ant_numeric_format(27500, 5, 0, 0, nbuf, sizeof nbuf);
        assert(!strcmp(nbuf, "27500"));
        oa_ant_numeric_format(42, 5, 0, 1, nbuf, sizeof nbuf);
        assert(!strcmp(nbuf, "00042"));
        oa_ant_numeric_format(255, 4, 7, 0, nbuf, sizeof nbuf);
        assert(!strcmp(nbuf, "FF"));
        oa_ant_numeric_format(255, 4, 7, 1, nbuf, sizeof nbuf);
        assert(!strcmp(nbuf, "00FF"));
    }

    puts("ok antenna dialogs: direct mask, diseqc labels, unicable slots");
    return 0;
}

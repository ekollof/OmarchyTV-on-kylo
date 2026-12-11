/* Manual-search tuning model (stringToFrequency @0xe02074,
 * widget catalogue labels from init @0xe05108). */
#include <assert.h>
#include <stdio.h>
#include <string.h>

#include "openaurora/manual_tune.h"

int main(void)
{
    /* Canonical "474.00" -> 474000 (weights 10,100,skip,1000,10000,100000). */
    assert(oa_manual_string_to_frequency("474.00") == 474000);
    /* Vendor fixed-offset parse of "11494.": indices 5..0 skipping 3:
     * '.'*10 + '4'*100 + '4'*1000 + '1'*10000 + '1'*100000 = 114380. */
    assert(oa_manual_string_to_frequency("11494.") == 114380);
    /* Length gate 5..10: shorter/longer -> 0. */
    assert(oa_manual_string_to_frequency("474.") == 0);
    assert(oa_manual_string_to_frequency("474.0000000") == 0);
    assert(oa_manual_string_to_frequency("") == 0);
    assert(oa_manual_string_to_frequency(NULL) == 0);
    /* Non-digit chars parse as (byte - '0') per vendor arithmetic. */
    assert(oa_manual_string_to_frequency("474.0x") ==
           4 * 100000 + 7 * 10000 + 4 * 1000 + 0 * 100 + ('x' - '0') * 10);

    assert(!strcmp(oa_manual_widget_label_key(OA_MANUAL_WIDGET_SEARCH_TYPE),
                   "SEARCH_TYPE_STR"));
    assert(!strcmp(oa_manual_widget_label_key(OA_MANUAL_WIDGET_FREQUENCY),
                   "FREQUENCY_STR"));
    assert(!strcmp(oa_manual_widget_label_key(OA_MANUAL_WIDGET_FINETUNE),
                   "FINE_TUNE"));
    assert(!strcmp(oa_manual_widget_label_key(OA_MANUAL_WIDGET_SYMBOLRATE),
                   "SYMBOL_RATE"));
    assert(oa_manual_widget_label_key(OA_MANUAL_WIDGET_COUNT)[0] == '\0');
    assert(oa_manual_widget_label_key(-1)[0] == '\0');

    /* Terrestrial validity: fullband inside band1 -> valid (1);
     * outside both bands -> band3 decides; !fullband + outside
     * band2 -> band3 decides. */
    assert(oa_manual_terr_valid(474000, 1, 1, 174000, 230000, 470000,
                                862000, 40000, 900000) == 1);
    assert(oa_manual_terr_valid(200000, 1, 1, 174000, 230000, 470000,
                                862000, 40000, 900000) == 1);
    assert(oa_manual_terr_valid(300000, 1, 1, 174000, 230000, 470000,
                                862000, 40000, 900000) == 1); /* band3 */
    assert(oa_manual_terr_valid(950000, 1, 1, 174000, 230000, 470000,
                                862000, 40000, 900000) == 0);
    assert(oa_manual_terr_valid(474000, 0, 0, 174000, 230000, 470000,
                                862000, 40000, 900000) == 1); /* band3 */
    assert(oa_manual_terr_valid(950000, 0, 0, 174000, 230000, 470000,
                                862000, 40000, 900000) == 0);
    /* flag35 set + inside band2 but !fullband: gate1 true (!full),
     * gate2 false -> result is fullband flag (0). */
    assert(oa_manual_terr_valid(474000, 0, 1, 174000, 230000, 470000,
                                862000, 40000, 900000) == 0);

    assert(oa_manual_analog_valid(599250, 45000, 900000) == 1);
    assert(oa_manual_analog_valid(44999, 45000, 900000) == 0);
    assert(oa_manual_analog_valid(900001, 45000, 900000) == 0);

    /* Outcome dispatch by delivery type. */
    assert(oa_manual_freq_outcome(0x11, 474000, 1, 1, 174000, 230000,
                                  470000, 862000, 40000, 900000, 45000,
                                  900000) == OA_MANUAL_TUNE_OK);
    assert(oa_manual_freq_outcome(0x11, 950000, 1, 1, 174000, 230000,
                                  470000, 862000, 40000, 900000, 45000,
                                  900000) == OA_MANUAL_TUNE_RANGE_WARNING);
    assert(oa_manual_freq_outcome(8, 599250, 1, 1, 0, 0, 0, 0, 0, 0,
                                  45000, 900000) == OA_MANUAL_TUNE_OK);
    assert(oa_manual_freq_outcome(8, 1000, 1, 1, 0, 0, 0, 0, 0, 0, 45000,
                                  900000) == OA_MANUAL_TUNE_RANGE_WARNING);
    /* Cable/satellite always fall through. */
    assert(oa_manual_freq_outcome(4, 402000, 1, 1, 0, 0, 0, 0, 0, 0, 0,
                                  0) == OA_MANUAL_TUNE_FALLTHROUGH);
    assert(oa_manual_freq_outcome(0x22, 11494000, 1, 1, 0, 0, 0, 0, 0, 0,
                                  0, 0) == OA_MANUAL_TUNE_FALLTHROUGH);

    /* Fine-tune slidebar range -64..64 (create args -0x40/0x40). */
    assert(oa_manual_finetune_clamp(0) == 0);
    assert(oa_manual_finetune_clamp(-64) == -64);
    assert(oa_manual_finetune_clamp(64) == 64);
    assert(oa_manual_finetune_clamp(-100) == -64);
    assert(oa_manual_finetune_clamp(100) == 64);

    puts("ok manual tune: stringToFrequency weights/gates, widget labels");
    return 0;
}

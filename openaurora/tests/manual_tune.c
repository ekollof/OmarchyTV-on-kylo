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

    puts("ok manual tune: stringToFrequency weights/gates, widget labels");
    return 0;
}

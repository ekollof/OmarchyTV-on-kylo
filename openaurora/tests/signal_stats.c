/* SignalInfoWindow stats model (updateSignalValues @0xd58058):
 * clamp, failure-zeroing, change detection, "%d" text. */
#include <assert.h>
#include <stdio.h>
#include <string.h>

#include "openaurora/signal_stats.h"

int main(void)
{
    oa_signal_params raw = { 80, 65, 12345, 1 }, out, cache;

    assert(oa_signal_clamp_pct(0) == 0);
    assert(oa_signal_clamp_pct(100) == 100);
    assert(oa_signal_clamp_pct(101) == 100);
    assert(oa_signal_clamp_pct(0xffffffffu) == 100);

    oa_signal_params_apply(1, &raw, &out);
    assert(out.quality == 80 && out.strength == 65 && out.ber == 12345 &&
           out.has_ber == 1);

    /* Failure (ret 0): all zeroed, ber flag cleared. */
    oa_signal_params_apply(0, &raw, &out);
    assert(out.quality == 0 && out.strength == 0 && out.ber == 0 &&
           out.has_ber == 0);
    oa_signal_params_apply(1, NULL, &out);
    assert(out.quality == 0 && out.strength == 0);

    /* Clamping applies to both percentages. */
    raw.quality = 250;
    raw.strength = 101;
    oa_signal_params_apply(1, &raw, &out);
    assert(out.quality == 100 && out.strength == 100);

    /* Change detection vs cache. */
    memset(&cache, 0, sizeof cache);
    assert(oa_signal_quality_changed(&cache, &out) == 1);
    assert(oa_signal_strength_changed(&cache, &out) == 1);
    cache = out;
    assert(oa_signal_quality_changed(&cache, &out) == 0);
    assert(oa_signal_strength_changed(&cache, &out) == 0);
    out.strength = 42;
    assert(oa_signal_strength_changed(&cache, &out) == 1);
    assert(oa_signal_quality_changed(&cache, &out) == 0);

    /* Percentage text: plain %d, clamped. */
    {
        char buf[16];
        oa_signal_pct_text(0, buf, sizeof buf);
        assert(!strcmp(buf, "0"));
        oa_signal_pct_text(42, buf, sizeof buf);
        assert(!strcmp(buf, "42"));
        oa_signal_pct_text(250, buf, sizeof buf);
        assert(!strcmp(buf, "100"));
    }

    puts("ok signal stats: clamp, failure-zero, change detection, pct text");
    return 0;
}

/* SignalInfoWindow stats model; see signal_stats.h. */
#include "openaurora/signal_stats.h"

#include <stdio.h>
#include <string.h>

uint32_t oa_signal_clamp_pct(uint32_t v)
{
    return v > 100u ? 100u : v;
}

void oa_signal_params_apply(int ret, const oa_signal_params *raw,
                            oa_signal_params *out)
{
    if (!out)
        return;
    memset(out, 0, sizeof *out);
    if (ret == 0 || !raw)
        return; /* vendor failure path zeroes all three values */
    out->quality = oa_signal_clamp_pct(raw->quality);
    out->strength = oa_signal_clamp_pct(raw->strength);
    out->ber = raw->ber;
    out->has_ber = raw->has_ber;
}

int oa_signal_strength_changed(const oa_signal_params *cache,
                               const oa_signal_params *next)
{
    return !cache || !next || cache->strength != next->strength;
}

int oa_signal_quality_changed(const oa_signal_params *cache,
                             const oa_signal_params *next)
{
    return !cache || !next || cache->quality != next->quality;
}

void oa_signal_pct_text(uint32_t pct, char *out, size_t len)
{
    if (!out || len == 0)
        return;
    snprintf(out, len, "%u", oa_signal_clamp_pct(pct));
}

/* SignalInfoWindow live-stats model.
 * Recovered from SignalInfoWindow::create @0xd57a40 and
 * updateSignalValues @0xd58058 (aurora MD5
 * 64c252340d3af6c5d66072611b7bad7a), plus the Direct dialog's
 * 1000 ms signal timer (@0xd9acc0 onSignalInfoTimer: kill,
 * update, re-arm). Layout: transponder label (satellite branch:
 * LNB_REFERENCE_TRANSPONDER_LABEL + value; other branch: berLabel
 * "Ber:" + berValue + networkInformation), qualityLabel
 * (SIGNAL_QUALITY) + quality progress bar, strengthLabel
 * (SIGNAL_STRENGTH) + strength progress bar, and — when the
 * percentage flag is on — qualityPercentage/strengthPercentage
 * text boxes formatted "%d".
 * Values come from NovoTunerConfiguration::getSignalParameters
 * (NovoSignalParams: +0 quality, +4 strength, +8 ber, ber-valid
 * byte from the TS-info fetch): failure zeroes all three; both
 * percentages clamp to 100; bars/text update only on change
 * (cached at +0x1d70 strength / +0x1d74 quality); BER text only
 * when the valid flag is set. */
#ifndef OPENAURORA_SIGNAL_STATS_H
#define OPENAURORA_SIGNAL_STATS_H

#include <stddef.h>
#include <stdint.h>

typedef struct {
    uint32_t quality; /* clamped 0..100 */
    uint32_t strength;
    uint32_t ber;
    int has_ber;
} oa_signal_params;

/* Clamp one percentage to 100 (vendor: if (100 < v) v = 100). */
uint32_t oa_signal_clamp_pct(uint32_t v);

/* Apply one poll: ret!=0 uses raw params, ret==0 zeroes them
 * (vendor getSignalParameters failure path). Outputs clamped
 * quality/strength; ber/has_ber preserved from raw on ret!=0. */
void oa_signal_params_apply(int ret, const oa_signal_params *raw,
                            oa_signal_params *out);

/* Change detection mirroring the vendor cached comparisons. */
int oa_signal_strength_changed(const oa_signal_params *cache,
                               const oa_signal_params *next);
int oa_signal_quality_changed(const oa_signal_params *cache,
                              const oa_signal_params *next);

/* Percentage textbox text: plain "%d" (vendor format). */
void oa_signal_pct_text(uint32_t pct, char *out, size_t len);

#endif /* OPENAURORA_SIGNAL_STATS_H */

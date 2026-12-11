/* ManualInstallationDialog tuning widgets + frequency parsing.
 * Recovered from init @0xe05108, sendTuneCommand @0xe034f0,
 * frequencyToString @0xe01d54 and stringToFrequency @0xe02074
 * (aurora MD5 64c252340d3af6c5d66072611b7bad7a):
 *  - Fullscreen glyph 0x32f; title MANUAL_SEARCH_TITLE normally,
 *    or NETWORK_SEARCH + " - " + SATELLITE in fine-tune mode.
 *  - Widget rows (SVG descriptions): searchType (Box A),
 *    satelliteType, searchPolarization, satelliteDiseqcButton,
 *    searchBand, searchTvSystem, searchChannel (+Name),
 *    searchFrequency entry, fineTune slidebar + value,
 *    searchModulation, searchSymbolRate entry, warningText.
 *  - frequencyToString is byte-identical to the signal-info one
 *    (template "000.00 MHz", range [40000,900000] kHz).
 *  - stringToFrequency: length must be 5..10; parses fixed
 *    positions 5..0 skipping index 3 ('.'), weights 10,100,
 *    (skip),1000,10000,100000 — text shorter than 6 chars reads
 *    past its end into the NUL/padding (vendor behaviour kept).
 *  - sendTuneCommand: frequency entry -> stringToFrequency ->
 *    updateChannelConfigurationForFrequencyChange; failure on
 *    terrestrial types shows the range warning. */
#ifndef OPENAURORA_MANUAL_TUNE_H
#define OPENAURORA_MANUAL_TUNE_H

#include <stdint.h>

/* Parse a frequency entry to kHz (vendor algorithm). */
int oa_manual_string_to_frequency(const char *text);

/* Widget row kinds for the manual-search screen catalogue. */
enum {
    OA_MANUAL_WIDGET_SEARCH_TYPE = 0,
    OA_MANUAL_WIDGET_SATELLITE_TYPE,
    OA_MANUAL_WIDGET_POLARIZATION,
    OA_MANUAL_WIDGET_DISEQC_BUTTON,
    OA_MANUAL_WIDGET_BAND,
    OA_MANUAL_WIDGET_TV_SYSTEM,
    OA_MANUAL_WIDGET_CHANNEL,
    OA_MANUAL_WIDGET_FREQUENCY,
    OA_MANUAL_WIDGET_FINETUNE,
    OA_MANUAL_WIDGET_MODULATION,
    OA_MANUAL_WIDGET_SYMBOLRATE,
    OA_MANUAL_WIDGET_COUNT,
};

/* Label lookup key for a widget row ("" at the end). */
const char *oa_manual_widget_label_key(int widget);

/* Frequency-change validation (isValidTerrestrialFrequency
 * @0xf0f93c / checkAnalogFrequencyIsInRange @0xf0f340):
 * terrestrial: outside band1 (or !fullband) AND outside band2
 * (or flag clear) -> must lie in band3 [lo3,hi3]; otherwise the
 * fullband flag itself is the result. Analogue: [minf,maxf]. */
int oa_manual_terr_valid(int freq, int fullband, int flag35,
                         int lo1, int hi1, int lo2, int hi2, int lo3,
                         int hi3);
int oa_manual_analog_valid(int freq, int minf, int maxf);

enum {
    OA_MANUAL_TUNE_OK = 0,
    OA_MANUAL_TUNE_RANGE_WARNING,
    OA_MANUAL_TUNE_FALLTHROUGH, /* cable/sat: tune with old config */
};

/* Fine-tune slidebar range (SVGSlideBar::create args -0x40..0x40
 * at init @0xe05108; value stored at dialog+0xa738 and copied to
 * NovoChannelConfiguration word +0x28 for tuneToChannelConfiguration). */
#define OA_MANUAL_FINETUNE_MIN (-64)
#define OA_MANUAL_FINETUNE_MAX 64
int oa_manual_finetune_clamp(int value);

/* sendTuneCommand frequency-path outcome for a delivery type. */
int oa_manual_freq_outcome(uint32_t type, int freq, int fullband,
                           int flag35, int lo1, int hi1, int lo2, int hi2,
                           int lo3, int hi3, int analog_min, int analog_max);

#endif /* OPENAURORA_MANUAL_TUNE_H */

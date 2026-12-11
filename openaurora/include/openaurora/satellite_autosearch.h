/* SatelliteAutoSearchDialog progress model.
 * Recovered by parallel subagent recovery (see
 * artifacts/analysis/installation-satautosearch/results.txt):
 * the dialog has NO SettingItem widgets — it is a fullscreen
 * scan-progress dialog inheriting AutoSearchDialog widgets
 * (welcomeText, foundList, foundListInfo, progressBar, waitLabel,
 * percentage, statistic1-5, FTI tabButtons). Ctor args
 * (SearchType=7 satellite, InstallationType stored-only, bool1
 * Digiturk/SimpliTV branch never set at recovered call sites,
 * bool2 operator-controller dispatch). Text builders recovered:
 *  - welcome: lookup(AUTO_SEARCH) + " - " + lookup(SATELLITE),
 *    word order swapped under OSD horizontal mirror; gated on
 *    !FTICompleted && SearchType==7.
 *  - percentage: "<pct> %" normally, "% <pct>" for Turkish;
 *    pct >= 101 is a no-op.
 *  - scanning line (reason 0): lookup(SCANNING_TRANSPONDER)
 *    + (" " + satellite name if nonempty) + freq/1000 +
 *    polarisation lookup; mirrored order reverses the parts.
 *    Pol keys: field0 -> POLARISATION_VERTICAL /
 *    TRANSPONDER_LEFT_SHORT; field1 -> POLARISATION_HORIZONTAL /
 *    TRANSPONDER_RIGHT_SHORT (style1 = linear wording).
 *  - found entry: "No information", else
 *    network + ": " + name + optional " (ENCRYPTED)" +
 *    optional " (hidden)".
 * Result codes: 5 done, 59 CanalDigital alt-Thor, 1 all-scans,
 * 0 cancel, -1 standby (suppresses 5/59), 666/605/607 menu-confirm. */
#ifndef OPENAURORA_SATELLITE_AUTOSEARCH_H
#define OPENAURORA_SATELLITE_AUTOSEARCH_H

#include <stddef.h>
#include <stdint.h>

typedef const char *(*oa_sat_autosearch_lookup)(void *ud, const char *key);

enum {
    OA_SAT_AS_RESULT_DONE = 5,
    OA_SAT_AS_RESULT_ALT_THOR = 59,
    OA_SAT_AS_RESULT_ALL_SCANS_DONE = 1,
    OA_SAT_AS_RESULT_CANCEL = 0,
    OA_SAT_AS_RESULT_STANDBY = -1,
};

void oa_sat_autosearch_welcome(int mirrored, oa_sat_autosearch_lookup lk,
                               void *ud, char *out, size_t len);
/* Returns 1 when text written (pct < 101), else 0 (no-op). */
int oa_sat_autosearch_percentage(int pct, int turkish,
                                 char *out, size_t len);
/* Polarisation lookup key for field/style; "" when unknown field. */
const char *oa_sat_autosearch_pol_key(int field, int style1);
/* Scanning-transponder waitLabel text; mirrored reverses parts. */
void oa_sat_autosearch_scanning_text(const char *sat_name, int freq_khz,
                                    int pol_field, int style1,
                                    int mirrored,
                                    oa_sat_autosearch_lookup lk, void *ud,
                                    char *out, size_t len);
/* Found-channel entry text. */
void oa_sat_autosearch_found_entry(const char *network, const char *name,
                                   int have_name, int encrypted,
                                   int hidden, char *out, size_t len);

#endif /* OPENAURORA_SATELLITE_AUTOSEARCH_H */

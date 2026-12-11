/* SatelliteListDialog row formatting + config list parsing.
 * Recovered from onRefreshContents @0xda64f8,
 * orbitalPositionToString @0xda641c and transponderInfoToString
 * @0xda61a8 (aurora MD5 64c252340d3af6c5d66072611b7bad7a). The
 * dialog lists tuner-configuration satellites in four columns
 * (SATELLITE_NAME_LABEL, SATELLITE_POSITION_LABEL,
 * SATELLITE_REFERENCE_TP_LABEL, BLANK); entries come from the
 * tuner config at runtime (no static catalogue), modelled here by
 * a config string. Row texts:
 *  - position: convertAngleToString(|tenths|) + WEST/EAST lookup
 *    (negative = west). Angle rendering assumed degrees.tenths.
 *  - reference TP: "<freq>/<pol>/<symrate>"; pol field 0 ->
 *    POLARISATION_HORIZONTAL or TRANSPONDER_RIGHT_SHORT, field 1 ->
 *    POLARISATION_VERTICAL or TRANSPONDER_LEFT_SHORT, selected by
 *    the satellite-info flag (vt+0x104 == 1). No reference TP
 *    (freq 0) renders TRANSPONDER_NOT_DEFINED.
 * Config format: entries separated by ';', fields by ':' —
 * "name:pos_tenths:freq_mhz:pol:symrate". */
#ifndef OPENAURORA_SATELLITE_LIST_H
#define OPENAURORA_SATELLITE_LIST_H

#include <stddef.h>
#include <stdint.h>

#define OA_SAT_LIST_MAX 16
#define OA_SAT_NAME_MAX 32

typedef struct {
    char name[OA_SAT_NAME_MAX];
    int pos_tenths; /* signed; negative = west */
    int freq_mhz;   /* 0 = no reference transponder */
    int pol;        /* 0 = H-side, 1 = V-side */
    int symrate;
} oa_satellite_entry;

/* Localized string lookup: key -> text ("" when unknown). */
typedef const char *(*oa_satellite_lookup)(void *ud, const char *key);

/* Parse config entries; returns count (malformed entries skipped). */
int oa_satellite_list_parse(const char *config, oa_satellite_entry *out,
                            unsigned max);

/* "19.2East"-style position text (tenths assumed). */
void oa_satellite_position_string(int pos_tenths,
                                  oa_satellite_lookup lookup, void *ud,
                                  char *out, size_t len);

/* "<freq>/<pol>/<symrate>" or TRANSPONDER_NOT_DEFINED when freq==0. */
void oa_satellite_tp_string(const oa_satellite_entry *e, int satellite_flag,
                            oa_satellite_lookup lookup, void *ud,
                            char *out, size_t len);

/* Composite row: "name  position  tp". */
void oa_satellite_row_text(const oa_satellite_entry *e, int satellite_flag,
                           oa_satellite_lookup lookup, void *ud,
                           char *out, size_t len);

#endif /* OPENAURORA_SATELLITE_LIST_H */

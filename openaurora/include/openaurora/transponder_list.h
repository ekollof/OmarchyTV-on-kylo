/* TransponderListEditDialog (Polsat home transponders) data.
 * Recovered from doNavigatePolsatHomeTransponders @0xd11744,
 * TransponderListEditDialog::init @0xdab0d0 /
 * updateTransponderList @0xdaaded and TransponderListDialog::
 * createComponents @0xdaa6ec (aurora MD5
 * 64c252340d3af6c5d66072611b7bad7a). The dialog is the fullscreen
 * list family with columns TRANSPONDER_FREQUENCY_LABEL,
 * TRANSPONDER_POLARISATION_LABEL, TRANSPONDER_SYMBOL_RATE_LABEL,
 * BLANK under title TRANSPONDER_LIST_TITLE; in edit mode its rows
 * come from NovoPolsatChannelScanController::
 * getPolsatHomeTransponders. Entries are config-driven here:
 * "freq_mhz:pol:symrate;..." (pol 0 = H-side, 1 = V-side, using
 * the same polarization label keys as satellite_list). */
#ifndef OPENAURORA_TRANSPONDER_LIST_H
#define OPENAURORA_TRANSPONDER_LIST_H

#include <stddef.h>

#define OA_TP_LIST_MAX 16

typedef struct {
    int freq_mhz;
    int pol; /* 0 H-side, 1 V-side */
    int symrate;
} oa_transponder_entry;

typedef const char *(*oa_transponder_lookup)(void *ud, const char *key);

int oa_transponder_list_parse(const char *config, oa_transponder_entry *out,
                              unsigned max);

/* "<freq>  <pol>  <symrate>" column text. */
void oa_transponder_row_text(const oa_transponder_entry *e,
                             int satellite_flag,
                             oa_transponder_lookup lookup, void *ud,
                             char *out, size_t len);

#endif /* OPENAURORA_TRANSPONDER_LIST_H */

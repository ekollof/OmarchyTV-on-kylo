#ifndef OPENAURORA_DEFAULT_TRANSPONDERS_H
#define OPENAURORA_DEFAULT_TRANSPONDERS_H

#include <stddef.h>
#include <stdint.h>

#include "openaurora/default_tables.h"

#ifdef __cplusplus
extern "C" {
#endif

/*
 * Per-adder default transponder rows.
 *
 * Extracted from every DefaultSatelliteAndTransponder-
 * TableProvider add* loader body in aurora.elf (MD5
 * 64c252340d3af6c5d66072611b7bad7a) by register-tracked
 * objdump parsing: each NovoTransponderInfo(-1, satId,
 * freq, pol, sym) ctor kept only when followed by
 * TransponderConfiguration::addTransponder (trailing
 * reference-lookup temps excluded). 2085 rows across the
 * 71 adders. Validation: the 28 non-GCC adders reproduce
 * the saved SatTxTable exactly (1364 rows, in order) with
 * ONE documented divergence — addTurkSat_42_0E row
 * (11767,1,15000) in firmware vs (10980,1,12500) in the
 * saved DB; the firmware value is kept (firmware is the
 * source of truth). Regenerate with
 * artifacts/analysis/default-transponders-2026-12-12/
 * extract_tx.py + gen_tx_c.py; do not hand-edit the table.
 */
typedef struct {
    int32_t frequency;
    int32_t polarisation;
    int32_t symbol_rate;
} oa_default_transponder;

/* Rows for one adder (master order aligned with
 * oa_default_satellite_at), or NULL for unknown/NULL adder
 * (*count_out set to 0 when non-NULL). */
const oa_default_transponder *oa_default_transponders_for_adder(
    const char *adder, size_t *count_out);

size_t oa_default_transponder_total(void);

#ifdef __cplusplus
}
#endif

#endif /* OPENAURORA_DEFAULT_TRANSPONDERS_H */

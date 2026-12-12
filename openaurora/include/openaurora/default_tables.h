#ifndef OPENAURORA_DEFAULT_TABLES_H
#define OPENAURORA_DEFAULT_TABLES_H

#include <stddef.h>
#include <stdint.h>

#include "openaurora/satellite_db.h"
#include "openaurora/transponder_db.h"

#ifdef __cplusplus
extern "C" {
#endif

/*
 * DefaultSatelliteAndTransponderTableProvider dispatch.
 *
 * Stock (aurora MD5 64c252340d3af6c5d66072611b7bad7a):
 * NovoSatelliteHelper::loadDefaultSatelliteAndTransponder-
 * Tables @0xfe4034 forwards to the provider's
 * loadDefaultSatelliteAndTransponderTables @0x109d3f8:
 * clearTransponderTable, clearSatelliteTable,
 * clearOADTransponderTable (in that order), then
 * ProfileConfiguration::isGCCCountryEnabled @0xf5dee0
 * (Profile_GetGCCCountryEnabled()==1) selects the GCC
 * loader @0x109d22c (69 adders) over 28 hardcoded adders:
 * each adder builds NovoSatelliteInfo(-1, name, orbital,
 * -1, -1), calls SatelliteConfiguration::addSatellite
 * (forces oad/ref -1, assigns next id), then adds its
 * transponders via TransponderConfiguration::
 * addTransponder.
 *
 * This model carries the recovered dispatch and the
 * satellite-level defaults for all 71 unique adders
 * (name + orbital10): the 28 non-GCC rows are validated
 * against the saved settingsDB SatTable (name+orbital in
 * adder order); GCC-only rows are matched from the RW
 * pointer table @0x178dbe4 by orbital+band. Per-adder
 * transponder rows (~2091 ctor calls across all adders;
 * non-GCC sums to 1370 vs 1364 saved DB rows) are NOT
 * extracted here: the adder hook is caller-supplied
 * content (insert the satellite row via the existing
 * list ops plus its transponders). Documented limit.
 *
 * Anomalies preserved/noted: addExpressAT_1_56_0E passes
 * orbital 56 in stock asm while DB/name say 560 (modeled
 * as 560); Thor orbital is -10 in DB though its name says
 * (0.8W). In this ELF every adder's name pool word reads
 * 0x12f5cda (empty string; no reloc fixes it, append is
 * plain strlen) — pools are broken in this build; names
 * here come from the saved DB / RW table (see analysis).
 */
typedef struct {
    const char *adder;
    const char *name;
    int32_t orbital10;
} oa_default_satellite;

typedef int (*oa_default_adder_fn)(void *ud,
                                   const oa_default_satellite *sat);

size_t oa_default_satellite_count(void);
const oa_default_satellite *oa_default_satellite_at(size_t index);
const oa_default_satellite *oa_default_satellite_by_adder(const char *adder);
size_t oa_default_nongcc_count(void);
size_t oa_default_gcc_count(void);

/* Clears txs, sats, oads (stock order), then invokes the
 * adder hook once per loader in list order (GCC list when
 * gcc_enabled != 0, else the 28-loader list). Returns the
 * number of loaders invoked, or -EINVAL for NULL lists.
 * A NULL hook still performs the clears and returns 0. */
int oa_default_tables_load(struct oa_satellite_list *sats,
                           struct oa_transponder_list *txs,
                           struct oa_transponder_list *oads,
                           int gcc_enabled, oa_default_adder_fn adder,
                           void *ud);

/* Ready-made adder content installer for use as the
 * oa_default_tables_load hook (via a small trampoline):
 * adds the satellite row (defaults + orbital + name),
 * then every extracted transponder row for the adder
 * (oa_default_transponders_for_adder). Returns the
 * assigned satellite id, or -1 on NULL inputs / add
 * failure. */
int oa_default_install_adder(struct oa_satellite_list *sats,
                             struct oa_transponder_list *txs,
                             const oa_default_satellite *sat);

#ifdef __cplusplus
}
#endif

#endif /* OPENAURORA_DEFAULT_TABLES_H */

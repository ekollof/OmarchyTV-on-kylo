#ifndef OPENAURORA_USALS_CITY_H
#define OPENAURORA_USALS_CITY_H

#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

/*
 * USALS preset city-location table.
 *
 * USALSConfiguration::createCityLocationTable @0x109d8b0
 * builds 29 NovoCityLocationTableEntry records (UString name
 * at +0, longitude*10 at +8, latitude*10 at +0xc; 16 bytes
 * each) in a fixed order: index 0 is "Custom" (0,0), then
 * city presets. All coordinates were recovered instruction
 * by instruction (mov/movw/mvn immediates and literal-pool
 * words; see artifacts/analysis/usals-city-2026-12-12).
 *
 * Accessors mirror the vendor ones:
 * - cityLocationTableSize @0x109d5dc: (end-begin)>>4.
 * - getCityLocationTableEntry @0x109d614: begin + index*16,
 *   NO bounds check in stock; this wrapper returns NULL for
 *   out-of-range indices instead of reading past the table.
 * - lookupCityLocationTableEntry @0x109d648: first index
 *   whose (lon10, lat10) matches exactly, else -1.
 * - customLocation @0x109d5ac: unconditional `return 0`
 *   stub in stock firmware (verified in asm).
 *
 * Vendor spelling/data quirks preserved bug-for-bug:
 * "Starsbourg", "Edinburg", and Madrid with a POSITIVE
 * longitude (+37) despite its western location.
 */
typedef struct {
    const char *name;
    int32_t longitude10;
    int32_t latitude10;
} oa_usals_city_entry;

size_t oa_usals_city_count(void);
const oa_usals_city_entry *oa_usals_city_entry_at(size_t index);
int oa_usals_city_lookup(int32_t longitude10, int32_t latitude10);
int oa_usals_city_custom_location(void);

#ifdef __cplusplus
}
#endif

#endif /* OPENAURORA_USALS_CITY_H */

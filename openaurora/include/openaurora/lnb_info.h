/* NovoLNBInfo defaults model.
 * Recovered from NovoLNBInfo::applyDefaultSettings @0xfdef84
 * (aurora MD5 64c252340d3af6c5d66072611b7bad7a). Word offsets in
 * the 0x60-byte struct; only fields read by recovered callers are
 * modelled: +0x04 band type, +0x08 =1, +0x1c/+0x30/+0x38 band-
 * type frequencies, +0x24/+0x3c = -1, +0x28/+0x2c = 1, +0x40 = 0,
 * +0x44/+0x48/+0x4c(=2)/+0x50/+0x54/+0x58/+0x5c. Band-type values:
 * 0 -> +0x1c=0, +0x30=5150, +0x38=0
 * 1 -> +0x1c=10600, +0x30=9750, +0x38=9550
 * 2 -> +0x1c=0, +0x30=21200, +0x38=0 (uVar3 stays 0)
 * else -> +0x1c=0, +0x30=0, +0x38=0
 * The satellite TS converter stores LNB word +0x3c (default -1
 * until a fetch overwrites it) into TS word7. */
#ifndef OPENAURORA_LNB_INFO_H
#define OPENAURORA_LNB_INFO_H

#include <stddef.h>
#include <stdint.h>
#include <sys/types.h>

#include "openaurora/satellite_info.h"
#include "openaurora/satellite_lnb_config.h"
#include "openaurora/transponder_info.h"

struct oa_lnb_list;

#define OA_LNB_WORDS 24

typedef struct {
    uint32_t w[OA_LNB_WORDS];
} oa_lnb_info;

/* applyDefaultSettings(band_type) into out. */
void oa_lnb_apply_defaults(int band_type, oa_lnb_info *out);

/* Read one word offset (bytes) from an LNB info block; 0 when out
 * of range. */
uint32_t oa_lnb_word(const oa_lnb_info *lnb, unsigned byte_offset);

/* SQLite column mapping (lnb_info_struct ctor @0xf525b4, 23
 * columns in order). Column i lives at byte offset 4*(i+1). */
#define OA_LNB_COLUMNS 23
const char *oa_lnb_column_name(int index);
int oa_lnb_column_offset(int index); /* byte offset, -1 when invalid */

/* ApplicationLNBConfiguration lookup semantics
 * (getIndexForLNBId @0x1080108, getLNBWithId @0x1080170):
 * linear search for the signed m_id word at +0x24; a hit copies
 * the whole 0x60-byte row and reports error word 0, a miss
 * reports 6 and leaves the output untouched. */
#define OA_LNB_ERR_OK 0
#define OA_LNB_ERR_NOT_FOUND 6
ssize_t oa_lnb_find_index(const oa_lnb_info *rows, size_t count, int32_t id);
int oa_lnb_get_with_id(const oa_lnb_info *rows, size_t count, int32_t id,
                       oa_lnb_info *out);

/* Satellite-id queries (getLNBsWithSatelliteId @0x1080468:
 * clears the output pointer vector, then appends row pointers
 * whose +0x3c word equals the satellite id, in row order,
 * error word always 0. Our collect returns the total match
 * count and fills up to cap row indexes.)
 * getTunerTypeForLNBWithId @0x10801c8 (asm-verified): copies
 * word +0x50 (m_tuner_type) on a hit; miss reports 6 and leaves
 * the output untouched. */
size_t oa_lnb_count_with_satellite_id(const oa_lnb_info *rows,
                                      size_t count, int32_t satellite_id);
size_t oa_lnb_collect_with_satellite_id(const oa_lnb_info *rows,
                                        size_t count, int32_t satellite_id,
                                        size_t *indexes, size_t cap);
int oa_lnb_get_tuner_type(const oa_lnb_info *rows, size_t count, int32_t id,
                          uint32_t *out_tuner_type);

/* Satellite-index fetch (NovoSatelliteHelper::
 * getLNBInfoWithSatelliteIndex @0xfe3e70 ->
 * getLNBIdWithSatelliteIndex @0xfe66d4: satellite id at the
 * index, first LNB with that satellite id supplies its m_id,
 * or -1 when none; then getLNBWithId by that id). The -1
 * fallback therefore fetches an m_id==-1 row when one exists
 * (vendor quirk preserved). satellite_ids abstracts the
 * SatelliteConfiguration index lookup. Returns
 * OA_LNB_ERR_OK/NOT_FOUND; *out untouched on miss. */
int oa_lnb_get_with_satellite_index(const oa_lnb_info *rows, size_t count,
                                    const int32_t *satellite_ids,
                                    size_t satellite_count, size_t index,
                                    oa_lnb_info *out);

/* Band classification (NovoSatelliteHelper::getBand @0xfe4bec
 * asm/decompile-verified via isValidKuBandFreq @0xfe3af4,
 * isValidKaBandFreq @0xfe3b38, isValidCBandFreq @0xfe3b78):
 * Ku [10700,12750] -> 1, Ka [19700,20200] -> 2, C [3400,4200]
 * -> 0, otherwise 3. All ranges are unsigned-offset checks.
 * getLNBInfoWithDefaultSettings @0xfe4398 (asm): fetch the
 * satellite's reference transponder (word +0x10) into a default
 * template, classify its frequency word (+8), and apply those
 * band defaults wholesale into *out; a missing transponder
 * leaves frequency 0, hence band 3. A null satellite is treated
 * as reference -1 (safe deviation; vendor would dereference). */
/* Orbital-position LNB pairs (NovoSatelliteHelper::
 * setLNBWithOrbitalPosition @0xfe5e6c: gate isSatelliteValid
 * @0xfe3ab0 = index != -1 && index != satellite_count; lnb id
 * via getLNBIdWithSatelliteIndex @0xfe66d4 (first LNB for the
 * indexed satellite, else -1); orbital from the indexed
 * satellite (temp default 0 when out of range); exact pairs
 * are deduplicated, else appended. getList @0xfe3a80 returns
 * the vector; clear @0xfe5154 empties it. */
typedef struct {
    int32_t lnb_id;
    int32_t orbital;
} oa_lnb_orbital_entry;

typedef struct {
    oa_lnb_orbital_entry *rows;
    size_t count;
    size_t capacity;
} oa_lnb_orbital_list;

int oa_lnb_orbital_is_valid_index(int32_t index, size_t satellite_count);
/* Returns 1 appended, 0 duplicate/invalid/null. */
int oa_lnb_orbital_add(oa_lnb_orbital_list *list, int32_t lnb_id,
                        int32_t orbital);
int oa_lnb_orbital_contains(const oa_lnb_orbital_list *list, int32_t lnb_id,
                             int32_t orbital);
void oa_lnb_orbital_clear(oa_lnb_orbital_list *list);
void oa_lnb_orbital_list_free(oa_lnb_orbital_list *list);
/* Full set-from-index composition. Returns 1 appended, 0 else. */
int oa_lnb_orbital_set_from_index(oa_lnb_orbital_list *list,
                                  const oa_satellite_info *sat_rows,
                                  size_t sat_count,
                                  const oa_lnb_info *lnb_rows,
                                  size_t lnb_count, int32_t index);

int oa_lnb_band_for_frequency(int32_t frequency);

/* UsalsCalculator::calculate @0x112ca48 (float, bit-exact
 * constants): site longitude/latitude and satellite orbital
 * position in tenths of degrees. Returns 1 and stores the
 * signed angle x10 in *out on success; 0 (out untouched)
 * when inputs are out of range or the result exceeds 65
 * degrees. Guards: |lon| < 1801, |sat| < 1801, |lat| < 901,
 * wrapped longitude difference <= 65 degrees. */
int oa_usals_calculate(int32_t site_longitude10, int32_t latitude10,
                       int32_t satellite_longitude10, int32_t *out);
typedef int (*oa_lnb_lookup_check_fn)(void *ud,
                                      const oa_transponder_info *tx);
typedef void (*oa_lnb_lookup_action_fn)(void *ud,
                                        const oa_transponder_info *tx);

/* CA leg of lookupLNBForSatellite @0xfe48d4 tail (asm): after
 * the loop, hit or exhausted, stock calls
 * EASIControlInterface::conditionalAccess(this+0x4c,&iface)
 * @0x9785dc -> EASIControlTask::conditionalAccess @0x9909ec,
 * returning 1 (and storing task+0x268 as the iface) when the
 * interface is present, else 0. On nonzero it calls
 * EASIConditionalAccessInterface::returnLNBConfigId(iface,
 * caller_id, candidate) @0x9f8810 ->
 * EASIControlTask::caReceiveLNBConfigId @0x9913b0, posting a
 * 12-byte AnyMessage {type@+0, caller_id@+4, candidate@+8}.
 * Stock is effectively void: r0 at the epilogue is
 * conditionalAccess's 0, or postMessage's r0 — the stack
 * canary word reloaded in EASIControlTask::postMessage
 * @0x989e00; the candidate is delivered ONLY via the
 * message (exhausted loop posts -1 too). The wrapper below
 * mirrors the call order/arguments (available hook; NULL =
 * absent interface, no return call) but returns the
 * candidate like the core — a documented modeling deviation,
 * since stock r0 carries no observable value. */
typedef int (*oa_lnb_ca_available_fn)(void *ud);
typedef void (*oa_lnb_ca_return_fn)(void *ud, uint32_t caller_id,
                                    int32_t candidate);
int32_t oa_lnb_lookup_for_satellite_ca(const oa_satellite_info *sat_rows,
                                       size_t sat_count,
                                       const oa_lnb_info *lnb_rows,
                                       size_t lnb_count, int32_t orbital,
                                       int32_t polarisation,
                                       int32_t frequency,
                                       int32_t symbol_rate,
                                       oa_lnb_lookup_check_fn check,
                                       oa_lnb_lookup_action_fn action,
                                       uint32_t caller_id,
                                       oa_lnb_ca_available_fn available,
                                       oa_lnb_ca_return_fn return_id,
                                       void *ud,
                                       oa_transponder_info *out_tx);

/* lookupLNBForSatellite @0xfe48d4 pure core (asm): iterate
 * satellites by index; orbital word must equal the target;
 * candidate = first LNB id for that satellite (or -1); a
 * transponder temp (-1, index, freq/1000, pol, sym) is built
 * and offered to the caller's check hook (vt+0xe4) and, when
 * the check passes, action hook (vt+0x90); the first
 * candidate with lnb_id != -1 wins, else -1. The CA
 * returnLNBConfigId leg (caller id + candidate) stays with
 * the caller. Division is signed. */
int32_t oa_lnb_lookup_for_satellite(const oa_satellite_info *sat_rows,
                                    size_t sat_count,
                                    const oa_lnb_info *lnb_rows,
                                    size_t lnb_count, int32_t orbital,
                                    int32_t polarisation, int32_t frequency,
                                    int32_t symbol_rate,
                                    oa_lnb_lookup_check_fn check,
                                    oa_lnb_lookup_action_fn action,
                                    void *ud,
                                    oa_transponder_info *out_tx);

void oa_lnb_apply_defaults_for_satellite(const oa_satellite_info *sat,
                                         const oa_transponder_info *tx_rows,
                                         size_t tx_count,
                                         oa_lnb_info *out);

/* oa_lnb_add_from_config (NovoSatelliteHelper::addLNB
 * composition @0xfe5188) is declared in lnb_db.h alongside
 * the list ops it uses. */

#endif /* OPENAURORA_LNB_INFO_H */

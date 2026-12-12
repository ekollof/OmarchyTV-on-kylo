#ifndef OPENAURORA_SATELLITE_DB_H
#define OPENAURORA_SATELLITE_DB_H

#include <stddef.h>

#include "openaurora/lnb_db.h"
#include "openaurora/satellite_info.h"
#include "openaurora/transponder_db.h"
#include "openaurora/transponder_info.h"

#ifdef __cplusplus
extern "C" {
#endif

/*
 * Read-only settingsDB SatTable adapter.
 *
 * Vendor chain: SatelliteConfiguration::readSatelliteTableFrom-
 * NVRAM -> NvramStorage::readSatelliteTableFromNVRAM @0xf5c834.
 * The table name is db_tables[26] at byte +104 ("SatTable",
 * NvramStorage ctor @0xf563d8). Rows map through
 * satellite_info_struct @0xf52970 (4 int32 columns at
 * +0x04..+0x10, one 80-byte text column) into a template
 * NovoSatelliteInfo default-constructed (-1, empty, 0, -1, -1)
 * and copied at the 0x6c stride. Unlike the LNB reader, the
 * satellite reader skips the query when the table did not exist
 * before its (mutating) sync. This companion is read-only: it
 * never syncs/creates, so a missing table/column is an error.
 * The name blob is zero-padded/truncated to 80 bytes here; the
 * vendor reuses one text buffer across rows (identical result
 * for the well-formed 80-byte blobs in the saved DB).
 */
struct oa_satellite_list {
    oa_satellite_info *rows;
    size_t count;
    size_t capacity;
    int dirty; /* vendor SatelliteConfiguration byte +0x18 */
};

/* The caller passes a zero-initialized or previously returned
 * list; existing rows are released first. On error the partial
 * list is freed and zeroed. Returns 0 or a negative errno. */
int oa_satellite_db_read_all(const char *path, struct oa_satellite_list *out,
                             char *error, size_t error_size);
void oa_satellite_db_free(struct oa_satellite_list *list);

/* Persist rows[count] to SatTable, mirroring
 * NvramStorage::writeSatelliteTableToNVRAM @0xf58df8: one
 * transaction, DELETE existing rows, sync missing columns
 * (creation only when count > 0), INSERT every row (signed
 * 32-bit words, 80-byte name blob), COMMIT; any failure rolls
 * back with the prior table intact and returns a negative
 * errno. Storage always returns 0 in the vendor (wrapper
 * dirty-clear at @0xfe9438 is dead); the dirty gate is modeled
 * by service-level flush instead. Documented deviations mirror
 * oa_lnb_db_write_all (rollback/error reporting, PRAGMA sync). */
int oa_satellite_db_write_all(const char *path,
                              const oa_satellite_info *rows, size_t count,
                              char *error, size_t error_size);

/* writeSatelliteConfigurationsToNVRAM @0xfe409c: LNB, then
 * Satellite, then Transponder dirty-gated writes in that
 * order; stops at the first failure (negative errno). The
 * LNB/satellite dirty flags stay set after a successful
 * write (their storage layers always return 0, dead clear
 * branch); the transponder flag clears on success (its
 * storage returns 1 when the DB is present). Clean lists
 * are skipped without touching the DB. */
int oa_satellite_write_configurations(const char *path,
                                      struct oa_satellite_list *sats,
                                      struct oa_lnb_list *lnbs,
                                      struct oa_transponder_list *txs,
                                      char *error, size_t error_size);

/* In-memory SatelliteConfiguration table operations
 * (maxSatellites @0xfe9164 = 100; getNextAvailableSatelliteId
 * @0xfe9de4 sorts by m_id then mexes; addSatellite @0xfe9eb8
 * forces oad/reference words to -1, assigns the mex id, caps
 * at 100 with error 2/return -1, sets dirty byte +0x18;
 * modifySatelliteWithId @0xfe9380 forces the replacement id
 * word to the target id and always sets dirty -- stock has no
 * miss guard (index -1 writes out of bounds), modeled safely
 * as error 5/no-op here; removeSatelliteWithId @0xfe97e0
 * shifts left and additionally decrements UserPreferences
 * selected-satellite slots above the removed index (16
 * slots) -- that prefs side effect is NOT modeled in this
 * pure list (remove returns the removed index so callers can
 * adjust); clearSatelliteTable @0xfe96dc empties WITHOUT
 * setting dirty, unlike the LNB clear). */
#define OA_SAT_MAX_ROWS 100

int oa_satellite_list_next_id(struct oa_satellite_list *list);
int oa_satellite_list_add(struct oa_satellite_list *list,
                          const oa_satellite_info *row);
int oa_satellite_list_modify(struct oa_satellite_list *list, int32_t id,
                             const oa_satellite_info *row);
/* Returns the removed index, or -1 on miss/invalid. */
int oa_satellite_list_remove(struct oa_satellite_list *list, int32_t id);
void oa_satellite_list_clear(struct oa_satellite_list *list);

/* NovoSatelliteHelper::modifySatelliteWithId @0xfe50cc
 * (pure validation leg): id == -1 -> helper error 5, return 0;
 * reference transponder (row word +0x10) other than -1 must
 * exist in tx_rows, else error 4, return 0; otherwise the
 * config modify runs (id forced, dirty set) and returns 1
 * with *error_word untouched. A satellite miss is modeled
 * safely as error 5/no-op (stock config modify has no miss
 * guard and would write out of bounds). */
int oa_satellite_helper_modify(struct oa_satellite_list *list, int32_t id,
                               const oa_satellite_info *row,
                               const oa_transponder_info *tx_rows,
                               size_t tx_count, int *error_word);

/* NovoSatelliteHelper transponder wrappers (@0xfe3d1c add,
 * @0xfe4ad4 modify, @0xfe4f24 remove): add/modify first require
 * the satellite (row word +4) to exist, else helper error 5
 * (add returns -1, modify 0). Remove: transponder miss ->
 * error 4/return 0; when the transponder is the satellite's
 * reference (+0x10) and force is false -> error 8/return 0;
 * otherwise satellite reference/oad words naming it are
 * cleared via config modify (dirty), the transponder is
 * removed, error untouched, return 1. *error_word is only
 * written on the failure paths above. */
#define OA_SAT_HELPER_ERR_TX_NOT_FOUND 4
#define OA_SAT_HELPER_ERR_REFUSED 8
int oa_transponder_helper_add(struct oa_transponder_list *list,
                              const oa_satellite_info *sat_rows,
                              size_t sat_count,
                              const oa_transponder_info *row,
                              int *error_word);
int oa_transponder_helper_modify(struct oa_transponder_list *list,
                                 const oa_satellite_info *sat_rows,
                                 size_t sat_count, int32_t id,
                                 const oa_transponder_info *row,
                                 int *error_word);
/* initLater fastscan block @0xfe5384 (pure leg): resolve the
 * named satellite's index, its first LNB id (-1 fallback),
 * and record the orbital pair. Returns 1 when the block ran
 * (name resolved or not -- vendor proceeds regardless),
 * *out_lnb_id set to the candidate. */
int oa_satellite_fastscan_block(oa_lnb_orbital_list *orbitals,
                                const oa_satellite_info *sat_rows,
                                size_t sat_count,
                                const oa_lnb_info *lnb_rows,
                                size_t lnb_count, const char *name,
                                int32_t *out_lnb_id);

/* init composition (@0xfe4c54 + initLater @0xfe5384 pure
 * legs): read LNB table, clear orbital pairs, then read
 * satellite/transponder/OAD tables; run each ready fastscan
 * block (fransat/tivibu/polsat/dsmart names, country/profile
 * gating precomputed by the caller into ready flags).
 * Profile/EASI setter legs and the tuner apply stay external.
 * Returns 0 or the first negative reader errno. */
typedef struct {
    int fransat_ready;
    int tivibu_ready;
    int polsat_ready;
    int dsmart_ready;
} oa_satellite_init_flags;
int oa_satellite_helper_init(const char *path,
                             struct oa_satellite_list *sats,
                             struct oa_lnb_list *lnbs,
                             struct oa_transponder_list *txs,
                             struct oa_transponder_list *oad_txs,
                             oa_lnb_orbital_list *orbitals,
                             const oa_satellite_init_flags *flags);

int oa_transponder_helper_remove(struct oa_satellite_list *sat_list,
                                 struct oa_transponder_list *tx_list,
                                 int32_t id, int force,
                                 int *error_word);

/* configureAntennaSettings fresh leg @0xfe635c (!setupCompleted
 * branch): clear orbital pairs + LNB table, then addLNB for
 * every config in order (gate failures skip silently).
 * Returns the number of configs processed. The completed-
 * setup branch (selected-slot diseqc scan) is not modeled. */
int oa_satellite_configure_fresh(struct oa_lnb_list *lnb_list,
                                 oa_lnb_orbital_list *orbitals,
                                 const oa_satellite_info *sat_rows,
                                 size_t sat_count,
                                 const oa_transponder_info *tx_rows,
                                 size_t tx_count, int32_t antenna_type,
                                 const oa_satellite_lnb_config *configs,
                                 size_t config_count);

/* configureAntennaSettings selected-rewrite tail (param_3==0
 * leg @0xfe635c): slots[i] = configs[i].w0 == satellite_count
 * ? -1 : configs[i].w0, for i < config_count. */
void oa_satellite_configure_selected_rewrite(
    int32_t *slots, const oa_satellite_lnb_config *configs,
    size_t config_count, size_t satellite_count);

/* configureAntennaSettings completed-setup branch @0xfe635c
 * (asm-reconstructed): reset LNB table from DB, then per
 * config: type 2 diseqc paths (valid cfg + invalid selected
 * -> stored setSelected; valid both but different -> prefs
 * setSelected then stored setSelected; invalid cfg ->
 * mixed-config setSelected when selected is valid and no
 * earlier slot matched its config word0), other types ->
 * stored setSelected when cfg word0 passes isSatelliteValid.
 * Prefs config = defaults with word0=selected slot and
 * word2=diseqc_version; the mixed call takes word0/word1
 * from the stored config and words2.. from prefs.
 * rewrite_selected != 0 applies the selected-rewrite tail.
 * Returns configs processed or a negative reader errno. */
int oa_satellite_configure_completed(const char *path,
                                     struct oa_satellite_list *sats,
                                     struct oa_lnb_list *lnbs,
                                     struct oa_transponder_list *txs,
                                     oa_lnb_orbital_list *orbitals,
                                     const oa_satellite_lnb_config *configs,
                                     size_t config_count,
                                     int32_t antenna_type,
                                     int32_t diseqc_version,
                                     int32_t *selected_slots,
                                     int rewrite_selected);

/* doTuneToReferenceTransponder pure leg @0xfe65f4: satellite
 * fetched BY INDEX into a default temp (id -1 on miss), first
 * LNB for that satellite id fetched over a band-1 default
 * LNB temp; the tuner call itself stays caller-side. */
void oa_satellite_resolve_tune_lnb(const oa_satellite_info *sat_rows,
                                   size_t sat_count,
                                   const oa_lnb_info *lnb_rows,
                                   size_t lnb_count, int32_t index,
                                   oa_lnb_info *out);

/* Scan statistics words at helper+0x14 (get/set @0xfe39e8/
 * @0xfe3a18: plain 8-word copy in/out). */
typedef struct {
    uint32_t w[8];
} oa_satellite_scan_statistics;
void oa_satellite_scan_statistics_set(oa_satellite_scan_statistics *dst,
                                      const oa_satellite_scan_statistics *src);
void oa_satellite_scan_statistics_get(oa_satellite_scan_statistics *dst,
                                      const oa_satellite_scan_statistics *src);

/* removeSatelliteWithId cascade @0xfe6784 (asm-verified):
 * id == -1 -> error 5. Collect LNBs for the satellite; when
 * any exist, isSatelliteInstalled @0xfe417c (satellite index
 * present in selected slots[0..count)) -> error 10 abort.
 * services_installed is the caller-supplied
 * isAnyServiceInstalledFromSatellite result for the FIRST
 * LNB (compute it via oa_app_svc_is_any_installed_from_
 * satellite in app_service_list.h; with force the caller
 * runs oa_app_svc_remove_installed_from_satellite and the
 * result is taken as removed). Force removes every
 * transponder of the satellite. Remaining transponders ->
 * error 9 (no services) or 0x11 (services); none left but
 * services flagged -> error 0x12. Success removes the first
 * LNB when flagged, removes the satellite, adjusts selected
 * slots, sets *error_word = 0. Returns 1/0. */
#define OA_SAT_HELPER_ERR_SERVICES 0x11
#define OA_SAT_HELPER_ERR_INSTALLED 0x12
#define OA_SAT_HELPER_ERR_SELECTED 10
#define OA_SAT_HELPER_ERR_TX_REMAIN 9
/* swapReferenceTransponderWithSatelliteInfo @0xfe5d74: find the
 * first transponder of sat (by id word +4) matching
 * freq/pol/sym; on match sat->reference = its id (assigned
 * before the config modify, mirroring stock) and the helper
 * modify runs. Returns helper result 1/0 (0 also when no
 * transponder matches, sat untouched then). NULL sat makes
 * the reference assignment impossible: returns 0. */
int oa_satellite_swap_reference(struct oa_satellite_list *sat_list,
                                const oa_transponder_info *tx_rows,
                                size_t tx_count, oa_satellite_info *sat,
                                int32_t frequency, int32_t polarisation,
                                int32_t symbol_rate);

/* isInValidRange @0xfe4700: satellite miss -> *error =
 * satellite-config error (5); reference transponder miss ->
 * *error = transponder-config error (4); reference band 3 ->
 * return 0 with *error untouched; new freq band 3 ->
 * *error = 0xd/0xe/0xf by reference band (sym valid) or
 * 0x10 (sym invalid), return 0; otherwise *error = sym
 * valid ? 0 : 0xc and return sym validity (symbol rate
 * must be > 999, isValidSymbolRate @0xfe3bb4). */
#define OA_SAT_RANGE_ERR_BAND_C 0xd
#define OA_SAT_RANGE_ERR_BAND_KU 0xe
#define OA_SAT_RANGE_ERR_BAND_KA 0xf
#define OA_SAT_RANGE_ERR_SYM_BAND 0x10
#define OA_SAT_RANGE_ERR_SYM 0xc
int oa_satellite_is_in_valid_range(const oa_satellite_info *sat_rows,
                                   size_t sat_count,
                                   const oa_transponder_info *tx_rows,
                                   size_t tx_count, int32_t satellite_id,
                                   int32_t frequency, int32_t symbol_rate,
                                   int *error_word);

int oa_satellite_helper_remove(struct oa_satellite_list *sat_list,
                               struct oa_lnb_list *lnb_list,
                               struct oa_transponder_list *tx_list,
                               int32_t *selected_slots, int32_t id,
                               int force, int services_installed,
                               int *error_word);

#ifdef __cplusplus
}
#endif

#endif /* OPENAURORA_SATELLITE_DB_H */

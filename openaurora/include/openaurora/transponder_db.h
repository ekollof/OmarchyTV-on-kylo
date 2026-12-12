#ifndef OPENAURORA_TRANSPONDER_DB_H
#define OPENAURORA_TRANSPONDER_DB_H

#include <stddef.h>

#include "openaurora/transponder_info.h"

#ifdef __cplusplus
extern "C" {
#endif

/*
 * Read-only settingsDB SatTxTable adapter + transactional write.
 *
 * Vendor chain: NvramStorage::readTransponderTableFromNVRAM
 * @0xf5b3e0 / writeTransponderTableToNVRAM @0xf58ef0 on
 * db_tables[27] (+108) = "SatTxTable". The read maps record
 * fields (transponder_info_struct @0xf555b0) into info words
 * per row (id->+0, satellite->+4, frequency->+8,
 * polarisation->+0xc, symbol_rate->+0x10) through a reused
 * default template; the vendor reader syncs (mutating) and
 * queries unconditionally. This companion reads read-only
 * (missing table/column is an error, never a sync), while
 * write_all mirrors the storage write: BEGIN, DELETE when
 * present, sync/create only for count>0, insert all rows,
 * COMMIT, rollback on any failure. Documented deviations
 * mirror oa_lnb_db_write_all (rollback+errno instead of
 * ignored SQL errors; PRAGMA sync instead of strstr scan).
 */
struct oa_transponder_list {
    oa_transponder_info *rows;
    size_t count;
    size_t capacity;
    int dirty; /* vendor TransponderConfiguration byte +0x20 */
};

int oa_transponder_db_read_all(const char *path,
                               struct oa_transponder_list *out,
                               char *error, size_t error_size);
void oa_transponder_db_free(struct oa_transponder_list *list);

/* Returns 0 or a negative errno; prior table intact on error. */
int oa_transponder_db_write_all(const char *path,
                                const oa_transponder_info *rows,
                                size_t count, char *error,
                                size_t error_size);

/* SatOADTxTable (db_tables[30], +120) counterparts: the vendor
 * read/write wrappers @0xfeac48/@0xfeac10 call storage directly
 * with no dirty gate; storage mirrors the SatTxTable shape. */
int oa_transponder_db_read_oad_all(const char *path,
                                   struct oa_transponder_list *out,
                                   char *error, size_t error_size);
int oa_transponder_db_write_oad_all(const char *path,
                                    const oa_transponder_info *rows,
                                    size_t count, char *error,
                                    size_t error_size);

/* In-memory TransponderConfiguration ops (addTransponder
 * @0xfeb6f0: cap 5000 with error 1/return -1, mex id into
 * word0, append, dirty; modifyTransponderWithId @0xfea9d0:
 * guarded, forces id word, dirty, error 4 on miss;
 * removeTransponderWithId @0xfeaec0: asm shows the OAD-list
 * scan is dead code (loop condition true immediately), so
 * only the main vector is erased -- at index -1 on a miss
 * (UB in stock; modeled safely as -1/no-op here, and the
 * separate OAD list ops are not modeled);
 * clearTransponderTable @0xfeac80: empties WITHOUT setting
 * dirty; getNextAvailableTransponderId @0xfeb624 sorts by
 * id then mexes). */
#define OA_TX_MAX_ROWS 5000

int oa_transponder_list_next_id(struct oa_transponder_list *list);
int oa_transponder_list_add(struct oa_transponder_list *list,
                            const oa_transponder_info *row);
int oa_transponder_list_modify(struct oa_transponder_list *list,
                               int32_t id,
                               const oa_transponder_info *row);
/* Returns the removed index, or -1 on miss/invalid. */
int oa_transponder_list_remove(struct oa_transponder_list *list,
                               int32_t id);
void oa_transponder_list_clear(struct oa_transponder_list *list);

/* OAD vector ops on a separate oa_transponder_list (the vendor
 * object holds main and OAD vectors side by side; no OAD op
 * touches the dirty byte): addOadTransponder @0xfeace8 appends
 * as-is (cap 5000, returns bool); setOADTransponder @0xfead64
 * overwrites EVERY row whose satellite word matches (else
 * adds); removeOADTransponder @0xfeaf40 is index-based and
 * bounds-checked; clearOADTransponderTable @0xfeacb4 empties.
 * Returns: add 1/0; set 1 replaced / 0 added / -1 invalid-or-
 * full; remove_at 1 erased / 0 out of range. */
int oa_transponder_oad_add(struct oa_transponder_list *list,
                           const oa_transponder_info *row);
int oa_transponder_oad_set(struct oa_transponder_list *list,
                           const oa_transponder_info *row);
int oa_transponder_oad_remove_at(struct oa_transponder_list *list,
                                 int32_t index);
void oa_transponder_oad_clear(struct oa_transponder_list *list);

#ifdef __cplusplus
}
#endif

#endif /* OPENAURORA_TRANSPONDER_DB_H */

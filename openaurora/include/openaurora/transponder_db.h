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

#ifdef __cplusplus
}
#endif

#endif /* OPENAURORA_TRANSPONDER_DB_H */

#ifndef OPENAURORA_LNB_DB_H
#define OPENAURORA_LNB_DB_H

#include <stddef.h>

#include "openaurora/lnb_info.h"

#ifdef __cplusplus
extern "C" {
#endif

/*
 * Read-only settingsDB LNBTable adapter.
 *
 * Vendor chain (aurora MD5 64c252340d3af6c5d66072611b7bad7a):
 * NovoSatelliteHelper::getLNBWithId (vt+0xa4) ->
 * ApplicationLNBConfiguration::getLNBWithId @0x1080170 ->
 * NvramStorage::readLNBTableFromNVRAM @0xf5b1a4. The table name is
 * db_tables[25] at byte +100, assigned "LNBTable" by the
 * NvramStorage ctor @0xf563d8 (literal @0xf565bc). Rows are mapped
 * by lnb_info_struct @0xf525b4 (oa_lnb_column_* in lnb_info.h) and
 * copied through SequentialQuery::getNextRow @0xbd2f2c, which
 * stores sqlite3_column_int for every mapped word into one
 * NovoLNBInfo template default-constructed with band type 1.
 *
 * This companion is deliberately read-only: the vendor reader also
 * calls syncMixTypeTable inside a transaction, which can create
 * the table or add columns. We never mutate schema or data here,
 * so a missing table/column is an error, not a silent repair. The
 * query names all 23 mapped columns and orders by rowid for a
 * deterministic saved-row order; the vendor SELECT builder adds
 * no ORDER BY. Word 0 is outside the mapping and stays zero in
 * this model.
 */
struct oa_lnb_list {
    oa_lnb_info *rows;
    size_t count;
    size_t capacity;
};

/* The caller passes a zero-initialized or previously returned list;
 * existing rows are released first. On error the partial list is
 * freed and zeroed, and `error` (when supplied) describes the
 * failure. Returns 0 or a negative errno. */
int oa_lnb_db_read_all(const char *path, struct oa_lnb_list *out,
                       char *error, size_t error_size);
void oa_lnb_db_free(struct oa_lnb_list *list);

#ifdef __cplusplus
}
#endif

#endif /* OPENAURORA_LNB_DB_H */

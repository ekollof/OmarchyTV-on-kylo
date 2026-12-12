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
    int dirty; /* vendor ApplicationLNBConfiguration byte +0x14 */
};

/* The caller passes a zero-initialized or previously returned list;
 * existing rows are released first. On error the partial list is
 * freed and zeroed, and `error` (when supplied) describes the
 * failure. Returns 0 or a negative errno. */
int oa_lnb_db_read_all(const char *path, struct oa_lnb_list *out,
                       char *error, size_t error_size);
void oa_lnb_db_free(struct oa_lnb_list *list);

/* Persist rows[count] to LNBTable, mirroring
 * NvramStorage::writeLNBTableToNVRAM @0xf58d1c: inside one
 * transaction, clear the existing table (DELETE FROM, the
 * clearTable SQL), sync any missing mapped columns (only when
 * count > 0; a missing table is created in that case, never for
 * an empty write), INSERT every row with signed 32-bit values
 * (%d formatting in insertIntoMixTypeTable @0xbd1f14), COMMIT.
 * Any failure rolls back, leaving the prior table untouched.
 * Opens read-write without CREATE (missing DB file is an error)
 * and always writes; the dirty-byte gate lives in the vendor
 * ApplicationLNBConfiguration wrapper @0x1080220, whose
 * dirty-clear branch is dead against the storage layer's
 * always-0 return (asm-verified) and is not modeled here.
 * Returns 0 or a negative errno. */
int oa_lnb_db_write_all(const char *path, const oa_lnb_info *rows,
                        size_t count, char *error, size_t error_size);

/* In-memory ApplicationLNBConfiguration table operations
 * (maxLNBs @0x1080034 = 20; getNextAvailableLNBId @0x1080c48
 * sorts by signed m_id via LNBInfoComparer::less @0x107febc then
 * returns the mex; addLNB @0x1080d10 asm-verified assigns that
 * id into the copy's +0x24 word, appends, sets dirty, returns
 * the id (-1/error 3 when full); modifyLNBWithId @0x1080314
 * replaces the whole row only when it differs (dirty then);
 * removeLNBWithId @0x10806b4 asm-verified ignores its bool
 * argument, shifts left, returns 1/0; clearLNBTable @0x108071c
 * empties and sets dirty; getLNBAtIndex @0x10800a4 reports
 * error 7 out of range). These operate only on the held list;
 * persistence (writeLNBTable/reset reload) is separate. */
#define OA_LNB_MAX_ROWS 20
#define OA_LNB_ERR_FULL 3
#define OA_LNB_ERR_BAD_INDEX 7

/* Sorts rows by signed m_id (vendor side effect) and returns
 * the mex (>=0), or -1 for a null list. */
int oa_lnb_list_next_id(struct oa_lnb_list *list);
/* Assigns the mex id into a copy of *row, appends it, sets
 * dirty, and returns the id; -1 on null args, full, or OOM. */
int oa_lnb_list_add(struct oa_lnb_list *list, const oa_lnb_info *row);
/* Replaces the row with slot id wholesale when it differs
 * (dirty only then). Returns OA_LNB_ERR_OK (0) or
 * OA_LNB_ERR_NOT_FOUND (6, also for null args). */
int oa_lnb_list_modify(struct oa_lnb_list *list, int32_t id,
                       const oa_lnb_info *row);
/* Removes slot id (shift left, dirty). Returns 1 hit, 0 miss. */
int oa_lnb_list_remove(struct oa_lnb_list *list, int32_t id);
/* Empties the list and sets dirty (even when already empty). */
void oa_lnb_list_clear(struct oa_lnb_list *list);

/* addLNB(AntennaType, config, &out) composition @0xfe5188
 * (asm-verified): gate isSatelliteValid(config word0);
 * satellite fetched BY INDEX word0 (temp defaults on miss);
 * band from its reference transponder frequency; LNB word
 * +0x3c = satellite m_id (temp -1 on miss); antenna branch
 * copies (type 2 diseqc: config w1/w2 -> LNB +0x14/+0x18;
 * type 1 unicable: config w9->+0x28, w3->+0x40, w4->+0x58,
 * w5->+0x5c, w6->+0x44, w7->+0x48, w8->+0x10, w10->+0x54);
 * list add assigns the mex id to *out_id; then the orbital
 * set-from-index runs when an orbital list is given.
 * Returns 1 on the add path (*out_id may be -1 when full),
 * 0 when the gate fails or arguments are null. */
int oa_lnb_add_from_config(struct oa_lnb_list *lnb_list,
                           oa_lnb_orbital_list *orbital_list,
                           const oa_satellite_info *sat_rows,
                           size_t sat_count,
                           const oa_transponder_info *tx_rows,
                           size_t tx_count, int32_t antenna_type,
                           const oa_satellite_lnb_config *config,
                           int32_t *out_id);

/* setSelectedSatelliteLNBId @0xfe61ac: fetch the satellite by
 * config word0 INDEX (temp defaults on miss, no gate here);
 * collect its LNBs -- none: delegate to add_from_config;
 * else modify the FIRST such LNB in place with the same
 * antenna-branch copies, *out_id = its id, then the orbital
 * set-from-index. Returns 1 on either path, 0 on nulls
 * (*out_id untouched then). */
int oa_lnb_set_selected_from_config(struct oa_lnb_list *lnb_list,
                                    oa_lnb_orbital_list *orbital_list,
                                    const oa_satellite_info *sat_rows,
                                    size_t sat_count,
                                    const oa_transponder_info *tx_rows,
                                    size_t tx_count, int32_t antenna_type,
                                    const oa_satellite_lnb_config *config,
                                    int32_t *out_id);
/* Copies rows[index]. Returns OA_LNB_ERR_OK (0) or
 * OA_LNB_ERR_BAD_INDEX (7, *out untouched; also for nulls). */
int oa_lnb_list_get_at_index(const struct oa_lnb_list *list,
                             int32_t index, oa_lnb_info *out);

#ifdef __cplusplus
}
#endif

#endif /* OPENAURORA_LNB_DB_H */

/* Read-only SatTable adapter; see satellite_db.h. */
#include "openaurora/satellite_db.h"

#include <errno.h>
#include <stdint.h>
#include <sqlite3.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static const char query_text[] =
    "SELECT m_id,m_oad_transponder_id,m_orbital_position,"
    "m_reference_transponder_id,m_name_serialized "
    "FROM SatTable ORDER BY rowid";

static void set_error(char *error, size_t cap, const char *text)
{
    if (error && cap)
        snprintf(error, cap, "%s", text ? text : "");
}

static int sql_error(int rc)
{
    if (rc == SQLITE_BUSY || rc == SQLITE_LOCKED)
        return -EBUSY;
    if (rc == SQLITE_NOMEM)
        return -ENOMEM;
    return -EIO;
}

static int append_row(struct oa_satellite_list *list,
                      const oa_satellite_info *row)
{
    if (list->count == list->capacity) {
        size_t capacity = list->capacity ? list->capacity * 2 : 16;
        oa_satellite_info *rows;
        if (capacity < list->capacity ||
            capacity > SIZE_MAX / sizeof *list->rows)
            return -EOVERFLOW;
        rows = realloc(list->rows, capacity * sizeof *rows);
        if (!rows)
            return -ENOMEM;
        list->rows = rows;
        list->capacity = capacity;
    }
    list->rows[list->count++] = *row;
    return 0;
}

int oa_satellite_db_read_all(const char *path,
                             struct oa_satellite_list *out,
                             char *error, size_t error_size)
{
    sqlite3 *db = NULL;
    sqlite3_stmt *st = NULL;
    oa_satellite_info current;
    int result = -EIO;
    int rc;

    if (!path || !out)
        return -EINVAL;
    oa_satellite_db_free(out);
    set_error(error, error_size, "");

    rc = sqlite3_open_v2(path, &db, SQLITE_OPEN_READONLY, NULL);
    if (rc != SQLITE_OK) {
        set_error(error, error_size, db ? sqlite3_errmsg(db) : "open failed");
        result = sql_error(rc);
        goto done;
    }
    sqlite3_busy_timeout(db, 1000);

    rc = sqlite3_prepare_v2(db, query_text, -1, &st, NULL);
    if (rc != SQLITE_OK) {
        set_error(error, error_size, sqlite3_errmsg(db));
        result = sql_error(rc);
        goto done;
    }

    oa_satellite_apply_defaults(&current);
    for (;;) {
        int col;
        const unsigned char *blob;
        int bytes;
        rc = sqlite3_step(st);
        if (rc == SQLITE_DONE)
            break;
        if (rc != SQLITE_ROW) {
            set_error(error, error_size, sqlite3_errmsg(db));
            result = sql_error(rc);
            goto done;
        }
        for (col = 0; col < OA_SAT_COLUMNS; col++) {
            int offset = oa_satellite_column_offset(col);
            ((uint32_t *)&current)[offset / 4] =
                (uint32_t)sqlite3_column_int64(st, col);
        }
        memset(current.name, 0, sizeof current.name);
        blob = sqlite3_column_blob(st, OA_SAT_COLUMNS);
        bytes = sqlite3_column_bytes(st, OA_SAT_COLUMNS);
        if (blob && bytes > 0) {
            size_t n = (size_t)bytes < sizeof current.name
                           ? (size_t)bytes
                           : sizeof current.name;
            memcpy(current.name, blob, n);
        }
        rc = append_row(out, &current);
        if (rc) {
            set_error(error, error_size, "out of memory");
            result = rc;
            goto done;
        }
    }
    result = 0;

done:
    if (st) {
        rc = sqlite3_finalize(st);
        if (!result && rc != SQLITE_OK) {
            set_error(error, error_size, db ? sqlite3_errmsg(db) : "");
            result = sql_error(rc);
        }
    }
    if (db) {
        rc = sqlite3_close(db);
        if (!result && rc != SQLITE_OK && rc != SQLITE_BUSY) {
            set_error(error, error_size, "close failed");
            result = sql_error(rc);
        }
    }
    if (result)
        oa_satellite_db_free(out);
    return result;
}

static int db_exec(sqlite3 *db, const char *sql, char *error,
                   size_t error_size)
{
    int rc = sqlite3_exec(db, sql, NULL, NULL, NULL);
    if (rc != SQLITE_OK)
        set_error(error, error_size, sqlite3_errmsg(db));
    return rc == SQLITE_OK ? 0 : sql_error(rc);
}

static int sat_table_exists(sqlite3 *db, int *exists)
{
    sqlite3_stmt *st = NULL;
    int rc = sqlite3_prepare_v2(db,
        "SELECT 1 FROM sqlite_master WHERE type='table' AND name='SatTable';",
        -1, &st, NULL);
    if (rc != SQLITE_OK) {
        if (st)
            sqlite3_finalize(st);
        return sql_error(rc);
    }
    rc = sqlite3_step(st);
    *exists = rc == SQLITE_ROW;
    sqlite3_finalize(st);
    return *exists || rc == SQLITE_DONE ? 0 : sql_error(rc);
}

static int sync_sat_columns(sqlite3 *db, char *error, size_t error_size)
{
    int have_scalar[OA_SAT_COLUMNS];
    int have_name = 0;
    sqlite3_stmt *st = NULL;
    int rc, col, result = 0;

    memset(have_scalar, 0, sizeof have_scalar);
    rc = sqlite3_prepare_v2(db, "PRAGMA table_info(SatTable);", -1, &st,
                            NULL);
    if (rc != SQLITE_OK)
        return sql_error(rc);
    while ((rc = sqlite3_step(st)) == SQLITE_ROW) {
        const unsigned char *name = sqlite3_column_text(st, 1);
        if (!name)
            continue;
        for (col = 0; col < OA_SAT_COLUMNS; col++) {
            if (!strcmp((const char *)name, oa_satellite_column_name(col)))
                have_scalar[col] = 1;
        }
        if (!strcmp((const char *)name, OA_SAT_NAME_COLUMN))
            have_name = 1;
    }
    if (rc != SQLITE_DONE)
        result = sql_error(rc);
    sqlite3_finalize(st);
    if (result)
        return result;
    for (col = 0; col < OA_SAT_COLUMNS && !result; col++) {
        if (!have_scalar[col]) {
            char sql[128];
            snprintf(sql, sizeof sql,
                     "ALTER TABLE SatTable ADD COLUMN %s integer;",
                     oa_satellite_column_name(col));
            result = db_exec(db, sql, error, error_size);
        }
    }
    if (!result && !have_name)
        result = db_exec(db,
            "ALTER TABLE SatTable ADD COLUMN m_name_serialized blob;",
            error, error_size);
    return result;
}

static int create_sat_table(sqlite3 *db, char *error, size_t error_size)
{
    return db_exec(db,
        "CREATE TABLE SatTable(m_id integer,"
        "m_oad_transponder_id integer,m_orbital_position integer,"
        "m_reference_transponder_id integer,m_name_serialized blob);",
        error, error_size);
}

static int insert_sat_rows(sqlite3 *db, const oa_satellite_info *rows,
                           size_t count, char *error, size_t error_size)
{
    static const char sql[] =
        "INSERT INTO SatTable(m_id,m_oad_transponder_id,"
        "m_orbital_position,m_reference_transponder_id,"
        "m_name_serialized) VALUES(?,?,?,?,?);";
    sqlite3_stmt *st = NULL;
    size_t i;
    int col, rc;

    rc = sqlite3_prepare_v2(db, sql, -1, &st, NULL);
    if (rc != SQLITE_OK) {
        set_error(error, error_size, sqlite3_errmsg(db));
        return sql_error(rc);
    }
    for (i = 0; i < count; i++) {
        for (col = 0; col < OA_SAT_COLUMNS; col++) {
            int offset = oa_satellite_column_offset(col);
            sqlite3_bind_int64(st, col + 1,
                               (int64_t)(int32_t)oa_satellite_word(
                                   &rows[i], (unsigned)offset));
        }
        sqlite3_bind_blob(st, OA_SAT_COLUMNS + 1, rows[i].name,
                          OA_SAT_NAME_SIZE, SQLITE_TRANSIENT);
        rc = sqlite3_step(st);
        if (rc != SQLITE_DONE) {
            set_error(error, error_size, sqlite3_errmsg(db));
            sqlite3_finalize(st);
            return sql_error(rc);
        }
        sqlite3_reset(st);
        sqlite3_clear_bindings(st);
    }
    rc = sqlite3_finalize(st);
    return rc == SQLITE_OK ? 0 : sql_error(rc);
}

int oa_satellite_db_write_all(const char *path,
                              const oa_satellite_info *rows, size_t count,
                              char *error, size_t error_size)
{
    sqlite3 *db = NULL;
    int exists = 0;
    int result = -EIO;
    int rc;

    if (!path || (count && !rows))
        return -EINVAL;
    set_error(error, error_size, "");

    rc = sqlite3_open_v2(path, &db, SQLITE_OPEN_READWRITE, NULL);
    if (rc != SQLITE_OK) {
        set_error(error, error_size, db ? sqlite3_errmsg(db) : "open failed");
        result = sql_error(rc);
        goto done;
    }
    sqlite3_busy_timeout(db, 1000);

    result = db_exec(db, "BEGIN IMMEDIATE;", error, error_size);
    if (result)
        goto done;
    result = sat_table_exists(db, &exists);
    if (!result && exists)
        result = db_exec(db, "DELETE FROM SatTable;", error, error_size);
    if (!result && count > 0) {
        if (!exists)
            result = create_sat_table(db, error, error_size);
        else
            result = sync_sat_columns(db, error, error_size);
        if (!result)
            result = insert_sat_rows(db, rows, count, error, error_size);
    }
    if (!result)
        result = db_exec(db, "COMMIT;", error, error_size);
    if (result)
        (void)db_exec(db, "ROLLBACK;", error, error_size);

done:
    if (db && sqlite3_close(db) != SQLITE_OK && !result)
        result = -EIO;
    return result;
}

void oa_satellite_db_free(struct oa_satellite_list *list)
{
    if (!list)
        return;
    free(list->rows);
    memset(list, 0, sizeof *list);
}

static int sat_id_compare(const void *a, const void *b)
{
    int32_t x = (int32_t)((const oa_satellite_info *)a)->w[OA_SAT_OFF_ID / 4];
    int32_t y = (int32_t)((const oa_satellite_info *)b)->w[OA_SAT_OFF_ID / 4];
    return (x > y) - (x < y);
}

int oa_satellite_list_next_id(struct oa_satellite_list *list)
{
    size_t i;
    if (!list || (!list->rows && list->count))
        return -1;
    if (list->count > 1)
        qsort(list->rows, list->count, sizeof *list->rows, sat_id_compare);
    for (i = 0; i < list->count; i++) {
        if ((int32_t)list->rows[i].w[OA_SAT_OFF_ID / 4] != (int32_t)i)
            break;
    }
    return (int)i;
}

int oa_satellite_list_add(struct oa_satellite_list *list,
                          const oa_satellite_info *row)
{
    oa_satellite_info copy;
    int id;
    if (!list || !row)
        return -1;
    if (list->count >= OA_SAT_MAX_ROWS)
        return -1;
    id = oa_satellite_list_next_id(list);
    if (id < 0)
        return -1;
    copy = *row;
    copy.w[OA_SAT_OFF_OAD / 4] = 0xffffffffu;
    copy.w[OA_SAT_OFF_REFERENCE / 4] = 0xffffffffu;
    copy.w[OA_SAT_OFF_ID / 4] = (uint32_t)id;
    if (append_row(list, &copy) != 0)
        return -1;
    list->dirty = 1;
    return id;
}

int oa_satellite_list_modify(struct oa_satellite_list *list, int32_t id,
                             const oa_satellite_info *row)
{
    ssize_t index;
    if (!list || !row)
        return OA_SAT_ERR_NOT_FOUND;
    index = oa_satellite_find_index(list->rows, list->count, id);
    if (index < 0)
        return OA_SAT_ERR_NOT_FOUND; /* safe deviation: stock writes OOB */
    list->rows[index] = *row;
    list->rows[index].w[OA_SAT_OFF_ID / 4] = (uint32_t)id;
    list->dirty = 1;
    return OA_SAT_ERR_OK;
}

int oa_satellite_list_remove(struct oa_satellite_list *list, int32_t id)
{
    ssize_t index;
    if (!list)
        return -1;
    index = oa_satellite_find_index(list->rows, list->count, id);
    if (index < 0)
        return -1; /* safe deviation: stock has no miss guard */
    if ((size_t)index + 1 < list->count) {
        memmove(&list->rows[index], &list->rows[index + 1],
                (list->count - (size_t)index - 1) * sizeof *list->rows);
    }
    list->count--;
    list->dirty = 1;
    return (int)index;
}

void oa_satellite_list_clear(struct oa_satellite_list *list)
{
    if (!list)
        return;
    list->count = 0; /* vendor clear does not set dirty */
}

int oa_satellite_write_configurations(const char *path,
                                      struct oa_satellite_list *sats,
                                      struct oa_lnb_list *lnbs,
                                      struct oa_transponder_list *txs,
                                      char *error, size_t error_size)
{
    int rc;
    if (!path || !sats || !lnbs || !txs)
        return -EINVAL;
    if (lnbs->dirty) {
        rc = oa_lnb_db_write_all(path, lnbs->rows, lnbs->count, error,
                                 error_size);
        if (rc)
            return rc;
        /* dirty stays set: vendor storage always returns 0 */
    }
    if (sats->dirty) {
        rc = oa_satellite_db_write_all(path, sats->rows, sats->count, error,
                                       error_size);
        if (rc)
            return rc;
        /* dirty stays set: same dead clear branch */
    }
    if (txs->dirty) {
        rc = oa_transponder_db_write_all(path, txs->rows, txs->count, error,
                                         error_size);
        if (rc)
            return rc;
        txs->dirty = 0; /* storage returns 1 on DB-present success */
    }
    return 0;
}

int oa_satellite_helper_modify(struct oa_satellite_list *list, int32_t id,
                               const oa_satellite_info *row,
                               const oa_transponder_info *tx_rows,
                               size_t tx_count, int *error_word)
{
    int32_t reference;
    if (!list || !row) {
        if (error_word)
            *error_word = OA_SAT_ERR_NOT_FOUND;
        return 0;
    }
    if (id == -1) {
        if (error_word)
            *error_word = OA_SAT_ERR_NOT_FOUND;
        return 0;
    }
    reference = (int32_t)row->w[OA_SAT_OFF_REFERENCE / 4];
    if (reference != -1 &&
        oa_transponder_find_index(tx_rows, tx_count, reference) < 0) {
        if (error_word)
            *error_word = OA_TX_ERR_NOT_FOUND;
        return 0;
    }
    if (oa_satellite_list_modify(list, id, row) != OA_SAT_ERR_OK) {
        if (error_word)
            *error_word = OA_SAT_ERR_NOT_FOUND;
        return 0;
    }
    return 1;
}

int oa_transponder_helper_add(struct oa_transponder_list *list,
                              const oa_satellite_info *sat_rows,
                              size_t sat_count,
                              const oa_transponder_info *row,
                              int *error_word)
{
    if (!list || !row) {
        if (error_word)
            *error_word = OA_SAT_ERR_NOT_FOUND;
        return -1;
    }
    if (oa_satellite_find_index(sat_rows, sat_count,
                                (int32_t)row->w[OA_TX_OFF_SATELLITE_ID / 4]) < 0) {
        if (error_word)
            *error_word = OA_SAT_ERR_NOT_FOUND;
        return -1;
    }
    return oa_transponder_list_add(list, row);
}

int oa_transponder_helper_modify(struct oa_transponder_list *list,
                                 const oa_satellite_info *sat_rows,
                                 size_t sat_count, int32_t id,
                                 const oa_transponder_info *row,
                                 int *error_word)
{
    if (!list || !row) {
        if (error_word)
            *error_word = OA_SAT_ERR_NOT_FOUND;
        return 0;
    }
    if (oa_satellite_find_index(sat_rows, sat_count,
                                (int32_t)row->w[OA_TX_OFF_SATELLITE_ID / 4]) < 0) {
        if (error_word)
            *error_word = OA_SAT_ERR_NOT_FOUND;
        return 0;
    }
    return oa_transponder_list_modify(list, id, row) == OA_TX_ERR_OK;
}

int oa_transponder_helper_remove(struct oa_satellite_list *sat_list,
                                 struct oa_transponder_list *tx_list,
                                 int32_t id, int force,
                                 int *error_word)
{
    oa_satellite_info sat;
    oa_transponder_info tx;
    int32_t satellite_id;
    int is_reference = 0;

    if (!tx_list) {
        if (error_word)
            *error_word = OA_SAT_HELPER_ERR_TX_NOT_FOUND;
        return 0;
    }
    if (oa_transponder_find_index(tx_list->rows, tx_list->count, id) < 0) {
        if (error_word)
            *error_word = OA_SAT_HELPER_ERR_TX_NOT_FOUND;
        return 0;
    }
    (void)oa_transponder_get_with_id(tx_list->rows, tx_list->count, id, &tx);
    satellite_id = (int32_t)tx.w[OA_TX_OFF_SATELLITE_ID / 4];
    if (sat_list &&
        oa_satellite_get_with_id(sat_list->rows, sat_list->count,
                                 satellite_id, &sat) == OA_SAT_ERR_OK) {
        if ((int32_t)sat.w[OA_SAT_OFF_REFERENCE / 4] == id)
            is_reference = 1;
        if (is_reference && !force) {
            if (error_word)
                *error_word = OA_SAT_HELPER_ERR_REFUSED;
            return 0;
        }
        if (is_reference) {
            sat.w[OA_SAT_OFF_REFERENCE / 4] = 0xffffffffu;
            (void)oa_satellite_list_modify(sat_list, satellite_id, &sat);
        }
        if ((int32_t)sat.w[OA_SAT_OFF_OAD / 4] == id) {
            sat.w[OA_SAT_OFF_OAD / 4] = 0xffffffffu;
            (void)oa_satellite_list_modify(sat_list, satellite_id, &sat);
        }
    }
    (void)oa_transponder_list_remove(tx_list, id);
    return 1;
}

int oa_satellite_swap_reference(struct oa_satellite_list *sat_list,
                                const oa_transponder_info *tx_rows,
                                size_t tx_count, oa_satellite_info *sat,
                                int32_t frequency, int32_t polarisation,
                                int32_t symbol_rate)
{
    size_t indexes[OA_TX_MAX_ROWS];
    size_t total, i;
    int32_t satellite_id;
    oa_satellite_info copy;

    if (!sat_list || !sat || !tx_rows)
        return 0;
    satellite_id = (int32_t)sat->w[OA_SAT_OFF_ID / 4];
    total = oa_transponder_collect_with_satellite_id(tx_rows, tx_count,
                                                     satellite_id, indexes,
                                                     OA_TX_MAX_ROWS);
    for (i = 0; i < total; i++) {
        const oa_transponder_info *tx = &tx_rows[indexes[i]];
        if ((int32_t)tx->w[OA_TX_OFF_FREQUENCY / 4] == frequency &&
            (int32_t)tx->w[OA_TX_OFF_POLARISATION / 4] == polarisation &&
            (int32_t)tx->w[OA_TX_OFF_SYMBOL_RATE / 4] == symbol_rate) {
            sat->w[OA_SAT_OFF_REFERENCE / 4] = tx->w[OA_TX_OFF_ID / 4];
            copy = *sat;
            return oa_satellite_helper_modify(sat_list, satellite_id, &copy,
                                              tx_rows, tx_count, NULL);
        }
    }
    return 0;
}

int oa_satellite_is_in_valid_range(const oa_satellite_info *sat_rows,
                                   size_t sat_count,
                                   const oa_transponder_info *tx_rows,
                                   size_t tx_count, int32_t satellite_id,
                                   int32_t frequency, int32_t symbol_rate,
                                   int *error_word)
{
    oa_satellite_info sat;
    oa_transponder_info tx;
    int32_t reference;
    int band_ref, band_new, sym_valid;

    if (!sat_rows ||
        oa_satellite_get_with_id(sat_rows, sat_count, satellite_id,
                                 &sat) != OA_SAT_ERR_OK) {
        if (error_word)
            *error_word = OA_SAT_ERR_NOT_FOUND;
        return 0;
    }
    reference = (int32_t)sat.w[OA_SAT_OFF_REFERENCE / 4];
    if (oa_transponder_get_with_id(tx_rows, tx_count, reference, &tx) !=
        OA_TX_ERR_OK) {
        if (error_word)
            *error_word = OA_TX_ERR_NOT_FOUND;
        return 0;
    }
    band_ref = oa_lnb_band_for_frequency(
        (int32_t)tx.w[OA_TX_OFF_FREQUENCY / 4]);
    if (band_ref == 3)
        return 0; /* error word untouched */
    band_new = oa_lnb_band_for_frequency(frequency);
    sym_valid = symbol_rate > 999;
    if (band_new == 3) {
        if (error_word) {
            if (!sym_valid)
                *error_word = OA_SAT_RANGE_ERR_SYM_BAND;
            else if (band_ref == 0)
                *error_word = OA_SAT_RANGE_ERR_BAND_C;
            else if (band_ref == 1)
                *error_word = OA_SAT_RANGE_ERR_BAND_KU;
            else
                *error_word = OA_SAT_RANGE_ERR_BAND_KA;
        }
        return 0;
    }
    if (error_word)
        *error_word = sym_valid ? 0 : OA_SAT_RANGE_ERR_SYM;
    return sym_valid;
}

int oa_satellite_fastscan_block(oa_lnb_orbital_list *orbitals,
                                const oa_satellite_info *sat_rows,
                                size_t sat_count,
                                const oa_lnb_info *lnb_rows,
                                size_t lnb_count, const char *name,
                                int32_t *out_lnb_id)
{
    ssize_t index;
    int32_t satellite_id = -1;
    int32_t orbital = 0;
    int32_t lnb_id = -1;
    size_t indexes[1];

    if (!orbitals || !name || !out_lnb_id)
        return 0;
    index = oa_satellite_index_for_name(sat_rows, sat_count, name);
    if (index >= 0) {
        satellite_id = (int32_t)sat_rows[index].w[OA_SAT_OFF_ID / 4];
        orbital = (int32_t)sat_rows[index].w[OA_SAT_OFF_ORBITAL / 4];
    }
    if (oa_lnb_collect_with_satellite_id(lnb_rows, lnb_count, satellite_id,
                                         indexes, 1) > 0)
        lnb_id = (int32_t)lnb_rows[indexes[0]].w[0x24 / 4];
    *out_lnb_id = lnb_id;
    (void)oa_lnb_orbital_add(orbitals, lnb_id, orbital);
    return 1;
}

int oa_satellite_helper_init(const char *path,
                             struct oa_satellite_list *sats,
                             struct oa_lnb_list *lnbs,
                             struct oa_transponder_list *txs,
                             struct oa_transponder_list *oad_txs,
                             oa_lnb_orbital_list *orbitals,
                             const oa_satellite_init_flags *flags)
{
    int32_t lnb_id;
    int rc;

    if (!path || !sats || !lnbs || !txs || !oad_txs || !orbitals)
        return -EINVAL;
    rc = oa_lnb_db_read_all(path, lnbs, NULL, 0);
    if (rc)
        return rc;
    oa_lnb_orbital_clear(orbitals);
    rc = oa_satellite_db_read_all(path, sats, NULL, 0);
    if (rc)
        return rc;
    rc = oa_transponder_db_read_all(path, txs, NULL, 0);
    if (rc)
        return rc;
    rc = oa_transponder_db_read_oad_all(path, oad_txs, NULL, 0);
    if (rc)
        return rc;
    if (flags) {
        if (flags->fransat_ready)
            (void)oa_satellite_fastscan_block(
                orbitals, sats->rows, sats->count, lnbs->rows, lnbs->count,
                "Eutelsat 5 West A (5.0W) - Ku", &lnb_id);
        if (flags->tivibu_ready)
            (void)oa_satellite_fastscan_block(
                orbitals, sats->rows, sats->count, lnbs->rows, lnbs->count,
                "Turksat (42.0E)", &lnb_id);
        if (flags->polsat_ready)
            (void)oa_satellite_fastscan_block(
                orbitals, sats->rows, sats->count, lnbs->rows, lnbs->count,
                "Hotbird (13.0E)", &lnb_id);
        if (flags->dsmart_ready)
            (void)oa_satellite_fastscan_block(
                orbitals, sats->rows, sats->count, lnbs->rows, lnbs->count,
                "Turksat (42.0E)", &lnb_id);
    }
    return 0;
}

int oa_satellite_configure_fresh(struct oa_lnb_list *lnb_list,
                                 oa_lnb_orbital_list *orbitals,
                                 const oa_satellite_info *sat_rows,
                                 size_t sat_count,
                                 const oa_transponder_info *tx_rows,
                                 size_t tx_count, int32_t antenna_type,
                                 const oa_satellite_lnb_config *configs,
                                 size_t config_count)
{
    size_t i;
    int processed = 0;
    if (!lnb_list || !orbitals || (config_count && !configs))
        return 0;
    oa_lnb_orbital_clear(orbitals);
    oa_lnb_list_clear(lnb_list);
    for (i = 0; i < config_count; i++) {
        int32_t assigned = -1;
        (void)oa_lnb_add_from_config(lnb_list, orbitals, sat_rows, sat_count,
                                     tx_rows, tx_count, antenna_type,
                                     &configs[i], &assigned);
        processed++;
    }
    return processed;
}

void oa_satellite_configure_selected_rewrite(
    int32_t *slots, const oa_satellite_lnb_config *configs,
    size_t config_count, size_t satellite_count)
{
    size_t i;
    if (!slots || !configs)
        return;
    for (i = 0; i < config_count && i < OA_SAT_SELECTED_SLOTS; i++) {
        slots[i] = configs[i].w[0] == (uint32_t)satellite_count
                       ? -1
                       : (int32_t)configs[i].w[0];
    }
}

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
                                     int rewrite_selected)
{
    size_t i, j;
    int32_t assigned = -1;
    int rc;

    if (!path || !sats || !lnbs || !txs || !orbitals ||
        (config_count && !configs) || (config_count && !selected_slots))
        return -EINVAL;
    rc = oa_lnb_db_read_all(path, lnbs, NULL, 0);
    if (rc)
        return rc;
    for (i = 0; i < config_count; i++) {
        const oa_satellite_lnb_config *cfg = &configs[i];
        int32_t cfg_id = (int32_t)cfg->w[0];
        if (antenna_type == 2) {
            if (oa_lnb_orbital_is_valid_index(cfg_id, sats->count)) {
                if (!oa_lnb_orbital_is_valid_index(selected_slots[i],
                                                   sats->count)) {
                    (void)oa_lnb_set_selected_from_config(
                        lnbs, orbitals, sats->rows, sats->count, txs->rows,
                        txs->count, 2, cfg, &assigned);
                } else if (selected_slots[i] != cfg_id) {
                    oa_satellite_lnb_config prefs;
                    oa_satellite_lnb_config_apply_defaults(&prefs);
                    prefs.w[0] = (uint32_t)selected_slots[i];
                    prefs.w[2] = (uint32_t)diseqc_version;
                    (void)oa_lnb_set_selected_from_config(
                        lnbs, orbitals, sats->rows, sats->count, txs->rows,
                        txs->count, 2, &prefs, &assigned);
                    (void)oa_lnb_set_selected_from_config(
                        lnbs, orbitals, sats->rows, sats->count, txs->rows,
                        txs->count, 2, cfg, &assigned);
                } else {
                    (void)oa_lnb_set_selected_from_config(
                        lnbs, orbitals, sats->rows, sats->count, txs->rows,
                        txs->count, 2, cfg, &assigned);
                }
            } else {
                int matched = 0;
                for (j = 0; j < i; j++) {
                    if (selected_slots[j] == (int32_t)configs[j].w[0])
                        matched = 1;
                }
                if (oa_lnb_orbital_is_valid_index(selected_slots[i],
                                                  sats->count) &&
                    !matched) {
                    oa_satellite_lnb_config mixed = *cfg;
                    mixed.w[2] = (uint32_t)diseqc_version;
                    for (j = 3; j < 11; j++)
                        mixed.w[j] = j == 9 ? 1u : 0u;
                    (void)oa_lnb_set_selected_from_config(
                        lnbs, orbitals, sats->rows, sats->count, txs->rows,
                        txs->count, 2, &mixed, &assigned);
                }
            }
        } else if (oa_lnb_orbital_is_valid_index(cfg_id, sats->count)) {
            (void)oa_lnb_set_selected_from_config(
                lnbs, orbitals, sats->rows, sats->count, txs->rows,
                txs->count, antenna_type, cfg, &assigned);
        }
    }
    if (rewrite_selected)
        oa_satellite_configure_selected_rewrite(selected_slots, configs,
                                                config_count, sats->count);
    return (int)config_count;
}

void oa_satellite_resolve_tune_lnb(const oa_satellite_info *sat_rows,
                                   size_t sat_count,
                                   const oa_lnb_info *lnb_rows,
                                   size_t lnb_count, int32_t index,
                                   oa_lnb_info *out)
{
    oa_satellite_info sat;
    size_t indexes[1];
    int32_t satellite_id = -1;

    if (!out)
        return;
    oa_satellite_apply_defaults(&sat);
    if (oa_satellite_get_at_index(sat_rows, sat_count, index, &sat) ==
        OA_SAT_ERR_OK)
        satellite_id = (int32_t)sat.w[OA_SAT_OFF_ID / 4];
    oa_lnb_apply_defaults(1, out);
    if (oa_lnb_collect_with_satellite_id(lnb_rows, lnb_count, satellite_id,
                                         indexes, 1) > 0) {
        (void)oa_lnb_get_with_id(
            lnb_rows, lnb_count,
            (int32_t)lnb_rows[indexes[0]].w[0x24 / 4], out);
    }
}

void oa_satellite_scan_statistics_set(oa_satellite_scan_statistics *dst,
                                      const oa_satellite_scan_statistics *src)
{
    if (dst && src)
        *dst = *src;
}

void oa_satellite_scan_statistics_get(oa_satellite_scan_statistics *dst,
                                      const oa_satellite_scan_statistics *src)
{
    if (dst && src)
        *dst = *src;
}

int oa_satellite_helper_remove(struct oa_satellite_list *sat_list,
                               struct oa_lnb_list *lnb_list,
                               struct oa_transponder_list *tx_list,
                               int32_t *selected_slots, int32_t id,
                               int force, int services_installed,
                               int *error_word)
{
    size_t lnb_indexes[1];
    size_t lnb_count;
    int32_t first_lnb_id = -1;
    int32_t sat_index;
    int r4 = 0;
    int remove_lnb = 0;
    size_t i;
    int removed_index;

    if (!sat_list || !lnb_list || !tx_list) {
        if (error_word)
            *error_word = OA_SAT_ERR_NOT_FOUND;
        return 0;
    }
    if (id == -1) {
        if (error_word)
            *error_word = OA_SAT_ERR_NOT_FOUND;
        return 0;
    }
    sat_index = oa_satellite_find_index(sat_list->rows, sat_list->count, id);
    lnb_count = oa_lnb_collect_with_satellite_id(lnb_list->rows,
                                                  lnb_list->count, id,
                                                  lnb_indexes, 1);
    if (lnb_count > 0) {
        first_lnb_id = (int32_t)lnb_list->rows[lnb_indexes[0]].w[0x24 / 4];
        if (selected_slots) {
            size_t slot;
            for (slot = 0; slot < sat_list->count; slot++) {
                if (selected_slots[slot] == sat_index) {
                    if (error_word)
                        *error_word = OA_SAT_HELPER_ERR_SELECTED;
                    return 0;
                }
            }
        }
        r4 = services_installed;
        remove_lnb = services_installed == 0;
    }
    if (force) {
        if (services_installed != 0)
            remove_lnb = services_installed;
        {
            size_t tx_indexes[OA_TX_MAX_ROWS];
            size_t tx_total = oa_transponder_collect_with_satellite_id(
                tx_list->rows, tx_list->count, id, tx_indexes,
                OA_TX_MAX_ROWS);
            for (i = 0; i < tx_total; i++) {
                int32_t tx_id =
                    (int32_t)tx_list->rows[tx_indexes[i]].w[OA_TX_OFF_ID / 4];
                (void)oa_transponder_list_remove(tx_list, tx_id);
            }
            if (tx_total > 0)
                r4 = 0;
        }
    }
    if (oa_transponder_count_with_satellite_id(tx_list->rows, tx_list->count,
                                               id) > 0) {
        if (error_word)
            *error_word = r4 != 0 ? OA_SAT_HELPER_ERR_SERVICES
                                  : OA_SAT_HELPER_ERR_TX_REMAIN;
        return 0;
    }
    if (r4 != 0) {
        if (error_word)
            *error_word = OA_SAT_HELPER_ERR_INSTALLED;
        return 0;
    }
    if (remove_lnb)
        (void)oa_lnb_list_remove(lnb_list, first_lnb_id);
    removed_index = oa_satellite_list_remove(sat_list, id);
    if (selected_slots && removed_index >= 0)
        oa_satellite_selected_adjust_after_remove(selected_slots,
                                                  removed_index);
    if (error_word)
        *error_word = 0;
    return 1;
}

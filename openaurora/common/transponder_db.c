/* Read-only SatTxTable adapter + transactional write.
 * See transponder_db.h. */
#include "openaurora/transponder_db.h"

#include <errno.h>
#include <stdint.h>
#include <sqlite3.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static const char tx_columns[] =
    "m_frequency,m_id,m_polarisation,m_satellite_id,m_symbol_rate";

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

static int append_row(struct oa_transponder_list *list,
                      const oa_transponder_info *row)
{
    if (list->count == list->capacity) {
        size_t capacity = list->capacity ? list->capacity * 2 : 16;
        oa_transponder_info *rows;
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

static int read_all_table(const char *path, const char *table,
                          struct oa_transponder_list *out,
                          char *error, size_t error_size)
{
    sqlite3 *db = NULL;
    sqlite3_stmt *st = NULL;
    oa_transponder_info current;
    char query[256];
    int result = -EIO;
    int rc;

    if (!path || !out)
        return -EINVAL;
    oa_transponder_db_free(out);
    set_error(error, error_size, "");

    rc = sqlite3_open_v2(path, &db, SQLITE_OPEN_READONLY, NULL);
    if (rc != SQLITE_OK) {
        set_error(error, error_size, db ? sqlite3_errmsg(db) : "open failed");
        result = sql_error(rc);
        goto done;
    }
    sqlite3_busy_timeout(db, 1000);

    snprintf(query, sizeof query,
             "SELECT %s FROM %s ORDER BY rowid", tx_columns, table);
    rc = sqlite3_prepare_v2(db, query, -1, &st, NULL);
    if (rc != SQLITE_OK) {
        set_error(error, error_size, sqlite3_errmsg(db));
        result = sql_error(rc);
        goto done;
    }

    oa_transponder_apply_defaults(&current);
    for (;;) {
        int col;
        rc = sqlite3_step(st);
        if (rc == SQLITE_DONE)
            break;
        if (rc != SQLITE_ROW) {
            set_error(error, error_size, sqlite3_errmsg(db));
            result = sql_error(rc);
            goto done;
        }
        for (col = 0; col < OA_TX_COLUMNS; col++) {
            int offset = oa_transponder_column_info_offset(col);
            current.w[offset / 4] =
                (uint32_t)sqlite3_column_int64(st, col);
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
        oa_transponder_db_free(out);
    return result;
}

int oa_transponder_db_read_all(const char *path,
                               struct oa_transponder_list *out,
                               char *error, size_t error_size)
{
    return read_all_table(path, "SatTxTable", out, error, error_size);
}

int oa_transponder_db_read_oad_all(const char *path,
                                   struct oa_transponder_list *out,
                                   char *error, size_t error_size)
{
    return read_all_table(path, "SatOADTxTable", out, error, error_size);
}

static int db_exec(sqlite3 *db, const char *sql, char *error,
                   size_t error_size)
{
    int rc = sqlite3_exec(db, sql, NULL, NULL, NULL);
    if (rc != SQLITE_OK)
        set_error(error, error_size, sqlite3_errmsg(db));
    return rc == SQLITE_OK ? 0 : sql_error(rc);
}

static int tx_table_exists(sqlite3 *db, const char *table, int *exists)
{
    sqlite3_stmt *st = NULL;
    char query[256];
    int rc;
    snprintf(query, sizeof query,
             "SELECT 1 FROM sqlite_master WHERE type='table' AND name='%s';",
             table);
    rc = sqlite3_prepare_v2(db, query, -1, &st, NULL);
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

static int sync_tx_columns(sqlite3 *db, const char *table, char *error,
                           size_t error_size)
{
    int present[OA_TX_COLUMNS];
    sqlite3_stmt *st = NULL;
    char query[128];
    int rc, col, result = 0;

    memset(present, 0, sizeof present);
    snprintf(query, sizeof query, "PRAGMA table_info(%s);", table);
    rc = sqlite3_prepare_v2(db, query, -1, &st, NULL);
    if (rc != SQLITE_OK)
        return sql_error(rc);
    while ((rc = sqlite3_step(st)) == SQLITE_ROW) {
        const unsigned char *name = sqlite3_column_text(st, 1);
        if (!name)
            continue;
        for (col = 0; col < OA_TX_COLUMNS; col++) {
            if (!strcmp((const char *)name, oa_transponder_column_name(col)))
                present[col] = 1;
        }
    }
    if (rc != SQLITE_DONE)
        result = sql_error(rc);
    sqlite3_finalize(st);
    if (result)
        return result;
    for (col = 0; col < OA_TX_COLUMNS && !result; col++) {
        if (!present[col]) {
            char sql[128];
            snprintf(sql, sizeof sql,
                     "ALTER TABLE %s ADD COLUMN %s integer;",
                     table, oa_transponder_column_name(col));
            result = db_exec(db, sql, error, error_size);
        }
    }
    return result;
}

static int write_all_table(const char *path, const char *table,
                           const oa_transponder_info *rows, size_t count,
                           char *error, size_t error_size)
{
    sqlite3 *db = NULL;
    sqlite3_stmt *st = NULL;
    char sql[512];
    int exists = 0;
    int result = -EIO;
    int rc;
    size_t i;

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
    result = tx_table_exists(db, table, &exists);
    if (!result && exists) {
        snprintf(sql, sizeof sql, "DELETE FROM %s;", table);
        result = db_exec(db, sql, error, error_size);
    }
    if (!result && count > 0) {
        if (!exists) {
            snprintf(sql, sizeof sql,
                     "CREATE TABLE %s(m_frequency integer,m_id integer,"
                     "m_polarisation integer,m_satellite_id integer,"
                     "m_symbol_rate integer);", table);
            result = db_exec(db, sql, error, error_size);
        } else {
            result = sync_tx_columns(db, table, error, error_size);
        }
    }
    if (!result && count > 0) {
        snprintf(sql, sizeof sql,
                 "INSERT INTO %s(%s) VALUES(?,?,?,?,?);", table, tx_columns);
        rc = sqlite3_prepare_v2(db, sql, -1, &st, NULL);
        if (rc != SQLITE_OK) {
            set_error(error, error_size, sqlite3_errmsg(db));
            result = sql_error(rc);
        }
    }
    for (i = 0; !result && i < count; i++) {
        int col;
        for (col = 0; col < OA_TX_COLUMNS; col++) {
            int offset = oa_transponder_column_info_offset(col);
            sqlite3_bind_int64(st, col + 1,
                               (int64_t)(int32_t)rows[i].w[offset / 4]);
        }
        rc = sqlite3_step(st);
        if (rc != SQLITE_DONE) {
            set_error(error, error_size, sqlite3_errmsg(db));
            result = sql_error(rc);
            break;
        }
        sqlite3_reset(st);
        sqlite3_clear_bindings(st);
    }
    if (st) {
        rc = sqlite3_finalize(st);
        if (!result && rc != SQLITE_OK)
            result = sql_error(rc);
        st = NULL;
    }
    if (!result)
        result = db_exec(db, "COMMIT;", error, error_size);
    if (result)
        (void)db_exec(db, "ROLLBACK;", error, error_size);

done:
    if (st)
        sqlite3_finalize(st);
    if (db && sqlite3_close(db) != SQLITE_OK && !result)
        result = -EIO;
    return result;
}

int oa_transponder_db_write_all(const char *path,
                                const oa_transponder_info *rows,
                                size_t count, char *error,
                                size_t error_size)
{
    return write_all_table(path, "SatTxTable", rows, count, error,
                           error_size);
}

int oa_transponder_db_write_oad_all(const char *path,
                                    const oa_transponder_info *rows,
                                    size_t count, char *error,
                                    size_t error_size)
{
    return write_all_table(path, "SatOADTxTable", rows, count, error,
                           error_size);
}

void oa_transponder_db_free(struct oa_transponder_list *list)
{
    if (!list)
        return;
    free(list->rows);
    memset(list, 0, sizeof *list);
}

static int tx_id_compare(const void *a, const void *b)
{
    int32_t x = (int32_t)((const oa_transponder_info *)a)->w[OA_TX_OFF_ID / 4];
    int32_t y = (int32_t)((const oa_transponder_info *)b)->w[OA_TX_OFF_ID / 4];
    return (x > y) - (x < y);
}

int oa_transponder_list_next_id(struct oa_transponder_list *list)
{
    size_t i;
    if (!list || (!list->rows && list->count))
        return -1;
    if (list->count > 1)
        qsort(list->rows, list->count, sizeof *list->rows, tx_id_compare);
    for (i = 0; i < list->count; i++) {
        if ((int32_t)list->rows[i].w[OA_TX_OFF_ID / 4] != (int32_t)i)
            break;
    }
    return (int)i;
}

int oa_transponder_list_add(struct oa_transponder_list *list,
                            const oa_transponder_info *row)
{
    oa_transponder_info copy;
    int id;
    if (!list || !row)
        return -1;
    if (list->count >= OA_TX_MAX_ROWS)
        return -1;
    id = oa_transponder_list_next_id(list);
    if (id < 0)
        return -1;
    copy = *row;
    copy.w[OA_TX_OFF_ID / 4] = (uint32_t)id;
    if (append_row(list, &copy) != 0)
        return -1;
    list->dirty = 1;
    return id;
}

int oa_transponder_list_modify(struct oa_transponder_list *list,
                               int32_t id,
                               const oa_transponder_info *row)
{
    ssize_t index;
    if (!list || !row)
        return OA_TX_ERR_NOT_FOUND;
    index = oa_transponder_find_index(list->rows, list->count, id);
    if (index < 0)
        return OA_TX_ERR_NOT_FOUND;
    list->rows[index] = *row;
    list->rows[index].w[OA_TX_OFF_ID / 4] = (uint32_t)id;
    list->dirty = 1;
    return OA_TX_ERR_OK;
}

int oa_transponder_list_remove(struct oa_transponder_list *list,
                               int32_t id)
{
    ssize_t index;
    if (!list)
        return -1;
    index = oa_transponder_find_index(list->rows, list->count, id);
    if (index < 0)
        return -1; /* safe deviation: stock erases at begin-0x14 */
    if ((size_t)index + 1 < list->count) {
        memmove(&list->rows[index], &list->rows[index + 1],
                (list->count - (size_t)index - 1) * sizeof *list->rows);
    }
    list->count--;
    list->dirty = 1;
    return (int)index;
}

void oa_transponder_list_clear(struct oa_transponder_list *list)
{
    if (!list)
        return;
    list->count = 0; /* vendor clear does not set dirty */
}

/* OAD ops: the vendor never touches the dirty byte here, and
 * addOadTransponder stores the row as-is (no id assignment). */
int oa_transponder_oad_add(struct oa_transponder_list *list,
                           const oa_transponder_info *row)
{
    if (!list || !row)
        return 0;
    if (list->count >= OA_TX_MAX_ROWS)
        return 0;
    return append_row(list, row) == 0;
}

int oa_transponder_oad_set(struct oa_transponder_list *list,
                           const oa_transponder_info *row)
{
    size_t i;
    int replaced = 0;
    if (!list || !row)
        return -1;
    for (i = 0; i < list->count; i++) {
        if (list->rows[i].w[OA_TX_OFF_SATELLITE_ID / 4] ==
            row->w[OA_TX_OFF_SATELLITE_ID / 4]) {
            list->rows[i] = *row;
            replaced = 1;
        }
    }
    if (replaced)
        return 1;
    return oa_transponder_oad_add(list, row) ? 0 : -1;
}

int oa_transponder_oad_remove_at(struct oa_transponder_list *list,
                                 int32_t index)
{
    if (!list || index < 0 || (size_t)index >= list->count)
        return 0;
    if ((size_t)index + 1 < list->count) {
        memmove(&list->rows[index], &list->rows[index + 1],
                (list->count - (size_t)index - 1) * sizeof *list->rows);
    }
    list->count--;
    return 1;
}

void oa_transponder_oad_clear(struct oa_transponder_list *list)
{
    if (!list)
        return;
    list->count = 0;
}

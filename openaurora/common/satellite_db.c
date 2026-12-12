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

void oa_satellite_db_free(struct oa_satellite_list *list)
{
    if (!list)
        return;
    free(list->rows);
    memset(list, 0, sizeof *list);
}

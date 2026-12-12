/* USALS longitude/latitude int-table persistence.
 * See usals_db.h. */
#include "openaurora/usals_db.h"

#include <errno.h>
#include <sqlite3.h>
#include <stdio.h>
#include <string.h>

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

static int table_exists(sqlite3 *db, const char *table, int *exists)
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

/* Reads all rows of one int table; *count_out receives the row
 * count and values[0..1] (when present) receive the first two. */
static int read_int_table(sqlite3 *db, const char *table, int32_t *values,
                          size_t *count_out, char *error, size_t error_size)
{
    sqlite3_stmt *st = NULL;
    char query[256];
    size_t count = 0;
    int exists = 0;
    int rc = table_exists(db, table, &exists);
    if (rc || !exists) {
        *count_out = 0;
        return rc;
    }
    snprintf(query, sizeof query, "SELECT * FROM %s ORDER BY ROWID;", table);
    rc = sqlite3_prepare_v2(db, query, -1, &st, NULL);
    if (rc != SQLITE_OK) {
        set_error(error, error_size, sqlite3_errmsg(db));
        *count_out = 0;
        return sql_error(rc);
    }
    while ((rc = sqlite3_step(st)) == SQLITE_ROW) {
        if (count < 2)
            values[count] = (int32_t)sqlite3_column_int64(st, 0);
        count++;
    }
    sqlite3_finalize(st);
    *count_out = count;
    return rc == SQLITE_DONE ? 0 : sql_error(rc);
}

int oa_usals_db_read(const char *path, oa_usals_info *out, char *error,
                     size_t error_size)
{
    sqlite3 *db = NULL;
    int32_t lon_values[2] = { 0, 0 };
    int32_t lat_values[2] = { 0, 0 };
    size_t lon_count = 0, lat_count = 0;
    int result = -EIO;
    int rc;

    if (!path || !out)
        return -EINVAL;
    set_error(error, error_size, "");

    rc = sqlite3_open_v2(path, &db, SQLITE_OPEN_READONLY, NULL);
    if (rc != SQLITE_OK) {
        set_error(error, error_size, db ? sqlite3_errmsg(db) : "open failed");
        result = sql_error(rc);
        goto done;
    }
    sqlite3_busy_timeout(db, 1000);
    rc = read_int_table(db, "USALSLongitude", lon_values, &lon_count, error,
                        error_size);
    if (rc) {
        result = rc;
        goto done;
    }
    rc = read_int_table(db, "USALSLatitude", lat_values, &lat_count, error,
                        error_size);
    if (rc) {
        result = rc;
        goto done;
    }
    if (lon_count == 1 && lat_count == 1) {
        out->longitude10 = lon_values[0];
        out->latitude10 = lat_values[0];
        result = 1;
    } else {
        result = 0; /* absent/malformed: *out untouched */
    }

done:
    if (db && sqlite3_close(db) != SQLITE_OK && result > 0)
        result = -EIO;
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

static int insert_one(sqlite3 *db, const char *table, int32_t value,
                      char *error, size_t error_size)
{
    sqlite3_stmt *st = NULL;
    char sql[128];
    int rc;
    snprintf(sql, sizeof sql, "INSERT INTO %s VALUES (?1);", table);
    rc = sqlite3_prepare_v2(db, sql, -1, &st, NULL);
    if (rc != SQLITE_OK) {
        set_error(error, error_size, sqlite3_errmsg(db));
        return sql_error(rc);
    }
    sqlite3_bind_int64(st, 1, value);
    rc = sqlite3_step(st);
    sqlite3_finalize(st);
    if (rc != SQLITE_DONE) {
        set_error(error, error_size, sqlite3_errmsg(db));
        return sql_error(rc);
    }
    return 0;
}

int oa_usals_db_write(const char *path, const oa_usals_info *info,
                      char *error, size_t error_size)
{
    sqlite3 *db = NULL;
    int result = -EIO;
    int rc;

    if (!path || !info)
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
    if (!result)
        result = db_exec(db,
            "CREATE TABLE IF NOT EXISTS USALSLongitude(value INTEGER);",
            error, error_size);
    if (!result)
        result = db_exec(db,
            "CREATE TABLE IF NOT EXISTS USALSLatitude(value INTEGER);",
            error, error_size);
    if (!result)
        result = db_exec(db, "DELETE FROM USALSLongitude;", error,
                         error_size);
    if (!result)
        result = db_exec(db, "DELETE FROM USALSLatitude;", error,
                         error_size);
    if (!result)
        result = insert_one(db, "USALSLongitude", info->longitude10, error,
                            error_size);
    if (!result)
        result = insert_one(db, "USALSLatitude", info->latitude10, error,
                            error_size);
    if (!result)
        result = db_exec(db, "COMMIT;", error, error_size);
    if (result)
        (void)db_exec(db, "ROLLBACK;", error, error_size);

done:
    if (db && sqlite3_close(db) != SQLITE_OK && !result)
        result = -EIO;
    return result;
}

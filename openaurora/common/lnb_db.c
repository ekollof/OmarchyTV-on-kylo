/* Read-only LNBTable adapter; see lnb_db.h. */
#include "openaurora/lnb_db.h"

#include <errno.h>
#include <stdint.h>
#include <sqlite3.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static const char query_text[] =
    "SELECT m_band_type,m_diseqc_motor_position,m_diseqc_motor_type,"
    "m_diseqc_repeat_count,m_diseqc_switch_type,m_diseqc_version,"
    "m_high_frequency,m_high_frequency_highband,m_id,m_lnb_type,"
    "m_lnb_voltage,m_low_frequency,m_low_frequency_highband,"
    "m_medium_frequency,m_satellite_id,m_satellite_position,"
    "m_second_user_band,m_second_user_band_frequency,m_tone_22kHz_mode,"
    "m_tuner_type,m_unicable_standart,m_user_band,m_user_band_frequency "
    "FROM LNBTable ORDER BY rowid";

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

static int append_row(struct oa_lnb_list *list, const oa_lnb_info *row)
{
    if (list->count == list->capacity) {
        size_t capacity = list->capacity ? list->capacity * 2 : 8;
        oa_lnb_info *rows;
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

int oa_lnb_db_read_all(const char *path, struct oa_lnb_list *out,
                       char *error, size_t error_size)
{
    sqlite3 *db = NULL;
    sqlite3_stmt *st = NULL;
    oa_lnb_info current;
    int result = -EIO;
    int rc;

    if (!path || !out)
        return -EINVAL;
    oa_lnb_db_free(out);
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

    /* Vendor getNextRow overwrites every mapped word of one reused
     * band-type-1 template; with all 23 columns selected, only the
     * unmapped word 0 retains the template value (zero here). */
    oa_lnb_apply_defaults(1, &current);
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
        for (col = 0; col < OA_LNB_COLUMNS; col++) {
            int offset = oa_lnb_column_offset(col);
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
        oa_lnb_db_free(out);
    return result;
}

void oa_lnb_db_free(struct oa_lnb_list *list)
{
    if (!list)
        return;
    free(list->rows);
    memset(list, 0, sizeof *list);
}

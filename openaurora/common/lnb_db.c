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

static int lnb_id_compare(const void *a, const void *b)
{
    int32_t x = (int32_t)((const oa_lnb_info *)a)->w[0x24 / 4];
    int32_t y = (int32_t)((const oa_lnb_info *)b)->w[0x24 / 4];
    return (x > y) - (x < y);
}

int oa_lnb_list_next_id(struct oa_lnb_list *list)
{
    size_t i;
    if (!list || (!list->rows && list->count))
        return -1;
    if (list->count > 1)
        qsort(list->rows, list->count, sizeof *list->rows, lnb_id_compare);
    for (i = 0; i < list->count; i++) {
        if ((int32_t)list->rows[i].w[0x24 / 4] != (int32_t)i)
            break;
    }
    return (int)i;
}

int oa_lnb_list_add(struct oa_lnb_list *list, const oa_lnb_info *row)
{
    oa_lnb_info copy;
    int id;
    if (!list || !row)
        return -1;
    if (list->count >= OA_LNB_MAX_ROWS)
        return -1;
    id = oa_lnb_list_next_id(list);
    if (id < 0)
        return -1;
    copy = *row;
    copy.w[0x24 / 4] = (uint32_t)id;
    if (append_row(list, &copy) != 0)
        return -1;
    list->dirty = 1;
    return id;
}

int oa_lnb_list_modify(struct oa_lnb_list *list, int32_t id,
                       const oa_lnb_info *row)
{
    ssize_t index;
    if (!list || !row)
        return OA_LNB_ERR_NOT_FOUND;
    index = oa_lnb_find_index(list->rows, list->count, id);
    if (index < 0)
        return OA_LNB_ERR_NOT_FOUND;
    if (memcmp(&list->rows[index], row, sizeof *row) != 0) {
        list->rows[index] = *row;
        list->dirty = 1;
    }
    return OA_LNB_ERR_OK;
}

int oa_lnb_list_remove(struct oa_lnb_list *list, int32_t id)
{
    ssize_t index;
    if (!list)
        return 0;
    index = oa_lnb_find_index(list->rows, list->count, id);
    if (index < 0)
        return 0;
    if ((size_t)index + 1 < list->count) {
        memmove(&list->rows[index], &list->rows[index + 1],
                (list->count - (size_t)index - 1) * sizeof *list->rows);
    }
    list->count--;
    list->dirty = 1;
    return 1;
}

void oa_lnb_list_clear(struct oa_lnb_list *list)
{
    if (!list)
        return;
    list->count = 0;
    list->dirty = 1;
}

int oa_lnb_list_get_at_index(const struct oa_lnb_list *list,
                             int32_t index, oa_lnb_info *out)
{
    if (!list || !out || index < 0 || (size_t)index >= list->count)
        return OA_LNB_ERR_BAD_INDEX;
    *out = list->rows[index];
    return OA_LNB_ERR_OK;
}

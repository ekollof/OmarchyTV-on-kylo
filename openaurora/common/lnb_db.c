/* Read-only LNBTable adapter; see lnb_db.h. */
#include "openaurora/lnb_configuration.h"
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

static int db_exec(sqlite3 *db, const char *sql, char *error,
                   size_t error_size)
{
    int rc = sqlite3_exec(db, sql, NULL, NULL, NULL);
    if (rc != SQLITE_OK)
        set_error(error, error_size, sqlite3_errmsg(db));
    return rc == SQLITE_OK ? 0 : sql_error(rc);
}

static int table_exists(sqlite3 *db, int *exists)
{
    sqlite3_stmt *st = NULL;
    int rc = sqlite3_prepare_v2(db,
        "SELECT 1 FROM sqlite_master WHERE type='table' AND name='LNBTable';",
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

static int sync_columns(sqlite3 *db, char *error, size_t error_size)
{
    int present[OA_LNB_COLUMNS];
    sqlite3_stmt *st = NULL;
    int rc, col, result = 0;

    memset(present, 0, sizeof present);
    rc = sqlite3_prepare_v2(db, "PRAGMA table_info(LNBTable);", -1, &st,
                            NULL);
    if (rc != SQLITE_OK)
        return sql_error(rc);
    while ((rc = sqlite3_step(st)) == SQLITE_ROW) {
        const unsigned char *name = sqlite3_column_text(st, 1);
        if (!name)
            continue;
        for (col = 0; col < OA_LNB_COLUMNS; col++) {
            if (!strcmp((const char *)name, oa_lnb_column_name(col)))
                present[col] = 1;
        }
    }
    if (rc != SQLITE_DONE)
        result = sql_error(rc);
    sqlite3_finalize(st);
    if (result)
        return result;
    for (col = 0; col < OA_LNB_COLUMNS && !result; col++) {
        if (!present[col]) {
            char sql[128];
            snprintf(sql, sizeof sql, "ALTER TABLE LNBTable ADD COLUMN %s integer;",
                     oa_lnb_column_name(col));
            result = db_exec(db, sql, error, error_size);
        }
    }
    return result;
}

static int create_table(sqlite3 *db, char *error, size_t error_size)
{
    char sql[1024];
    size_t len = 0;
    int col, n;

    n = snprintf(sql, sizeof sql, "CREATE TABLE LNBTable(");
    if (n < 0 || (size_t)n >= sizeof sql)
        return -EOVERFLOW;
    len = (size_t)n;
    for (col = 0; col < OA_LNB_COLUMNS; col++) {
        n = snprintf(sql + len, sizeof sql - len, "%s%s integer",
                     col ? "," : "", oa_lnb_column_name(col));
        if (n < 0 || (size_t)n >= sizeof sql - len)
            return -EOVERFLOW;
        len += (size_t)n;
    }
    n = snprintf(sql + len, sizeof sql - len, ");");
    if (n < 0 || (size_t)n >= sizeof sql - len)
        return -EOVERFLOW;
    return db_exec(db, sql, error, error_size);
}

static int insert_rows(sqlite3 *db, const oa_lnb_info *rows, size_t count,
                       char *error, size_t error_size)
{
    char sql[1024];
    size_t len = 0, i;
    int col, n, rc;
    sqlite3_stmt *st = NULL;

    n = snprintf(sql, sizeof sql, "INSERT INTO LNBTable(");
    if (n < 0 || (size_t)n >= sizeof sql)
        return -EOVERFLOW;
    len = (size_t)n;
    for (col = 0; col < OA_LNB_COLUMNS; col++) {
        n = snprintf(sql + len, sizeof sql - len, "%s%s",
                     col ? "," : "", oa_lnb_column_name(col));
        if (n < 0 || (size_t)n >= sizeof sql - len)
            return -EOVERFLOW;
        len += (size_t)n;
    }
    n = snprintf(sql + len, sizeof sql - len, ") VALUES(");
    if (n < 0 || (size_t)n >= sizeof sql - len)
        return -EOVERFLOW;
    len += (size_t)n;
    for (col = 0; col < OA_LNB_COLUMNS; col++) {
        n = snprintf(sql + len, sizeof sql - len, "%s?", col ? "," : "");
        if (n < 0 || (size_t)n >= sizeof sql - len)
            return -EOVERFLOW;
        len += (size_t)n;
    }
    n = snprintf(sql + len, sizeof sql - len, ");");
    if (n < 0 || (size_t)n >= sizeof sql - len)
        return -EOVERFLOW;

    rc = sqlite3_prepare_v2(db, sql, -1, &st, NULL);
    if (rc != SQLITE_OK) {
        set_error(error, error_size, sqlite3_errmsg(db));
        return sql_error(rc);
    }
    for (i = 0; i < count; i++) {
        for (col = 0; col < OA_LNB_COLUMNS; col++) {
            int offset = oa_lnb_column_offset(col);
            sqlite3_bind_int64(st, col + 1,
                               (int64_t)(int32_t)rows[i].w[offset / 4]);
        }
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

int oa_lnb_db_write_all(const char *path, const oa_lnb_info *rows,
                        size_t count, char *error, size_t error_size)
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
    result = table_exists(db, &exists);
    if (!result && exists)
        result = db_exec(db, "DELETE FROM LNBTable;", error, error_size);
    if (!result && count > 0) {
        if (!exists)
            result = create_table(db, error, error_size);
        else
            result = sync_columns(db, error, error_size);
        if (!result)
            result = insert_rows(db, rows, count, error, error_size);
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

void oa_lnb_configuration_preset(oa_lnb_configuration *out)
{
    if (!out)
        return;
    memset(out, 0, sizeof *out);
    out->w[2] = 1;
    out->w[4] = 1;
    out->w[5] = 1;
}

void oa_lnb_configuration_make(const oa_lnb_info *lnb, int apply_motor,
                               int32_t usals_angle, int usals_ok,
                               oa_lnb_configuration *out)
{
    uint32_t lnb_type;
    int32_t tone, voltage, motor;
    if (!lnb || !out)
        return;
    oa_lnb_configuration_preset(out);
    out->w[8] = 0; /* +0x20 always zeroed first in stock */
    out->w[9] = (uint32_t)((int32_t)lnb->w[0x1c / 4] * 1000);
    out->w[6] = (uint32_t)((int32_t)lnb->w[0x30 / 4] * 1000);
    out->w[7] = (uint32_t)((int32_t)lnb->w[0x34 / 4] * 1000);
    out->w[10] = (uint32_t)((int32_t)lnb->w[0x20 / 4] * 1000);

    lnb_type = lnb->w[0x28 / 4];
    if (lnb_type < 2) {
        out->w[11] = (int32_t)lnb->w[0x1c / 4] <= 0 ? 0u : 0xb28720u;
    } else if (lnb_type == 7) {
        out->w[11] = 0;
    } else if (lnb_type >= 2 && lnb_type <= 6) {
        if (lnb_type == 2)
            out->w[11] = (int32_t)lnb->w[0x30 / 4] <= 0 ? 0u : 0xb28720u;
        else
            out->w[11] = (int32_t)lnb->w[0x1c / 4] <= 0 ? 0u : 0xa71570u;
    }
    /* other lnb_type values: word11 untouched (preset 0) */

    out->w[4] = lnb->w[0x28 / 4];
    out->w[24] = lnb->w[0x54 / 4];
    out->w[13] = lnb->w[0x58 / 4];
    out->w[12] = (uint32_t)((int32_t)lnb->w[0x5c / 4] * 1000);
    out->w[15] = lnb->w[0x44 / 4];
    out->w[14] = (uint32_t)((int32_t)lnb->w[0x48 / 4] * 1000);
    if ((int32_t)lnb->w[0x40 / 4] <= 2 && (int32_t)lnb->w[0x40 / 4] >= 0)
        out->w[16] = lnb->w[0x40 / 4];

    tone = (int32_t)lnb->w[0x4c / 4];
    if (tone == 0) {
        out->w[0] = 1;
        out->w[1] = 0;
    } else if (tone == 1) {
        out->w[0] = 1;
        out->w[1] = 1;
    } else {
        out->w[0] = 0;
    }
    if ((int32_t)lnb->w[0x28 / 4] != 1 && (int32_t)lnb->w[0x28 / 4] != 7) {
        out->w[0] = 1;
        out->w[1] = 0;
    }

    voltage = (int32_t)lnb->w[0x2c / 4];
    if (voltage == 0) {
        out->w[3] = 0;
        out->w[2] = 3;
    } else {
        out->w[2] = voltage == 2 ? 2u : 1u;
    }

    {
        uint32_t sw = lnb->w[0x14 / 4];
        if (sw <= 18u)
            out->w[18] = sw == 0 ? 0u : sw + 1u;
    }
    if ((int32_t)lnb->w[0x18 / 4] <= 1 && (int32_t)lnb->w[0x18 / 4] >= 0)
        out->w[19] = lnb->w[0x18 / 4];

    if (!apply_motor) {
        motor = (int32_t)lnb->w[0xc / 4];
        if (motor == 1) {
            out->w[20] = 1;
            out->w[21] = lnb->w[0x08 / 4];
        } else if (motor == 2) {
            out->w[20] = 2;
            out->w[21] = usals_ok ? (uint32_t)usals_angle : 0u;
        }
    }
    out->w[22] = lnb->w[0x10 / 4];
}

int oa_lnb_add_from_config(struct oa_lnb_list *lnb_list,
                           oa_lnb_orbital_list *orbital_list,
                           const oa_satellite_info *sat_rows,
                           size_t sat_count,
                           const oa_transponder_info *tx_rows,
                           size_t tx_count, int32_t antenna_type,
                           const oa_satellite_lnb_config *config,
                           int32_t *out_id)
{
    oa_satellite_info sat;
    oa_transponder_info tx;
    oa_lnb_info lnb;
    int32_t index, satellite_id = -1, reference = -1, frequency = 0;
    int assigned;

    if (!lnb_list || !config || !out_id)
        return 0;
    index = (int32_t)config->w[0];
    if (!oa_lnb_orbital_is_valid_index(index, sat_count))
        return 0;

    oa_satellite_apply_defaults(&sat);
    if (oa_satellite_get_at_index(sat_rows, sat_count, index, &sat) ==
        OA_SAT_ERR_OK) {
        satellite_id = (int32_t)sat.w[OA_SAT_OFF_ID / 4];
        reference = (int32_t)sat.w[OA_SAT_OFF_REFERENCE / 4];
    }
    oa_transponder_apply_defaults(&tx);
    if (oa_transponder_get_with_id(tx_rows, tx_count, reference, &tx) ==
        OA_TX_ERR_OK)
        frequency = (int32_t)tx.w[OA_TX_OFF_FREQUENCY / 4];

    oa_lnb_apply_defaults(oa_lnb_band_for_frequency(frequency), &lnb);
    lnb.w[0x3c / 4] = (uint32_t)satellite_id;
    if (antenna_type == 2) {
        lnb.w[0x14 / 4] = config->w[1];
        lnb.w[0x18 / 4] = config->w[2];
    } else if (antenna_type == 1) {
        lnb.w[0x28 / 4] = config->w[9];
        lnb.w[0x40 / 4] = config->w[3];
        lnb.w[0x58 / 4] = config->w[4];
        lnb.w[0x5c / 4] = config->w[5];
        lnb.w[0x44 / 4] = config->w[6];
        lnb.w[0x48 / 4] = config->w[7];
        lnb.w[0x10 / 4] = config->w[8];
        lnb.w[0x54 / 4] = config->w[10];
    }
    assigned = oa_lnb_list_add(lnb_list, &lnb);
    *out_id = assigned;
    if (orbital_list)
        (void)oa_lnb_orbital_set_from_index(orbital_list, sat_rows,
                                            sat_count, lnb_list->rows,
                                            lnb_list->count, index);
    return 1;
}

int oa_lnb_set_selected_from_config(struct oa_lnb_list *lnb_list,
                                    oa_lnb_orbital_list *orbital_list,
                                    const oa_satellite_info *sat_rows,
                                    size_t sat_count,
                                    const oa_transponder_info *tx_rows,
                                    size_t tx_count, int32_t antenna_type,
                                    const oa_satellite_lnb_config *config,
                                    int32_t *out_id)
{
    oa_satellite_info sat;
    oa_lnb_info lnb;
    size_t indexes[1];
    int32_t index, satellite_id = -1, first_id;

    if (!lnb_list || !config || !out_id)
        return 0;
    index = (int32_t)config->w[0];

    oa_satellite_apply_defaults(&sat);
    if (oa_satellite_get_at_index(sat_rows, sat_count, index, &sat) ==
        OA_SAT_ERR_OK)
        satellite_id = (int32_t)sat.w[OA_SAT_OFF_ID / 4];

    if (oa_lnb_collect_with_satellite_id(lnb_list->rows, lnb_list->count,
                                         satellite_id, indexes, 1) == 0) {
        return oa_lnb_add_from_config(lnb_list, orbital_list, sat_rows,
                                      sat_count, tx_rows, tx_count,
                                      antenna_type, config, out_id);
    }
    first_id = (int32_t)lnb_list->rows[indexes[0]].w[0x24 / 4];
    *out_id = first_id;
    (void)oa_lnb_get_with_id(lnb_list->rows, lnb_list->count, first_id,
                             &lnb);
    if (antenna_type == 2) {
        lnb.w[0x14 / 4] = config->w[1];
        lnb.w[0x18 / 4] = config->w[2];
    } else if (antenna_type == 1) {
        lnb.w[0x28 / 4] = config->w[9];
        lnb.w[0x40 / 4] = config->w[3];
        lnb.w[0x58 / 4] = config->w[4];
        lnb.w[0x5c / 4] = config->w[5];
        lnb.w[0x44 / 4] = config->w[6];
        lnb.w[0x48 / 4] = config->w[7];
        lnb.w[0x10 / 4] = config->w[8];
        lnb.w[0x54 / 4] = config->w[10];
    }
    (void)oa_lnb_list_modify(lnb_list, first_id, &lnb);
    if (orbital_list)
        (void)oa_lnb_orbital_set_from_index(orbital_list, sat_rows,
                                            sat_count, lnb_list->rows,
                                            lnb_list->count, index);
    return 1;
}

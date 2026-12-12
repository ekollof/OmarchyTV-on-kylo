/* Read-only LNBTable adapter: synthetic rows, lookup semantics,
 * missing-table failure, and an optional saved-settingsDB probe. */
#include <assert.h>
#include <errno.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <unistd.h>

#include <sqlite3.h>

#include "openaurora/lnb_db.h"

static void exec_sql(sqlite3 *db, const char *sql)
{
    char *error = NULL;
    if (sqlite3_exec(db, sql, NULL, NULL, &error) != SQLITE_OK) {
        fprintf(stderr, "sqlite: %s\n", error ? error : "?");
        sqlite3_free(error);
        exit(1);
    }
}

static const char schema_sql[] =
    "CREATE TABLE LNBTable(m_band_type integer,"
    "m_diseqc_motor_position integer,m_diseqc_motor_type integer,"
    "m_diseqc_repeat_count integer,m_diseqc_switch_type integer,"
    "m_diseqc_version integer,m_high_frequency integer,"
    "m_high_frequency_highband integer,m_id integer,m_lnb_type integer,"
    "m_lnb_voltage integer,m_low_frequency integer,"
    "m_low_frequency_highband integer,m_medium_frequency integer,"
    "m_satellite_id integer,m_satellite_position integer,"
    "m_second_user_band integer,m_second_user_band_frequency integer,"
    "m_tone_22kHz_mode integer,m_tuner_type integer,"
    "m_unicable_standart integer,m_user_band integer,"
    "m_user_band_frequency integer);";

static void make_synthetic(const char *path)
{
    sqlite3 *db = NULL;
    assert(sqlite3_open(path, &db) == SQLITE_OK);
    exec_sql(db, schema_sql);
    /* Row 0 mirrors the saved settingsDB row (id 0, satellite 26). */
    exec_sql(db,
        "INSERT INTO LNBTable VALUES(1,1,0,0,3,0,10600,0,0,1,1,9750,"
        "24714600,9550,26,0,0,0,2,0,0,0,0);");
    /* Row 1: distinct values, negative id/satellite, NULL mapped words. */
    exec_sql(db,
        "INSERT INTO LNBTable VALUES(2,9,8,7,6,5,21200,111,-3,4,5,5150,"
        "NULL,0,-1,123,5,678,NULL,9,10,11,1212);");
    assert(sqlite3_close(db) == SQLITE_OK);
}

static oa_lnb_info make_row(int32_t id, uint32_t satellite)
{
    oa_lnb_info row;
    oa_lnb_apply_defaults(1, &row);
    row.w[0x24 / 4] = (uint32_t)id;
    row.w[0x3c / 4] = satellite;
    return row;
}

/* Pure ApplicationLNBConfiguration table ops (no DB involved). */
static void table_ops(void)
{
    struct oa_lnb_list list = { 0 };
    oa_lnb_info row, out;
    int i;

    memset(&list, 0, sizeof list);
    assert(oa_lnb_list_next_id(NULL) == -1);
    assert(oa_lnb_list_next_id(&list) == 0);
    assert(!list.dirty);

    /* add assigns the mex id into the stored copy, sets dirty. */
    row = make_row(55, 26);
    assert(oa_lnb_list_add(&list, &row) == 0);
    assert(list.count == 1 && list.dirty == 1);
    assert(oa_lnb_word(&list.rows[0], 0x24) == 0);
    assert(oa_lnb_word(&list.rows[0], 0x3c) == 26);
    row = make_row(56, 19);
    assert(oa_lnb_list_add(&list, &row) == 1);
    row = make_row(57, 9);
    assert(oa_lnb_list_add(&list, &row) == 2);
    assert(oa_lnb_list_add(NULL, &row) == -1);
    assert(oa_lnb_list_add(&list, NULL) == -1);

    /* remove shifts left; next_id sorts in place then mexes. */
    assert(oa_lnb_list_remove(&list, 1) == 1);
    assert(list.count == 2);
    assert(oa_lnb_word(&list.rows[1], 0x24) == 2);
    assert(oa_lnb_list_remove(&list, 99) == 0);
    assert(oa_lnb_list_next_id(&list) == 1);
    row = make_row(58, 5);
    assert(oa_lnb_list_add(&list, &row) == 1);
    assert(oa_lnb_word(&list.rows[2], 0x24) == 1); /* appended last */

    /* get_at_index: error 7 out of range, output untouched. */
    assert(oa_lnb_list_get_at_index(&list, 2, &out) == OA_LNB_ERR_OK);
    assert(oa_lnb_word(&out, 0x24) == 1);
    memset(&out, 0xa5, sizeof out);
    assert(oa_lnb_list_get_at_index(&list, 3, &out) ==
           OA_LNB_ERR_BAD_INDEX);
    assert(oa_lnb_list_get_at_index(&list, -1, &out) ==
           OA_LNB_ERR_BAD_INDEX);
    assert(oa_lnb_list_get_at_index(NULL, 0, &out) ==
           OA_LNB_ERR_BAD_INDEX);
    assert(out.w[0] == 0xa5a5a5a5u);

    /* modify: wholesale replace; dirty only on an actual change. */
    row = make_row(2, 42);
    list.dirty = 0;
    assert(oa_lnb_list_modify(&list, 2, &row) == OA_LNB_ERR_OK);
    assert(list.dirty == 1);
    assert(oa_lnb_word(&list.rows[1], 0x3c) == 42);
    list.dirty = 0;
    assert(oa_lnb_list_modify(&list, 2, &row) == OA_LNB_ERR_OK);
    assert(list.dirty == 0); /* identical row: no dirty */
    row = make_row(9, 43); /* replacement id differs: copied as-is */
    assert(oa_lnb_list_modify(&list, 2, &row) == OA_LNB_ERR_OK);
    assert(oa_lnb_find_index(list.rows, list.count, 2) == -1);
    assert(oa_lnb_find_index(list.rows, list.count, 9) == 1);
    assert(oa_lnb_list_modify(&list, 99, &row) == OA_LNB_ERR_NOT_FOUND);
    assert(oa_lnb_list_modify(NULL, 9, &row) == OA_LNB_ERR_NOT_FOUND);
    assert(oa_lnb_list_modify(&list, 9, NULL) == OA_LNB_ERR_NOT_FOUND);

    /* Full at OA_LNB_MAX_ROWS (20): add returns -1. */
    while (list.count < OA_LNB_MAX_ROWS) {
        row = make_row(1000, 1);
        assert(oa_lnb_list_add(&list, &row) >= 0);
    }
    assert(list.count == OA_LNB_MAX_ROWS);
    row = make_row(1001, 1);
    assert(oa_lnb_list_add(&list, &row) == -1);
    assert(list.count == OA_LNB_MAX_ROWS);

    /* clear empties and sets dirty even when already empty. */
    oa_lnb_list_clear(&list);
    assert(list.count == 0 && list.dirty == 1);
    list.dirty = 0;
    oa_lnb_list_clear(&list);
    assert(list.count == 0 && list.dirty == 1);
    oa_lnb_list_clear(NULL);
    for (i = 0; i < 1; i++)
        assert(oa_lnb_list_next_id(&list) == 0);
    oa_lnb_db_free(&list);
    assert(list.count == 0 && !list.rows && !list.dirty);
}

static void temp_db_path(char *path, size_t cap)
{
    int fd;
    assert(cap > 32);
    snprintf(path, cap, "/tmp/oa-lnb-write-XXXXXX");
    fd = mkstemp(path);
    assert(fd >= 0);
    close(fd);
    remove(path);
}

static int table_count(sqlite3 *db)
{
    sqlite3_stmt *st = NULL;
    int rc = sqlite3_prepare_v2(db,
        "SELECT count(*) FROM sqlite_master WHERE type='table' "
        "AND name='LNBTable';", -1, &st, NULL);
    assert(rc == SQLITE_OK);
    assert(sqlite3_step(st) == SQLITE_ROW);
    rc = sqlite3_column_int(st, 0);
    sqlite3_finalize(st);
    return rc;
}

/* Persistence: clear+insert roundtrip, empty write, create/sync,
 * and rollback preserving the prior table on insert failure. */
static void write_ops(void)
{
    char path[64];
    char error[200];
    oa_lnb_info rows[2];
    struct oa_lnb_list list = { 0 };
    sqlite3 *db = NULL;
    int col;

    rows[0] = make_row(0, 26);
    rows[1] = make_row(1, 0xffffffffu);

    /* Existing table: old row replaced by the written rows. */
    temp_db_path(path, sizeof path);
    assert(sqlite3_open(path, &db) == SQLITE_OK);
    exec_sql(db, schema_sql);
    exec_sql(db,
        "INSERT INTO LNBTable VALUES(1,1,0,0,3,0,10600,0,77,1,1,9750,"
        "24714600,9550,26,0,0,0,2,0,0,0,0);");
    assert(sqlite3_close(db) == SQLITE_OK);
    memset(&list, 0, sizeof list);
    assert(oa_lnb_db_write_all(path, rows, 2, error, sizeof error) == 0);
    assert(oa_lnb_db_read_all(path, &list, error, sizeof error) == 0);
    assert(list.count == 2);
    for (col = 0; col < OA_LNB_COLUMNS; col++) {
        int offset = oa_lnb_column_offset(col);
        assert(oa_lnb_word(&list.rows[1], (unsigned)offset) ==
               oa_lnb_word(&rows[1], (unsigned)offset));
    }
    oa_lnb_db_free(&list);
    /* Signed %d storage: satellite -1 reads back as -1 raw. */
    assert(sqlite3_open(path, &db) == SQLITE_OK);
    {
        sqlite3_stmt *st = NULL;
        assert(sqlite3_prepare_v2(db,
            "SELECT m_satellite_id FROM LNBTable WHERE m_id=1;",
            -1, &st, NULL) == SQLITE_OK);
        assert(sqlite3_step(st) == SQLITE_ROW);
        assert(sqlite3_column_int64(st, 0) == -1);
        sqlite3_finalize(st);
    }
    /* Empty write clears the table but keeps it. */
    assert(oa_lnb_db_write_all(path, NULL, 0, error, sizeof error) == 0);
    assert(table_count(db) == 1);
    assert(sqlite3_close(db) == SQLITE_OK);
    assert(oa_lnb_db_read_all(path, &list, error, sizeof error) == 0);
    assert(list.count == 0);
    oa_lnb_db_free(&list);
    unlink(path);

    /* Missing table: created for count>0, never for count==0. */
    temp_db_path(path, sizeof path);
    assert(sqlite3_open(path, &db) == SQLITE_OK);
    assert(sqlite3_close(db) == SQLITE_OK);
    assert(oa_lnb_db_write_all(path, NULL, 0, error, sizeof error) == 0);
    assert(sqlite3_open(path, &db) == SQLITE_OK);
    assert(table_count(db) == 0);
    assert(sqlite3_close(db) == SQLITE_OK);
    assert(oa_lnb_db_write_all(path, rows, 2, error, sizeof error) == 0);
    assert(oa_lnb_db_read_all(path, &list, error, sizeof error) == 0);
    assert(list.count == 2);
    oa_lnb_db_free(&list);
    unlink(path);

    /* Missing mapped columns are added (sync) before insert. */
    temp_db_path(path, sizeof path);
    assert(sqlite3_open(path, &db) == SQLITE_OK);
    exec_sql(db,
        "CREATE TABLE LNBTable(m_id integer,m_satellite_id integer);"
        "INSERT INTO LNBTable VALUES(55,66);");
    assert(sqlite3_close(db) == SQLITE_OK);
    rows[0] = make_row(3, 44);
    assert(oa_lnb_db_write_all(path, rows, 1, error, sizeof error) == 0);
    assert(oa_lnb_db_read_all(path, &list, error, sizeof error) == 0);
    assert(list.count == 1);
    assert(oa_lnb_word(&list.rows[0], 0x24) == 3);
    assert(oa_lnb_word(&list.rows[0], 0x3c) == 44);
    assert(oa_lnb_word(&list.rows[0], 0x1c) == 10600);
    oa_lnb_db_free(&list);
    unlink(path);

    /* Insert failure rolls back: the prior row survives intact. */
    temp_db_path(path, sizeof path);
    assert(sqlite3_open(path, &db) == SQLITE_OK);
    exec_sql(db, schema_sql);
    exec_sql(db, "ALTER TABLE LNBTable ADD COLUMN m_note TEXT NOT NULL;");
    exec_sql(db,
        "INSERT INTO LNBTable VALUES(1,1,0,0,3,0,10600,0,77,1,1,9750,"
        "24714600,9550,26,0,0,0,2,0,0,0,0,'old');");
    assert(sqlite3_close(db) == SQLITE_OK);
    rows[0] = make_row(0, 26);
    rows[1] = make_row(1, 19);
    assert(oa_lnb_db_write_all(path, rows, 2, error, sizeof error) < 0);
    assert(error[0]);
    assert(oa_lnb_db_read_all(path, &list, error, sizeof error) == 0);
    assert(list.count == 1);
    assert(oa_lnb_word(&list.rows[0], 0x24) == 77);
    oa_lnb_db_free(&list);
    unlink(path);

    assert(oa_lnb_db_write_all("/nonexistent/dir/settingsDB.db", rows, 1,
                               error, sizeof error) < 0);
    assert(oa_lnb_db_write_all(NULL, rows, 1, error, sizeof error) ==
           -EINVAL);
    assert(oa_lnb_db_write_all("/tmp/oa-lnb-write-x.db", NULL, 1,
                               error, sizeof error) == -EINVAL);
}

static void synthetic(void)
{
    char path[] = "/tmp/oa-lnb-db-XXXXXX";
    int fd = mkstemp(path);
    struct oa_lnb_list list = { 0 };
    oa_lnb_info out;
    char error[200];
    int col;
    static const int64_t row0[OA_LNB_COLUMNS] = {
        1, 1, 0, 0, 3, 0, 10600, 0, 0, 1, 1, 9750, 24714600, 9550, 26,
        0, 0, 0, 2, 0, 0, 0, 0,
    };

    assert(fd >= 0);
    close(fd);
    remove(path);
    make_synthetic(path);

    memset(&list, 0, sizeof list);
    assert(oa_lnb_db_read_all(path, &list, error, sizeof error) == 0);
    assert(list.count == 2);
    assert(list.rows[0].w[0] == 0);
    for (col = 0; col < OA_LNB_COLUMNS; col++) {
        int offset = oa_lnb_column_offset(col);
        assert(offset == 4 * (col + 1));
        assert(oa_lnb_word(&list.rows[0], (unsigned)offset) ==
               (uint32_t)(int32_t)row0[col]);
    }
    /* NULL mapped words read as sqlite3_column_int NULL -> 0. */
    assert(oa_lnb_word(&list.rows[1], 0x34) == 0); /* low freq highband */
    assert(oa_lnb_word(&list.rows[1], 0x4c) == 0); /* tone 22kHz */
    assert(oa_lnb_word(&list.rows[1], 0x04) == 2);
    assert((int32_t)oa_lnb_word(&list.rows[1], 0x24) == -3);
    assert(oa_lnb_word(&list.rows[1], 0x3c) == 0xffffffffu);
    assert(oa_lnb_word(&list.rows[1], 0x5c) == 1212);

    assert(oa_lnb_get_with_id(list.rows, list.count, 0, &out) ==
           OA_LNB_ERR_OK);
    assert(oa_lnb_word(&out, 0x3c) == 26);
    assert(oa_lnb_get_with_id(list.rows, list.count, -3, &out) ==
           OA_LNB_ERR_OK);
    assert(oa_lnb_word(&out, 0x3c) == 0xffffffffu);
    memset(&out, 0xa5, sizeof out);
    assert(oa_lnb_get_with_id(list.rows, list.count, 99, &out) ==
           OA_LNB_ERR_NOT_FOUND);
    assert(out.w[0] == 0xa5a5a5a5u);
    oa_lnb_db_free(&list);
    assert(list.count == 0 && !list.rows);

    /* Missing table is an error, not an empty provider list. */
    {
        sqlite3 *db = NULL;
        assert(sqlite3_open(path, &db) == SQLITE_OK);
        exec_sql(db, "DROP TABLE LNBTable;");
        assert(sqlite3_close(db) == SQLITE_OK);
    }
    assert(oa_lnb_db_read_all(path, &list, error, sizeof error) < 0);
    assert(error[0]);
    assert(list.count == 0 && !list.rows);
    assert(oa_lnb_db_read_all("/nonexistent/settingsDB.db", &list,
                              error, sizeof error) < 0);
    assert(error[0]);
    unlink(path);
}

static int probe_saved(const char *path)
{
    struct stat before, after;
    struct oa_lnb_list list = { 0 };
    oa_lnb_info out;
    char error[200];

    if (stat(path, &before)) {
        fprintf(stderr, "skipping saved LNBTable probe: %s unavailable\n",
                path);
        return 77;
    }
    assert(oa_lnb_db_read_all(path, &list, error, sizeof error) == 0);
    assert(list.count == 2);
    assert((int32_t)oa_lnb_word(&list.rows[0], 0x24) == 0);
    assert(oa_lnb_word(&list.rows[0], 0x3c) == 26);
    assert(oa_lnb_word(&list.rows[0], 0x1c) == 10600);
    assert(oa_lnb_word(&list.rows[0], 0x34) == 24714600u);
    assert((int32_t)oa_lnb_word(&list.rows[1], 0x24) == 1);
    assert(oa_lnb_get_with_id(list.rows, list.count, 1, &out) ==
           OA_LNB_ERR_OK);
    assert(oa_lnb_word(&out, 0x3c) == 19);
    oa_lnb_db_free(&list);

    assert(!stat(path, &after));
    assert(after.st_size == before.st_size);
    assert(after.st_mtime == before.st_mtime);
    printf("ok saved LNBTable probe: 2 rows read-only\n");
    return 0;
}

int main(int argc, char **argv)
{
    table_ops();
    write_ops();
    synthetic();
    if (argc > 1)
        return probe_saved(argv[1]);
    puts("ok lnb db: synthetic rows, NULL words, lookup, failures");
    return 0;
}

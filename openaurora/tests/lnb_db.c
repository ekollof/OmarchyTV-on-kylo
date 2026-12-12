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

#include "openaurora/lnb_configuration.h"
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

/* addLNB composition (@0xfe5188): gate, band defaults,
 * diseqc/unicable field copies, mex id + orbital side effect. */
static void add_from_config_ops(void)
{
    struct oa_lnb_list list = { 0 };
    oa_lnb_orbital_list orbitals = { 0 };
    oa_satellite_info sats[2];
    oa_transponder_info txs[2];
    oa_satellite_lnb_config config;
    oa_lnb_info out;
    int32_t assigned = -77;
    int i;

    for (i = 0; i < 2; i++) {
        oa_satellite_apply_defaults(&sats[i]);
        oa_transponder_apply_defaults(&txs[i]);
    }
    sats[0].w[OA_SAT_OFF_ID / 4] = 26;
    sats[0].w[OA_SAT_OFF_REFERENCE / 4] = 43;
    sats[0].w[OA_SAT_OFF_ORBITAL / 4] = 192;
    sats[1].w[OA_SAT_OFF_ID / 4] = 19;
    sats[1].w[OA_SAT_OFF_REFERENCE / 4] = 44;
    sats[1].w[OA_SAT_OFF_ORBITAL / 4] = 282;
    txs[0].w[OA_TX_OFF_ID / 4] = 43;
    txs[0].w[OA_TX_OFF_FREQUENCY / 4] = 10714;
    txs[1].w[OA_TX_OFF_ID / 4] = 44;
    txs[1].w[OA_TX_OFF_FREQUENCY / 4] = 3600;

    /* Diseqc branch (type 2): switch/version land at +0x14/+0x18. */
    oa_satellite_lnb_config_apply_defaults(&config);
    config.w[0] = 0;
    config.w[1] = 3;
    config.w[2] = 1;
    assert(oa_lnb_add_from_config(&list, &orbitals, sats, 2, txs, 2, 2,
                                  &config, &assigned) == 1);
    assert(assigned == 0);
    assert(oa_lnb_get_with_id(list.rows, list.count, 0, &out) ==
           OA_LNB_ERR_OK);
    assert(oa_lnb_word(&out, 0x3c) == 26);
    assert(oa_lnb_word(&out, 0x14) == 3);
    assert(oa_lnb_word(&out, 0x18) == 1);
    assert(oa_lnb_word(&out, 0x30) == 9750); /* Ku band defaults */
    assert(oa_lnb_orbital_contains(&orbitals, 0, 192) == 1);

    /* Unicable branch (type 1): all eight copies land. */
    oa_satellite_lnb_config_apply_defaults(&config);
    config.w[0] = 1;
    config.w[3] = 31;
    config.w[4] = 32;
    config.w[5] = 33;
    config.w[6] = 34;
    config.w[7] = 35;
    config.w[8] = 4;
    config.w[9] = 36;
    config.w[10] = 2;
    assert(oa_lnb_add_from_config(&list, &orbitals, sats, 2, txs, 2, 1,
                                  &config, &assigned) == 1);
    assert(assigned == 1);
    assert(oa_lnb_get_with_id(list.rows, list.count, 1, &out) ==
           OA_LNB_ERR_OK);
    assert(oa_lnb_word(&out, 0x3c) == 19);
    assert(oa_lnb_word(&out, 0x28) == 36);
    assert(oa_lnb_word(&out, 0x40) == 31);
    assert(oa_lnb_word(&out, 0x58) == 32);
    assert(oa_lnb_word(&out, 0x5c) == 33);
    assert(oa_lnb_word(&out, 0x44) == 34);
    assert(oa_lnb_word(&out, 0x48) == 35);
    assert(oa_lnb_word(&out, 0x10) == 4);
    assert(oa_lnb_word(&out, 0x54) == 2);
    assert(oa_lnb_word(&out, 0x30) == 5150); /* C band defaults */

    /* Other antenna type: defaults + satellite id only. */
    config.w[0] = 0;
    assert(oa_lnb_add_from_config(&list, NULL, sats, 2, txs, 2, 0,
                                  &config, &assigned) == 1);
    assert(assigned == 2);
    assert(oa_lnb_get_with_id(list.rows, list.count, 2, &out) ==
           OA_LNB_ERR_OK);
    assert(oa_lnb_word(&out, 0x14) == 0);

    /* Gate failures leave *out_id untouched and add nothing. */
    config.w[0] = 0xffffffffu;
    assigned = -77;
    assert(oa_lnb_add_from_config(&list, &orbitals, sats, 2, txs, 2, 2,
                                  &config, &assigned) == 0);
    assert(assigned == -77);
    config.w[0] = 2; /* == satellite count */
    assert(oa_lnb_add_from_config(&list, &orbitals, sats, 2, txs, 2, 2,
                                  &config, &assigned) == 0);
    assert(list.count == 3);
    /* Index beyond count passes the gate (quirk): temp defaults. */
    config.w[0] = 9;
    assert(oa_lnb_add_from_config(&list, NULL, sats, 2, txs, 2, 2,
                                  &config, &assigned) == 1);
    assert(oa_lnb_get_with_id(list.rows, list.count, assigned, &out) ==
           OA_LNB_ERR_OK);
    assert(oa_lnb_word(&out, 0x3c) == 0xffffffffu);
    assert(oa_lnb_word(&out, 0x04) == 3); /* band 3 defaults */

    assert(oa_lnb_add_from_config(NULL, &orbitals, sats, 2, txs, 2, 2,
                                  &config, &assigned) == 0);
    assert(oa_lnb_add_from_config(&list, &orbitals, sats, 2, txs, 2, 2,
                                  NULL, &assigned) == 0);

    /* setSelected: existing first LNB for the satellite is
     * modified in place; *out_id is its id; count unchanged. */
    oa_satellite_lnb_config_apply_defaults(&config);
    config.w[0] = 0;
    config.w[1] = 9;
    config.w[2] = 8;
    assigned = -77;
    assert(oa_lnb_set_selected_from_config(&list, &orbitals, sats, 2, txs, 2,
                                           2, &config, &assigned) == 1);
    assert(assigned == 0);
    assert(oa_lnb_get_with_id(list.rows, list.count, 0, &out) ==
           OA_LNB_ERR_OK);
    assert(oa_lnb_word(&out, 0x14) == 9 && oa_lnb_word(&out, 0x18) == 8);
    assert(list.count == 4); /* diseqc + unicable + other + fallback */

    /* setSelected with no LNB for the satellite delegates to add. */
    {
        struct oa_lnb_list fresh = { 0 };
        config.w[0] = 1;
        config.w[1] = 4;
        config.w[2] = 2;
        assigned = -77;
        assert(oa_lnb_set_selected_from_config(&fresh, NULL, sats, 2, txs, 2,
                                               2, &config, &assigned) == 1);
        assert(assigned == 0 && fresh.count == 1);
        assert(oa_lnb_get_with_id(fresh.rows, fresh.count, 0, &out) ==
               OA_LNB_ERR_OK);
        assert(oa_lnb_word(&out, 0x3c) == 19);
        /* Gate failure inside the delegated add: out untouched. */
        config.w[0] = 0xffffffffu;
        assigned = -77;
        assert(oa_lnb_set_selected_from_config(&fresh, NULL, sats, 2, txs, 2,
                                               2, &config, &assigned) == 0);
        assert(assigned == -77 && fresh.count == 1);
        assert(oa_lnb_set_selected_from_config(NULL, NULL, sats, 2, txs, 2,
                                               2, &config, &assigned) == 0);
        oa_lnb_db_free(&fresh);
    }
    oa_lnb_db_free(&list);
    oa_lnb_orbital_list_free(&orbitals);
}

/* makeLNBConfiguration (@0xfea274) field map. */
static void lnb_configuration_ops(void)
{
    oa_lnb_configuration out;
    oa_lnb_info lnb;

    /* Preset: words 2/4/5 = 1, rest 0. */
    oa_lnb_configuration_preset(&out);
    assert(out.w[2] == 1 && out.w[4] == 1 && out.w[5] == 1 &&
           out.w[0] == 0 && out.w[24] == 0);
    oa_lnb_configuration_preset(NULL);

    /* Universal diseqc LNB: frequencies scale by 1000. */
    oa_lnb_apply_defaults(1, &lnb);
    lnb.w[0x14 / 4] = 3;   /* diseqc switch */
    lnb.w[0x18 / 4] = 1;   /* diseqc version */
    lnb.w[0x28 / 4] = 1;   /* lnb_type universal */
    lnb.w[0x2c / 4] = 2;   /* voltage */
    lnb.w[0x40 / 4] = 1;   /* satellite position */
    lnb.w[0x4c / 4] = 1;   /* tone mode */
    oa_lnb_configuration_make(&lnb, 0, 0, 0, &out);
    assert(out.w[6] == 9750000u);
    assert(out.w[7] == 0u); /* low_hb default 0 */
    assert(out.w[9] == 10600000u);
    assert(out.w[10] == 0u);
    assert(out.w[11] == 0xb28720u); /* type<2 pool literal, high>0 */
    assert(out.w[4] == 1);
    assert(out.w[0] == 1 && out.w[1] == 1); /* tone 1 kept (type 1) */
    assert(out.w[2] == 2);                  /* voltage 2 */
    assert(out.w[18] == 4);                 /* switch 3 -> mode 4 */
    assert(out.w[19] == 1);
    assert(out.w[16] == 1);
    assert(out.w[22] == 0); /* repeat count default */

    /* lnb_type 7: word11 forced 0; type 9: untouched preset 0,
     * tone overridden to flag=1/value=0. */
    lnb.w[0x28 / 4] = 7;
    oa_lnb_configuration_make(&lnb, 0, 0, 0, &out);
    assert(out.w[11] == 0);
    lnb.w[0x28 / 4] = 9;
    lnb.w[0x4c / 4] = 5;
    oa_lnb_configuration_make(&lnb, 0, 0, 0, &out);
    assert(out.w[11] == 0);
    assert(out.w[0] == 1 && out.w[1] == 0);

    /* Voltage 0 -> mode 3; tone 0 -> flag1/value0. */
    lnb.w[0x28 / 4] = 1;
    lnb.w[0x2c / 4] = 0;
    lnb.w[0x4c / 4] = 0;
    oa_lnb_configuration_make(&lnb, 0, 0, 0, &out);
    assert(out.w[2] == 3 && out.w[3] == 0);
    assert(out.w[0] == 1 && out.w[1] == 0);

    /* Diseqc switch out of range: mode word stays preset 0. */
    lnb.w[0x14 / 4] = 99;
    oa_lnb_configuration_make(&lnb, 0, 0, 0, &out);
    assert(out.w[18] == 0);
    lnb.w[0x14 / 4] = 0;
    oa_lnb_configuration_make(&lnb, 0, 0, 0, &out);
    assert(out.w[18] == 0);

    /* Motor: type 1 copies position; apply_motor=true skips. */
    lnb.w[0xc / 4] = 1;
    lnb.w[0x08 / 4] = 1234;
    oa_lnb_configuration_make(&lnb, 0, 0, 0, &out);
    assert(out.w[20] == 1 && out.w[21] == 1234);
    oa_lnb_configuration_make(&lnb, 1, 0, 0, &out);
    assert(out.w[20] == 0 && out.w[21] == 0);
    /* Motor type 2 (USALS): angle only when ok. */
    lnb.w[0xc / 4] = 2;
    oa_lnb_configuration_make(&lnb, 0, 777, 1, &out);
    assert(out.w[20] == 2 && out.w[21] == 777);
    oa_lnb_configuration_make(&lnb, 0, 777, 0, &out);
    assert(out.w[20] == 2 && out.w[21] == 0);

    oa_lnb_configuration_make(NULL, 0, 0, 0, &out);
    oa_lnb_configuration_make(&lnb, 0, 0, 0, NULL);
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
    lnb_configuration_ops();
    add_from_config_ops();
    write_ops();
    synthetic();
    if (argc > 1)
        return probe_saved(argv[1]);
    puts("ok lnb db: synthetic rows, NULL words, lookup, failures");
    return 0;
}

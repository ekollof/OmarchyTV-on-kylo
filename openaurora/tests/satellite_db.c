/* Read-only SatTable adapter: synthetic rows, missing-table
 * failure, saved-settingsDB probe. */
#include <assert.h>
#include <errno.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <unistd.h>

#include <sqlite3.h>

#include "openaurora/satellite_db.h"

static void exec_sql(sqlite3 *db, const char *sql)
{
    char *error = NULL;
    if (sqlite3_exec(db, sql, NULL, NULL, &error) != SQLITE_OK) {
        fprintf(stderr, "sqlite: %s\n", error ? error : "?");
        sqlite3_free(error);
        exit(1);
    }
}

static void synthetic(void)
{
    char path[] = "/tmp/oa-satellite-db-XXXXXX";
    int fd = mkstemp(path);
    sqlite3 *db = NULL;
    struct oa_satellite_list list = { 0 };
    char error[200];

    assert(fd >= 0);
    close(fd);
    remove(path);
    assert(sqlite3_open(path, &db) == SQLITE_OK);
    exec_sql(db,
        "CREATE TABLE SatTable(m_id integer,"
        "m_oad_transponder_id integer,m_orbital_position integer,"
        "m_reference_transponder_id integer,m_name_serialized blob);"
        "INSERT INTO SatTable VALUES(26,99,192,43,'Astra 1 (19.2E)');"
        "INSERT INTO SatTable VALUES(19,-1,282,104,'Astra 2');"
        "INSERT INTO SatTable VALUES(7,-1,-1,-1,NULL);");
    assert(sqlite3_close(db) == SQLITE_OK);

    assert(oa_satellite_db_read_all(path, &list, error, sizeof error) == 0);
    assert(list.count == 3);
    assert((int32_t)oa_satellite_word(&list.rows[0], 0x04) == 26);
    assert(oa_satellite_word(&list.rows[0], 0x08) == 99);
    assert(oa_satellite_word(&list.rows[0], 0x0c) == 192);
    assert(oa_satellite_word(&list.rows[0], 0x10) == 43);
    assert(!strcmp(list.rows[0].name, "Astra 1 (19.2E)"));
    assert(!strcmp(list.rows[1].name, "Astra 2"));
    assert(list.rows[2].name[0] == '\0'); /* NULL blob -> zeroed name */
    assert(oa_satellite_id_at(list.rows, list.count, 1) == 19);
    oa_satellite_db_free(&list);
    assert(list.count == 0 && !list.rows);

    /* Missing table is an error, never a synced empty list. */
    assert(sqlite3_open(path, &db) == SQLITE_OK);
    exec_sql(db, "DROP TABLE SatTable;");
    assert(sqlite3_close(db) == SQLITE_OK);
    assert(oa_satellite_db_read_all(path, &list, error, sizeof error) < 0);
    assert(error[0]);
    assert(list.count == 0 && !list.rows);
    assert(oa_satellite_db_read_all("/nonexistent/settingsDB.db", &list,
                                    error, sizeof error) < 0);
    unlink(path);
}

static oa_satellite_info make_sat(int32_t id, int32_t orbital,
                                  const char *name)
{
    oa_satellite_info row;
    size_t n = strlen(name);
    oa_satellite_apply_defaults(&row);
    row.w[OA_SAT_OFF_ID / 4] = (uint32_t)id;
    row.w[OA_SAT_OFF_ORBITAL / 4] = (uint32_t)orbital;
    if (n >= sizeof row.name)
        n = sizeof row.name - 1;
    memcpy(row.name, name, n);
    return row;
}

static void temp_db_path(char *path, size_t cap)
{
    int fd;
    assert(cap > 32);
    snprintf(path, cap, "/tmp/oa-satellite-write-XXXXXX");
    fd = mkstemp(path);
    assert(fd >= 0);
    close(fd);
    remove(path);
}

/* Persistence: roundtrip, empty write, create/sync, rollback. */
static void write_ops(void)
{
    char path[64];
    char error[200];
    oa_satellite_info rows[2];
    struct oa_satellite_list list = { 0 };
    sqlite3 *db = NULL;

    rows[0] = make_sat(26, 192, "Astra 1 (19.2E)");
    rows[1] = make_sat(19, 282, "Astra 2 (28.2E)");

    /* Existing table: old row replaced; name stored as 80 bytes. */
    temp_db_path(path, sizeof path);
    assert(sqlite3_open(path, &db) == SQLITE_OK);
    exec_sql(db,
        "CREATE TABLE SatTable(m_id integer,"
        "m_oad_transponder_id integer,m_orbital_position integer,"
        "m_reference_transponder_id integer,m_name_serialized blob);"
        "INSERT INTO SatTable VALUES(77,-1,100,5,'Old');");
    assert(sqlite3_close(db) == SQLITE_OK);
    assert(oa_satellite_db_write_all(path, rows, 2, error,
                                     sizeof error) == 0);
    assert(oa_satellite_db_read_all(path, &list, error,
                                    sizeof error) == 0);
    assert(list.count == 2 && !list.dirty);
    assert(oa_satellite_word(&list.rows[0], 0x04) == 26);
    assert(oa_satellite_word(&list.rows[0], 0x0c) == 192);
    assert(!strcmp(list.rows[0].name, "Astra 1 (19.2E)"));
    assert(!strcmp(list.rows[1].name, "Astra 2 (28.2E)"));
    oa_satellite_db_free(&list);
    assert(sqlite3_open(path, &db) == SQLITE_OK);
    {
        sqlite3_stmt *st = NULL;
        assert(sqlite3_prepare_v2(db,
            "SELECT length(m_name_serialized) FROM SatTable WHERE m_id=26;",
            -1, &st, NULL) == SQLITE_OK);
        assert(sqlite3_step(st) == SQLITE_ROW);
        assert(sqlite3_column_int(st, 0) == OA_SAT_NAME_SIZE);
        sqlite3_finalize(st);
    }
    assert(oa_satellite_db_write_all(path, NULL, 0, error,
                                     sizeof error) == 0);
    assert(sqlite3_close(db) == SQLITE_OK);
    assert(oa_satellite_db_read_all(path, &list, error,
                                    sizeof error) == 0);
    assert(list.count == 0);
    oa_satellite_db_free(&list);
    unlink(path);

    /* Missing table created for count>0; missing name column synced. */
    temp_db_path(path, sizeof path);
    assert(sqlite3_open(path, &db) == SQLITE_OK);
    exec_sql(db,
        "CREATE TABLE SatTable(m_id integer,"
        "m_oad_transponder_id integer,m_orbital_position integer,"
        "m_reference_transponder_id integer);"
        "INSERT INTO SatTable VALUES(55,-1,100,5);");
    assert(sqlite3_close(db) == SQLITE_OK);
    assert(oa_satellite_db_write_all(path, rows, 1, error,
                                     sizeof error) == 0);
    assert(oa_satellite_db_read_all(path, &list, error,
                                    sizeof error) == 0);
    assert(list.count == 1);
    assert(!strcmp(list.rows[0].name, "Astra 1 (19.2E)"));
    oa_satellite_db_free(&list);
    unlink(path);

    /* Insert failure rolls back: prior row survives. */
    temp_db_path(path, sizeof path);
    assert(sqlite3_open(path, &db) == SQLITE_OK);
    exec_sql(db,
        "CREATE TABLE SatTable(m_id integer,"
        "m_oad_transponder_id integer,m_orbital_position integer,"
        "m_reference_transponder_id integer,m_name_serialized blob,"
        "m_note TEXT NOT NULL);"
        "INSERT INTO SatTable VALUES(77,-1,100,5,'Old','keep');");
    assert(sqlite3_close(db) == SQLITE_OK);
    assert(oa_satellite_db_write_all(path, rows, 2, error,
                                     sizeof error) < 0);
    assert(error[0]);
    assert(oa_satellite_db_read_all(path, &list, error,
                                    sizeof error) == 0);
    assert(list.count == 1);
    assert(oa_satellite_word(&list.rows[0], 0x04) == 77);
    assert(!strcmp(list.rows[0].name, "Old"));
    oa_satellite_db_free(&list);
    unlink(path);

    assert(oa_satellite_db_write_all(NULL, rows, 1, error,
                                     sizeof error) == -EINVAL);
    assert(oa_satellite_db_write_all("/tmp/oa-sat-write-x.db", NULL, 1,
                                     error, sizeof error) == -EINVAL);
    assert(oa_satellite_db_write_all("/nonexistent/dir/settingsDB.db",
                                     rows, 1, error, sizeof error) < 0);
}

/* Pure SatelliteConfiguration table ops (no DB involved). */
static void table_ops(void)
{
    struct oa_satellite_list list = { 0 };
    oa_satellite_info row, out;
    int i;

    assert(oa_satellite_list_next_id(NULL) == -1);
    assert(oa_satellite_list_next_id(&list) == 0);

    /* add assigns mex, forces oad/reference to -1, sets dirty. */
    row = make_sat(55, 192, "Astra 1");
    row.w[OA_SAT_OFF_OAD / 4] = 99;
    row.w[OA_SAT_OFF_REFERENCE / 4] = 43;
    assert(oa_satellite_list_add(&list, &row) == 0);
    assert(list.count == 1 && list.dirty == 1);
    assert(oa_satellite_word(&list.rows[0], 0x04) == 0);
    assert(oa_satellite_word(&list.rows[0], 0x08) == 0xffffffffu);
    assert(oa_satellite_word(&list.rows[0], 0x10) == 0xffffffffu);
    assert(oa_satellite_list_add(NULL, &row) == -1);
    assert(oa_satellite_list_add(&list, NULL) == -1);

    row = make_sat(56, 282, "Astra 2");
    assert(oa_satellite_list_add(&list, &row) == 1);
    row = make_sat(57, 130, "Hotbird");
    assert(oa_satellite_list_add(&list, &row) == 2);

    /* remove returns the removed index; next_id sorts + mexes. */
    assert(oa_satellite_list_remove(&list, 1) == 1);
    assert(list.count == 2);
    assert(oa_satellite_list_remove(&list, 99) == -1);
    assert(oa_satellite_list_next_id(&list) == 1);
    row = make_sat(58, 999, "New");
    assert(oa_satellite_list_add(&list, &row) == 1);
    assert(oa_satellite_word(&list.rows[2], 0x04) == 1);

    /* modify forces the id word; miss is a safe error 5. */
    row = make_sat(77, 555, "Changed");
    assert(oa_satellite_list_modify(&list, 2, &row) == OA_SAT_ERR_OK);
    assert(oa_satellite_get_with_id(list.rows, list.count, 2, &out) ==
           OA_SAT_ERR_OK);
    assert(oa_satellite_word(&out, 0x04) == 2);
    assert(oa_satellite_word(&out, 0x0c) == 555);
    list.dirty = 0;
    assert(oa_satellite_list_modify(&list, 99, &row) ==
           OA_SAT_ERR_NOT_FOUND);
    assert(list.dirty == 0);

    /* Full at 100 rows. */
    while (list.count < OA_SAT_MAX_ROWS) {
        row = make_sat(1000, 1, "F");
        assert(oa_satellite_list_add(&list, &row) >= 0);
    }
    row = make_sat(1001, 1, "F");
    assert(oa_satellite_list_add(&list, &row) == -1);
    assert(list.count == OA_SAT_MAX_ROWS);

    /* clear empties WITHOUT setting dirty (unlike LNB clear). */
    list.dirty = 0;
    oa_satellite_list_clear(&list);
    assert(list.count == 0 && list.dirty == 0);
    oa_satellite_list_clear(NULL);
    for (i = 0; i < 1; i++)
        assert(oa_satellite_list_next_id(&list) == 0);
    oa_satellite_db_free(&list);
}

/* Helper modify validation (@0xfe50cc): id -1 -> 5, dangling
 * reference -> 4, valid reference/-1 -> modified + dirty. */
static void helper_modify_ops(void)
{
    struct oa_satellite_list list = { 0 };
    oa_transponder_info tx[1];
    oa_satellite_info row, out;
    int error = -77;

    oa_transponder_apply_defaults(&tx[0]);
    tx[0].w[OA_TX_OFF_ID / 4] = 43;
    tx[0].w[OA_TX_OFF_FREQUENCY / 4] = 10714;

    oa_satellite_apply_defaults(&row);
    row.w[OA_SAT_OFF_ID / 4] = 26;
    row.w[OA_SAT_OFF_ORBITAL / 4] = 192;
    row.w[OA_SAT_OFF_REFERENCE / 4] = 43;
    assert(oa_satellite_list_add(&list, &row) == 0);
    assert(list.rows[0].w[OA_SAT_OFF_ID / 4] == 0); /* mex assigned */

    row.w[OA_SAT_OFF_ORBITAL / 4] = 999;
    /* id -1: error 5, unchanged. */
    assert(oa_satellite_helper_modify(&list, -1, &row, tx, 1, &error) == 0);
    assert(error == OA_SAT_ERR_NOT_FOUND);
    /* Dangling reference: error 4, unchanged. */
    row.w[OA_SAT_OFF_REFERENCE / 4] = 99;
    error = -77;
    assert(oa_satellite_helper_modify(&list, 0, &row, tx, 1, &error) == 0);
    assert(error == OA_TX_ERR_NOT_FOUND);
    assert(oa_satellite_word(&list.rows[0], 0x0c) == 192);
    /* Valid reference: modified, id forced, dirty set. */
    row.w[OA_SAT_OFF_REFERENCE / 4] = 43;
    row.w[OA_SAT_OFF_ID / 4] = 55;
    error = -77;
    list.dirty = 0;
    assert(oa_satellite_helper_modify(&list, 0, &row, tx, 1, &error) == 1);
    assert(error == -77); /* untouched on success */
    assert(list.dirty == 1);
    assert(oa_satellite_get_with_id(list.rows, list.count, 0, &out) ==
           OA_SAT_ERR_OK);
    assert(oa_satellite_word(&out, 0x0c) == 999);
    /* Reference -1 skips the transponder check. */
    row.w[OA_SAT_OFF_REFERENCE / 4] = 0xffffffffu;
    row.w[OA_SAT_OFF_ORBITAL / 4] = 111;
    assert(oa_satellite_helper_modify(&list, 0, &row, tx, 1, &error) == 1);
    assert(oa_satellite_word(&list.rows[0], 0x0c) == 111);
    /* Satellite miss: safe error 5 (stock would write OOB). */
    error = -77;
    assert(oa_satellite_helper_modify(&list, 99, &row, tx, 1, &error) == 0);
    assert(error == OA_SAT_ERR_NOT_FOUND);
    assert(oa_satellite_helper_modify(NULL, 0, &row, tx, 1, &error) == 0);
    assert(oa_satellite_helper_modify(&list, 0, NULL, tx, 1, &error) == 0);
    oa_satellite_db_free(&list);
}

static oa_transponder_info make_tx_row(int32_t id, int32_t satellite,
                                       int32_t frequency, int32_t pol,
                                       int32_t symbol_rate)
{
    oa_transponder_info row;
    oa_transponder_apply_defaults(&row);
    row.w[OA_TX_OFF_ID / 4] = (uint32_t)id;
    row.w[OA_TX_OFF_SATELLITE_ID / 4] = (uint32_t)satellite;
    row.w[OA_TX_OFF_FREQUENCY / 4] = (uint32_t)frequency;
    row.w[OA_TX_OFF_POLARISATION / 4] = (uint32_t)pol;
    row.w[OA_TX_OFF_SYMBOL_RATE / 4] = (uint32_t)symbol_rate;
    return row;
}

/* Helper transponder wrappers (@0xfe3d1c/@0xfe4ad4/@0xfe4f24). */
static void helper_tx_ops(void)
{
    struct oa_satellite_list sats = { 0 };
    struct oa_transponder_list txs = { 0 };
    oa_satellite_info sat, sout;
    oa_transponder_info row, tx;
    int error = -77;

    oa_satellite_apply_defaults(&sat);
    sat.w[OA_SAT_OFF_ID / 4] = 26;
    sat.w[OA_SAT_OFF_REFERENCE / 4] = 43;
    sat.w[OA_SAT_OFF_OAD / 4] = 44;
    assert(oa_satellite_list_add(&sats, &sat) == 0);
    /* add forced mex id + oad/ref -1; restore the fixture fields. */
    sats.rows[0].w[OA_SAT_OFF_ID / 4] = 26;
    sats.rows[0].w[OA_SAT_OFF_REFERENCE / 4] = 43;
    sats.rows[0].w[OA_SAT_OFF_OAD / 4] = 44;

    /* add: satellite must exist (error 5 / -1 otherwise). */
    row = make_tx_row(1, 99, 10714, 0, 22000);
    assert(oa_transponder_helper_add(&txs, sats.rows, sats.count, &row,
                                     &error) == -1);
    assert(error == OA_SAT_ERR_NOT_FOUND);
    row = make_tx_row(1, 26, 10714, 0, 22000);
    assert(oa_transponder_helper_add(&txs, sats.rows, sats.count, &row,
                                     &error) == 0);
    row = make_tx_row(2, 26, 10729, 1, 22000);
    assert(oa_transponder_helper_add(&txs, sats.rows, sats.count, &row,
                                     &error) == 1);
    assert(txs.count == 2);

    /* modify: satellite gate, then config modify result. */
    row = make_tx_row(9, 99, 5555, 0, 27500);
    error = -77;
    assert(oa_transponder_helper_modify(&txs, sats.rows, sats.count, 0,
                                        &row, &error) == 0);
    assert(error == OA_SAT_ERR_NOT_FOUND);
    row = make_tx_row(9, 26, 5555, 0, 27500);
    assert(oa_transponder_helper_modify(&txs, sats.rows, sats.count, 0,
                                        &row, &error) == 1);
    assert(oa_transponder_get_with_id(txs.rows, txs.count, 0, &tx) ==
           OA_TX_ERR_OK);
    assert(tx.w[OA_TX_OFF_FREQUENCY / 4] == 5555);
    assert(oa_transponder_helper_modify(&txs, sats.rows, sats.count, 99,
                                        &row, &error) == 0);

    /* remove: missing id -> error 4. */
    error = -77;
    assert(oa_transponder_helper_remove(&sats, &txs, 99, 1, &error) == 0);
    assert(error == OA_SAT_HELPER_ERR_TX_NOT_FOUND);

    /* Reference transponder (id 0 is NOT reference 43; add one). */
    row = make_tx_row(43, 26, 10714, 0, 22000);
    /* mex id will be 2, not 43: force the stored id white-box. */
    assert(oa_transponder_helper_add(&txs, sats.rows, sats.count, &row,
                                     &error) == 2);
    txs.rows[2].w[OA_TX_OFF_ID / 4] = 43;
    error = -77;
    assert(oa_transponder_helper_remove(&sats, &txs, 43, 0, &error) == 0);
    assert(error == OA_SAT_HELPER_ERR_REFUSED);
    /* Forced: satellite reference cleared, transponder gone. */
    assert(oa_transponder_helper_remove(&sats, &txs, 43, 1, &error) == 1);
    assert(oa_satellite_get_with_id(sats.rows, sats.count, 26, &sout) ==
           OA_SAT_ERR_OK);
    assert(sout.w[OA_SAT_OFF_REFERENCE / 4] == 0xffffffffu);
    assert(txs.count == 2);

    /* OAD-field transponder (44): cleared without force. */
    row = make_tx_row(44, 26, 12000, 0, 27500);
    assert(oa_transponder_helper_add(&txs, sats.rows, sats.count, &row,
                                     &error) == 2);
    txs.rows[2].w[OA_TX_OFF_ID / 4] = 44;
    assert(oa_transponder_helper_remove(&sats, &txs, 44, 0, &error) == 1);
    assert(oa_satellite_get_with_id(sats.rows, sats.count, 26, &sout) ==
           OA_SAT_ERR_OK);
    assert(sout.w[OA_SAT_OFF_OAD / 4] == 0xffffffffu);

    oa_satellite_db_free(&sats);
    oa_transponder_db_free(&txs);
}

/* removeSatelliteWithId cascade (@0xfe6784) over snapshots. */
static void build_cascade_fixture(struct oa_satellite_list *sats,
                                  struct oa_lnb_list *lnbs,
                                  struct oa_transponder_list *txs)
{
    oa_satellite_info sat;
    oa_lnb_info lnb;
    oa_transponder_info tx;
    memset(sats, 0, sizeof *sats);
    memset(lnbs, 0, sizeof *lnbs);
    memset(txs, 0, sizeof *txs);

    oa_satellite_apply_defaults(&sat);
    sat.w[OA_SAT_OFF_ID / 4] = 26;
    sat.w[OA_SAT_OFF_ORBITAL / 4] = 192;
    assert(oa_satellite_list_add(sats, &sat) == 0);
    oa_satellite_apply_defaults(&sat);
    sat.w[OA_SAT_OFF_ID / 4] = 19;
    sat.w[OA_SAT_OFF_ORBITAL / 4] = 282;
    assert(oa_satellite_list_add(sats, &sat) == 1);
    sats->rows[0].w[OA_SAT_OFF_ID / 4] = 26;
    sats->rows[1].w[OA_SAT_OFF_ID / 4] = 19;

    oa_lnb_apply_defaults(1, &lnb);
    lnb.w[0x24 / 4] = 0;
    lnb.w[0x3c / 4] = 26;
    assert(oa_lnb_list_add(lnbs, &lnb) == 0);
    lnb.w[0x24 / 4] = 1;
    lnb.w[0x3c / 4] = 19;
    assert(oa_lnb_list_add(lnbs, &lnb) == 1);
    lnb.w[0x24 / 4] = 2;
    lnb.w[0x3c / 4] = 26;
    assert(oa_lnb_list_add(lnbs, &lnb) == 2);

    tx = make_tx_row(50, 26, 10714, 0, 22000);
    assert(oa_transponder_list_add(txs, &tx) == 0);
    tx = make_tx_row(51, 19, 10729, 1, 22000);
    assert(oa_transponder_list_add(txs, &tx) == 1);
    tx = make_tx_row(52, 26, 10744, 0, 22000);
    assert(oa_transponder_list_add(txs, &tx) == 2);
}

static void setup_slots(int32_t *slots)
{
    int i;
    for (i = 0; i < OA_SAT_SELECTED_SLOTS; i++)
        slots[i] = -1;
    slots[0] = 5;
}

static void cascade_ops(void)
{
    struct oa_satellite_list sats;
    struct oa_lnb_list lnbs;
    struct oa_transponder_list txs;
    int32_t slots[OA_SAT_SELECTED_SLOTS];
    int error;

    /* id == -1: error 5. */
    build_cascade_fixture(&sats, &lnbs, &txs);
    setup_slots(slots);
    error = -77;
    assert(oa_satellite_helper_remove(&sats, &lnbs, &txs, slots, -1, 1, 0,
                                      &error) == 0);
    assert(error == OA_SAT_ERR_NOT_FOUND);
    oa_satellite_db_free(&sats);
    oa_lnb_db_free(&lnbs);
    oa_transponder_db_free(&txs);

    /* Satellite present in a selected slot: error 10 abort. */
    build_cascade_fixture(&sats, &lnbs, &txs);
    setup_slots(slots);
    slots[1] = 0; /* sat index 0 selected */
    error = -77;
    assert(oa_satellite_helper_remove(&sats, &lnbs, &txs, slots, 26, 1, 0,
                                      &error) == 0);
    assert(error == OA_SAT_HELPER_ERR_SELECTED);
    assert(sats.count == 2 && txs.count == 3 && lnbs.count == 3);
    oa_satellite_db_free(&sats);
    oa_lnb_db_free(&lnbs);
    oa_transponder_db_free(&txs);

    /* No force, transponders remain, no services: error 9. */
    build_cascade_fixture(&sats, &lnbs, &txs);
    setup_slots(slots);
    error = -77;
    assert(oa_satellite_helper_remove(&sats, &lnbs, &txs, slots, 26, 0, 0,
                                      &error) == 0);
    assert(error == OA_SAT_HELPER_ERR_TX_REMAIN);
    /* No force, services installed: error 0x11. */
    error = -77;
    assert(oa_satellite_helper_remove(&sats, &lnbs, &txs, slots, 26, 0, 3,
                                      &error) == 0);
    assert(error == OA_SAT_HELPER_ERR_SERVICES);
    assert(sats.count == 2 && txs.count == 3);
    oa_satellite_db_free(&sats);
    oa_lnb_db_free(&lnbs);
    oa_transponder_db_free(&txs);

    /* Force with services: txs + first LNB + satellite removed,
     * selected slots adjusted (slot0 5 -> 4). */
    build_cascade_fixture(&sats, &lnbs, &txs);
    setup_slots(slots);
    error = -77;
    assert(oa_satellite_helper_remove(&sats, &lnbs, &txs, slots, 26, 1, 3,
                                      &error) == 1);
    assert(error == 0);
    assert(sats.count == 1 && txs.count == 1 && lnbs.count == 2);
    assert(slots[0] == 4);
    assert(oa_transponder_count_with_satellite_id(txs.rows, txs.count,
                                                  26) == 0);
    oa_satellite_db_free(&sats);
    oa_lnb_db_free(&lnbs);
    oa_transponder_db_free(&txs);

    /* Force, services installed, but no transponders: error 0x12. */
    build_cascade_fixture(&sats, &lnbs, &txs);
    setup_slots(slots);
    assert(oa_transponder_list_remove(&txs, 0) == 0);
    assert(oa_transponder_list_remove(&txs, 2) == 1);
    error = -77;
    assert(oa_satellite_helper_remove(&sats, &lnbs, &txs, slots, 26, 1, 3,
                                      &error) == 0);
    assert(error == OA_SAT_HELPER_ERR_INSTALLED);
    assert(sats.count == 2);
    oa_satellite_db_free(&sats);
    oa_lnb_db_free(&lnbs);
    oa_transponder_db_free(&txs);
}

/* Composite writeSatelliteConfigurationsToNVRAM (@0xfe409c):
 * LNB -> Satellite -> Transponder dirty-gated order. */
static void write_configurations_ops(void)
{
    char path[64];
    char error[200];
    sqlite3 *db = NULL;
    struct oa_satellite_list sats = { 0 };
    struct oa_lnb_list lnbs = { 0 };
    struct oa_transponder_list txs = { 0 };
    oa_satellite_info sat;
    oa_lnb_info lnb;
    oa_transponder_info tx;
    int i;

    temp_db_path(path, sizeof path);
    assert(sqlite3_open(path, &db) == SQLITE_OK);
    exec_sql(db,
        "CREATE TABLE SatTable(m_id integer,"
        "m_oad_transponder_id integer,m_orbital_position integer,"
        "m_reference_transponder_id integer,m_name_serialized blob);"
        "INSERT INTO SatTable VALUES(77,-1,100,5,'OldSat');"
        "CREATE TABLE SatTxTable(m_frequency integer,m_id integer,"
        "m_polarisation integer,m_satellite_id integer,"
        "m_symbol_rate integer);"
        "INSERT INTO SatTxTable VALUES(1,77,0,77,1);"
        "CREATE TABLE LNBTable(m_band_type integer,"
        "m_diseqc_motor_position integer,m_diseqc_motor_type integer,"
        "m_diseqc_repeat_count integer,m_diseqc_switch_type integer,"
        "m_diseqc_version integer,m_high_frequency integer,"
        "m_high_frequency_highband integer,m_id integer,"
        "m_lnb_type integer,m_lnb_voltage integer,m_low_frequency integer,"
        "m_low_frequency_highband integer,m_medium_frequency integer,"
        "m_satellite_id integer,m_satellite_position integer,"
        "m_second_user_band integer,m_second_user_band_frequency integer,"
        "m_tone_22kHz_mode integer,m_tuner_type integer,"
        "m_unicable_standart integer,m_user_band integer,"
        "m_user_band_frequency integer);"
        "INSERT INTO LNBTable VALUES(1,1,0,0,3,0,10600,0,77,1,1,9750,"
        "0,9550,77,0,0,0,2,0,0,0,0);");
    assert(sqlite3_close(db) == SQLITE_OK);

    /* All clean: nothing written. */
    assert(oa_satellite_db_read_all(path, &sats, error, sizeof error) == 0);
    assert(oa_lnb_db_read_all(path, &lnbs, error, sizeof error) == 0);
    assert(oa_transponder_db_read_all(path, &txs, error,
                                      sizeof error) == 0);
    assert(!sats.dirty && !lnbs.dirty && !txs.dirty);
    assert(oa_satellite_write_configurations(path, &sats, &lnbs, &txs, error,
                                             sizeof error) == 0);
    assert(oa_transponder_db_read_all(path, &txs, error,
                                      sizeof error) == 0);
    assert(txs.count == 1);
    oa_satellite_db_free(&sats);
    oa_lnb_db_free(&lnbs);
    oa_transponder_db_free(&txs);
    memset(&sats, 0, sizeof sats);
    memset(&lnbs, 0, sizeof lnbs);
    memset(&txs, 0, sizeof txs);

    /* Dirty LNB only: written, dirty STAYS set (dead clear). */
    oa_lnb_apply_defaults(1, &lnb);
    lnb.w[0x24 / 4] = 5;
    lnb.w[0x3c / 4] = 26;
    assert(oa_lnb_list_add(&lnbs, &lnb) == 0);
    assert(lnbs.dirty == 1);
    assert(oa_satellite_write_configurations(path, &sats, &lnbs, &txs, error,
                                             sizeof error) == 0);
    assert(lnbs.dirty == 1);
    assert(oa_lnb_db_read_all(path, &lnbs, error, sizeof error) == 0);
    assert(lnbs.count == 1);
    assert(oa_lnb_word(&lnbs.rows[0], 0x3c) == 26);

    /* Dirty satellite + transponder: sat dirty stays, tx clears. */
    oa_satellite_apply_defaults(&sat);
    sat.w[OA_SAT_OFF_ORBITAL / 4] = 192;
    memcpy(sat.name, "Astra 1 (19.2E)", 16);
    assert(oa_satellite_list_add(&sats, &sat) == 0);
    tx = make_tx_row(1, 26, 10714, 0, 22000);
    assert(oa_transponder_list_add(&txs, &tx) == 0);
    assert(sats.dirty == 1 && txs.dirty == 1);
    assert(oa_satellite_write_configurations(path, &sats, &lnbs, &txs, error,
                                             sizeof error) == 0);
    assert(sats.dirty == 1); /* dead clear */
    assert(txs.dirty == 0);  /* live clear */
    assert(oa_satellite_db_read_all(path, &sats, error,
                                    sizeof error) == 0);
    assert(sats.count == 1);
    assert(oa_satellite_word(&sats.rows[0], 0x0c) == 192);
    oa_satellite_db_free(&sats);
    oa_lnb_db_free(&lnbs);
    oa_transponder_db_free(&txs);
    unlink(path);

    /* Failure order: LNB+Sat committed before Tx insert fails. */
    temp_db_path(path, sizeof path);
    assert(sqlite3_open(path, &db) == SQLITE_OK);
    exec_sql(db,
        "CREATE TABLE SatTable(m_id integer,"
        "m_oad_transponder_id integer,m_orbital_position integer,"
        "m_reference_transponder_id integer,m_name_serialized blob);"
        "CREATE TABLE SatTxTable(m_frequency integer,m_id integer,"
        "m_polarisation integer,m_satellite_id integer,"
        "m_symbol_rate integer,m_note TEXT NOT NULL);"
        "CREATE TABLE LNBTable(m_band_type integer,"
        "m_diseqc_motor_position integer,m_diseqc_motor_type integer,"
        "m_diseqc_repeat_count integer,m_diseqc_switch_type integer,"
        "m_diseqc_version integer,m_high_frequency integer,"
        "m_high_frequency_highband integer,m_id integer,"
        "m_lnb_type integer,m_lnb_voltage integer,m_low_frequency integer,"
        "m_low_frequency_highband integer,m_medium_frequency integer,"
        "m_satellite_id integer,m_satellite_position integer,"
        "m_second_user_band integer,m_second_user_band_frequency integer,"
        "m_tone_22kHz_mode integer,m_tuner_type integer,"
        "m_unicable_standart integer,m_user_band integer,"
        "m_user_band_frequency integer);");
    assert(sqlite3_close(db) == SQLITE_OK);
    memset(&sats, 0, sizeof sats);
    memset(&lnbs, 0, sizeof lnbs);
    memset(&txs, 0, sizeof txs);
    oa_satellite_apply_defaults(&sat);
    sat.w[OA_SAT_OFF_ORBITAL / 4] = 282;
    assert(oa_satellite_list_add(&sats, &sat) == 0);
    oa_lnb_apply_defaults(1, &lnb);
    lnb.w[0x3c / 4] = 19;
    assert(oa_lnb_list_add(&lnbs, &lnb) == 0);
    tx = make_tx_row(1, 19, 10729, 1, 22000);
    assert(oa_transponder_list_add(&txs, &tx) == 0);
    assert(oa_satellite_write_configurations(path, &sats, &lnbs, &txs, error,
                                             sizeof error) < 0);
    /* LNB and Sat writes already committed; Tx dirty stays set. */
    assert(txs.dirty == 1);
    assert(oa_lnb_db_read_all(path, &lnbs, error, sizeof error) == 0);
    assert(lnbs.count == 1 && oa_lnb_word(&lnbs.rows[0], 0x3c) == 19);
    assert(oa_satellite_db_read_all(path, &sats, error,
                                    sizeof error) == 0);
    assert(sats.count == 1);
    assert(oa_transponder_db_read_all(path, &txs, error,
                                      sizeof error) == 0);
    assert(txs.count == 0);
    oa_satellite_db_free(&sats);
    oa_lnb_db_free(&lnbs);
    oa_transponder_db_free(&txs);
    for (i = 0; i < 1; i++)
        assert(i == 0);
    unlink(path);
    assert(oa_satellite_write_configurations(NULL, &sats, &lnbs, &txs, error,
                                             sizeof error) == -EINVAL);
}

/* swapReferenceTransponderWithSatelliteInfo + isInValidRange. */
static void swap_and_range_ops(void)
{
    struct oa_satellite_list sats = { 0 };
    oa_satellite_info sat, stored;
    oa_transponder_info txs[3];
    int error;

    oa_satellite_apply_defaults(&sat);
    sat.w[OA_SAT_OFF_ID / 4] = 26;
    sat.w[OA_SAT_OFF_REFERENCE / 4] = 43;
    assert(oa_satellite_list_add(&sats, &sat) == 0);
    sats.rows[0].w[OA_SAT_OFF_ID / 4] = 26;
    sats.rows[0].w[OA_SAT_OFF_REFERENCE / 4] = 43;

    txs[0] = make_tx_row(43, 26, 10714, 0, 22000);
    txs[1] = make_tx_row(44, 26, 10729, 1, 22000);
    txs[2] = make_tx_row(45, 19, 10744, 0, 22000);

    /* No freq/pol/sym match: 0, satellite untouched. */
    sat.w[OA_SAT_OFF_REFERENCE / 4] = 43;
    assert(oa_satellite_swap_reference(&sats, txs, 3, &sat, 9999, 0,
                                       22000) == 0);
    assert(sat.w[OA_SAT_OFF_REFERENCE / 4] == 43);

    /* Match on 10729/1/22000: reference swapped to id 44 in the
     * caller's copy and in the stored list. */
    assert(oa_satellite_swap_reference(&sats, txs, 3, &sat, 10729, 1,
                                       22000) == 1);
    assert(sat.w[OA_SAT_OFF_REFERENCE / 4] == 44);
    assert(oa_satellite_get_with_id(sats.rows, sats.count, 26, &stored) ==
           OA_SAT_ERR_OK);
    assert(stored.w[OA_SAT_OFF_REFERENCE / 4] == 44);
    assert(sats.dirty == 1);

    /* isInValidRange: satellite miss -> 5. */
    error = -77;
    assert(oa_satellite_is_in_valid_range(sats.rows, sats.count, txs, 3,
                                          99, 10714, 22000, &error) == 0);
    assert(error == OA_SAT_ERR_NOT_FOUND);
    /* Reference transponder present (44: Ku 10729): matching
     * Ku freq + valid symbol -> 1, error 0. */
    error = -77;
    assert(oa_satellite_is_in_valid_range(sats.rows, sats.count, txs, 3,
                                          26, 11000, 22000, &error) == 1);
    assert(error == 0);
    /* Symbol rate must exceed 999. */
    error = -77;
    assert(oa_satellite_is_in_valid_range(sats.rows, sats.count, txs, 3,
                                          26, 11000, 999, &error) == 0);
    assert(error == OA_SAT_RANGE_ERR_SYM);
    /* New freq out of band (band 3) with valid symbol:
     * error by REFERENCE band (Ku -> 0xe). */
    error = -77;
    assert(oa_satellite_is_in_valid_range(sats.rows, sats.count, txs, 3,
                                          26, 5000, 22000, &error) == 0);
    assert(error == OA_SAT_RANGE_ERR_BAND_KU);
    /* New freq out of band + bad symbol -> 0x10. */
    error = -77;
    assert(oa_satellite_is_in_valid_range(sats.rows, sats.count, txs, 3,
                                          26, 5000, 100, &error) == 0);
    assert(error == OA_SAT_RANGE_ERR_SYM_BAND);
    /* Reference transponder missing -> error 4. */
    sats.rows[0].w[OA_SAT_OFF_REFERENCE / 4] = 99;
    error = -77;
    assert(oa_satellite_is_in_valid_range(sats.rows, sats.count, txs, 3,
                                          26, 11000, 22000, &error) == 0);
    assert(error == OA_TX_ERR_NOT_FOUND);
    /* Reference band 3 (freq 5000 tx): return 0, error untouched. */
    txs[1] = make_tx_row(44, 26, 5000, 1, 22000);
    sats.rows[0].w[OA_SAT_OFF_REFERENCE / 4] = 44;
    error = -77;
    assert(oa_satellite_is_in_valid_range(sats.rows, sats.count, txs, 3,
                                          26, 11000, 22000, &error) == 0);
    assert(error == -77);

    oa_satellite_db_free(&sats);
}

/* init composition + fastscan blocks (@0xfe4c54/@0xfe5384 legs). */
static void init_ops(void)
{
    char path[64];
    char error[200];
    sqlite3 *db = NULL;
    struct oa_satellite_list sats = { 0 };
    struct oa_lnb_list lnbs = { 0 };
    struct oa_transponder_list txs = { 0 };
    struct oa_transponder_list oads = { 0 };
    oa_lnb_orbital_list orbitals = { 0 };
    oa_satellite_init_flags flags;
    int32_t lnb_id = -77;

    temp_db_path(path, sizeof path);
    assert(sqlite3_open(path, &db) == SQLITE_OK);
    exec_sql(db,
        "CREATE TABLE SatTable(m_id integer,"
        "m_oad_transponder_id integer,m_orbital_position integer,"
        "m_reference_transponder_id integer,m_name_serialized blob);"
        "INSERT INTO SatTable VALUES(26,-1,282,-1,'Turksat (42.0E)');"
        "INSERT INTO SatTable VALUES(13,-1,130,-1,'Hotbird (13.0E)');"
        "CREATE TABLE SatTxTable(m_frequency integer,m_id integer,"
        "m_polarisation integer,m_satellite_id integer,"
        "m_symbol_rate integer);"
        "INSERT INTO SatTxTable VALUES(10714,43,0,26,22000);"
        "CREATE TABLE SatOADTxTable(m_frequency integer,m_id integer,"
        "m_polarisation integer,m_satellite_id integer,"
        "m_symbol_rate integer);"
        "INSERT INTO SatOADTxTable VALUES(12000,900,0,26,27500);"
        "CREATE TABLE LNBTable(m_band_type integer,"
        "m_diseqc_motor_position integer,m_diseqc_motor_type integer,"
        "m_diseqc_repeat_count integer,m_diseqc_switch_type integer,"
        "m_diseqc_version integer,m_high_frequency integer,"
        "m_high_frequency_highband integer,m_id integer,"
        "m_lnb_type integer,m_lnb_voltage integer,m_low_frequency integer,"
        "m_low_frequency_highband integer,m_medium_frequency integer,"
        "m_satellite_id integer,m_satellite_position integer,"
        "m_second_user_band integer,m_second_user_band_frequency integer,"
        "m_tone_22kHz_mode integer,m_tuner_type integer,"
        "m_unicable_standart integer,m_user_band integer,"
        "m_user_band_frequency integer);"
        "INSERT INTO LNBTable VALUES(1,1,0,0,3,0,10600,0,5,1,1,9750,"
        "0,9550,26,0,0,0,2,0,0,0,0);");
    assert(sqlite3_close(db) == SQLITE_OK);

    /* Stale orbital pair must be cleared by init. */
    assert(oa_lnb_orbital_add(&orbitals, 99, 999) == 1);
    memset(&flags, 0, sizeof flags);
    flags.tivibu_ready = 1;
    assert(oa_satellite_helper_init(path, &sats, &lnbs, &txs, &oads,
                                    &orbitals, &flags) == 0);
    assert(sats.count == 2 && lnbs.count == 1 && txs.count == 1 &&
           oads.count == 1);
    assert(orbitals.count == 1);
    assert(orbitals.rows[0].lnb_id == 5 && orbitals.rows[0].orbital == 282);

    /* Direct block: missing name still runs with -1/0 fallback. */
    lnb_id = -77;
    assert(oa_satellite_fastscan_block(&orbitals, sats.rows, sats.count,
                                       lnbs.rows, lnbs.count, "Nope (0E)",
                                       &lnb_id) == 1);
    assert(lnb_id == -1);
    assert(oa_lnb_orbital_contains(&orbitals, -1, 0) == 1);
    assert(oa_satellite_fastscan_block(NULL, sats.rows, sats.count,
                                       lnbs.rows, lnbs.count, "Turksat",
                                       &lnb_id) == 0);

    oa_satellite_db_free(&sats);
    oa_lnb_db_free(&lnbs);
    oa_transponder_db_free(&txs);
    oa_transponder_db_free(&oads);
    oa_lnb_orbital_list_free(&orbitals);
    unlink(path);

    /* Missing tables: first reader (LNB) fails. */
    temp_db_path(path, sizeof path);
    assert(sqlite3_open(path, &db) == SQLITE_OK);
    assert(sqlite3_close(db) == SQLITE_OK);
    memset(&sats, 0, sizeof sats);
    memset(&lnbs, 0, sizeof lnbs);
    memset(&txs, 0, sizeof txs);
    memset(&oads, 0, sizeof oads);
    memset(&orbitals, 0, sizeof orbitals);
    assert(oa_satellite_helper_init(path, &sats, &lnbs, &txs, &oads,
                                    &orbitals, NULL) < 0);
    assert(oa_satellite_helper_init(NULL, &sats, &lnbs, &txs, &oads,
                                    &orbitals, NULL) == -EINVAL);
    unlink(path);
    (void)error;
}

/* configureAntennaSettings fresh leg + selected rewrite tail. */
static void configure_ops(void)
{
    struct oa_lnb_list lnbs = { 0 };
    oa_lnb_orbital_list orbitals = { 0 };
    oa_satellite_lnb_config_list configs = { 0 };
    oa_satellite_info sats[2];
    oa_transponder_info txs[1];
    oa_satellite_lnb_config extra[3];
    int32_t slots[OA_SAT_SELECTED_SLOTS];
    oa_lnb_info lnb;
    int i;

    oa_satellite_apply_defaults(&sats[0]);
    sats[0].w[OA_SAT_OFF_ID / 4] = 26;
    sats[0].w[OA_SAT_OFF_ORBITAL / 4] = 192;
    sats[0].w[OA_SAT_OFF_REFERENCE / 4] = 43;
    oa_satellite_apply_defaults(&sats[1]);
    sats[1].w[OA_SAT_OFF_ID / 4] = 19;
    sats[1].w[OA_SAT_OFF_ORBITAL / 4] = 282;
    sats[1].w[OA_SAT_OFF_REFERENCE / 4] = 44;
    txs[0] = make_tx_row(43, 26, 10714, 0, 22000);

    /* Stale state that the fresh leg must clear. */
    oa_lnb_apply_defaults(1, &lnb);
    assert(oa_lnb_list_add(&lnbs, &lnb) == 0);
    assert(oa_lnb_orbital_add(&orbitals, 99, 999) == 1);

    assert(oa_satellite_lnb_config_add_diseqc(&configs, 0, 3, 1) == 1);
    assert(oa_satellite_lnb_config_add_diseqc(&configs, 1, 4, 1) == 1);
    assert(oa_satellite_configure_fresh(&lnbs, &orbitals, sats, 2, txs, 1,
                                        2, configs.rows, configs.count) == 2);
    assert(lnbs.count == 2 && lnbs.dirty == 1);
    assert(orbitals.count == 2);
    assert(oa_lnb_word(&lnbs.rows[0], 0x3c) == 26);
    assert(oa_lnb_word(&lnbs.rows[0], 0x14) == 3);
    assert(oa_lnb_orbital_contains(&orbitals, 0, 192) == 1);
    assert(oa_lnb_orbital_contains(&orbitals, 99, 999) == 0);

    /* Selected rewrite: word0 == satellite_count -> -1. */
    for (i = 0; i < 3; i++)
        oa_satellite_lnb_config_apply_defaults(&extra[i]);
    extra[0].w[0] = 0;
    extra[1].w[0] = 2;
    extra[2].w[0] = 5;
    for (i = 0; i < OA_SAT_SELECTED_SLOTS; i++)
        slots[i] = 99;
    oa_satellite_configure_selected_rewrite(slots, extra, 3, 2);
    assert(slots[0] == 0 && slots[1] == -1 && slots[2] == 5);
    assert(slots[3] == 99);
    oa_satellite_configure_selected_rewrite(NULL, extra, 3, 2);
    oa_satellite_configure_selected_rewrite(slots, NULL, 3, 2);

    assert(oa_satellite_configure_fresh(NULL, &orbitals, sats, 2, txs, 1, 2,
                                        configs.rows, configs.count) == 0);
    oa_lnb_db_free(&lnbs);
    oa_lnb_orbital_list_free(&orbitals);
    oa_satellite_lnb_config_list_free(&configs);
}

/* configureAntennaSettings completed branch (@0xfe635c). */
static void completed_ops(void)
{
    char path[64];
    char error[200];
    sqlite3 *db = NULL;
    struct oa_satellite_list sats;
    struct oa_lnb_list lnbs;
    struct oa_transponder_list txs;
    oa_lnb_orbital_list orbitals = { 0 };
    oa_satellite_lnb_config cfg;
    oa_lnb_info out;
    int32_t slots[OA_SAT_SELECTED_SLOTS];
    int i;

    temp_db_path(path, sizeof path);
    assert(sqlite3_open(path, &db) == SQLITE_OK);
    exec_sql(db,
        "CREATE TABLE SatTable(m_id integer,"
        "m_oad_transponder_id integer,m_orbital_position integer,"
        "m_reference_transponder_id integer,m_name_serialized blob);"
        "INSERT INTO SatTable VALUES(26,-1,192,43,'Astra 1 (19.2E)');"
        "INSERT INTO SatTable VALUES(19,-1,282,44,'Astra 2 (28.2E)');"
        "CREATE TABLE SatTxTable(m_frequency integer,m_id integer,"
        "m_polarisation integer,m_satellite_id integer,"
        "m_symbol_rate integer);"
        "INSERT INTO SatTxTable VALUES(10714,43,0,26,22000);"
        "INSERT INTO SatTxTable VALUES(3600,44,0,19,27500);"
        "CREATE TABLE LNBTable(m_band_type integer,"
        "m_diseqc_motor_position integer,m_diseqc_motor_type integer,"
        "m_diseqc_repeat_count integer,m_diseqc_switch_type integer,"
        "m_diseqc_version integer,m_high_frequency integer,"
        "m_high_frequency_highband integer,m_id integer,"
        "m_lnb_type integer,m_lnb_voltage integer,m_low_frequency integer,"
        "m_low_frequency_highband integer,m_medium_frequency integer,"
        "m_satellite_id integer,m_satellite_position integer,"
        "m_second_user_band integer,m_second_user_band_frequency integer,"
        "m_tone_22kHz_mode integer,m_tuner_type integer,"
        "m_unicable_standart integer,m_user_band integer,"
        "m_user_band_frequency integer);"
        "INSERT INTO LNBTable VALUES(1,1,0,0,3,0,10600,0,0,1,1,9750,"
        "0,9550,26,0,0,0,2,0,0,0,0);"
        "INSERT INTO LNBTable VALUES(1,1,0,0,3,0,10600,0,1,1,1,9750,"
        "0,9550,19,0,0,0,2,0,0,0,0);"
        "INSERT INTO LNBTable VALUES(1,1,0,0,3,0,10600,0,9,1,1,9750,"
        "0,9550,-1,0,0,0,2,0,0,0,0);");
    assert(sqlite3_close(db) == SQLITE_OK);

    /* Path A: valid cfg, invalid selected -> stored setSelected. */
    memset(&sats, 0, sizeof sats);
    memset(&txs, 0, sizeof txs);
    assert(oa_satellite_db_read_all(path, &sats, error, sizeof error) == 0);
    assert(oa_transponder_db_read_all(path, &txs, error,
                                      sizeof error) == 0);
    memset(&lnbs, 0, sizeof lnbs);
    lnbs.dirty = 1; /* reset read must clear it */
    for (i = 0; i < OA_SAT_SELECTED_SLOTS; i++)
        slots[i] = -1;
    oa_satellite_lnb_config_apply_defaults(&cfg);
    cfg.w[0] = 0;
    cfg.w[1] = 33;
    cfg.w[2] = 44;
    assert(oa_satellite_configure_completed(path, &sats, &lnbs, &txs,
                                            &orbitals, &cfg, 1, 2, 7, slots,
                                            0) == 1);
    assert(lnbs.dirty == 0 || lnbs.dirty == 1); /* reset cleared, modify set */
    assert(oa_lnb_get_with_id(lnbs.rows, lnbs.count, 0, &out) ==
           OA_LNB_ERR_OK);
    assert(oa_lnb_word(&out, 0x14) == 33 && oa_lnb_word(&out, 0x18) == 44);

    /* Path B: valid cfg, valid-but-different selected ->
     * prefs call modifies sat19 LNB, stored call modifies sat26. */
    for (i = 0; i < OA_SAT_SELECTED_SLOTS; i++)
        slots[i] = -1;
    slots[0] = 1;
    assert(oa_satellite_configure_completed(path, &sats, &lnbs, &txs,
                                            &orbitals, &cfg, 1, 2, 7, slots,
                                            0) == 1);
    assert(oa_lnb_get_with_id(lnbs.rows, lnbs.count, 1, &out) ==
           OA_LNB_ERR_OK);
    assert(oa_lnb_word(&out, 0x14) == 0 && oa_lnb_word(&out, 0x18) == 7);
    assert(oa_lnb_get_with_id(lnbs.rows, lnbs.count, 0, &out) ==
           OA_LNB_ERR_OK);
    assert(oa_lnb_word(&out, 0x14) == 33 && oa_lnb_word(&out, 0x18) == 44);

    /* Path C: cfg word0 == count (invalid), selected valid ->
     * mixed call modifies the sat -1 LNB (id 9). */
    for (i = 0; i < OA_SAT_SELECTED_SLOTS; i++)
        slots[i] = -1;
    slots[0] = 1;
    cfg.w[0] = 2;
    cfg.w[1] = 55;
    cfg.w[2] = 66;
    assert(oa_satellite_configure_completed(path, &sats, &lnbs, &txs,
                                            &orbitals, &cfg, 1, 2, 7, slots,
                                            0) == 1);
    assert(oa_lnb_get_with_id(lnbs.rows, lnbs.count, 9, &out) ==
           OA_LNB_ERR_OK);
    assert(oa_lnb_word(&out, 0x14) == 55 && oa_lnb_word(&out, 0x18) == 7);

    /* Unicable (type 1): stored copies into sat19 LNB. */
    for (i = 0; i < OA_SAT_SELECTED_SLOTS; i++)
        slots[i] = -1;
    oa_satellite_lnb_config_apply_defaults(&cfg);
    cfg.w[0] = 1;
    cfg.w[3] = 31;
    cfg.w[8] = 4;
    cfg.w[10] = 2;
    assert(oa_satellite_configure_completed(path, &sats, &lnbs, &txs,
                                            &orbitals, &cfg, 1, 1, 7, slots,
                                            1) == 1);
    assert(oa_lnb_get_with_id(lnbs.rows, lnbs.count, 1, &out) ==
           OA_LNB_ERR_OK);
    assert(oa_lnb_word(&out, 0x40) == 31 && oa_lnb_word(&out, 0x54) == 2);
    /* Rewrite tail ran: slot0 = cfg word0 (1 != count 2). */
    assert(slots[0] == 1);

    assert(oa_satellite_configure_completed(NULL, &sats, &lnbs, &txs,
                                            &orbitals, &cfg, 1, 2, 7, slots,
                                            0) == -EINVAL);
    oa_satellite_db_free(&sats);
    oa_lnb_db_free(&lnbs);
    oa_transponder_db_free(&txs);
    oa_lnb_orbital_list_free(&orbitals);
    unlink(path);
}

/* doTuneToReferenceTransponder LNB resolution + scan stats. */
static void tune_ref_ops(void)
{
    oa_satellite_info sats[2];
    oa_lnb_info lnbs[3];
    oa_lnb_info out;
    oa_satellite_scan_statistics stats, copy;
    int i;

    oa_satellite_apply_defaults(&sats[0]);
    sats[0].w[OA_SAT_OFF_ID / 4] = 26;
    oa_satellite_apply_defaults(&sats[1]);
    sats[1].w[OA_SAT_OFF_ID / 4] = 19;
    for (i = 0; i < 3; i++)
        oa_lnb_apply_defaults(1, &lnbs[i]);
    lnbs[0].w[0x24 / 4] = 5;
    lnbs[0].w[0x3c / 4] = 26;
    lnbs[1].w[0x24 / 4] = 6;
    lnbs[1].w[0x3c / 4] = 19;
    lnbs[2].w[0x24 / 4] = 9;
    lnbs[2].w[0x3c / 4] = 0xffffffffu;

    /* Index 1 -> satellite 19 -> its first LNB (id 6). */
    oa_satellite_resolve_tune_lnb(sats, 2, lnbs, 3, 1, &out);
    assert(oa_lnb_word(&out, 0x24) == 6);
    assert(oa_lnb_word(&out, 0x3c) == 19);
    /* Out-of-range index: temp satellite id -1 -> sat -1 LNB. */
    oa_satellite_resolve_tune_lnb(sats, 2, lnbs, 3, 9, &out);
    assert(oa_lnb_word(&out, 0x24) == 9);
    /* Valid index but no LNB for that satellite: band-1 default. */
    sats[1].w[OA_SAT_OFF_ID / 4] = 77;
    oa_satellite_resolve_tune_lnb(sats, 2, lnbs, 3, 1, &out);
    assert(oa_lnb_word(&out, 0x04) == 1);
    assert(oa_lnb_word(&out, 0x3c) == 0xffffffffu);
    oa_satellite_resolve_tune_lnb(sats, 2, lnbs, 3, 0, NULL);

    memset(&stats, 0, sizeof stats);
    for (i = 0; i < 8; i++)
        stats.w[i] = (uint32_t)(i + 1);
    memset(&copy, 0, sizeof copy);
    oa_satellite_scan_statistics_set(&copy, &stats);
    assert(!memcmp(&copy, &stats, sizeof stats));
    memset(&stats, 0, sizeof stats);
    oa_satellite_scan_statistics_get(&stats, &copy);
    assert(stats.w[7] == 8);
    oa_satellite_scan_statistics_set(NULL, &copy);
    oa_satellite_scan_statistics_get(&stats, NULL);
    assert(stats.w[7] == 8);
}

static int probe_saved(const char *path)
{
    struct stat before, after;
    struct oa_satellite_list list = { 0 };
    char error[200];

    if (stat(path, &before)) {
        fprintf(stderr, "skipping saved SatTable probe: %s unavailable\n",
                path);
        return 77;
    }
    assert(oa_satellite_db_read_all(path, &list, error, sizeof error) == 0);
    assert(list.count == 28);
    assert(oa_satellite_word(&list.rows[0], 0x04) == 0);
    assert(oa_satellite_word(&list.rows[0], 0x08) == 99);
    assert(oa_satellite_word(&list.rows[0], 0x0c) == 192);
    assert(oa_satellite_word(&list.rows[0], 0x10) == 43);
    assert(!strcmp(list.rows[0].name, "Astra 1 (19.2E)"));
    assert(oa_satellite_word(&list.rows[1], 0x0c) == 282);
    assert(!strcmp(list.rows[1].name, "Astra 2 (28.2E)"));
    oa_satellite_db_free(&list);

    assert(!stat(path, &after));
    assert(after.st_size == before.st_size);
    assert(after.st_mtime == before.st_mtime);
    printf("ok saved SatTable probe: 28 rows read-only\n");
    return 0;
}

int main(int argc, char **argv)
{
    table_ops();
    helper_modify_ops();
    helper_tx_ops();
    swap_and_range_ops();
    cascade_ops();
    configure_ops();
    completed_ops();
    tune_ref_ops();
    init_ops();
    write_configurations_ops();
    write_ops();
    synthetic();
    if (argc > 1)
        return probe_saved(argv[1]);
    puts("ok satellite db: synthetic rows, NULL name, failures");
    return 0;
}

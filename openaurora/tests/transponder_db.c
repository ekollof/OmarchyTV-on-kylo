/* SatTxTable adapter: synthetic read/write roundtrip, sync,
 * rollback, missing-table failure, saved probe. */
#include <assert.h>
#include <errno.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <unistd.h>

#include <sqlite3.h>

#include "openaurora/transponder_db.h"

static void exec_sql(sqlite3 *db, const char *sql)
{
    char *error = NULL;
    if (sqlite3_exec(db, sql, NULL, NULL, &error) != SQLITE_OK) {
        fprintf(stderr, "sqlite: %s\n", error ? error : "?");
        sqlite3_free(error);
        exit(1);
    }
}

static oa_transponder_info make_tx(int32_t id, int32_t satellite,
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

static void temp_db_path(char *path, size_t cap)
{
    int fd;
    assert(cap > 32);
    snprintf(path, cap, "/tmp/oa-transponder-db-XXXXXX");
    fd = mkstemp(path);
    assert(fd >= 0);
    close(fd);
    remove(path);
}

static const char schema_sql[] =
    "CREATE TABLE SatTxTable(m_frequency integer,m_id integer,"
    "m_polarisation integer,m_satellite_id integer,"
    "m_symbol_rate integer);";

static void synthetic_and_write(void)
{
    char path[64];
    char error[200];
    oa_transponder_info rows[2];
    struct oa_transponder_list list = { 0 };
    sqlite3 *db = NULL;

    rows[0] = make_tx(43, 0, 10714, 0, 22000);
    rows[1] = make_tx(44, 0, 10729, 1, 27500);

    temp_db_path(path, sizeof path);
    assert(sqlite3_open(path, &db) == SQLITE_OK);
    exec_sql(db, schema_sql);
    exec_sql(db, "INSERT INTO SatTxTable VALUES(1,77,0,0,1);");
    assert(sqlite3_close(db) == SQLITE_OK);

    /* Read maps DB columns into info words. */
    assert(oa_transponder_db_read_all(path, &list, error,
                                      sizeof error) == 0);
    assert(list.count == 1);
    assert(list.rows[0].w[OA_TX_OFF_ID / 4] == 77);
    assert(list.rows[0].w[OA_TX_OFF_FREQUENCY / 4] == 1);
    oa_transponder_db_free(&list);

    /* Write replaces the table; read back matches field-for-field. */
    assert(oa_transponder_db_write_all(path, rows, 2, error,
                                       sizeof error) == 0);
    assert(oa_transponder_db_read_all(path, &list, error,
                                      sizeof error) == 0);
    assert(list.count == 2);
    assert(!memcmp(&list.rows[0], &rows[0], sizeof rows[0]));
    assert(!memcmp(&list.rows[1], &rows[1], sizeof rows[1]));
    oa_transponder_db_free(&list);

    /* Empty write clears but keeps the table. */
    assert(oa_transponder_db_write_all(path, NULL, 0, error,
                                       sizeof error) == 0);
    assert(oa_transponder_db_read_all(path, &list, error,
                                      sizeof error) == 0);
    assert(list.count == 0);
    oa_transponder_db_free(&list);
    unlink(path);

    /* Missing table: created for count>0; missing column synced. */
    temp_db_path(path, sizeof path);
    assert(sqlite3_open(path, &db) == SQLITE_OK);
    exec_sql(db,
        "CREATE TABLE SatTxTable(m_frequency integer,m_id integer,"
        "m_polarisation integer,m_satellite_id integer);"
        "INSERT INTO SatTxTable VALUES(5,55,0,0);");
    assert(sqlite3_close(db) == SQLITE_OK);
    assert(oa_transponder_db_write_all(path, rows, 1, error,
                                       sizeof error) == 0);
    assert(oa_transponder_db_read_all(path, &list, error,
                                      sizeof error) == 0);
    assert(list.count == 1);
    assert(list.rows[0].w[OA_TX_OFF_SYMBOL_RATE / 4] == 22000);
    oa_transponder_db_free(&list);
    unlink(path);

    /* Insert failure rolls back: prior row survives. */
    temp_db_path(path, sizeof path);
    assert(sqlite3_open(path, &db) == SQLITE_OK);
    exec_sql(db, schema_sql);
    exec_sql(db,
        "ALTER TABLE SatTxTable ADD COLUMN m_note TEXT NOT NULL;"
        "INSERT INTO SatTxTable VALUES(9,77,0,0,1,'keep');");
    assert(sqlite3_close(db) == SQLITE_OK);
    assert(oa_transponder_db_write_all(path, rows, 2, error,
                                       sizeof error) < 0);
    assert(error[0]);
    assert(oa_transponder_db_read_all(path, &list, error,
                                      sizeof error) == 0);
    assert(list.count == 1);
    assert(list.rows[0].w[OA_TX_OFF_ID / 4] == 77);
    oa_transponder_db_free(&list);
    unlink(path);

    /* Missing table read is an error (no sync creation on read). */
    temp_db_path(path, sizeof path);
    assert(sqlite3_open(path, &db) == SQLITE_OK);
    assert(sqlite3_close(db) == SQLITE_OK);
    assert(oa_transponder_db_read_all(path, &list, error,
                                      sizeof error) < 0);
    assert(oa_transponder_db_write_all(NULL, rows, 1, error,
                                       sizeof error) == -EINVAL);
    assert(oa_transponder_db_write_all("/tmp/oa-tx-db-x.db", NULL, 1,
                                       error, sizeof error) == -EINVAL);
    unlink(path);
}

/* Pure TransponderConfiguration ops (no DB involved). */
static void table_ops(void)
{
    struct oa_transponder_list list = { 0 };
    oa_transponder_info row, out;
    int i;

    assert(oa_transponder_list_next_id(NULL) == -1);
    assert(oa_transponder_list_next_id(&list) == 0);

    /* add assigns mex id into word0 and sets dirty. */
    row = make_tx(55, 0, 10714, 0, 22000);
    assert(oa_transponder_list_add(&list, &row) == 0);
    assert(list.count == 1 && list.dirty == 1);
    assert(list.rows[0].w[OA_TX_OFF_ID / 4] == 0);
    assert(oa_transponder_list_add(NULL, &row) == -1);
    assert(oa_transponder_list_add(&list, NULL) == -1);
    row = make_tx(56, 0, 10729, 1, 22000);
    assert(oa_transponder_list_add(&list, &row) == 1);
    row = make_tx(57, 0, 10744, 0, 22000);
    assert(oa_transponder_list_add(&list, &row) == 2);

    /* remove returns the removed index; next_id sorts + mexes. */
    assert(oa_transponder_list_remove(&list, 1) == 1);
    assert(list.count == 2);
    assert(oa_transponder_list_remove(&list, 99) == -1);
    assert(oa_transponder_list_next_id(&list) == 1);
    row = make_tx(58, 0, 10800, 0, 22000);
    assert(oa_transponder_list_add(&list, &row) == 1);
    assert(list.rows[2].w[OA_TX_OFF_ID / 4] == 1);

    /* modify forces the id word; miss is error 4, no dirty. */
    row = make_tx(77, 3, 5555, 1, 27500);
    assert(oa_transponder_list_modify(&list, 2, &row) == OA_TX_ERR_OK);
    assert(oa_transponder_get_with_id(list.rows, list.count, 2, &out) ==
           OA_TX_ERR_OK);
    assert(out.w[OA_TX_OFF_ID / 4] == 2);
    assert(out.w[OA_TX_OFF_FREQUENCY / 4] == 5555);
    list.dirty = 0;
    assert(oa_transponder_list_modify(&list, 99, &row) ==
           OA_TX_ERR_NOT_FOUND);
    assert(list.dirty == 0);

    /* Full at 5000 rows (white-box count; add must refuse). */
    oa_transponder_db_free(&list);
    list.rows = malloc(OA_TX_MAX_ROWS * sizeof *list.rows);
    assert(list.rows);
    list.capacity = OA_TX_MAX_ROWS;
    for (i = 0; i < OA_TX_MAX_ROWS; i++) {
        list.rows[i] = make_tx(i, 0, 10714, 0, 22000);
    }
    list.count = OA_TX_MAX_ROWS;
    row = make_tx(9999, 0, 1, 0, 1);
    assert(oa_transponder_list_add(&list, &row) == -1);
    assert(list.count == OA_TX_MAX_ROWS);

    /* clear empties WITHOUT setting dirty. */
    list.dirty = 0;
    oa_transponder_list_clear(&list);
    assert(list.count == 0 && list.dirty == 0);
    oa_transponder_list_clear(NULL);
    oa_transponder_db_free(&list);
}

/* OAD ops + SatOADTxTable roundtrip (no dirty ever touched). */
static void oad_ops(void)
{
    struct oa_transponder_list list = { 0 };
    oa_transponder_info row, out;
    char path[64];
    char error[200];
    sqlite3 *db = NULL;

    row = make_tx(55, 5, 10714, 0, 22000);
    assert(oa_transponder_oad_add(&list, &row) == 1);
    assert(list.count == 1 && list.dirty == 0);
    assert(list.rows[0].w[OA_TX_OFF_ID / 4] == 55); /* as-is, no mex */
    row = make_tx(56, 5, 10729, 1, 22000);
    assert(oa_transponder_oad_add(&list, &row) == 1);

    /* set replaces EVERY row with the same satellite word. */
    row = make_tx(99, 5, 20000, 1, 27500);
    assert(oa_transponder_oad_set(&list, &row) == 1);
    assert(list.count == 2);
    assert(list.rows[0].w[OA_TX_OFF_ID / 4] == 99);
    assert(list.rows[1].w[OA_TX_OFF_ID / 4] == 99);
    /* set with a new satellite adds. */
    row = make_tx(60, 9, 3400, 0, 1000);
    assert(oa_transponder_oad_set(&list, &row) == 0);
    assert(list.count == 3);
    assert(oa_transponder_oad_set(NULL, &row) == -1);
    assert(oa_transponder_oad_set(&list, NULL) == -1);
    assert(list.dirty == 0);

    /* get-with-satellite-id through the info helper. */
    assert(oa_transponder_oad_get_with_satellite_id(list.rows, list.count,
                                                    9, &out) == 2);
    assert(out.w[OA_TX_OFF_ID / 4] == 60);

    /* Index-based remove is bounds-checked; clear keeps dirty. */
    assert(oa_transponder_oad_remove_at(&list, 3) == 0);
    assert(oa_transponder_oad_remove_at(&list, -1) == 0);
    assert(oa_transponder_oad_remove_at(&list, 0) == 1);
    assert(list.count == 2);
    oa_transponder_oad_clear(&list);
    assert(list.count == 0 && list.dirty == 0);
    oa_transponder_db_free(&list);

    /* SatOADTxTable write/read roundtrip into a fresh DB. */
    temp_db_path(path, sizeof path);
    assert(sqlite3_open(path, &db) == SQLITE_OK);
    assert(sqlite3_close(db) == SQLITE_OK);
    row = make_tx(43, 0, 10714, 0, 22000);
    assert(oa_transponder_db_write_oad_all(path, &row, 1, error,
                                           sizeof error) == 0);
    assert(oa_transponder_db_read_oad_all(path, &list, error,
                                          sizeof error) == 0);
    assert(list.count == 1);
    assert(!memcmp(&list.rows[0], &row, sizeof row));
    oa_transponder_db_free(&list);
    assert(sqlite3_open(path, &db) == SQLITE_OK);
    exec_sql(db, "DROP TABLE SatOADTxTable;");
    assert(sqlite3_close(db) == SQLITE_OK);
    assert(oa_transponder_db_read_oad_all(path, &list, error,
                                          sizeof error) < 0);
    unlink(path);
}

static int probe_saved(const char *path)
{
    struct stat before, after;
    struct oa_transponder_list list = { 0 };
    oa_transponder_info out;
    char error[200];

    if (stat(path, &before)) {
        fprintf(stderr, "skipping saved SatTxTable probe: %s unavailable\n",
                path);
        return 77;
    }
    assert(oa_transponder_db_read_all(path, &list, error,
                                      sizeof error) == 0);
    assert(list.count == 1364);
    assert(list.rows[0].w[OA_TX_OFF_FREQUENCY / 4] == 10714);
    assert(list.rows[0].w[OA_TX_OFF_ID / 4] == 0);
    assert(list.rows[0].w[OA_TX_OFF_SYMBOL_RATE / 4] == 22000);
    assert(oa_transponder_get_with_id(list.rows, list.count, 0, &out) ==
           OA_TX_ERR_OK);
    assert(out.w[OA_TX_OFF_FREQUENCY / 4] == 10714);
    oa_transponder_db_free(&list);

    /* Saved SatOADTxTable is empty. */
    assert(oa_transponder_db_read_oad_all(path, &list, error,
                                          sizeof error) == 0);
    assert(list.count == 0);
    oa_transponder_db_free(&list);

    assert(!stat(path, &after));
    assert(after.st_size == before.st_size);
    assert(after.st_mtime == before.st_mtime);
    printf("ok saved SatTxTable probe: 1364 rows read-only\n");
    return 0;
}

int main(int argc, char **argv)
{
    table_ops();
    oad_ops();
    synthetic_and_write();
    if (argc > 1)
        return probe_saved(argv[1]);
    puts("ok transponder db: synthetic read/write, sync, rollback");
    return 0;
}

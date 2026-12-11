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

static void synthetic(void)
{
    char path[] = "/tmp/oa-lnb-db-XXXXXX";
    int fd = mkstemp(path);
    struct oa_lnb_list list;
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
    struct oa_lnb_list list;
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
    synthetic();
    if (argc > 1)
        return probe_saved(argv[1]);
    puts("ok lnb db: synthetic rows, NULL words, lookup, failures");
    return 0;
}

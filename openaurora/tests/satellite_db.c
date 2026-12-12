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
    synthetic();
    if (argc > 1)
        return probe_saved(argv[1]);
    puts("ok satellite db: synthetic rows, NULL name, failures");
    return 0;
}

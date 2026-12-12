/* USALS longitude/latitude int tables: absent/malformed reads,
 * write/read roundtrip, saved-DB absence probe. */
#include <assert.h>
#include <errno.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <unistd.h>

#include <sqlite3.h>

#include "openaurora/usals_db.h"

static void exec_sql(sqlite3 *db, const char *sql)
{
    char *error = NULL;
    if (sqlite3_exec(db, sql, NULL, NULL, &error) != SQLITE_OK) {
        fprintf(stderr, "sqlite: %s\n", error ? error : "?");
        sqlite3_free(error);
        exit(1);
    }
}

static void temp_db_path(char *path, size_t cap)
{
    int fd;
    assert(cap > 32);
    snprintf(path, cap, "/tmp/oa-usals-db-XXXXXX");
    fd = mkstemp(path);
    assert(fd >= 0);
    close(fd);
    remove(path);
}

static void synthetic(void)
{
    char path[64];
    char error[200];
    oa_usals_info info = { -77, -88 };
    sqlite3 *db = NULL;

    /* Absent tables: returns 0, *out untouched. */
    temp_db_path(path, sizeof path);
    assert(sqlite3_open(path, &db) == SQLITE_OK);
    assert(sqlite3_close(db) == SQLITE_OK);
    assert(oa_usals_db_read(path, &info, error, sizeof error) == 0);
    assert(info.longitude10 == -77 && info.latitude10 == -88);

    /* Write creates both tables; read back roundtrips. */
    info.longitude10 = 130;
    info.latitude10 = 520;
    assert(oa_usals_db_write(path, &info, error, sizeof error) == 0);
    info.longitude10 = -77;
    info.latitude10 = -88;
    assert(oa_usals_db_read(path, &info, error, sizeof error) == 1);
    assert(info.longitude10 == 130 && info.latitude10 == 520);

    /* Malformed: two longitude rows -> 0, untouched. */
    assert(sqlite3_open(path, &db) == SQLITE_OK);
    exec_sql(db, "INSERT INTO USALSLongitude VALUES(999);");
    assert(sqlite3_close(db) == SQLITE_OK);
    info.longitude10 = -77;
    info.latitude10 = -88;
    assert(oa_usals_db_read(path, &info, error, sizeof error) == 0);
    assert(info.longitude10 == -77 && info.latitude10 == -88);
    unlink(path);

    assert(oa_usals_db_read("/nonexistent/settingsDB.db", &info, error,
                            sizeof error) < 0);
    assert(oa_usals_db_read(NULL, &info, error, sizeof error) == -EINVAL);
    assert(oa_usals_db_read(path, NULL, error, sizeof error) == -EINVAL);
    assert(oa_usals_db_write(NULL, &info, error, sizeof error) == -EINVAL);
    assert(oa_usals_db_write(path, NULL, error, sizeof error) == -EINVAL);
}

static int probe_saved(const char *path)
{
    struct stat before, after;
    oa_usals_info info = { -77, -88 };
    char error[200];
    int rc;

    if (stat(path, &before)) {
        fprintf(stderr, "skipping saved USALS probe: %s unavailable\n",
                path);
        return 77;
    }
    /* The saved settingsDB predates any USALS write: tables absent. */
    rc = oa_usals_db_read(path, &info, error, sizeof error);
    assert(rc == 0);
    assert(info.longitude10 == -77 && info.latitude10 == -88);
    assert(!stat(path, &after));
    assert(after.st_size == before.st_size);
    assert(after.st_mtime == before.st_mtime);
    printf("ok saved USALS probe: tables absent, read-only\n");
    return 0;
}

int main(int argc, char **argv)
{
    synthetic();
    if (argc > 1)
        return probe_saved(argv[1]);
    puts("ok usals db: absent/malformed untouched, write roundtrip");
    return 0;
}

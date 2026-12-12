/* settings.satellite v1 through the reloadable settings module.
 * Synthetic settingsDB only; never touches the TV. */
#include "host.h"
#include "openaurora/satellite_db.h"
#include "openaurora/services.h"

#include <assert.h>
#include <errno.h>
#include <pthread.h>
#include <sqlite3.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

static const char *db_path;

static const char *config(void *ud, const char *key, const char *def)
{
    (void)ud;
    if (!strcmp(key, "settings.db"))
        return db_path;
    if (!strcmp(key, "settings.readonly"))
        return "1";
    return def;
}

static void exec_sql(sqlite3 *db, const char *sql)
{
    char *error = NULL;
    int rc = sqlite3_exec(db, sql, NULL, NULL, &error);
    if (rc != SQLITE_OK)
        fprintf(stderr, "sqlite fixture: %s\n", error ? error : "?");
    sqlite3_free(error);
    assert(rc == SQLITE_OK);
}

static const oa_settings_satellite_iface *sat_iface(oa_host *h)
{
    const oa_settings_satellite_iface *s =
        h->api.lookup(h, OA_SVC_SETTINGS_SATELLITE, 1);
    assert(s);
    return s;
}

static void check_rows(const oa_settings_satellite_iface *sat)
{
    struct oa_satellite_list *list = NULL;
    oa_satellite_info row;

    assert(sat->read_all(NULL) == -EINVAL);
    assert(sat->read_all(&list) == 0);
    assert(list && sat->count(list) == 2);
    assert(sat->count(NULL) == 0);

    assert(sat->get_at_index(list, 0, &row) == OA_SAT_ERR_OK);
    assert(oa_satellite_word(&row, 0x04) == 26);
    assert(oa_satellite_word(&row, 0x0c) == 192);
    assert(!strcmp(row.name, "Astra 1 (19.2E)"));
    assert(sat->id_at(list, 0) == 26);
    assert(sat->id_at(list, 1) == 19);
    assert(sat->id_at(list, 2) == -1);
    assert(sat->id_at(NULL, 0) == -1);

    memset(&row, 0xa5, sizeof row);
    assert(sat->get_at_index(list, 2, &row) == OA_SAT_ERR_BAD_INDEX);
    assert(sat->get_at_index(list, -1, &row) == OA_SAT_ERR_BAD_INDEX);
    assert(row.w[0] == 0xa5a5a5a5u);
    assert(sat->get_at_index(NULL, 0, &row) == -EINVAL);
    assert(sat->get_at_index(list, 0, NULL) == -EINVAL);

    sat->release(list);
}

int main(int argc, char **argv)
{
    char dir[] = "/tmp/oa-settings-sat.XXXXXX";
    char path[256];
    sqlite3 *writer = NULL;
    oa_host *h;
    oa_mod *m;

    assert(argc == 2);
    assert(mkdtemp(dir));
    snprintf(path, sizeof path, "%s/settings.db", dir);
    db_path = path;

    assert(sqlite3_open(path, &writer) == SQLITE_OK);
    exec_sql(writer,
        "CREATE TABLE Settings(m_cec_enabled INTEGER);"
        "INSERT INTO Settings VALUES(1);"
        "CREATE TABLE SatTable(m_id integer,"
        "m_oad_transponder_id integer,m_orbital_position integer,"
        "m_reference_transponder_id integer,m_name_serialized blob);"
        "INSERT INTO SatTable VALUES(26,99,192,43,'Astra 1 (19.2E)');"
        "INSERT INTO SatTable VALUES(19,-1,282,104,'Astra 2 (28.2E)');");

    h = calloc(1, sizeof *h);
    assert(h && !oa_host_init(h, argv[1], NULL));
    h->log_level = -1;
    h->api.config_get = config;

    m = oa_module_load(h, "settings");
    assert(m && !oa_module_start(h, m));
    check_rows(sat_iface(h));

    /* Missing table: read fails, provider never syncs it back. */
    exec_sql(writer, "DROP TABLE SatTable;");
    {
        const oa_settings_satellite_iface *sat = sat_iface(h);
        struct oa_satellite_list *list = NULL;
        assert(sat->read_all(&list) < 0);
        assert(!list);
    }
    exec_sql(writer,
        "CREATE TABLE SatTable(m_id integer,"
        "m_oad_transponder_id integer,m_orbital_position integer,"
        "m_reference_transponder_id integer,m_name_serialized blob);"
        "INSERT INTO SatTable VALUES(26,99,192,43,'Astra 1 (19.2E)');"
        "INSERT INTO SatTable VALUES(19,-1,282,104,'Astra 2 (28.2E)');");
    check_rows(sat_iface(h));

    /* Restart republishes; stop removes the service. */
    assert(!oa_module_stop(h, m));
    assert(!h->api.lookup(h, OA_SVC_SETTINGS_SATELLITE, 1));
    assert(!oa_module_start(h, m));
    check_rows(sat_iface(h));
    assert(!oa_module_stop(h, m));
    assert(!oa_module_unload(h, "settings", 0));

    assert(sqlite3_close(writer) == SQLITE_OK);
    assert(!unlink(path) && !rmdir(dir));
    close(h->selfpipe[0]);
    close(h->selfpipe[1]);
    pthread_mutex_destroy(&h->post_mu);
    free(h);
    puts("ok settings.satellite: synthetic rows, at-index/id_at, "
         "no-sync failure, restart lifecycle");
    return 0;
}

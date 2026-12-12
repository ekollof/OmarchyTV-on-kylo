/* settings.transponder v1+v2 through the reloadable settings
 * module. Synthetic settingsDB only; never touches the TV. */
#include "host.h"
#include "openaurora/services.h"
#include "openaurora/transponder_db.h"

#include <assert.h>
#include <errno.h>
#include <pthread.h>
#include <sqlite3.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

static const char *db_path;
static const char *readonly_mode = "1";

static const char *config(void *ud, const char *key, const char *def)
{
    (void)ud;
    if (!strcmp(key, "settings.db"))
        return db_path;
    if (!strcmp(key, "settings.readonly"))
        return readonly_mode;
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

static const oa_settings_transponder_iface_v2 *tx_iface2(oa_host *h)
{
    const oa_settings_transponder_iface_v2 *s =
        h->api.lookup(h, OA_SVC_SETTINGS_TRANSPONDER, 2);
    assert(s);
    return s;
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

static void check_reads(const oa_settings_transponder_iface *tx)
{
    struct oa_transponder_list *list = NULL;
    struct oa_transponder_list *oad = NULL;
    oa_transponder_info row;

    assert(tx->read_all(NULL) == -EINVAL);
    assert(tx->read_all(&list) == 0);
    assert(list && tx->count(list) == 2);
    assert(tx->count(NULL) == 0);
    assert(tx->get_with_id(list, 43, &row) == OA_TX_ERR_OK);
    assert(row.w[OA_TX_OFF_FREQUENCY / 4] == 10714);
    memset(&row, 0xa5, sizeof row);
    assert(tx->get_with_id(list, 99, &row) == OA_TX_ERR_NOT_FOUND);
    assert(row.w[0] == 0xa5a5a5a5u);
    assert(tx->get_with_id(NULL, 43, &row) == -EINVAL);
    tx->release(list);

    assert(tx->read_oad_all(&oad) == 0);
    assert(oad && tx->count(oad) == 1);
    assert(tx->oad_get_with_satellite_id(oad, 0, &row) == 0);
    assert(row.w[OA_TX_OFF_ID / 4] == 900);
    assert(tx->oad_get_with_satellite_id(oad, 99, &row) == -1);
    assert(tx->oad_get_with_satellite_id(NULL, 0, &row) == -1);
    tx->release(oad);
}

static void create_tables(sqlite3 *db)
{
    exec_sql(db,
        "CREATE TABLE SatTxTable(m_frequency integer,m_id integer,"
        "m_polarisation integer,m_satellite_id integer,"
        "m_symbol_rate integer);"
        "INSERT INTO SatTxTable VALUES(10714,43,0,0,22000);"
        "INSERT INTO SatTxTable VALUES(10729,44,1,0,22000);"
        "CREATE TABLE SatOADTxTable(m_frequency integer,m_id integer,"
        "m_polarisation integer,m_satellite_id integer,"
        "m_symbol_rate integer);"
        "INSERT INTO SatOADTxTable VALUES(12000,900,0,0,27500);");
}

int main(int argc, char **argv)
{
    char dir[] = "/tmp/oa-settings-tx.XXXXXX";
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
        "INSERT INTO Settings VALUES(1);");
    create_tables(writer);

    h = calloc(1, sizeof *h);
    assert(h && !oa_host_init(h, argv[1], NULL));
    h->log_level = -1;
    h->api.config_get = config;

    m = oa_module_load(h, "settings");
    assert(m && !oa_module_start(h, m));
    check_reads(&tx_iface2(h)->base);

    /* v2 writes gated off while settings.readonly=1. */
    {
        const oa_settings_transponder_iface_v2 *tx = tx_iface2(h);
        struct oa_transponder_list *list = NULL;
        oa_transponder_info row = make_tx(5, 0, 10714, 0, 22000);
        assert(tx->write_all(&row, 1) == EROFS);
        assert(tx->write_oad_all(&row, 1) == EROFS);
        assert(tx->base.read_all(&list) == 0);
        assert(tx->flush(list) == EROFS);
        tx->base.release(list);
    }
    assert(!oa_module_stop(h, m));
    assert(!h->api.lookup(h, OA_SVC_SETTINGS_TRANSPONDER, 1));

    /* Writable restart: write/flush roundtrips for both tables. */
    readonly_mode = "0";
    assert(!oa_module_start(h, m));
    {
        const oa_settings_transponder_iface_v2 *tx = tx_iface2(h);
        struct oa_transponder_list *list = NULL;
        oa_transponder_info row = make_tx(5, 0, 10714, 0, 22000);
        sqlite3_stmt *st = NULL;

        assert(tx->write_all(&row, 1) == 0);
        assert(tx->base.read_all(&list) == 0);
        assert(tx->base.count(list) == 1);
        /* dirty flush persists an in-place edit, then clears. */
        list->rows[0].w[OA_TX_OFF_FREQUENCY / 4] = 10729;
        list->dirty = 1;
        assert(tx->flush(list) == 0);
        assert(list->dirty == 0);
        /* clean flush returns 1 without touching the DB. */
        exec_sql(writer, "DROP TABLE SatTxTable;");
        assert(tx->flush(list) == 1);
        assert(sqlite3_prepare_v2(writer,
            "SELECT count(*) FROM sqlite_master WHERE name='SatTxTable';",
            -1, &st, NULL) == SQLITE_OK);
        assert(sqlite3_step(st) == SQLITE_ROW);
        assert(sqlite3_column_int(st, 0) == 0);
        sqlite3_finalize(st);
        tx->base.release(list);
        exec_sql(writer,
            "CREATE TABLE SatTxTable(m_frequency integer,m_id integer,"
            "m_polarisation integer,m_satellite_id integer,"
            "m_symbol_rate integer);"
            "INSERT INTO SatTxTable VALUES(10714,43,0,0,22000);"
            "INSERT INTO SatTxTable VALUES(10729,44,1,0,22000);");

        /* OAD write replaces SatOADTxTable unconditionally. */
        row = make_tx(901, 1, 12000, 0, 27500);
        assert(tx->write_oad_all(&row, 1) == 0);
        assert(tx->base.read_oad_all(&list) == 0);
        assert(tx->base.count(list) == 1);
        assert(tx->base.oad_get_with_satellite_id(list, 1, &row) == 0);
        assert(row.w[OA_TX_OFF_ID / 4] == 901);
        tx->base.release(list);

        assert(tx->write_all(NULL, 1) == EINVAL);
        assert(tx->write_oad_all(NULL, 1) == EINVAL);
        assert(tx->flush(NULL) == EINVAL);
        /* Restore the OAD fixture for the read-only check below. */
        exec_sql(writer, "DROP TABLE SatOADTxTable;");
        exec_sql(writer,
            "CREATE TABLE SatOADTxTable(m_frequency integer,m_id integer,"
            "m_polarisation integer,m_satellite_id integer,"
            "m_symbol_rate integer);"
            "INSERT INTO SatOADTxTable VALUES(12000,900,0,0,27500);");
    }
    readonly_mode = "1";
    assert(!oa_module_stop(h, m));
    assert(!oa_module_start(h, m));
    check_reads(&tx_iface2(h)->base);
    assert(!oa_module_stop(h, m));
    assert(!h->api.lookup(h, OA_SVC_SETTINGS_TRANSPONDER, 1));
    assert(!oa_module_unload(h, "settings", 0));

    assert(sqlite3_close(writer) == SQLITE_OK);
    assert(!unlink(path) && !rmdir(dir));
    close(h->selfpipe[0]);
    close(h->selfpipe[1]);
    pthread_mutex_destroy(&h->post_mu);
    free(h);
    puts("ok settings.transponder: reads both tables, v2 EROFS gate/"
         "write/flush/write_oad, restart lifecycle");
    return 0;
}

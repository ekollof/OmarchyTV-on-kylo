/* settings.lnb v1+v2 through the reloadable settings module.
 * Synthetic settingsDB only; never touches the TV. */
#include "host.h"
#include "openaurora/lnb_db.h"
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

static int command(oa_host *h, const char *text)
{
    char line[80], reply[256];
    snprintf(line, sizeof line, "%s", text);
    return oa_control_command(h, line, reply, sizeof reply);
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

static const oa_settings_lnb_iface *lnb_iface(oa_host *h)
{
    const oa_settings_lnb_iface *s =
        h->api.lookup(h, OA_SVC_SETTINGS_LNB, 1);
    assert(s);
    return s;
}

static const oa_settings_lnb_iface_v2 *lnb_iface2(oa_host *h)
{
    const oa_settings_lnb_iface_v2 *s =
        h->api.lookup(h, OA_SVC_SETTINGS_LNB, 2);
    assert(s);
    return s;
}

static oa_lnb_info make_lnb_row(int32_t id, uint32_t satellite)
{
    oa_lnb_info row;
    oa_lnb_apply_defaults(1, &row);
    row.w[0x24 / 4] = (uint32_t)id;
    row.w[0x3c / 4] = satellite;
    return row;
}

static void create_lnb_table(sqlite3 *db)
{
    exec_sql(db,
        "CREATE TABLE LNBTable(m_band_type integer,"
        "m_diseqc_motor_position integer,m_diseqc_motor_type integer,"
        "m_diseqc_repeat_count integer,m_diseqc_switch_type integer,"
        "m_diseqc_version integer,m_high_frequency integer,"
        "m_high_frequency_highband integer,m_id integer,"
        "m_lnb_type integer,m_lnb_voltage integer,m_low_frequency integer,"
        "m_low_frequency_highband integer,m_medium_frequency integer,"
        "m_satellite_id integer,m_satellite_position integer,"
        "m_second_user_band integer,"
        "m_second_user_band_frequency integer,m_tone_22kHz_mode integer,"
        "m_tuner_type integer,m_unicable_standart integer,"
        "m_user_band integer,m_user_band_frequency integer);"
        "INSERT INTO LNBTable VALUES(1,1,0,0,3,0,10600,0,0,1,1,9750,"
        "24714600,9550,26,0,0,0,2,0,0,0,0);"
        "INSERT INTO LNBTable VALUES(2,9,8,7,6,5,21200,111,-3,4,5,5150,"
        "NULL,0,-1,123,5,678,NULL,9,10,11,1212);");
}

static void check_rows(const oa_settings_lnb_iface *lnb)
{
    struct oa_lnb_list *list = NULL;
    oa_lnb_info row, out;

    assert(lnb->read_all(NULL) == -EINVAL);
    assert(lnb->read_all(&list) == 0);
    assert(list && lnb->count(list) == 2);
    assert(lnb->count(NULL) == 0);

    assert(lnb->get(list, 0, &row) == 0);
    assert(oa_lnb_word(&row, 0x24) == 0);
    assert(oa_lnb_word(&row, 0x3c) == 26);
    assert(oa_lnb_word(&row, 0x1c) == 10600);
    assert(oa_lnb_word(&row, 0x34) == 24714600u);
    assert(lnb->get(list, 2, &row) == -EINVAL);
    assert(lnb->get(NULL, 0, &row) == -EINVAL);
    assert(lnb->get(list, 0, NULL) == -EINVAL);

    assert(lnb->get_with_id(list, -3, &out) == OA_LNB_ERR_OK);
    assert(oa_lnb_word(&out, 0x3c) == 0xffffffffu);
    assert(oa_lnb_word(&out, 0x34) == 0); /* NULL word read as 0 */
    memset(&out, 0xa5, sizeof out);
    assert(lnb->get_with_id(list, 99, &out) == OA_LNB_ERR_NOT_FOUND);
    assert(out.w[0] == 0xa5a5a5a5u);
    assert(lnb->get_with_id(NULL, 0, &out) == -EINVAL);
    assert(lnb->get_with_id(list, 0, NULL) == -EINVAL);

    lnb->release(list);
}

int main(int argc, char **argv)
{
    char dir[] = "/tmp/oa-settings-lnb.XXXXXX";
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
    create_lnb_table(writer);

    h = calloc(1, sizeof *h);
    assert(h && !oa_host_init(h, argv[1], NULL));
    h->log_level = -1;
    h->api.config_get = config;

    m = oa_module_load(h, "settings");
    assert(m && !oa_module_start(h, m));
    check_rows(lnb_iface(h));

    /* v2 writes are gated off while settings.readonly=1. */
    {
        const oa_settings_lnb_iface_v2 *lnb2 = lnb_iface2(h);
        struct oa_lnb_list *list = NULL;
        oa_lnb_info row = make_lnb_row(5, 44);
        assert(lnb2->write_all(&row, 1) == EROFS);
        assert(lnb2->base.read_all(&list) == 0);
        assert(lnb2->flush(list) == EROFS);
        lnb2->base.release(list);
    }

    /* Missing table: read fails and the provider must not sync it back. */
    exec_sql(writer, "DROP TABLE LNBTable;");
    {
        const oa_settings_lnb_iface *lnb = lnb_iface(h);
        struct oa_lnb_list *list = NULL;
        sqlite3_stmt *st = NULL;
        assert(lnb->read_all(&list) < 0);
        assert(!list);
        assert(sqlite3_prepare_v2(writer,
            "SELECT count(*) FROM sqlite_master WHERE name='LNBTable';",
            -1, &st, NULL) == SQLITE_OK);
        assert(sqlite3_step(st) == SQLITE_ROW);
        assert(sqlite3_column_int(st, 0) == 0);
        sqlite3_finalize(st);
    }
    create_lnb_table(writer);
    check_rows(lnb_iface(h));

    /* Restart republishes the same service. */
    assert(!oa_module_stop(h, m));
    assert(!h->api.lookup(h, OA_SVC_SETTINGS_LNB, 1));
    assert(!oa_module_start(h, m));
    check_rows(lnb_iface(h));

    /* Writable restart: v2 write_all/flush persist the held list. */
    assert(!oa_module_stop(h, m));
    readonly_mode = "0";
    assert(!oa_module_start(h, m));
    {
        const oa_settings_lnb_iface_v2 *lnb2 = lnb_iface2(h);
        struct oa_lnb_list *list = NULL;
        oa_lnb_info row = make_lnb_row(5, 44);
        sqlite3_stmt *st = NULL;

        assert(lnb2->write_all(&row, 1) == 0);
        assert(lnb2->base.read_all(&list) == 0);
        assert(list && lnb2->base.count(list) == 1);
        assert(oa_lnb_word(&list->rows[0], 0x24) == 5);
        assert(oa_lnb_word(&list->rows[0], 0x3c) == 44);

        /* flush writes only when dirty, then clears the flag. */
        row = make_lnb_row(6, 45);
        assert(oa_lnb_list_add(list, &row) == 0); /* mex of {5} */
        assert(list->dirty == 1);
        assert(lnb2->flush(list) == 0);
        assert(list->dirty == 0);
        assert(lnb2->base.count(list) == 2);

        /* Clean flush returns 1 without touching the database. */
        exec_sql(writer, "DROP TABLE LNBTable;");
        assert(lnb2->flush(list) == 1);
        assert(sqlite3_prepare_v2(writer,
            "SELECT count(*) FROM sqlite_master WHERE name='LNBTable';",
            -1, &st, NULL) == SQLITE_OK);
        assert(sqlite3_step(st) == SQLITE_ROW);
        assert(sqlite3_column_int(st, 0) == 0);
        sqlite3_finalize(st);
        lnb2->base.release(list);
        create_lnb_table(writer);

        assert(lnb2->write_all(NULL, 1) == EINVAL);
        assert(lnb2->flush(NULL) == EINVAL);
    }
    readonly_mode = "1";
    assert(!oa_module_stop(h, m));
    assert(!oa_module_start(h, m));
    check_rows(lnb_iface(h));

    /* A consumer hold pins the provider against stop. */
    {
        oa_mod *consumer = oa_module_load(h, "ticker");
        assert(consumer);
        h->cur_module = consumer->id;
        assert(h->api.lookup(h, OA_SVC_SETTINGS_LNB, 1));
        assert(command(h, "stop settings") == -1);
        h->api.release(h, OA_SVC_SETTINGS_LNB);
        h->cur_module = 0;
        assert(!oa_module_unload(h, "ticker", 0));
    }
    assert(!command(h, "stop settings"));
    assert(!h->api.lookup(h, OA_SVC_SETTINGS_LNB, 1));
    assert(!oa_module_unload(h, "settings", 0));

    assert(sqlite3_close(writer) == SQLITE_OK);
    assert(!unlink(path) && !rmdir(dir));
    close(h->selfpipe[0]);
    close(h->selfpipe[1]);
    pthread_mutex_destroy(&h->post_mu);
    free(h);
    puts("ok settings.lnb: synthetic rows, 0/6 lookup, no-sync failure, "
         "v2 EROFS gate/write/flush, restart/hold-pin lifecycle");
    return 0;
}

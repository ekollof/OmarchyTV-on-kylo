/*
 * passive_suspend — PASSIVE suspend-class assertion (see
 * NETWORK-MODE-DESIGN-2026-12-23.md suspend-contract audit).
 *
 * PASSIVE modules (settings, service_db, channels, epg, i18n,
 * audio_curve) are declared stateless/read-only for suspend
 * purposes: flag-only suspend/resume, holding no host timers.
 * This test loads each one in a fresh host, starts it, and
 * asserts the invariant across a suspend/resume cycle: the
 * host timer count owned after start is unchanged by suspend
 * and by resume, and the module returns to STARTED. A future
 * change that arms a timer in a PASSIVE module (or leaks one
 * across suspend) fails here instead of silently breaking the
 * subset-suspend contract.
 */
#include <assert.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <unistd.h>
#include "host.h"
#include "openaurora/audio_curve.h"

static char dir_path[256];
static char aq_path_buf[320];
static char settings_db[320];
static char service_db_path[320];
static char epg_path[320];

static const char *g_profile; /* explicit i18n fixture (argv[2]) */

static const char *config(void *ud, const char *key, const char *def)
{
    (void)ud;
    if (!strcmp(key, "audio_curve.aq"))
        return aq_path_buf;
    if (!strcmp(key, "audio_curve.profile"))
        return "0";
    if (!strcmp(key, "i18n.profile"))
        return g_profile;
    if (!strcmp(key, "settings.db"))
        return settings_db;
    if (!strcmp(key, "service_db.path"))
        return service_db_path;
    if (!strcmp(key, "epg.path"))
        return ""; /* empty: in-memory only, load_cache skipped */
    return def;
}

static int timer_count(oa_host *h)
{
    int n = 0;

    for (int i = 0; i < MAX_TIMERS; i++)
        if (h->timers[i].active)
            n++;
    return n;
}

static void touch(const char *path)
{
    FILE *f = fopen(path, "w");

    assert(f);
    fclose(f);
}

static void exercise(const char *modules, const char *name)
{
    oa_host h;
    oa_mod *m;
    int t0, t1, t2;

    assert(oa_host_init(&h, modules, NULL) == 0);
    h.log_level = OA_LOG_ERROR;
    h.api.config_get = config;
    m = oa_module_load(&h, name);
    assert(m);
    assert(oa_module_start(&h, m) == 0);
    t0 = timer_count(&h);
    assert(t0 == 0); /* PASSIVE: no host timers owned after start */
    assert(oa_module_suspend_all(&h) == 0);
    t1 = timer_count(&h);
    assert(t1 == t0);
    assert(oa_module_suspend_all(&h) == 0); /* repeat-safe */
    assert(oa_module_resume_all(&h) == 0);
    t2 = timer_count(&h);
    assert(t2 == t0);
    assert(m->state == OA_ST_STARTED);
    assert(oa_module_resume_all(&h) == 0); /* repeat-safe */
    assert(oa_module_unload(&h, name, 0) == 0);
    printf("ok passive_suspend: %s (timers=%d)\n", name, t0);
}

int main(int argc, char **argv)
{
    static const char *const names[] = {
        "settings", "service_db", "channels", "epg", "i18n", "audio_curve",
    };

    assert(argc == 3);
    g_profile = argv[2];
    {
        char tmpl[] = "/tmp/oa-passive-test-XXXXXX";

        assert(mkdtemp(tmpl));
        snprintf(dir_path, sizeof dir_path, "%s", tmpl);
    }
    snprintf(settings_db, sizeof settings_db, "%s/settings.db", dir_path);
    snprintf(service_db_path, sizeof service_db_path, "%s/service_db.db", dir_path);
    snprintf(epg_path, sizeof epg_path, "%s/epg.db", dir_path);
    /* Synthetic AQ fixture (pattern mirrors tests/audio_curve_module.c). */
    snprintf(aq_path_buf, sizeof aq_path_buf, "%s/aq.bin", dir_path);
    {
        uint8_t bytes[OA_AUDIO_AQ_SIZE] = {0};

        for (unsigned i = 0; i < OA_AUDIO_CURVE_POINTS; i++) {
            unsigned values[] = {100u + i, 600u + i};
            size_t offsets[] = {0x24 + 4u * i, 0x1b8 + 4u * i};

            for (unsigned j = 0; j < 2; j++) {
                bytes[offsets[j]] = (uint8_t)values[j];
                bytes[offsets[j] + 1] = (uint8_t)(values[j] >> 8);
            }
        }
        FILE *f = fopen(aq_path_buf, "wb");

        assert(f);
        assert(fwrite(bytes, 1, sizeof bytes, f) == sizeof bytes);
        assert(!fclose(f));
    }
    touch(settings_db);
    touch(epg_path);
    /* service_db reads the vendor DVB/EASI/Analog tables at start;
     * give it an empty schema (columns mirror common/service_db.c). */
    {
        char cmd[4096];

        snprintf(cmd, sizeof cmd,
                 "python3 -c \"import sqlite3; d=sqlite3.connect('%s'); "
                 "d.execute('CREATE TABLE DVBSerTable(m_id INTEGER,"
                 "m_handle INTEGER,m_channel_no INTEGER,m_lcn INTEGER,"
                 "m_type INTEGER,m_flags INTEGER,m_nid INTEGER,"
                 "m_onid INTEGER,m_tsid INTEGER,m_service_locator INTEGER,"
                 "m_video_pid INTEGER,m_audio_pid INTEGER,m_pmt_pid INTEGER,"
                 "m_pcr_pid INTEGER,m_network_type INTEGER,m_country INTEGER,"
                 "m_name_serialized BLOB,m_provider_serialized BLOB)'); "
                 "d.execute('CREATE TABLE EASISerTable(m_handle INTEGER,"
                 "m_rsn INTEGER,m_fine_tune_offset INTEGER,m_flags INTEGER,"
                 "m_name_serialized BLOB)'); "
                 "d.execute('CREATE TABLE AnalogSerTable(m_handle INTEGER,"
                 "m_channel_no INTEGER,m_lcn INTEGER,m_flags INTEGER,"
                 "m_type INTEGER,m_tv_system INTEGER,m_vps_code INTEGER,"
                 "m_aps_db_index INTEGER,m_name_serialized BLOB,"
                 "m_provider_serialized BLOB)'); d.commit()\"",
                 service_db_path);
        assert(system(cmd) == 0);
    }
    for (size_t i = 0; i < sizeof names / sizeof names[0]; i++)
        exercise(argv[1], names[i]);
    puts("ok passive_suspend: all PASSIVE modules timer-free across suspend/resume");
    return 0;
}

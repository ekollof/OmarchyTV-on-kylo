/* Per-adder default transponder contents: accessor pins,
 * end-to-end non-GCC install via the dispatch + installer,
 * and an optional saved-DB exactness probe (one documented
 * TurkSat divergence). */
#include <assert.h>
#include <errno.h>
#include <stdio.h>
#include <string.h>
#include <sys/stat.h>

#include "openaurora/default_tables.h"
#include "openaurora/default_transponders.h"

struct install_ctx {
    struct oa_satellite_list *sats;
    struct oa_transponder_list *txs;
};

static int install_hook(void *ud, const oa_default_satellite *sat)
{
    struct install_ctx *ctx = ud;
    return oa_default_install_adder(ctx->sats, ctx->txs, sat) >= 0;
}

static void accessor_pins(void)
{
    const oa_default_transponder *rows;
    size_t count = 99;
    size_t i;
    int found_turk_row = 0;
    int found_db_row = 0;

    assert(oa_default_transponder_total() == 2085);

    rows = oa_default_transponders_for_adder("addAstra1_19_2E", &count);
    assert(rows && count == 101);
    assert(rows[0].frequency == 10714 && rows[0].polarisation == 0 &&
           rows[0].symbol_rate == 22000);
    assert(rows[1].frequency == 10729 && rows[1].polarisation == 1 &&
           rows[1].symbol_rate == 22000);
    assert(rows[100].frequency == 12728 && rows[100].polarisation == 1 &&
           rows[100].symbol_rate == 22000);

    /* TurkSat: firmware row kept, saved-DB row absent. */
    rows = oa_default_transponders_for_adder("addTurkSat_42_0E", &count);
    assert(rows && count == 78);
    for (i = 0; i < count; i++) {
        if (rows[i].frequency == 11767 && rows[i].polarisation == 1 &&
            rows[i].symbol_rate == 15000)
            found_turk_row = 1;
        if (rows[i].frequency == 10980 && rows[i].polarisation == 1 &&
            rows[i].symbol_rate == 12500)
            found_db_row = 1;
    }
    assert(found_turk_row && !found_db_row);

    /* Every master adder has rows. */
    for (i = 0; i < oa_default_satellite_count(); i++) {
        const oa_default_satellite *sat = oa_default_satellite_at(i);
        size_t n = 0;
        assert(sat);
        assert(oa_default_transponders_for_adder(sat->adder, &n) != NULL);
        assert(n > 0);
    }

    /* Unknown / NULL adder. */
    count = 99;
    assert(oa_default_transponders_for_adder("addNope", &count) == NULL);
    assert(count == 0);
    assert(oa_default_transponders_for_adder(NULL, &count) == NULL);
    assert(count == 0);
    assert(oa_default_transponders_for_adder("addAstra1_19_2E", NULL) != NULL);
}

static void install_non_gcc(struct oa_satellite_list *sats,
                            struct oa_transponder_list *txs)
{
    struct oa_transponder_list oads = { 0 };
    struct install_ctx ctx = { sats, txs };
    oa_transponder_info t;
    oa_transponder_apply_defaults(&t);
    assert(oa_transponder_oad_add(&oads, &t) == 1);

    assert(oa_default_tables_load(sats, txs, &oads, 0, install_hook,
                                  &ctx) == 28);
    assert(sats->count == 28);
    assert(txs->count == 1364);
    assert(oads.count == 0);
    oa_transponder_db_free(&oads);
}

static int probe_saved(const char *path)
{
    struct stat before, after;
    struct oa_satellite_list sats = { 0 };
    struct oa_transponder_list txs = { 0 };
    struct oa_satellite_list db_sats = { 0 };
    struct oa_transponder_list db_txs = { 0 };
    size_t mismatches = 0;
    size_t si, ti;

    if (stat(path, &before)) {
        fprintf(stderr, "skipping saved default-tx probe: %s unavailable\n",
                path);
        return 77;
    }
    install_non_gcc(&sats, &txs);
    assert(oa_satellite_db_read_all(path, &db_sats, NULL, 0) == 0);
    assert(oa_transponder_db_read_all(path, &db_txs, NULL, 0) == 0);
    assert(db_sats.count == 28 && db_txs.count == 1364);

    /* Per-satellite row multisets must match exactly except
     * the single documented TurkSat divergence: firmware
     * (11767,1,15000) vs saved DB (10980,1,12500), at
     * different sequence positions. */
    for (si = 0; si < sats.count; si++) {
        int32_t sat_id = (int32_t)sats.rows[si].w[OA_SAT_OFF_ID / 4];
        int32_t db_sat_id = (int32_t)db_sats.rows[si].w[OA_SAT_OFF_ID / 4];
        size_t ours = 0, theirs = 0;
        size_t a, b;
        for (ti = 0; ti < txs.count; ti++) {
            if ((int32_t)txs.rows[ti].w[OA_TX_OFF_SATELLITE_ID / 4] == sat_id)
                ours++;
        }
        for (ti = 0; ti < db_txs.count; ti++) {
            if ((int32_t)db_txs.rows[ti].w[OA_TX_OFF_SATELLITE_ID / 4] ==
                db_sat_id)
                theirs++;
        }
        assert(ours == theirs);
        /* Multiset match with used flags over DB rows. */
        for (a = 0; a < txs.count; a++) {
            int found = 0;
            if ((int32_t)txs.rows[a].w[OA_TX_OFF_SATELLITE_ID / 4] != sat_id)
                continue;
            for (b = 0; b < db_txs.count; b++) {
                if ((int32_t)db_txs.rows[b].w[OA_TX_OFF_SATELLITE_ID / 4] !=
                        db_sat_id ||
                    db_txs.rows[b].w[OA_TX_OFF_ID / 4] == 0xffffffffu)
                    continue;
                if (db_txs.rows[b].w[OA_TX_OFF_FREQUENCY / 4] ==
                        txs.rows[a].w[OA_TX_OFF_FREQUENCY / 4] &&
                    db_txs.rows[b].w[OA_TX_OFF_POLARISATION / 4] ==
                        txs.rows[a].w[OA_TX_OFF_POLARISATION / 4] &&
                    db_txs.rows[b].w[OA_TX_OFF_SYMBOL_RATE / 4] ==
                        txs.rows[a].w[OA_TX_OFF_SYMBOL_RATE / 4]) {
                    db_txs.rows[b].w[OA_TX_OFF_ID / 4] = 0xffffffffu;
                    found = 1;
                    break;
                }
            }
            if (!found) {
                mismatches++;
                assert((int32_t)txs.rows[a].w[OA_TX_OFF_FREQUENCY / 4] ==
                           11767 &&
                       (int32_t)txs.rows[a].w[OA_TX_OFF_POLARISATION / 4] ==
                           1 &&
                       (int32_t)txs.rows[a].w[OA_TX_OFF_SYMBOL_RATE / 4] ==
                           15000);
            }
        }
        /* Any unmatched DB row must be the documented one. */
        for (b = 0; b < db_txs.count; b++) {
            if ((int32_t)db_txs.rows[b].w[OA_TX_OFF_SATELLITE_ID / 4] !=
                    db_sat_id ||
                db_txs.rows[b].w[OA_TX_OFF_ID / 4] == 0xffffffffu)
                continue;
            mismatches++;
            assert((int32_t)db_txs.rows[b].w[OA_TX_OFF_FREQUENCY / 4] ==
                       10980 &&
                   (int32_t)db_txs.rows[b].w[OA_TX_OFF_POLARISATION / 4] ==
                       1 &&
                   (int32_t)db_txs.rows[b].w[OA_TX_OFF_SYMBOL_RATE / 4] ==
                       12500);
        }
    }
    /* One ours-only row + one db-only row (TurkSat). */
    assert(mismatches == 2);
    assert(!stat(path, &after));
    assert(after.st_size == before.st_size);
    assert(after.st_mtime == before.st_mtime);

    oa_satellite_db_free(&sats);
    oa_transponder_db_free(&txs);
    oa_satellite_db_free(&db_sats);
    oa_transponder_db_free(&db_txs);
    printf("ok saved default-tx probe: exact except TurkSat row, "
           "read-only\n");
    return 0;
}

int main(int argc, char **argv)
{
    struct oa_satellite_list sats = { 0 };
    struct oa_transponder_list txs = { 0 };
    ssize_t turk;
    size_t count = 0;
    size_t i, seen = 0;

    accessor_pins();

    /* Installer NULL safety. */
    assert(oa_default_install_adder(NULL, &txs, NULL) == -1);
    assert(oa_default_install_adder(&sats, NULL, NULL) == -1);
    assert(oa_default_install_adder(&sats, &txs, NULL) == -1);
    assert(sats.count == 0 && txs.count == 0);

    /* End-to-end non-GCC install. */
    install_non_gcc(&sats, &txs);
    turk = oa_satellite_index_for_name(sats.rows, sats.count,
                                       "Turksat (42.0E)");
    assert(turk >= 0);
    {
        int32_t turk_id = (int32_t)sats.rows[turk].w[OA_SAT_OFF_ID / 4];
        for (i = 0; i < txs.count; i++) {
            if ((int32_t)txs.rows[i].w[OA_TX_OFF_SATELLITE_ID / 4] == turk_id)
                seen++;
        }
        assert(seen == 78);
        (void)count;
    }
    oa_satellite_db_free(&sats);
    oa_transponder_db_free(&txs);

    puts("ok default transponders: 2085 rows, install 28/1364, pins");
    if (argc > 1)
        return probe_saved(argv[1]);
    return 0;
}

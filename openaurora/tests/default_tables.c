/* Default table provider dispatch: list selection/order,
 * clear-before-adders, satellite header pins (incl. the
 * ExpressAT 560 anomaly and Thor -10). */
#include <assert.h>
#include <errno.h>
#include <stdio.h>
#include <string.h>

#include "openaurora/default_tables.h"

struct recorder {
    const char *adders[80];
    size_t count;
};

static int recording_adder(void *ud, const oa_default_satellite *sat)
{
    struct recorder *r = ud;
    assert(r->count < sizeof r->adders / sizeof r->adders[0]);
    r->adders[r->count++] = sat->adder;
    return 1;
}

static void seed_lists(struct oa_satellite_list *sats,
                       struct oa_transponder_list *txs,
                       struct oa_transponder_list *oads)
{
    oa_satellite_info s;
    oa_transponder_info t;
    oa_satellite_apply_defaults(&s);
    oa_transponder_apply_defaults(&t);
    assert(oa_satellite_list_add(sats, &s) == 0);
    assert(oa_transponder_list_add(txs, &t) == 0);
    assert(oa_transponder_oad_add(oads, &t) == 1);
}

int main(void)
{
    struct oa_satellite_list sats = { 0 };
    struct oa_transponder_list txs = { 0 };
    struct oa_transponder_list oads = { 0 };
    struct recorder rec;
    const oa_default_satellite *sat;
    size_t i;

    /* Master table + list sizes. */
    assert(oa_default_satellite_count() == 71);
    assert(oa_default_nongcc_count() == 28);
    assert(oa_default_gcc_count() == 69);
    assert(oa_default_satellite_at(71) == NULL);
    assert(oa_default_satellite_by_adder("addNoSuchAdder") == NULL);
    assert(oa_default_satellite_by_adder(NULL) == NULL);

    /* Header pins: DB-validated rows and anomalies. */
    sat = oa_default_satellite_by_adder("addAstra1_19_2E");
    assert(sat && sat->orbital10 == 192 &&
           strcmp(sat->name, "Astra 1 (19.2E)") == 0);
    sat = oa_default_satellite_by_adder("addExpressAT_1_56_0E");
    assert(sat && sat->orbital10 == 560); /* stock imm 56 anomaly */
    sat = oa_default_satellite_by_adder("addThor_0_8W");
    assert(sat && sat->orbital10 == -10);
    sat = oa_default_satellite_by_adder("addHispasat_30_0W");
    assert(sat && sat->orbital10 == -300);
    sat = oa_default_satellite_by_adder("addAmos_2_3_4_0_W");
    assert(sat && strcmp(sat->name, "Amos 2/3 (4.0W)") == 0);
    /* Every master row has a name and a plausible orbital. */
    for (i = 0; i < oa_default_satellite_count(); i++) {
        sat = oa_default_satellite_at(i);
        assert(sat && sat->adder[0] && sat->name[0]);
        assert(sat->orbital10 >= -1800 && sat->orbital10 <= 1800);
        assert(oa_default_satellite_by_adder(sat->adder) == sat);
    }

    /* Non-GCC load: clears first, then 28 adders in stock
     * order (Astra1 first, Yamal401 last). */
    seed_lists(&sats, &txs, &oads);
    memset(&rec, 0, sizeof rec);
    assert(oa_default_tables_load(&sats, &txs, &oads, 0,
                                  recording_adder, &rec) == 28);
    assert(sats.count == 0 && txs.count == 0 && oads.count == 0);
    assert(rec.count == 28);
    assert(strcmp(rec.adders[0], "addAstra1_19_2E") == 0);
    assert(strcmp(rec.adders[27], "addYamal401_90_0E_CBand") == 0);
    assert(strcmp(rec.adders[14], "addEutelsat_36A_36B_36_0E") == 0);
    assert(strcmp(rec.adders[15], "addEutelSat_36B_36_0E") == 0);
    assert(strcmp(rec.adders[21], "addEutelSat_KaSat_9_0E") == 0);

    /* GCC load: 69 adders, ABS1 C first, Yamal202 last; the
     * two non-GCC-only loaders never appear. */
    seed_lists(&sats, &txs, &oads);
    memset(&rec, 0, sizeof rec);
    assert(oa_default_tables_load(&sats, &txs, &oads, 1,
                                  recording_adder, &rec) == 69);
    assert(rec.count == 69);
    assert(strcmp(rec.adders[0], "addABS1_75_0E_CBand") == 0);
    assert(strcmp(rec.adders[68], "addYamal202_49_0E") == 0);
    for (i = 0; i < rec.count; i++) {
        assert(strcmp(rec.adders[i], "addEutelsat_36A_36B_36_0E") != 0);
        assert(strcmp(rec.adders[i], "addEutelSat_KaSat_9_0E") != 0);
    }

    /* NULL hook: clears only, returns 0. */
    seed_lists(&sats, &txs, &oads);
    assert(oa_default_tables_load(&sats, &txs, &oads, 1, NULL, NULL) == 0);
    assert(sats.count == 0 && txs.count == 0 && oads.count == 0);

    /* NULL lists rejected. */
    assert(oa_default_tables_load(NULL, &txs, &oads, 0,
                                  recording_adder, &rec) == -EINVAL);
    assert(oa_default_tables_load(&sats, NULL, &oads, 0,
                                  recording_adder, &rec) == -EINVAL);
    assert(oa_default_tables_load(&sats, &txs, NULL, 0,
                                  recording_adder, &rec) == -EINVAL);

    oa_satellite_db_free(&sats);
    oa_transponder_db_free(&txs);
    oa_transponder_db_free(&oads);
    puts("ok default tables: dispatch order, clears, header pins");
    return 0;
}

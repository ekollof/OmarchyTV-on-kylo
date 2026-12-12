/* Default satellite/transponder table provider dispatch;
 * see default_tables.h. Satellite rows: 71 unique adders
 * (GCC list order, then the two non-GCC-only loaders). */
#include "openaurora/default_tables.h"

#include <errno.h>
#include <string.h>

#include "openaurora/default_transponders.h"

static const oa_default_satellite default_satellites[] = {
    { "addABS1_75_0E_CBand", "ABS1 (75.0E) - C", 750 },
    { "addABS1_75_0E_KuBand", "ABS1 (75.0E) - Ku", 750 },
    { "addAmos_2_3_4_0_W", "Amos 2/3 (4.0W)", -40 },
    { "addAstra1_19_2E", "Astra 1 (19.2E)", 192 },
    { "addAstra2_28_2E", "Astra 2 (28.2E)", 282 },
    { "addAstra3_23_5E", "Astra 3 (23.5E)", 235 },
    { "addAstra5B_31_5E", "Astra 5B (31.5E)", 315 },
    { "addArabsat5A_30_5E_CBand", "Arabsat 5A (30.5E)-C", 305 },
    { "addArabsat5A_30_5E_KuBand", "Arabsat 5A (30.5E)-Ku", 305 },
    { "addAsiasat2_100_5E_CBand", "Asiasat2 (100.5E) - C", 1005 },
    { "addAsiasat2_100_5E_KuBand", "Asiasat2 (100.5E) - Ku", 1005 },
    { "addAsiasat3S_105_5E_CBand", "Asiasat3S (105.5E) - C", 1055 },
    { "addAsiasat3S_105_5E_KuBand", "Asiasat3S (105.5E) - Ku", 1055 },
    { "addAtlanticBird_3_5_0W_CBand", "Atlantic Bird 3 (5.0W) - C", -50 },
    { "addAtlanticBird_4A_7_0W", "Atlantic Bird 4A (7.0W)", -70 },
    { "addEutelSat_5_West_A_5_0W_KuBand", "Eutelsat 5 West A (5.0W) - Ku", -50 },
    { "addEutelSat_12_West_A_12_5W", "Eutelsat 12 West A (12.5W)", -125 },
    { "addEutelsat_28A_28_2E", "Eutelsat 28A (28.2E)", 282 },
    { "addEutelsat_33A_33_0E", "Eutelsat 33A (33.0E)", 330 },
    { "addEutelsat_9B_9_0E", "Eutelsat 9B (9.0E)", 90 },
    { "addEutelSat_Sesat_1_16_0E", "Eutelsat Sesat 1 (16.0E)", 160 },
    { "addEutelSat_W2_10_0E_CBand", "Eutelsat W2 (10.0E) - C", 100 },
    { "addEutelSat_10A_10_0E_KuBand", "Eutelsat 10A (10.0E) - Ku", 100 },
    { "addEutelSat_W5_70_5E", "Eutelsat W5 (70.5E)", 705 },
    { "addEutelSat_7A_7_0E", "Eutelsat 7A (7.0E)", 70 },
    { "addEutelSat_36B_36_0E", "Eutelsat 36B (36.0E)", 360 },
    { "addExpressAT_1_56_0E", "Express AT1 (56.0E)", 560 },
    { "addHellasSat_2_39_0E", "Hellas Sat2 (39.0E)", 390 },
    { "addHispasat_30_0W", "Hispasat (30.0W)", -300 },
    { "addHotbird_13_0E", "Hotbird (13.0E)", 130 },
    { "addInsat2E_83_0E", "Insat2E (83.0E)", 830 },
    { "addInsat_3A_93_5E", "Insat3A (93.5E)", 935 },
    { "addInsat_3C_74_0E", "Insat3C (74.0E)", 740 },
    { "addInsat_4B_93_5E_CBand", "Insat 4B (93.5) - C", 935 },
    { "addInsat_4B_93_5E_KuBand", "Insat 4B (93.5) - Ku", 935 },
    { "addIntelsat_7_10_68_5E_CBand", "Intelsat 7/10 (68.5E) - C", 685 },
    { "addIntelsat_7_10_68_5E_KuBand", "Intelsat 7/10 (68.5E) - Ku", 685 },
    { "addIntelsat902_62_0E_CBand", "Intelsat902 (62.0E) - C", 620 },
    { "addIntelsat902_62_0E_KuBand", "Intelsat902 (62.0E) - Ku", 620 },
    { "addIntelsat904_60_0E_CBand", "Intelsat904 (60.0E) - C", 600 },
    { "addIntelsat904_60_0E_KuBand", "Intelsat904 (60.0E) - Ku", 600 },
    { "addIntelsat906_64_2E_CBand", "Intelsat906 (64.2E) - C", 642 },
    { "addIntelsat906_64_2E_KuBand", "Intelsat906 (64.2E) - Ku", 642 },
    { "addIntelsat_15_85_1E", "Intelsat 15 (85.1E)", 851 },
    { "addMeasat3_91_5E_CBand", "Measat3 (91.5) - C", 915 },
    { "addMeasat3_91_5E_KuBand", "Measat3 (91.5) - Ku", 915 },
    { "addNilesat_7_0W", "Nilesat (7.0W)", -70 },
    { "addNoorsat1_25_5E", "Noorsat1 (25.5E)", 255 },
    { "addNoorsat2_7_2W", "Noorsat2 (7.2W)", -72 },
    { "addNoorsat3_8_0W", "Noorsat3 (8.0W)", -80 },
    { "addNSS6_95_0E", "NSS 6 (95.0E)", 950 },
    { "addNSS7_22_0W_CBand", "NSS 7 (22.0W) - C", -220 },
    { "addNSS7_22_0W_KuBand", "NSS 7 (22.0W) - Ku", -220 },
    { "addNSS12_57_0E_CBand", "Nss12 (57.0E) - C", 570 },
    { "addNSS12_57_0E_KuBand", "Nss12 (57.0E) - Ku", 570 },
    { "addOptusD1_160_0E", "Optus D1 (160.0E)", 1600 },
    { "addPaksat_38_0E_CBand", "Paksat (38.0E) - C", 380 },
    { "addPaksat_38_0E_KuBand", "Paksat (38.0E) - Ku", 380 },
    { "addSirius_4_4_8E", "Sirius 4 (4.8E)", 48 },
    { "addST1_88_0E_CBand", "ST1 (88.0E) - C", 880 },
    { "addST1_88_0E_KuBand", "ST1 (88.0E) - Ku", 880 },
    { "addTelstar12_15_0E", "Telstar12 (15.0E)", 150 },
    { "addThaicom5_78_5E_CBand", "Thaicom5 (78.5E) -C", 785 },
    { "addThaicom5_78_5E_KuBand", "Thaicom5 (78.5E) -Ku", 785 },
    { "addThor_0_8W", "Thor (0.8W)", -10 },
    { "addTurkSat_42_0E", "Turksat (42.0E)", 420 },
    { "addYamal401_90_0E_CBand", "Yamal401 (90.0E) - C", 900 },
    { "addYamal201_90_0E_KuBand", "Yamal201 (90.0E) - Ku", 900 },
    { "addYamal202_49_0E", "Yamal202 (49.0E)", 490 },
    { "addEutelsat_36A_36B_36_0E", "Eutelsat 36A/36B (36.0E)", 360 },
    { "addEutelSat_KaSat_9_0E", "Eutelsat Kasat 9A (9.0E)", 90 },
};

static const size_t default_nongcc_order[] = {
    3, 4, 5, 6, 7, 8, 14, 15, 16, 17, 18, 19, 20, 24, 69, 25, 26, 27, 28, 29, 43, 70, 46, 55, 58, 64, 65, 66
};

static const size_t default_gcc_order[] = {
    0, 1, 2, 3, 4, 5, 6, 7,
    8, 9, 10, 11, 12, 13, 14, 15,
    16, 17, 18, 19, 20, 21, 22, 23,
    24, 25, 26, 27, 28, 29, 30, 31,
    32, 33, 34, 35, 36, 37, 38, 39,
    40, 41, 42, 43, 44, 45, 46, 47,
    48, 49, 50, 51, 52, 53, 54, 55,
    56, 57, 58, 59, 60, 61, 62, 63,
    64, 65, 66, 67, 68,
};

size_t oa_default_satellite_count(void)
{
    return sizeof default_satellites / sizeof default_satellites[0];
}

const oa_default_satellite *oa_default_satellite_at(size_t index)
{
    if (index >= oa_default_satellite_count())
        return NULL;
    return &default_satellites[index];
}

const oa_default_satellite *oa_default_satellite_by_adder(const char *adder)
{
    size_t i;
    if (!adder)
        return NULL;
    for (i = 0; i < oa_default_satellite_count(); i++) {
        if (strcmp(default_satellites[i].adder, adder) == 0)
            return &default_satellites[i];
    }
    return NULL;
}

size_t oa_default_nongcc_count(void)
{
    return sizeof default_nongcc_order / sizeof default_nongcc_order[0];
}

size_t oa_default_gcc_count(void)
{
    return sizeof default_gcc_order / sizeof default_gcc_order[0];
}

int oa_default_tables_load(struct oa_satellite_list *sats,
                           struct oa_transponder_list *txs,
                           struct oa_transponder_list *oads,
                           int gcc_enabled, oa_default_adder_fn adder,
                           void *ud)
{
    const size_t *order;
    size_t count;
    size_t i;
    int invoked = 0;

    if (!sats || !txs || !oads)
        return -EINVAL;
    oa_transponder_list_clear(txs);
    oa_satellite_list_clear(sats);
    oa_transponder_oad_clear(oads);
    if (!adder)
        return 0;
    order = gcc_enabled ? default_gcc_order : default_nongcc_order;
    count = gcc_enabled ? oa_default_gcc_count() : oa_default_nongcc_count();
    for (i = 0; i < count; i++) {
        if (adder(ud, &default_satellites[order[i]]) != 0)
            invoked++;
    }
    return invoked;
}

int oa_default_install_adder(struct oa_satellite_list *sats,
                             struct oa_transponder_list *txs,
                             const oa_default_satellite *sat)
{
    oa_satellite_info row;
    const oa_default_transponder *rows;
    size_t count = 0;
    size_t i;
    size_t name_len;
    ssize_t index;
    int32_t satellite_id;

    if (!sats || !txs || !sat)
        return -1;
    oa_satellite_apply_defaults(&row);
    row.w[OA_SAT_OFF_ORBITAL / 4] = (uint32_t)sat->orbital10;
    name_len = strlen(sat->name);
    if (name_len >= sizeof row.name)
        name_len = sizeof row.name - 1;
    memcpy(row.name, sat->name, name_len);
    if (oa_satellite_list_add(sats, &row) < 0)
        return -1;
    index = oa_satellite_index_for_name(sats->rows, sats->count, sat->name);
    if (index < 0)
        return -1;
    satellite_id = (int32_t)sats->rows[index].w[OA_SAT_OFF_ID / 4];

    rows = oa_default_transponders_for_adder(sat->adder, &count);
    for (i = 0; i < count; i++) {
        oa_transponder_info tx;
        oa_transponder_apply_defaults(&tx);
        tx.w[OA_TX_OFF_SATELLITE_ID / 4] = (uint32_t)satellite_id;
        tx.w[OA_TX_OFF_FREQUENCY / 4] = (uint32_t)rows[i].frequency;
        tx.w[OA_TX_OFF_POLARISATION / 4] = (uint32_t)rows[i].polarisation;
        tx.w[OA_TX_OFF_SYMBOL_RATE / 4] = (uint32_t)rows[i].symbol_rate;
        if (oa_transponder_list_add(txs, &tx) < 0)
            return -1;
    }
    return satellite_id;
}

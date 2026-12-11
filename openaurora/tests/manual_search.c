/* ManualInstallationDialog catalogue + fine-tune gate +
 * initial-selection mapping. Pins recovered from initialiseFields
 * @0xe02c80 and doNavigateFineTuneMenu @0xd26b54. */
#include <assert.h>
#include <errno.h>
#include <stdio.h>
#include <string.h>

#include "openaurora/manual_search.h"

static void expect_box(const oa_manual_search_flags *f,
                       const int *ids, const char *const *labels,
                       int count)
{
    oa_manual_search_row rows[8];
    int n = oa_manual_search_box_a(f, rows, 8);
    assert(n == count);
    for (int i = 0; i < count; i++) {
        assert(rows[i].id == ids[i]);
        assert(!strcmp(rows[i].label, labels[i]));
    }
}

int main(void)
{
    oa_manual_search_flags f;
    oa_manual_search_row rows[8];
    memset(&f, 0, sizeof f);

    assert(oa_manual_search_box_a(NULL, rows, 8) == -EINVAL);
    assert(oa_manual_search_box_b(NULL, 8) == -EINVAL);
    assert(oa_manual_search_box_c(NULL, rows, 8) == -EINVAL);

    /* Fine-tune mode: box A holds only satellite search. */
    f.fine_tune = 1;
    {
        const int ids[] = { 3 };
        const char *const labels[] = { "SATELLITE_SEARCH" };
        expect_box(&f, ids, labels, 1);
    }
    f.fine_tune = 0;

    /* No terrestrial/cable support flags: digital only. */
    {
        const int ids[] = { 0 };
        const char *const labels[] = { "DIGITAL_STR" };
        expect_box(&f, ids, labels, 1);
    }

    /* f_115 only: terrestrial (+ satellite twice: direct append and
     * the shared tail append — vendor duplicate preserved). */
    f.f_115 = 1;
    f.f_a6d7 = 1;
    {
        const int ids[] = { 0, 3, 3 };
        const char *const labels[] = { "SEARCH_TYPE_TERRESTRIAL",
                                       "SATELLITE_SEARCH",
                                       "SATELLITE_SEARCH" };
        expect_box(&f, ids, labels, 3);
    }
    /* DIXONS-eng literal override. */
    f.dixons_eng = 1;
    {
        const int ids[] = { 0, 3, 3 };
        const char *const labels[] = { "Digital Aerial",
                                       "SATELLITE_SEARCH",
                                       "SATELLITE_SEARCH" };
        expect_box(&f, ids, labels, 3);
        assert(oa_manual_search_box_a(&f, rows, 8) == 3 &&
               rows[0].is_literal == 1);
    }
    f.dixons_eng = 0;
    f.f_115 = 0;
    f.f_a6d7 = 0;

    /* f_116 set, no a6da: analogue only when a705. */
    f.f_116 = 1;
    f.f_a705 = 1;
    {
        const int ids[] = { 2 };
        const char *const labels[] = { "ANALOGUE_STR" };
        expect_box(&f, ids, labels, 1);
    }
    /* a6da set: terrestrial; a6d9 adds cable. */
    f.f_a6da = 1;
    f.f_a6d9 = 1;
    {
        const int ids[] = { 0, 1, 2 };
        const char *const labels[] = { "SEARCH_TYPE_TERRESTRIAL",
                                       "SEARCH_TYPE_CABLE",
                                       "ANALOGUE_STR" };
        expect_box(&f, ids, labels, 3);
    }
    f.dixons_eng = 1;
    {
        const int ids[] = { 0, 1, 2 };
        const char *const labels[] = { "Digital Aerial",
                                       "Digital Cable", "ANALOGUE_STR" };
        expect_box(&f, ids, labels, 3);
    }

    /* Boxes B-E. */
    assert(oa_manual_search_box_b(rows, 8) == 2 && rows[0].id == 0 &&
           !strcmp(rows[0].label, "C_BAND_STR") && rows[1].id == 1);
    memset(&f, 0, sizeof f);
    assert(oa_manual_search_box_c(&f, rows, 8) == 3 && rows[2].id == 3);
    f.philips_or_mb100 = 1;
    assert(oa_manual_search_box_c(&f, rows, 8) == 5 && rows[3].id == 4 &&
           rows[4].id == 5 && !strcmp(rows[4].label, "LP_STR"));
    assert(oa_manual_search_box_d(rows, 8) == 6 && rows[0].id == 0xc &&
           rows[0].is_literal && rows[5].id == 9 &&
           !strcmp(rows[5].label, "256 QAM"));
    assert(oa_manual_search_box_e(rows, 8) == 2 && rows[0].id == 0 &&
           rows[1].id == 1);

    /* Initial selection mapping. */
    memset(&f, 0, sizeof f);
    assert(oa_manual_search_initial_selection(8, 0, &f) == 0);
    f.f_a705 = 1;
    assert(oa_manual_search_initial_selection(8, 0, &f) == 2);
    assert(oa_manual_search_initial_selection(1, 0, &f) == 0);
    assert(oa_manual_search_initial_selection(0x10, 0, &f) == 0);
    assert(oa_manual_search_initial_selection(0x11, 0, &f) == 0);
    assert(oa_manual_search_initial_selection(2, 0, &f) == 0);
    f.f_a6d7 = 1;
    assert(oa_manual_search_initial_selection(2, 0, &f) == 3);
    assert(oa_manual_search_initial_selection(0x20, 0, &f) == 3);
    assert(oa_manual_search_initial_selection(0x22, 0, &f) == 3);
    /* Cable type 4 fallthrough quirk. */
    f.f_a6da = 1;
    assert(oa_manual_search_initial_selection(4, 0, &f) == 0);
    f.f_a6d9 = 1;
    assert(oa_manual_search_initial_selection(4, 0, &f) == 1);
    f.f_a6da = 0;
    assert(oa_manual_search_initial_selection(4, 0, &f) == 2);
    /* Default branch + config failure: only fine-tune+satellite sets. */
    assert(oa_manual_search_initial_selection(3, 0, &f) == -1);
    f.fine_tune = 1;
    assert(oa_manual_search_initial_selection(3, 0, &f) == 3);
    assert(oa_manual_search_initial_selection(0, 1, &f) == 3);
    f.f_a6d7 = 0;
    assert(oa_manual_search_initial_selection(0, 1, &f) == -1);
    assert(oa_manual_search_initial_selection(8, 0, NULL) == -EINVAL);

    /* Fine-tune entry gate. */
    assert(oa_manual_search_finetune_opens(1, 0xff, 1) == 1);
    assert(oa_manual_search_finetune_opens(0, 0xff, 1) == 0);
    assert(oa_manual_search_finetune_opens(1, 1, 1) == 0);
    assert(oa_manual_search_finetune_opens(1, 0xff, 0) == 0);

    puts("ok manual search catalogue: boxes A-E, dixons override, initial selection, finetune gate");
    return 0;
}

/* ApplicationServiceList satellite legs: isAny passthrough
 * return, +0x18 word comparison (getLNBConfigID quirk),
 * reverse-order removal, NULL safety. */
#include <assert.h>
#include <stdio.h>
#include <string.h>

#include "openaurora/app_service_list.h"

struct fake_entry {
    int32_t handle;
    int query_result;
    uint32_t pol;      /* stock +0x18 word */
    uint32_t lnb_word; /* stock +0x1c word (must NOT match) */
};

struct fake {
    const struct fake_entry *entries;
    size_t count;
    int32_t seen[16];
    size_t seen_count;
};

static int fake_query(void *ud, int32_t handle, oa_ts_address *out)
{
    struct fake *f = ud;
    size_t i;
    assert(f->seen_count < sizeof f->seen / sizeof f->seen[0]);
    f->seen[f->seen_count++] = handle;
    memset(out, 0, sizeof *out);
    for (i = 0; i < f->count; i++) {
        if (f->entries[i].handle == handle) {
            out->pol = f->entries[i].pol;
            out->lnb_word = f->entries[i].lnb_word;
            return f->entries[i].query_result;
        }
    }
    return 0;
}

static const struct fake_entry table[] = {
    { 10, 3, 8, 5 },
    { 11, 7, 5, 99 },
    { 12, 0, 5, 5 },
    { 1, 1, 3, 9 },
    { 2, 1, 9, 3 },
    { 3, 0, 9, 9 },
    { 4, 1, 9, 4 },
    { 5, 1, 4, 9 },
};

int main(void)
{
    struct fake f = { table, sizeof table / sizeof table[0], { 0 }, 0 };
    int32_t handles[] = { 10, 11, 12 };
    int32_t rem[] = { 1, 2, 3, 4, 5 };
    size_t rem_count = 5;
    oa_ts_address tsa;

    /* getLNBConfigID reads the +0x18 word (our pol field),
     * never the +0x1c LNB word: vendor quirk pinned. */
    memset(&tsa, 0, sizeof tsa);
    tsa.pol = 0;
    tsa.lnb_word = 42;
    assert(oa_ts_get_lnb_config_id(&tsa) == 0);
    tsa.pol = 42;
    assert(oa_ts_get_lnb_config_id(&tsa) == 42);
    assert(oa_ts_get_lnb_config_id(NULL) == 0);

    /* Match on handle 11 (lnb_word 99 != 5, pol == 5): the
     * query result 7 is returned verbatim, not normalized. */
    assert(oa_app_svc_is_any_installed_from_satellite(
               handles, 3, fake_query, &f, 5) == 7);
    assert(f.seen_count == 2 && f.seen[0] == 10 && f.seen[1] == 11);

    /* Failed query (handle 12, result 0) cannot match. */
    f.seen_count = 0;
    assert(oa_app_svc_is_any_installed_from_satellite(
               handles + 2, 1, fake_query, &f, 5) == 0);
    /* No match anywhere. */
    assert(oa_app_svc_is_any_installed_from_satellite(
               handles, 3, fake_query, &f, 1234) == 0);
    /* NULL safety. */
    assert(oa_app_svc_is_any_installed_from_satellite(
               NULL, 3, fake_query, &f, 5) == 0);
    assert(oa_app_svc_is_any_installed_from_satellite(
               handles, 3, NULL, NULL, 5) == 0);

    /* Removal scans in reverse (stock): query order must be
     * 5,4,3,2,1; handles 4 and 2 match lnb 9 (handle 3's
     * query fails; handle 5 matches only via lnb_word). */
    f.seen_count = 0;
    oa_app_svc_remove_installed_from_satellite(
        rem, &rem_count, fake_query, &f, 9);
    assert(rem_count == 3);
    assert(rem[0] == 1 && rem[1] == 3 && rem[2] == 5);
    assert(f.seen_count == 5);
    assert(f.seen[0] == 5 && f.seen[1] == 4 && f.seen[2] == 3 &&
           f.seen[3] == 2 && f.seen[4] == 1);

    /* NULL safety: no column writes, count untouched. */
    oa_app_svc_remove_installed_from_satellite(
        NULL, &rem_count, fake_query, &f, 9);
    oa_app_svc_remove_installed_from_satellite(
        rem, NULL, fake_query, &f, 9);
    oa_app_svc_remove_installed_from_satellite(
        rem, &rem_count, NULL, NULL, 9);
    assert(rem_count == 3);

    puts("ok app service list: isAny passthrough, +0x18 quirk, "
         "reverse removal");
    return 0;
}

/* FastScan useDefaultServiceDetails decisions; see
 * fastscan_defaults.h. */
#include "openaurora/fastscan_defaults.h"

#include <stdio.h>
#include <string.h>

int oa_fastscan_is_fastscan_network(int32_t finder_word_1ec)
{
    uint32_t id = (uint32_t)finder_word_1ec;
    if (id <= 20)
        return (0x18800cu >> id) & 1u;
    return id == 26;
}

int32_t oa_service_map_type(uint8_t type_byte)
{
    uint32_t u = type_byte;
    if (u < 0x1d) {
        if (u >= 0x16)
            return (int32_t)u;
        if (u > 0xc)
            return (u == 0x10 || u == 0x11) ? (int32_t)u : 0;
        if (u >= 0xa)
            return (int32_t)u;
        return u <= 6 ? (int32_t)u : 0;
    }
    if (u < 0x83) {
        if (u > 0x80)
            return (int32_t)u;
        return (u == 0x1f || u == 0x20) ? (int32_t)u : 0;
    }
    if (u == 0xfe || u == 0xff || u == 0xd3)
        return (int32_t)u;
    return 0;
}

size_t oa_fastscan_use_default_details(
    const oa_fastscan_service_entry *entries, size_t count,
    const oa_fastscan_default_ctx *ctx, oa_fastscan_default_service *out,
    size_t out_cap)
{
    size_t produced = 0;
    size_t i;

    if (!entries || !ctx || !out || !ctx->enabled)
        return 0;
    for (i = 0; i < count && produced < out_cap; i++) {
        const oa_fastscan_service_entry *e = &entries[i];
        oa_fastscan_default_service *row = &out[produced];

        memset(row, 0, sizeof *row);
        if (ctx->polsat_mode) {
            snprintf(row->name, sizeof row->name, "%d.%d.%d",
                     (int32_t)e->service_id, (int)ctx->word48,
                     (int)ctx->word4c);
        } else {
            snprintf(row->name, sizeof row->name, "%s", "New program");
        }
        row->service_id = e->service_id;
        row->word10 = e->word10;
        row->word18 = e->word18;
        row->word48 = ctx->word48;
        row->word4c = ctx->word4c;
        row->network_id = ctx->network_id;
        row->network_type = ctx->network_type;
        row->mapped_type = oa_service_map_type(e->type_byte);
        row->fastscan_branch = ctx->fastscan_network != 0;

        if (ctx->fastscan_network) {
            row->flags = (ctx->param2 ? 0x100 : 0) | 5 |
                         (e->flag14 ? 2 : 0);
            produced++;
            continue;
        }
        row->flags = e->flag14 ? 7 : 5;
        if (e->word18 > 0) {
            row->flags |= 0x10;
            if (e->flag16)
                row->flags |= 0x20;
        }
        if (ctx->polsat_mode) {
            row->polsat_service = 1;
            if (e->polsat_id != 0) {
                row->polsat_id = e->polsat_id;
                row->polsat_locked = e->polsat_locked;
            }
            if (e->polsat_id == 0xffffu)
                continue; /* skipped: not pushed in stock */
        }
        produced++;
    }
    return produced;
}

size_t oa_fransat_use_default_details(
    const oa_fransat_ecn_entry *entries, size_t count,
    const oa_fransat_default_ctx *ctx, oa_fransat_ts_word_fn ts_word,
    void *ud, oa_fastscan_default_service *out, size_t out_cap)
{
    size_t produced = 0;
    size_t i;

    if (!entries || !ctx || !out || !ctx->enabled)
        return 0;
    for (i = 0; i < count && produced < out_cap; i++) {
        const oa_fransat_ecn_entry *e = &entries[i];
        oa_fastscan_default_service *row = &out[produced];
        int32_t word = 0;

        memset(row, 0, sizeof *row);
        if (ts_word && ts_word(ud, e->onid, e->tsid, &word) == 0)
            word = 0;
        snprintf(row->name, sizeof row->name, "%s", "New program");
        row->service_id = e->sid;
        row->ecn = e->ecn;
        row->onid = e->onid;
        row->tsid = e->tsid;
        row->ts_word = word;
        row->network_type = ctx->network_type;
        row->mapped_type = 1;
        row->flags = 7;
        row->fransat_service = 1;
        produced++;
    }
    return produced;
}

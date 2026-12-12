/* FastScan useDefaultServiceDetails decisions; see
 * fastscan_defaults.h. */
#include "openaurora/fastscan_defaults.h"

#include <stdio.h>
#include <string.h>

void oa_fastscan_service_entry_default(oa_fastscan_service_entry *out)
{
    if (!out)
        return;
    memset(out, 0, sizeof *out);
    out->word10 = -1;
    out->flag14 = 1;
    out->word18 = -1;
}

void oa_fastscan_service_entry_init(oa_fastscan_service_entry *out,
                                    uint32_t word0, uint32_t word4,
                                    uint32_t word8, uint32_t service_type)
{
    if (!out)
        return;
    oa_fastscan_service_entry_default(out);
    out->service_id = word0;
    out->word04 = word4;
    out->word08 = word8;
    out->type_word = service_type;
}

int32_t oa_fastscan_service_type_class(uint32_t type_word)
{
    uint32_t u = type_word;
    if (u >= 0x83) {
        if (u == 0xd3 || u == 0xff)
            return 1;
        return 0;
    }
    if (u >= 0x1a) {
        if (u == 0x82)
            return 2;
        if (u == 0x1f || u == 0x20)
            return 1;
        return 0;
    }
    if (u == 0x19 || u == 0x11 || u == 0x16 || u == 1)
        return 1;
    if (u == 2 || u == 10)
        return 2;
    return 0;
}

static oa_fastscan_service_entry *find_first(
    oa_fastscan_service_entry *entries, size_t count, uint32_t service_id)
{
    size_t i;
    if (!entries)
        return NULL;
    for (i = 0; i < count; i++) {
        if (entries[i].service_id == service_id)
            return &entries[i];
    }
    return NULL;
}

int oa_fastscan_update_service(oa_fastscan_service_entry *entries,
                               size_t count, uint32_t service_id,
                               int32_t word10, int flag14)
{
    oa_fastscan_service_entry *e = find_first(entries, count, service_id);
    if (!e)
        return 0;
    e->word10 = word10;
    e->flag14 = flag14 ? 1 : 0;
    return 1;
}

int oa_fastscan_update_service_type(oa_fastscan_service_entry *entries,
                                    size_t count, uint32_t service_id,
                                    uint32_t type_word)
{
    oa_fastscan_service_entry *e = find_first(entries, count, service_id);
    if (!e)
        return 0;
    e->type_word = type_word;
    return 1;
}

int oa_fastscan_find_and_update_with_position(
    oa_fastscan_service_entry *entries, size_t count, int32_t position,
    int32_t wanted_class)
{
    size_t i;
    if (!entries)
        return 0;
    for (i = 0; i < count; i++) {
        if (entries[i].word10 == position &&
            oa_fastscan_service_type_class(entries[i].type_word) ==
                wanted_class) {
            entries[i].polsat_locked = 1;
            return 1;
        }
    }
    return 0;
}

int oa_fastscan_update_polsat_service(oa_fastscan_service_entry *entries,
                                      size_t count, uint32_t service_id,
                                      uint32_t polsat_id, int32_t word10)
{
    oa_fastscan_service_entry *e = find_first(entries, count, service_id);
    if (!e)
        return 0;
    e->word10 = word10;
    e->polsat_id = polsat_id;
    e->flag14 = 1;
    return 1;
}

int oa_fastscan_is_polsat_previously_updated(
    const oa_fastscan_service_entry *entries, size_t count,
    uint32_t service_id, uint32_t polsat_id)
{
    size_t i;
    if (!entries)
        return 0;
    for (i = 0; i < count; i++) {
        if (entries[i].service_id == service_id &&
            entries[i].polsat_id == polsat_id &&
            entries[i].word10 != -1)
            return 1;
    }
    return 0;
}

int oa_fastscan_update_service_hd_simulcast_lcn(
    oa_fastscan_service_entry *entries, size_t count, uint32_t service_id,
    int32_t word18, int flag16)
{
    oa_fastscan_service_entry *e = find_first(entries, count, service_id);
    if (!e)
        return 0;
    e->word18 = word18;
    e->flag16 = flag16 ? 1 : 0;
    return 1;
}

int oa_fastscan_get_service(const oa_fastscan_service_entry *entries,
                            size_t count, uint32_t word0,
                            uint32_t value_at_08, uint32_t value_at_04,
                            oa_fastscan_service_entry *out)
{
    size_t i;
    if (!entries || !out)
        return 0;
    for (i = 0; i < count; i++) {
        if (entries[i].service_id == word0 &&
            entries[i].word08 == value_at_08 &&
            entries[i].word04 == value_at_04) {
            *out = entries[i];
            return 1;
        }
    }
    return 0;
}

int oa_fastscan_mark_service_complete(oa_fastscan_service_entry *entries,
                                      size_t count, uint32_t service_id,
                                      int32_t *completed_count)
{
    size_t i;
    if (!entries)
        return 0;
    for (i = 0; i < count; i++) {
        if (entries[i].complete == 0 &&
            entries[i].service_id == service_id) {
            entries[i].complete = 1;
            if (completed_count)
                (*completed_count)++;
            return 1;
        }
    }
    return 0;
}

size_t oa_fastscan_get_incomplete(const oa_fastscan_service_entry *entries,
                                  size_t count,
                                  oa_fastscan_service_entry *out,
                                  size_t out_cap)
{
    size_t produced = 0;
    size_t i;
    if (!entries || !out)
        return 0;
    for (i = 0; i < count && produced < out_cap; i++) {
        if (entries[i].complete == 0)
            out[produced++] = entries[i];
    }
    return produced;
}

int oa_fastscan_get_polsat_service_required(
    const oa_fastscan_service_entry *entries, size_t count,
    int32_t match_index, uint32_t service_id, uint32_t onid,
    uint32_t tsid, oa_fastscan_service_entry *out)
{
    size_t i;
    int32_t seen = -1;
    if (!entries || !out)
        return 0;
    for (i = 0; i < count; i++) {
        if (entries[i].service_id == service_id &&
            entries[i].word08 == onid && entries[i].word04 == tsid) {
            seen++;
            if (seen == match_index) {
                *out = entries[i];
                return 1;
            }
        }
    }
    return 0;
}

int oa_fastscan_nit_lnb_gate(int32_t finder_word_1ec, int fastscan_network,
                             int32_t lnb_id, const int32_t *lnb_list,
                             size_t lnb_count, int32_t configured_lnb_id,
                             int32_t *out_lnb_id)
{
    size_t i;
    int found = 0;

    if (finder_word_1ec == 0x16 || fastscan_network) {
        if (!lnb_list)
            return 0;
        for (i = 0; i < lnb_count; i++) {
            if (lnb_list[i] == lnb_id) {
                found = 1;
                break;
            }
        }
        if (!found || lnb_id < 0)
            return 0;
        if (out_lnb_id)
            *out_lnb_id = lnb_id;
        return 1;
    }
    if (finder_word_1ec == 0x19) {
        if (!lnb_list || lnb_count == 0)
            return 0;
        if (out_lnb_id)
            *out_lnb_id = lnb_list[0];
        return 1;
    }
    if (lnb_id < 0 || lnb_id != configured_lnb_id)
        return 0;
    if (out_lnb_id)
        *out_lnb_id = lnb_id;
    return 1;
}

int32_t oa_fastscan_nit_frequency(int32_t desc_freq, int32_t current_freq,
                                  int32_t desc_polarisation,
                                  int current_is_horizontal)
{
    int64_t diff = (int64_t)current_freq - desc_freq;
    uint32_t window;
    if (diff < 0)
        diff = -diff;
    window = (uint32_t)(diff - 0xbb9);
    if (window < 3999 &&
        ((desc_polarisation == 0) == (current_is_horizontal != 0)))
        return current_freq;
    return desc_freq;
}

int32_t oa_fastscan_nit_modulation_code(int is_dvbs2)
{
    return is_dvbs2 ? 0x20 : 0x22;
}

size_t oa_tivibu_replace_lcn_entries(oa_tivibu_lcn_entry *dst,
                                     size_t dst_cap,
                                     const oa_tivibu_lcn_entry *src,
                                     size_t src_count)
{
    size_t n = src_count < dst_cap ? src_count : dst_cap;
    size_t i;
    if (!dst || !src)
        return 0;
    for (i = 0; i < n; i++)
        dst[i] = src[i];
    return n;
}

int oa_fastscan_nit_polsat_channel_step(
    oa_fastscan_service_entry *entries, size_t count, uint32_t tsid,
    uint32_t onid, uint32_t service_id, uint32_t cp_service_id,
    int32_t channel_id, oa_fastscan_service_entry *out_entry,
    int *out_finder_flag_1a9)
{
    oa_fastscan_service_entry required;

    if (out_finder_flag_1a9)
        *out_finder_flag_1a9 = 0;
    if (!entries || !out_entry)
        return 0;
    if (!oa_fastscan_is_polsat_previously_updated(entries, count,
                                                  service_id,
                                                  cp_service_id)) {
        int produced = 0;
        if (!oa_fastscan_get_polsat_service_required(
                entries, count, 0, service_id, onid, tsid, &required)) {
            oa_fastscan_service_entry_init(out_entry, service_id, tsid,
                                           onid, 0);
            produced = 1;
        }
        (void)oa_fastscan_update_polsat_service(entries, count, service_id,
                                                cp_service_id, channel_id);
        return produced;
    }
    if (!oa_fastscan_get_polsat_service_required(
            entries, count, 0, service_id, onid, tsid, &required))
        return 0;
    *out_entry = required;
    out_entry->word10 = channel_id;
    out_entry->word18 = -1;
    out_entry->polsat_id = cp_service_id;
    out_entry->flag14 = 1;
    out_entry->complete = 0;
    out_entry->flag16 = 0;
    if (out_finder_flag_1a9)
        *out_finder_flag_1a9 = 1;
    return 1;
}

int oa_fastscan_nit_tsentry_push_condition(int service_entries_produced,
                                           int polsat_fresh_produced)
{
    return (service_entries_produced != 0 || polsat_fresh_produced != 0)
               ? 1
               : 0;
}

size_t oa_fastscan_apply_lcn_updates(oa_fastscan_service_entry *entries,
                                     size_t count,
                                     const oa_fastscan_lcn_update *updates,
                                     size_t update_count)
{
    size_t applied = 0;
    size_t i;
    if (!entries || !updates)
        return 0;
    for (i = 0; i < update_count; i++) {
        if (oa_fastscan_update_service(entries, count, updates[i].service_id,
                                       updates[i].lcn, updates[i].visible))
            applied++;
    }
    return applied;
}

size_t oa_fastscan_apply_hd_lcn_updates(
    oa_fastscan_service_entry *entries, size_t count,
    const oa_fastscan_lcn_update *updates, size_t update_count)
{
    size_t applied = 0;
    size_t i;
    if (!entries || !updates)
        return 0;
    for (i = 0; i < update_count; i++) {
        if (oa_fastscan_update_service_hd_simulcast_lcn(
                entries, count, updates[i].service_id, updates[i].lcn,
                updates[i].visible))
            applied++;
    }
    return applied;
}

oa_fastscan_lcn_mode oa_fastscan_nit_select_lcn(int logical1_present,
                                                int nordig1_present,
                                                int nordig2_present,
                                                int logical2_present,
                                                int logical3_present)
{
    if (logical1_present)
        return OA_FASTSCAN_LCN_LOGICAL_PLAIN;
    if (nordig1_present)
        return OA_FASTSCAN_LCN_NORDIG_PLAIN;
    if (nordig2_present)
        return OA_FASTSCAN_LCN_NORDIG_REQUIRED;
    if (logical2_present)
        return OA_FASTSCAN_LCN_LOGICAL_PLAIN;
    if (logical3_present)
        return OA_FASTSCAN_LCN_LOGICAL_FASTSCAN_ARG;
    return OA_FASTSCAN_LCN_NONE;
}

int oa_fastscan_nordig_country_matches(const char *country_if_string,
                                       const char *descriptor_country)
{
    size_t i;
    size_t dlen, ilen;
    if (!country_if_string || !descriptor_country)
        return 0;
    dlen = strlen(descriptor_country);
    ilen = strlen(country_if_string);
    for (i = 0; i < 3; i++) {
        unsigned char dc = i < dlen ? (unsigned char)descriptor_country[i] : 0;
        unsigned char ic = i < ilen ? (unsigned char)country_if_string[i] : 0;
        int lowered = dc;
        if (lowered >= 'A' && lowered <= 'Z')
            lowered += 'a' - 'A';
        if (ic != lowered)
            return 0;
    }
    return 1;
}

void oa_fastscan_finder_state_init(oa_fastscan_finder_state *state)
{
    if (!state)
        return;
    memset(state, 0, sizeof *state);
    state->country_1a0 = -1;
    state->word_1ac = 1000;
    state->word_1b0 = 1000;
    state->byte_1a8 = 1;
    state->polsat_found_1a9 = 1;
    state->word_1b4 = -1;
    state->word_200 = -1;
}

void oa_fastscan_state_set_country(oa_fastscan_finder_state *state,
                                   int32_t country_code)
{
    if (!state)
        return;
    state->country_1a0 = country_code;
}

void oa_fastscan_state_set_in_scanning(oa_fastscan_finder_state *state,
                                       int in_scanning)
{
    if (!state)
        return;
    state->in_scanning_1f0 = in_scanning ? 1 : 0;
    if (in_scanning) {
        state->word_34 = 0;
        state->word_5c = 0;
    }
}

int oa_fastscan_state_check_si_complete(
    oa_fastscan_finder_state *state, const void *nit_ptr,
    oa_fastscan_check_sdts_fn check_sdts, void *ud)
{
    if (!state)
        return 0;
    state->nit_present_gate_19a = nit_ptr != NULL ? 1 : 0;
    if (state->sdts_complete_199 == 0)
        state->sdts_complete_199 =
            (check_sdts && check_sdts(ud) != 0) ? 1 : 0;
    return state->nit_present_gate_19a;
}

int oa_fastscan_check_sdts_complete(const int32_t *sdt_tids, size_t count)
{
    if (!sdt_tids || count != 1)
        return 0;
    return sdt_tids[0] == 0x42 ? 1 : 0;
}

int oa_fastscan_set_sdt_version(uint32_t a, uint32_t b, uint32_t c)
{
    (void)a;
    (void)b;
    (void)c;
    return 1;
}

int oa_fastscan_tsentry_add_service(oa_fastscan_service_entry *entries,
                                    size_t *count_io, size_t cap,
                                    const oa_fastscan_service_entry *entry)
{
    if (!entries || !count_io || !entry)
        return 0;
    if (*count_io >= cap)
        return 0;
    entries[*count_io] = *entry;
    (*count_io)++;
    return 1;
}

oa_fastscan_thread_msg_kind oa_fastscan_thread_dispatch(int32_t msg_type)
{
    switch (msg_type) {
    case 0x12:
        return OA_FINDER_THREAD_SDT;
    case 0x11:
        return OA_FINDER_THREAD_TS_STATUS;
    case 0x13:
        return OA_FINDER_THREAD_BAT;
    case 0x14:
        return OA_FINDER_THREAD_NIT;
    case 0x2f:
        return OA_FINDER_THREAD_FST;
    default:
        return OA_FINDER_THREAD_IGNORE;
    }
}

int oa_fastscan_thread_ts_gate(uint32_t network_type, int32_t finder_word)
{
    if ((network_type & 0x22u) == 0)
        return 0;
    return finder_word != 0x11 && finder_word != 0;
}

oa_fastscan_ts_action oa_fastscan_thread_ts_action(int32_t status, int gate)
{
    if (status == 1)
        return gate ? OA_FINDER_TS_LOCK_FAIL : OA_FINDER_TS_NONE;
    if (status == 0)
        return gate ? OA_FINDER_TS_LOCKED : OA_FINDER_TS_NONE;
    if (status == 2)
        return OA_FINDER_TS_STOP;
    return OA_FINDER_TS_NONE;
}

int oa_fastscan_thread_bat_fst_accepted(int gate_19a, int locked_uvar11)
{
    return gate_19a != 0 && locked_uvar11 != 0;
}

int oa_fastscan_thread_sdt_should_process(int gate_19a, int locked_uvar11)
{
    return gate_19a != 0 && locked_uvar11 != 0;
}

int oa_fastscan_thread_sdt_should_check_si(int locked_uvar11)
{
    return locked_uvar11 != 0;
}

int oa_fastscan_thread_nit_accept(int32_t tid, int32_t finder_word,
                                  int home_transponder_match,
                                  int32_t network_id, int found_onid_46)
{
    if (tid == 0xbc)
        return 1;
    if (finder_word == 5)
        return found_onid_46 != 0;
    if (finder_word == 0x16)
        return network_id == 0x71 || home_transponder_match != 0;
    if (finder_word == 0xd)
        return 1;
    if (finder_word == 0x19)
        return home_transponder_match != 0;
    return 0;
}

int oa_fastscan_thread_nit_exits(int is_fastscan, int locked_before)
{
    return !is_fastscan && !locked_before;
}

oa_fastscan_timeout_decision oa_fastscan_thread_timeout_decision(
    int timed_out, int local_3e4, int local_3f0, int local_3f8,
    int32_t finder_word, int byte45, int byte46, int byte1a5,
    int byte1a6, int locked_uvar11)
{
    oa_fastscan_timeout_decision d;
    int word_special =
        (finder_word == 0x19 || finder_word == 0xd) &&
        !(byte45 && !byte46) && !(byte1a5 && !byte1a6);

    memset(&d, 0, sizeof d);
    if (!timed_out) {
        if (local_3e4 == 0)
            d.reset_locals = 1;
        else
            d.completion = 1;
        return d;
    }
    if (local_3e4 != 0 && local_3f0 != 0 && local_3f8 == 0) {
        if (!word_special) {
            d.normal_update = 1; /* LAB_00aa4f52 -> LAB_00aa4f64 */
        } else if (finder_word == 0x19) {
            d.completion = 1; /* LAB_00aa4eda -> LAB_00aa4fec */
            d.timeout_minus_one = 1;
            return d;
        } else if (!locked_uvar11) {
            d.completion = 1; /* word 0xd, unlocked: LAB_00aa4eda */
            d.timeout_minus_one = 1;
            return d;
        } else {
            d.linkage_update = 1; /* LAB_00aa4f70 -> LAB_00aa4fe0 */
            d.completion = 1;     /* local_3e4 != 0 here */
            d.timeout_minus_one = 1;
            return d;
        }
    }
    /* LAB_00aa4f64 flow. */
    if (locked_uvar11) {
        if (finder_word == 0xd)
            d.linkage_update = 1;
        d.timeout_minus_one = 1;
        if (local_3e4 == 0)
            d.reset_locals = 1;
        else
            d.completion = 1;
        return d;
    }
    d.reset_locals = 1;
    d.timeout_minus_one = 1;
    return d;
}

oa_fastscan_sdt_decision oa_fastscan_thread_sdt_decision(
    int32_t finder_word, int byte198, int byte1f0, int version_changed,
    int byte45, int byte46, int byte1a5, int byte1a6, int byte1a8,
    int update_result)
{
    oa_fastscan_sdt_decision d;

    d.mode = OA_FASTSCAN_SDT_NONE;
    d.reset_flags = 0;
    if (finder_word == 0x19 || finder_word == 0xd) {
        if (byte198 == 0)
            return d;
        if (byte1f0 != 0) {
            d.mode = OA_FASTSCAN_SDT_PLAIN_UPDATE;
            return d;
        }
        if (version_changed || (byte45 && !byte46) ||
            (byte1a5 && !byte1a6)) {
            d.mode = OA_FASTSCAN_SDT_VERSION_UPDATE;
            if (update_result != 0 && byte1a8 && !byte45 && !byte1a5)
                d.reset_flags = 1;
        }
        return d;
    }
    d.mode = OA_FASTSCAN_SDT_PLAIN_UPDATE;
    return d;
}

int oa_fastscan_tsentry_all_complete(int32_t completed_counter,
                                     size_t entry_count)
{
    return completed_counter == (int32_t)entry_count;
}

int oa_fransat_all_complete(size_t entry_count, int32_t completed_counter)
{
    return (int32_t)entry_count == completed_counter;
}

int oa_fastscan_tivibu_all_complete(size_t bouquet_count,
                                    int32_t finder_word_5c)
{
    return (int32_t)bouquet_count == finder_word_5c;
}

void oa_fransat_mark_all_complete(oa_fransat_ecn_entry *entries,
                                  size_t count, int32_t *counter)
{
    size_t i;
    if (!entries || !counter)
        return;
    *counter = (int32_t)count;
    for (i = 0; i < count; i++) {
        if (entries[i].complete == 0)
            entries[i].complete = 1;
    }
}

oa_finder_incomplete_decision oa_finder_update_clients_from_incomplete(
    const oa_finder_incomplete_input *input)
{
    oa_finder_incomplete_decision d;
    size_t i;

    memset(&d, 0, sizeof d);
    if (!input || input->gate_19a == 0)
        return d;
    if (input->finder_word == 0xd) {
        d.run_fransat_defaults = input->byte_1f0 == 0;
        if (input->all_fransat_complete &&
            !input->fransat_incomplete_nonzero && input->v84_result == 0) {
            d.broadcast = 1;
            d.set_byte214 = 1;
        }
        return d;
    }
    if (input->finder_word == 0x19) {
        if (input->all_tivibu_complete && input->v84_result == 0) {
            d.clear_tivibu_lcn = 1;
            d.set_byte214 = 1;
            d.broadcast = 1;
        }
        return d;
    }
    d.final_counter = input->initial_counter;
    if (input->tsentry_count == 0 || !input->tsentry_flags)
        return d;
    for (i = 0; i < input->tsentry_count; i++) {
        if (input->tsentry_flags[i] != 0)
            continue;
        d.defaults_runs++;
        d.final_counter++;
        if (d.final_counter == (int32_t)input->tsentry_count)
            d.reached_total = 1;
    }
    if (d.final_counter == (int32_t)input->tsentry_count &&
        input->v84_result == 0) {
        d.broadcast = 1;
        d.set_byte214 = 1;
    }
    return d;
}

size_t oa_finder_linkage_rows(const oa_fransat_ecn_entry *entries,
                              size_t count, oa_finder_linkage_ts_fn ts_resolve,
                              void *ud, oa_fastscan_default_service *out,
                              size_t out_cap)
{
    size_t produced = 0;
    size_t i;

    if (!entries || !out)
        return 0;
    for (i = 0; i < count && produced < out_cap; i++) {
        const oa_fransat_ecn_entry *e = &entries[i];
        oa_fastscan_default_service *row = &out[produced];
        int32_t word = 0;
        char namebuf[64];
        int rc = 0;

        namebuf[0] = '\0';
        if (ts_resolve)
            rc = ts_resolve(ud, e->onid, e->tsid, &word, namebuf,
                            sizeof namebuf);
        if (rc < 0)
            continue; /* setCurrent failure: stock skips entry */
        if (rc == 0)
            word = 0;
        memset(row, 0, sizeof *row);
        if (namebuf[0] != '\0')
            snprintf(row->name, sizeof row->name, "%s", namebuf);
        else
            snprintf(row->name, sizeof row->name, "%s", "New program");
        row->service_id = e->sid;
        row->word10 = 5000;
        row->onid = e->onid;
        row->tsid = e->tsid;
        row->ts_word = word;
        row->network_type = 0x22;
        row->mapped_type = 1;
        row->flags = 5;
        row->fransat_service = 1;
        produced++;
    }
    return produced;
}

oa_finder_completion_decision oa_fastscan_thread_completion_decision(
    int32_t finder_word, int byte199, int byte1a4, int byte20c_in,
    int v84_result, int gate_19a, int local_3f0, int counter_eq_total)
{
    oa_finder_completion_decision d;

    memset(&d, 0, sizeof d);
    d.local_3f8 = counter_eq_total ? 1 : 0;
    if (byte199 && byte1a4 && !byte20c_in) {
        if (finder_word == 0xd)
            d.mark_all_fransat = 1;
        if (v84_result == 0) {
            d.broadcast = 1;
            d.set_byte214 = 1;
        }
    }
    if (gate_19a && !local_3f0 && !counter_eq_total)
        d.timer_reset = 1;
    return d;
}

oa_finder_fst_decision oa_finder_update_clients_from_fst(
    const oa_finder_fst_input *input)
{
    oa_finder_fst_decision d;
    size_t i;

    memset(&d, 0, sizeof d);
    if (!input)
        return d;
    d.final_counter = input->initial_counter;
    if (input->gate_19a == 0 || input->tsentry_count == 0) {
        d.early_return = 1;
        return d;
    }
    if (input->is_fastscan) {
        uint32_t v = (uint32_t)input->fst_version;
        if (v - 1u > 0x1eu) {
            d.early_return = 1;
            return d;
        }
        if (input->byte_204_publisher)
            d.publish_search_state =
                input->fst_version != input->prev_version_200;
        if (input->byte_1f0)
            d.store_version = 1;
    }
    if (!input->was_complete_flags || !input->now_complete_flags)
        return d;
    for (i = 0; i < input->tsentry_count; i++) {
        d.parse_runs++;
        if (!input->was_complete_flags[i] &&
            input->now_complete_flags[i]) {
            d.final_counter++;
            if (d.final_counter == (int32_t)input->tsentry_count)
                d.reached_total_1a7 = 1;
        }
        if (d.final_counter == (int32_t)input->tsentry_count &&
            input->v84_result == 0) {
            d.broadcast_events++;
            d.set_byte214 = 1;
        }
    }
    return d;
}

oa_finder_sdt_decision oa_finder_update_clients_from_sdt(
    const oa_finder_sdt_input *input)
{
    oa_finder_sdt_decision d;
    size_t i;

    memset(&d, 0, sizeof d);
    if (!input)
        return d;
    d.final_counter = input->initial_counter;
    if (input->gate_19a == 0)
        return d;
    if (input->finder_word == 0xd) {
        d.do_parse_fransat = 1;
        if (input->parse_result == 0)
            return d;
        d.return_value = 1;
        if (input->all_fransat_complete &&
            !input->fransat_linkage_nonzero && input->v84_result == 0) {
            if (input->byte1a4 && !input->byte20c_in)
                d.set_byte20c = 1;
            if (!input->byte46_in)
                d.set_byte46 = 1;
            d.set_byte214 = 1;
            d.broadcast = 1;
        }
        return d;
    }
    if (input->finder_word == 0x19) {
        d.do_parse_tivibu = 1;
        if (input->parse_result == 0)
            return d;
        d.return_value = 1;
        if (input->all_tivibu_complete && input->v84_result == 0) {
            if (!input->byte46_in)
                d.set_byte46 = 1;
            if (!input->byte1a6_in)
                d.set_byte1a6 = 1;
            d.clear_tivibu = 1;
            d.set_byte214 = 1;
            d.broadcast = 1;
        }
        return d;
    }
    /* Generic / polsat per-TSEntry loop. */
    if (input->tsentry_count == 0 || !input->entry_tsids ||
        !input->entry_onids || !input->was_complete_flags ||
        !input->now_complete_flags)
        return d;
    d.return_value = 1;
    for (i = 0; i < input->tsentry_count; i++) {
        int was = input->was_complete_flags[i] != 0;
        if (input->entry_tsids[i] != (uint32_t)input->sdt_tsid ||
            input->entry_onids[i] != (uint32_t)input->sdt_onid)
            continue;
        if (input->finder_word == 0x16) {
            if (!was) {
                d.do_parse_polsat = 1;
                d.parse_runs++;
                if (input->now_complete_flags[i])
                    d.final_counter++;
            }
        } else {
            d.do_parse_generic = 1;
            d.parse_runs++;
            if (!was && input->now_complete_flags[i])
                d.final_counter++;
        }
        if (d.final_counter == (int32_t)input->tsentry_count &&
            input->v84_result == 0) {
            d.set_byte214 = 1;
            d.broadcast = 1;
        }
    }
    return d;
}

static uint32_t entry_word14(const oa_fastscan_service_entry *e)
{
    return (uint32_t)e->flag14 | ((uint32_t)e->complete << 8) |
           ((uint32_t)e->flag16 << 16);
}

size_t oa_fastscan_parse_from_sdt(
    oa_fastscan_service_entry *entries, size_t count,
    const oa_fastscan_parse_service_input *services, size_t service_count,
    int gate_19a, int32_t network_id, int32_t network_type,
    oa_fastscan_default_service *out, size_t out_cap,
    oa_fastscan_parse_outcome *outcome)
{
    size_t produced = 0;
    size_t i;

    if (outcome) {
        outcome->broadcast_first_arg = -1;
        outcome->rows_produced = 0;
    }
    if (!entries || !services || !out || !gate_19a)
        return 0;
    for (i = 0; i < service_count && produced < out_cap; i++) {
        const oa_fastscan_parse_service_input *svc = &services[i];
        oa_fastscan_service_entry found;
        oa_fastscan_default_service *row = &out[produced];
        uint32_t word14;
        int32_t mapped;

        if (!oa_fastscan_get_service(entries, count, svc->service_id,
                                     svc->onid, svc->tsid, &found))
            continue;
        (void)oa_fastscan_mark_service_complete(entries, count,
                                                svc->service_id, NULL);
        word14 = entry_word14(&found);
        if (word14 == 0) {
            mapped = oa_service_map_type(svc->accessor_type);
            (void)oa_fastscan_update_service_type(entries, count,
                                                  svc->service_id,
                                                  (uint32_t)mapped);
            mapped = oa_service_map_type((uint8_t)mapped);
        } else {
            mapped = oa_service_map_type((uint8_t)word14);
        }
        memset(row, 0, sizeof *row);
        snprintf(row->name, sizeof row->name, "%s",
                 svc->name ? svc->name : "");
        row->service_id = svc->service_id;
        row->word10 = found.word10;
        row->word18 = found.word18;
        row->word48 = svc->tsid;
        row->word4c = svc->onid;
        row->network_id = network_id;
        row->network_type = network_type;
        row->mapped_type = mapped;
        row->flags = found.flag14 ? 7 : 5;
        row->country_code = svc->country_available ? svc->country_code : 0;
        row->hevc_uhd = svc->hevc_uhd;
        produced++;
    }
    if (outcome) {
        outcome->rows_produced = produced;
        outcome->broadcast_first_arg = produced > 0 ? 0 : 4;
    }
    return produced;
}

size_t oa_fastscan_parse_from_fst(
    oa_fastscan_service_entry *entries, size_t count,
    const oa_fastscan_parse_service_input *services, size_t service_count,
    int gate_19a, int32_t network_id, int32_t network_type,
    oa_fastscan_default_service *out, size_t out_cap,
    oa_fastscan_parse_outcome *outcome)
{
    size_t produced = 0;
    size_t i;

    if (outcome) {
        outcome->broadcast_first_arg = -1;
        outcome->rows_produced = 0;
    }
    if (!entries || !services || !out || !gate_19a)
        return 0;
    for (i = 0; i < service_count && produced < out_cap; i++) {
        const oa_fastscan_parse_service_input *svc = &services[i];
        oa_fastscan_service_entry found;
        oa_fastscan_default_service *row = &out[produced];
        uint32_t word14;
        int32_t mapped;
        int32_t flags;

        if (!oa_fastscan_get_service(entries, count, svc->service_id,
                                     svc->onid, svc->tsid, &found))
            continue;
        (void)oa_fastscan_mark_service_complete(entries, count,
                                                svc->service_id, NULL);
        word14 = entry_word14(&found);
        if (word14 == 0) {
            mapped = oa_service_map_type(svc->accessor_type);
            (void)oa_fastscan_update_service_type(entries, count,
                                                  svc->service_id,
                                                  (uint32_t)mapped);
            mapped = oa_service_map_type((uint8_t)mapped);
        } else {
            mapped = oa_service_map_type((uint8_t)word14);
        }
        flags = found.flag14 ? 7 : 5;
        if (!svc->provider || strcmp(svc->provider, "Free to air") != 0)
            flags |= 8;
        memset(row, 0, sizeof *row);
        snprintf(row->name, sizeof row->name, "%s",
                 svc->name ? svc->name : "");
        row->service_id = svc->service_id;
        row->word10 = found.word10;
        row->word18 = -1;
        row->word48 = svc->tsid;
        row->word4c = svc->onid;
        row->network_id = network_id;
        row->network_type = network_type;
        row->mapped_type = mapped;
        row->flags = flags;
        produced++;
    }
    if (outcome) {
        outcome->rows_produced = produced;
        outcome->broadcast_first_arg = produced > 0 ? 0 : 4;
    }
    return produced;
}

int32_t oa_fastscan_sdt_scrambled_flags(int scrambled, int desc53_present,
                                        int eit_present_following)
{
    int32_t flags = (scrambled || desc53_present) ? 0xf : 7;
    if (eit_present_following)
        flags |= 0x2000;
    return flags;
}

size_t oa_fastscan_parse_polsat_from_sdt(
    oa_fastscan_service_entry *entries, size_t count,
    const oa_fastscan_polsat_parse_input *services, size_t service_count,
    int gate_19a, int finder_flag_1a9, int32_t network_id,
    int32_t network_type, oa_fastscan_default_service *out, size_t out_cap,
    oa_fastscan_parse_outcome *outcome)
{
    size_t produced = 0;
    size_t i;

    if (outcome) {
        outcome->broadcast_first_arg = -1;
        outcome->rows_produced = 0;
    }
    if (!entries || !services || !out || !gate_19a)
        return 0;
    for (i = 0; i < service_count && produced < out_cap; i++) {
        const oa_fastscan_polsat_parse_input *svc = &services[i];
        int32_t idx = 0;
        int again;

        do {
            oa_fastscan_service_entry req;
            oa_fastscan_default_service *row;
            uint32_t word14;
            int32_t mapped;
            int32_t flags;

            if (!oa_fastscan_get_polsat_service_required(
                    entries, count, idx, svc->service_id, svc->onid,
                    svc->tsid, &req))
                break;
            (void)oa_fastscan_mark_service_complete(entries, count,
                                                    svc->service_id, NULL);
            word14 = entry_word14(&req);
            if (word14 == 0) {
                mapped = oa_service_map_type(svc->accessor_type);
                (void)oa_fastscan_update_service_type(
                    entries, count, svc->service_id, (uint32_t)mapped);
                mapped = oa_service_map_type((uint8_t)mapped);
            } else {
                mapped = oa_service_map_type((uint8_t)word14);
            }
            flags = req.flag14 ? 7 : 5;
            if (req.word18 > 0) {
                flags |= 0x10;
                if (req.flag16)
                    flags |= 0x20;
            }
            if (svc->scrambled)
                flags |= 8;
            if (svc->eit_present_following)
                flags |= 0x2000;
            if (req.polsat_id != 0xffffu) {
                row = &out[produced];
                memset(row, 0, sizeof *row);
                snprintf(row->name, sizeof row->name, "%s",
                         svc->name ? svc->name : "");
                row->service_id = svc->service_id;
                row->word10 = req.word10;
                row->word18 = req.word18;
                row->word48 = svc->tsid;
                row->word4c = svc->onid;
                row->network_id = network_id;
                row->network_type = network_type;
                row->mapped_type = mapped;
                row->flags = flags;
                row->country_code =
                    svc->country_available ? svc->country_code : 0;
                row->hevc_uhd = svc->hevc_uhd;
                row->polsat_service = 1;
                if (req.polsat_id != 0) {
                    row->polsat_id = req.polsat_id;
                    row->polsat_locked = req.polsat_locked;
                }
                produced++;
            }
            idx++;
            again = finder_flag_1a9 != 0;
        } while (again && produced < out_cap);
    }
    if (outcome) {
        outcome->rows_produced = produced;
        outcome->broadcast_first_arg = produced > 0 ? 0 : 4;
    }
    return produced;
}

static int fill_operator_row(const oa_fastscan_operator_row_input *in,
                             oa_fastscan_default_service *out, int tivibu)
{
    if (!in || !out)
        return 0;
    memset(out, 0, sizeof *out);
    snprintf(out->name, sizeof out->name, "%s", in->name ? in->name : "");
    out->service_id = in->service_id;
    out->word10 = in->word10_value;
    out->word18 = -1;
    out->onid = in->onid;
    out->tsid = in->tsid;
    out->ts_word = in->ts_word;
    out->network_id = in->network_id;
    out->network_type = in->network_type;
    out->mapped_type = oa_service_map_type(in->accessor_type);
    out->flags = oa_fastscan_sdt_scrambled_flags(
        in->scrambled, in->desc53_present, in->eit_present_following);
    out->country_code = in->country_available ? in->country_code : 0;
    out->hevc_uhd = in->hevc_uhd;
    out->fransat_service = tivibu ? 0 : 1;
    out->tivibu_service = tivibu ? 1 : 0;
    return 1;
}

int oa_fastscan_fransat_row(const oa_fastscan_operator_row_input *in,
                            oa_fastscan_default_service *out)
{
    return fill_operator_row(in, out, 0);
}

int oa_fastscan_tivibu_row(const oa_fastscan_operator_row_input *in,
                           oa_fastscan_default_service *out)
{
    return fill_operator_row(in, out, 1);
}

int oa_fastscan_parse_tail_reset(int byte1a8, int byte1f0, int byte45,
                                 int byte1a5, int require_1a5_clear)
{
    if (!byte1a8 || byte1f0 || byte45)
        return 0;
    if (require_1a5_clear && byte1a5)
        return 0;
    return 1;
}

void oa_tivibu_lcn_entry_init(oa_tivibu_lcn_entry *out, uint32_t sid,
                              int32_t lcn)
{
    if (!out)
        return;
    memset(out, 0, sizeof *out);
    out->w[0] = sid;
    out->w[1] = (uint32_t)lcn;
}

int oa_tivibu_lcn_is_complete(const oa_tivibu_lcn_entry *entry)
{
    if (!entry)
        return 0;
    return (entry->w[2] & 0xffu) != 0;
}

int oa_fransat_mark_service_complete(oa_fransat_ecn_entry *entries,
                                     size_t count, uint32_t sid,
                                     uint32_t onid, uint32_t tsid,
                                     int32_t *counter)
{
    size_t i;
    if (!entries)
        return 0;
    for (i = 0; i < count; i++) {
        if (entries[i].complete != 0)
            continue;
        if (entries[i].sid == sid && entries[i].onid == onid &&
            entries[i].tsid == tsid) {
            entries[i].complete = 1;
            if (counter)
                (*counter)++;
            return 1;
        }
    }
    return 0;
}

int oa_tivibu_mark_service_complete(oa_tivibu_lcn_entry *entries,
                                    size_t count, uint32_t sid,
                                    int32_t lcn, int32_t *word_5c_counter)
{
    size_t i;
    if (!entries)
        return 0;
    for (i = 0; i < count; i++) {
        if (oa_tivibu_lcn_is_complete(&entries[i]))
            continue;
        if (entries[i].w[0] == sid && (int32_t)entries[i].w[1] == lcn) {
            entries[i].w[2] |= 1u;
            if (word_5c_counter)
                (*word_5c_counter)++;
            return 1;
        }
    }
    return 0;
}

void oa_fransat_linkage_append_entry(oa_fastscan_service_entry *out,
                                     uint32_t link_sid, uint32_t link_onid,
                                     uint32_t link_tsid)
{
    oa_fastscan_service_entry_init(out, link_sid, link_onid, link_tsid, 1);
}

int oa_fransat_linkage_row(uint32_t link_sid, uint32_t link_onid,
                           uint32_t link_tsid, int32_t ts_word,
                           const char *name_override,
                           oa_fastscan_default_service *out)
{
    if (!out)
        return 0;
    memset(out, 0, sizeof *out);
    snprintf(out->name, sizeof out->name, "%s",
             name_override ? name_override : "New program");
    out->service_id = link_sid;
    out->word10 = 5000;
    out->word18 = -1;
    out->onid = link_onid;
    out->tsid = link_tsid;
    out->ts_word = ts_word;
    out->network_type = 0x22;
    out->mapped_type = 1;
    out->flags = 5;
    out->fransat_service = 1;
    return 1;
}

int oa_fastscan_initialise_chain(int queue_ok, int mutex_ok, int thread_ok)
{
    if (!queue_ok)
        return 0;
    if (!mutex_ok)
        return 0;
    return thread_ok != 0;
}

void oa_fransat_bat_clear(size_t *desc_count)
{
    if (desc_count)
        *desc_count = 0;
}

void oa_tivibu_bat_clear(oa_tivibu_bat_state *state, size_t *count)
{
    if (state) {
        state->bouquet_id = 0;
        state->version = 0;
        state->name[0] = '\0';
    }
    if (count)
        *count = 0;
}

size_t oa_fransat_build_ecn_array(oa_fransat_ecn_entry *out, size_t cap,
                                  const oa_fransat_ecn_entry *parsed,
                                  size_t count)
{
    size_t n = count < cap ? count : cap;
    size_t i;
    if (!out || !parsed)
        return 0;
    for (i = 0; i < n; i++) {
        out[i] = parsed[i];
        out[i].complete = 0;
    }
    return n;
}

size_t oa_fransat_bat_build(oa_fransat_bat_state *state,
                            oa_fransat_ecn_descriptor *out, size_t cap,
                            uint32_t bouquet_id, uint32_t version,
                            const oa_fransat_ecn_descriptor *descs,
                            size_t desc_count)
{
    size_t n = desc_count < cap ? desc_count : cap;
    size_t i;
    if (!state || !out || !descs)
        return 0;
    state->bouquet_id = bouquet_id;
    state->version = version;
    for (i = 0; i < n; i++)
        out[i] = descs[i];
    return n;
}

size_t oa_tivibu_bat_build(oa_tivibu_bat_state *state,
                           oa_tivibu_lcn_entry *out, size_t cap,
                           uint32_t bouquet_id, uint32_t version,
                           const char *name,
                           const oa_tivibu_subtable_lcns *subtables,
                           size_t subtable_count)
{
    size_t produced = 0;
    size_t s, i;

    if (!state || !out || !subtables)
        return 0;
    state->bouquet_id = bouquet_id;
    state->version = version;
    snprintf(state->name, sizeof state->name, "%s", name ? name : "");
    for (s = 0; s < subtable_count; s++) {
        const oa_tivibu_subtable_lcns *sub = &subtables[s];
        if (sub->logical_entries) {
            for (i = 0; i < sub->logical_count && produced < cap; i++)
                out[produced++] = sub->logical_entries[i];
        }
        if (sub->nordig_entries) {
            for (i = 0; i < sub->nordig_count && produced < cap; i++)
                out[produced++] = sub->nordig_entries[i];
        }
    }
    return produced;
}

size_t oa_fransat_ecn_count(size_t descriptor_length)
{
    if (descriptor_length < 2)
        return 0;
    return (descriptor_length - 2) / 8;
}

static uint32_t be16_at(const uint8_t *p)
{
    return ((uint32_t)p[0] << 8) | p[1];
}

int oa_fransat_ecn_entry_at(const uint8_t *body, size_t descriptor_length,
                            size_t index, oa_fransat_ecn_entry *out)
{
    const uint8_t *e;
    if (!body || !out)
        return 0;
    if (index >= oa_fransat_ecn_count(descriptor_length))
        return 0;
    e = body + 2 + index * 8;
    memset(out, 0, sizeof *out);
    out->onid = be16_at(e + 0);
    out->tsid = be16_at(e + 2);
    out->sid = be16_at(e + 4);
    out->ecn = (int32_t)(((uint32_t)e[6] << 4) | (e[7] >> 4));
    out->complete = 0;
    return 1;
}

size_t oa_fransat_get_service(const oa_fransat_ecn_entry *entries,
                              size_t count, uint32_t sid, uint32_t onid,
                              uint32_t tsid, oa_fransat_ecn_entry *out,
                              size_t out_cap)
{
    size_t produced = 0;
    size_t i;
    if (!entries || !out)
        return 0;
    for (i = 0; i < count && produced < out_cap; i++) {
        if (entries[i].sid == sid && entries[i].onid == onid &&
            entries[i].tsid == tsid)
            out[produced++] = entries[i];
    }
    return produced;
}

size_t oa_fransat_get_incomplete(const oa_fransat_ecn_entry *entries,
                                 size_t count, oa_fransat_ecn_entry *out,
                                 size_t out_cap)
{
    size_t produced = 0;
    size_t i;
    if (!entries || !out)
        return 0;
    for (i = 0; i < count && produced < out_cap; i++) {
        if (entries[i].complete == 0)
            out[produced++] = entries[i];
    }
    return produced;
}

size_t oa_tivibu_get_service(const oa_tivibu_lcn_entry *entries,
                             size_t count, uint32_t sid,
                             oa_tivibu_lcn_entry *out, size_t out_cap)
{
    size_t produced = 0;
    size_t i;
    if (!entries || !out)
        return 0;
    for (i = 0; i < count && produced < out_cap; i++) {
        if (entries[i].w[0] == sid)
            out[produced++] = entries[i];
    }
    return produced;
}

static int freq_within_1mhz(int32_t mhz, int32_t freq_khz)
{
    int64_t diff = (int64_t)mhz * 1000 - freq_khz;
    if (diff < 0)
        diff = -diff;
    return diff < 1000;
}

int oa_fastscan_is_polsat_home_frequency(const int32_t *mhz_list,
                                         size_t count, int32_t freq_khz)
{
    size_t i;
    if (!mhz_list)
        return 0;
    for (i = 0; i < count; i++) {
        if (freq_within_1mhz(mhz_list[i], freq_khz))
            return 1;
    }
    return 0;
}

int oa_fastscan_is_tivibu_home_frequency(int32_t freq_khz)
{
    static const int32_t home_mhz[4] = { 11853, 11880, 12196, 11793 };
    size_t i;
    for (i = 0; i < 4; i++) {
        if (freq_within_1mhz(home_mhz[i], freq_khz))
            return 1;
    }
    return 0;
}

int oa_fastscan_query_bouquet_name(int descriptor_present,
                                   const char *descriptor_name, char *out,
                                   size_t out_cap)
{
    if (!descriptor_present || !descriptor_name || !out || out_cap == 0)
        return 0;
    snprintf(out, out_cap, "%s", descriptor_name);
    return 1;
}

int oa_fransat_nit_gate(int32_t lnb_id, const int32_t *lnb_list,
                        size_t lnb_count)
{
    size_t i;
    if (!lnb_list)
        return 0;
    for (i = 0; i < lnb_count; i++) {
        if (lnb_list[i] == lnb_id)
            return lnb_id >= 0;
    }
    return 0;
}

int32_t oa_fransat_nit_modulation_code(int is_dvbs2)
{
    return is_dvbs2 ? 0x20 : 2;
}

int oa_fransat_nit_build_tsentry(
    oa_fransat_nit_tsentry *out, uint32_t tsid, uint32_t onid,
    uint32_t network_id, uint32_t frequency, int32_t polarisation,
    uint32_t symbol_rate, int32_t lnb_id, uint32_t fec, uint32_t modulation,
    int is_dvbs2, int network_name_present, const char *network_name)
{
    if (!out)
        return 0;
    memset(out, 0, sizeof *out);
    out->tsid = tsid;
    out->onid = onid;
    out->network_id = network_id;
    out->frequency = frequency;
    out->polarisation = polarisation;
    out->symbol_rate = symbol_rate;
    out->lnb_id = lnb_id;
    out->fec = fec;
    out->modulation = modulation;
    out->modulation_code = oa_fransat_nit_modulation_code(is_dvbs2);
    if (network_name_present && network_name)
        snprintf(out->name, sizeof out->name, "%s", network_name);
    return 1;
}

int32_t oa_fastscan_lnb_id_for_orbital(int16_t orbital, int east,
                                       const int32_t *pairs,
                                       size_t pair_count)
{
    int32_t target = orbital;
    size_t i;
    if (!east)
        target = -(int32_t)orbital;
    if (!pairs)
        return -1;
    for (i = 0; i < pair_count; i++) {
        if (pairs[2 * i + 1] == target)
            return pairs[2 * i];
    }
    return -1;
}

int oa_fastscan_is_video_hevc_uhd(const oa_fastscan_component_info *comps,
                                  size_t count, int32_t service_type)
{
    size_t i;
    if (service_type != 0x1f && service_type != 0x20)
        return 0;
    if (!comps)
        return 0;
    for (i = 0; i < count; i++) {
        const oa_fastscan_component_info *c = &comps[i];
        if (c->stream_content == 9) {
            if (c->stream_content_ext != 0)
                continue;
            if (service_type != 0x1f)
                return 1;
            if (c->component_type == 4)
                return 1;
            continue;
        }
        if (c->stream_content != 0xb || c->stream_content_ext != 0xf)
            continue;
        if (service_type == 0x1f && c->component_type == 4)
            return 1;
        if (c->component_type == 5)
            return 1;
    }
    return 0;
}

static const oa_fastscan_tsentry_obj *find_tsentry(
    const oa_fastscan_tsentry_obj *entries, size_t count, uint32_t onid,
    uint32_t tsid)
{
    size_t i;
    if (!entries)
        return NULL;
    for (i = 0; i < count; i++) {
        if (entries[i].onid == onid && entries[i].tsid == tsid)
            return &entries[i];
    }
    return NULL;
}

int oa_fastscan_get_tsentry(const oa_fastscan_tsentry_obj *entries,
                            size_t count, uint32_t onid, uint32_t tsid,
                            oa_fastscan_tsentry_obj *out)
{
    const oa_fastscan_tsentry_obj *hit;
    if (!out)
        return 0;
    hit = find_tsentry(entries, count, onid, tsid);
    if (!hit)
        return 0;
    *out = *hit;
    return 1;
}

int oa_fastscan_set_current_tsaddr(const oa_fastscan_tsentry_obj *entries,
                                   size_t count, uint32_t onid,
                                   uint32_t tsid,
                                   oa_fastscan_tsentry_obj *current_out)
{
    const oa_fastscan_tsentry_obj *hit;
    if (!current_out)
        return 0;
    hit = find_tsentry(entries, count, onid, tsid);
    if (!hit)
        return 0;
    *current_out = *hit;
    return 1;
}

void oa_fastscan_state_set_searched_lnb_id(oa_fastscan_finder_state *state,
                                           int32_t lnb_id)
{
    if (!state)
        return;
    state->searched_lnb_id_1e8 = lnb_id;
}

int32_t oa_fastscan_state_get_current_fst_version(
    const oa_fastscan_finder_state *state)
{
    if (!state)
        return 0;
    return state->word_200;
}

void oa_fastscan_state_set_current_fst_version(
    oa_fastscan_finder_state *state, uint32_t version)
{
    if (!state)
        return;
    state->word_200 = (int32_t)version;
}

void oa_fastscan_state_set_version_control_required(
    oa_fastscan_finder_state *state, int required)
{
    if (!state)
        return;
    state->byte_204 = required ? 1 : 0;
}

void oa_fastscan_state_clear_nit_version_list(oa_fastscan_finder_state *state)
{
    if (!state)
        return;
    state->byte_214 = 0;
}

int oa_fastscan_is_premium_lcn_found(void)
{
    return 0;
}

int oa_fastscan_set_installation_type(int32_t installation_type)
{
    (void)installation_type;
    return 1;
}

oa_finder_lock_decision oa_fastscan_lock_event_decision(int kind)
{
    oa_finder_lock_decision d;

    memset(&d, 0, sizeof d);
    if (kind == OA_FINDER_LOCK_SUCCEEDED) {
        d.copy_slot_80 = 1;
        d.copy_slot_c8 = 1;
        d.copy_slot_110 = 1;
        d.start_looking = 1;
    } else if (kind == OA_FINDER_LOCK_FAIL) {
        d.copy_slot_80 = 1;
        d.copy_slot_c8 = 1;
        d.broadcast = 1;
    } else if (kind == OA_FINDER_LOCK_LOST) {
        d.stop_looking = 1;
    }
    return d;
}

void oa_fastscan_tsentry_obj_init(oa_fastscan_tsentry_obj *out,
                                  uint32_t tsid, uint32_t onid,
                                  int32_t word_50, const char *name)
{
    if (!out)
        return;
    memset(out, 0, sizeof *out);
    out->tsid = tsid;
    out->onid = onid;
    out->word_50 = word_50;
    if (name)
        snprintf(out->name, sizeof out->name, "%s", name);
}

void oa_fastscan_tsentry_obj_default(oa_fastscan_tsentry_obj *out)
{
    if (!out)
        return;
    memset(out, 0, sizeof *out);
}

oa_finder_bouquet_decision oa_fastscan_thread_bouquet_decision(
    int byte_1f1_processed, int32_t finder_word, int locked_uvar11,
    int bouquet_entry_count_nonzero)
{
    oa_finder_bouquet_decision d;

    memset(&d, 0, sizeof d);
    if (byte_1f1_processed != 0)
        return d;
    if (finder_word == 0xd) {
        d.set_byte1f1 = 1;
        if (locked_uvar11 && bouquet_entry_count_nonzero) {
            d.do_fransat = 1;
            d.keeper_process = 1;
            d.set_byte198 = 1;
        }
        return d;
    }
    if (finder_word == 0x19 && locked_uvar11) {
        d.set_byte1f1 = 1;
        if (bouquet_entry_count_nonzero) {
            d.do_tivibu = 1;
            d.keeper_process = 1;
            d.set_byte198 = 1;
        }
        return d;
    }
    return d;
}

size_t oa_finder_fransat_pmt_rows(
    const oa_fransat_ecn_entry *incomplete, size_t count,
    const uint32_t *pmt_word8s, size_t pmt_count, uint32_t hub_tsid,
    int gate_19a, oa_fransat_ts_word_fn ts_resolve, void *ud,
    int32_t network_type, oa_fastscan_default_service *out, size_t out_cap,
    int *out_aborted)
{
    size_t produced = 0;
    size_t p, i;

    if (out_aborted)
        *out_aborted = 0;
    if (!incomplete || !pmt_word8s || !out)
        return 0;
    for (p = 0; p < pmt_count && produced < out_cap; p++) {
        const oa_fransat_ecn_entry *hit = NULL;
        oa_fastscan_default_service *row;
        int32_t word = 0;

        for (i = 0; i < count; i++) {
            if (incomplete[i].sid == pmt_word8s[p] &&
                incomplete[i].tsid == hub_tsid &&
                incomplete[i].onid == 0x55fu) {
                hit = &incomplete[i];
                break;
            }
        }
        if (!hit)
            continue;
        if (!gate_19a) {
            if (out_aborted)
                *out_aborted = 1;
            return produced;
        }
        if (ts_resolve && ts_resolve(ud, hit->onid, hit->tsid, &word) == 0)
            word = 0;
        row = &out[produced];
        memset(row, 0, sizeof *row);
        snprintf(row->name, sizeof row->name, "%s", "New program");
        row->service_id = hit->sid;
        row->word10 = hit->ecn;
        row->word18 = -1;
        row->onid = hit->onid;
        row->tsid = hit->tsid;
        row->ts_word = word;
        row->network_type = network_type;
        row->mapped_type = 1;
        row->flags = 7;
        row->fransat_service = 1;
        produced++;
    }
    return produced;
}

size_t oa_fransat_flatten_bat_entries(oa_fransat_ecn_entry *out,
                                      size_t cap,
                                      const oa_fransat_ecn_entry *entries,
                                      size_t count, int32_t *counter_out)
{
    size_t n = count < cap ? count : cap;
    size_t i;
    if (counter_out)
        *counter_out = 0;
    if (!out || !entries)
        return 0;
    for (i = 0; i < n; i++)
        out[i] = entries[i];
    return n;
}

int oa_fransat_is_bouquet(int32_t mode_word_20, int32_t bouquet_id,
                          size_t entry_count, int32_t *selected_index_io)
{
    uint32_t id = (uint32_t)bouquet_id;
    if (mode_word_20 == 10) {
        if (id - 0x70u > 0xeu)
            return 0;
        if (bouquet_id == 0x71 && selected_index_io)
            *selected_index_io = (int32_t)entry_count;
        return 1;
    }
    if (mode_word_20 == 11) {
        if (id - 0x130u <= 0xeu || id - 0x550u <= 0xeu)
            return 1;
        return id - 0x70u < 0xfu;
    }
    return 0;
}

int oa_tivibu_is_bouquet(int32_t word_14, int32_t bouquet_id,
                         int is4k_supported)
{
    if (word_14 != 0x14)
        return 0;
    if (is4k_supported)
        return bouquet_id == 0x59;
    return bouquet_id == 0x58;
}

void oa_fransat_set_selected_bouquet_index(int32_t *selected_index_io,
                                           int32_t index)
{
    if (!selected_index_io)
        return;
    *selected_index_io = index;
}

int32_t oa_fransat_get_selected_bouquet_index(
    const int32_t *selected_index_io)
{
    if (!selected_index_io)
        return 0;
    return *selected_index_io;
}

oa_tivibu_update_plan oa_tivibu_update_decision(int is_bouquet,
                                                int word_28_nonzero)
{
    oa_tivibu_update_plan d;

    memset(&d, 0, sizeof d);
    if (!is_bouquet)
        return d;
    d.release_first = word_28_nonzero != 0;
    d.do_build = 1;
    d.do_found_notify = 1;
    return d;
}

int oa_fransat_query_name_in_bouquet(size_t bouquet_count, int32_t index,
                                     const char *per_bouquet_name,
                                     const char *selected_name, char *out,
                                     size_t out_cap)
{
    const char *src;
    if (!out || out_cap == 0)
        return -1;
    if (bouquet_count == 0 || (uint32_t)index >= bouquet_count) {
        src = selected_name;
        snprintf(out, out_cap, "%s", src ? src : "");
        return 0;
    }
    src = per_bouquet_name;
    snprintf(out, out_cap, "%s", src ? src : "");
    return 1;
}

const char *oa_fransat_selected_bouquet_name(const char *eclipse_name,
                                             const char *static_default)
{
    if (eclipse_name && eclipse_name[0] != '\0')
        return eclipse_name;
    return static_default;
}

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
        row->mapped_type = oa_service_map_type((uint8_t)e->type_word);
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

/* AntennaSettingsDirect/Unicable/DiseqcSwitch dialog structure.
 * Recovered from initialiseFields @0xd9ad68 (Direct),
 * @0xda022c (Unicable) and @0xd9cb94 (DiseqcSwitch), aurora MD5
 * 64c252340d3af6c5d66072611b7bad7a.
 *
 * Direct: one type-2 row (SATELLITE_SEARCH) whose values are the
 * satellite names. When the tuner index (this+0x22c4) is < 18 and
 * its bit is set in mask 0x2b022, all satellites are offered with
 * the current index preselected; otherwise only the current
 * satellite is offered.
 *
 * DiseqcSwitch: one type-2 row per switch port (count this+0x25bc),
 * label = lookup(DISEQC_SWITCH) + (port+1) + ")". Values: with the
 * tuner-mask branch (index < 0x16, mask DAT_00d9cf00) all satellite
 * names plus NONE last; otherwise a single preset name or NONE.
 *
 * Unicable: >=7 dynamic slots keyed by tuner-index bitmasks
 * (DAT_00da0584/0878/087c) with labels extracted here in case
 * order; per-slot value construction is deferred (documented). */
#ifndef OPENAURORA_ANTENNA_DIALOGS_H
#define OPENAURORA_ANTENNA_DIALOGS_H

#include <stddef.h>

/* Direct-dialog mask branch (0x2b022, index < 18): 1 when all
 * satellites are offered. */
int oa_ant_direct_offer_all(unsigned tuner_index);

/* DiseqcSwitch mask branch (0x2ab022, index < 0x16): 1 when all
 * satellites + NONE are offered per port. */
int oa_ant_diseqc_offer_all(unsigned tuner_index);

/* Deferred-save branch (mask 0x66002, bits {1,13,14,17,18}):
 * type < 0x13 with bit clear -> main path (types 0xf/0x10 push
 * key 0x211, mutating 0xf to 1 first); mask bit set or
 * type >= 0x13 -> push key 0x212. */
enum {
    OA_ANT_SAVE_MAIN = 0,
    OA_ANT_SAVE_KEY_211,
    OA_ANT_SAVE_KEY_212,
};
int oa_ant_save_branch(unsigned installation_type);

/* Shared tune/signal timers: 1000 ms, signal id 0, tune id 1. */
#define OA_ANT_TIMER_MS 1000
#define OA_ANT_TIMER_SIGNAL_ID 0
#define OA_ANT_TIMER_TUNE_ID 1

/* Diseqc port label: "<DISEQC_SWITCH lookup><n>)" — caller passes
 * the already-looked-up base text; out receives it + number + ')'. */
void oa_ant_diseqc_port_label(const char *base, int port_index, char *out,
                              size_t len);

/* SVGTextEntryBox numeric semantics (getNumericContents
 * @0x10b701c, setNumericContents @0x10b81f4): entry mode 7 parses
 * hex via strtol(...,16) and formats with a width format; other
 * modes parse right-to-left over alphabet "0123456789" (weight
 * advances only on found digits). Set clamps to [min,max] when
 * those are >= 0, silently does nothing for negative values or
 * overlong text; mode 8/10 zero-pads left to max chars. */
int oa_ant_numeric_parse(const char *text, int hex_mode);
int oa_ant_numeric_clamp(int value, int minv, int maxv);
void oa_ant_numeric_format(int value, int max_chars, int hex_mode,
                           int zero_pad, char *out, size_t len);

/* Unicable slot labels in case order (1..4, 6); slot 0/5 dynamic. */
const char *oa_ant_unicable_slot_label(int slot);

/* SatelliteAutoSearchInitDialog dispatch (init @0xda5ee4): the
 * tuner-config vt+0x54 antenna-type word selects the settings
 * dialog class; anything else returns result 1 with no dialog.
 * The InstallationType ctor argument (stored at dialog+0x22c0,
 * the value the Unicable/Diseqc masks index by) is forwarded by
 * this dispatcher; the antenna navigator passes 5. */
enum {
    OA_ANT_INIT_NONE = 0,
    OA_ANT_INIT_DIRECT,
    OA_ANT_INIT_UNICABLE,
    OA_ANT_INIT_DISEQC,
};
int oa_ant_init_dispatch(int antenna_type_word);

/* Unicable full slot model (initialiseFields @0xda022c):
 *  slot 0 STANDARD (type 2, VERSION 1/2 values, always)
 *  slot 1 SATELLITE_POSITION_1 (type 2; multi mask 0x22b022)
 *  slot 2 SATELLITE_POSITION_2 (type 2; multi mask 0x22b022)
 *  slot 3 USER_BAND (type 2; bands 1..32 under same mask)
 *  slot 4 BAND_FREQ (type 13 numeric)
 *  slot 5 USER_BAND (2) (type 2; mask 0x2b022; dual gate)
 *  slot 6 BAND_FREQ (2) (type 13 numeric; dual gate)
 * Slots 5/6 require multi-tuner && dual-cable-selected. */
enum {
    OA_UNI_VALUES_NONE = 0,
    OA_UNI_VALUES_VERSION12,
    OA_UNI_VALUES_MULTI_SATS,
    OA_UNI_VALUES_SINGLE,
    OA_UNI_VALUES_BANDS,
};
typedef struct {
    int id;
    const char *label;
    int type;
    int values_kind;
} oa_unicable_slot;

/* Cases 1-3 multi-offer gate: idx < 0x16 && bit in 0x22b022. */
int oa_ant_unicable_offer_all(unsigned tuner_index);
/* Case 5 values gate: idx < 0x12 && bit in 0x2b022. */
int oa_ant_unicable_case5_offer_all(unsigned tuner_index);
/* Current-fetch gate (cases 3/4/6): idx-2 < 0x14 && bit in 0x95409. */
int oa_ant_unicable_fetch_current(unsigned tuner_index);
/* Special index set S = {1,13,15,17}. */
int oa_ant_unicable_in_s(unsigned tuner_index);
/* Resolve one slot; -ENOENT when gated out (5/6 without dual). */
int oa_ant_unicable_resolve(int slot, int multi_tuner, int dual_cable,
                            unsigned tuner_index, oa_unicable_slot *out);

/* Per-slot persisted state (updateSettings @0xd9fec0 fields):
 * 0x25ac standard, 0x25a0/0x25a4 positions, 0x258c/0x2590 band1/
 * freq1, 0x2594/0x2598 band2/freq2, 0x25a9 freq1-dirty byte,
 * plus the derived current-satellite fields 0x4f8/0x538. */
typedef struct {
    int standard; /* 0 = VERSION 1, 1 = VERSION 2 */
    int pos1, pos2;
    int band1, freq1, band2, freq2;
    int freq1_dirty;
    int current_sat;
    int pos_sel; /* 1 or 2 */
} oa_unicable_state;

/* Default band frequencies (MHz), vendor table @0x14e1904. */
int oa_ant_unicable_default_freq(int band);

/* Apply one slot edit with vendor semantics (update* helpers):
 * pos slots update current/posSel with NONE-sentinel handling;
 * band slots clamp when standard==0 (band>8 -> 32?8:1) and refresh
 * freq1 from the default table when not dirty and offer-all;
 * freq slots write only under the offer-all gate. sat_count is
 * the NONE sentinel value. Returns 0 when tolerated. */
int oa_ant_unicable_apply(oa_unicable_state *st, int slot, int value,
                          unsigned tuner_index, int sat_count);

#endif /* OPENAURORA_ANTENNA_DIALOGS_H */

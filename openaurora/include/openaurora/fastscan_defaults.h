#ifndef OPENAURORA_FASTSCAN_DEFAULTS_H
#define OPENAURORA_FASTSCAN_DEFAULTS_H

#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

/*
 * SatelliteFastScanServiceFinder::useDefaultServiceDetails
 * pure per-entry decisions (aurora MD5
 * 64c252340d3af6c5d66072611b7bad7a; decompile + asm
 * @0xaa1fe4). Stock iterates SatelliteTSEntry incomplete
 * entries (36-byte records), marks each complete, builds a
 * Service object and pushes it to a vector (broadcast later
 * when nonempty; entry gate byte this+0x19a must be set).
 * The Service construction/broadcast legs are caller-side
 * here; this model returns the per-entry decisions:
 *
 * - name: "New program", except polsat mode (finder word
 *   +0x1ec == 0x16) -> sprintf("%d.%d.%d", service_id,
 *   word48, word4c). Provider string is "".
 * - non-fastscan flags: (flag14 ? 7 : 5), plus when
 *   word18 > 0: |0x10, and |0x20 when flag16 set.
 * - fastscan flags: (param2 ? 0x100 : 0) | 5 |
 *   (flag14 ? 2 : 0); always pushed.
 * - polsat mode (non-fastscan): polsat_service=true;
 *   polsat_id/locked copied when polsat_id != 0; the row
 *   is SKIPPED (not pushed) when polsat_id == 0xffff.
 * - mapped type via Service::mapType @0xaa8540 (identity
 *   for {0..6,10,11,12,16,17,22..28,31,32,129,130,211,254,
 *   255}, else 0; asm-verified).
 * - isFastScanNetwork @0xaa01ac: finder word +0x1ec with
 *   mask bit set in 0x18800c (ids {2,3,15,19,20} within
 *   <=20) or == 26 (asm-verified).
 *
 * Numeric Service-ctor argument mapping (positions after
 * name/provider; remaining stock args are branch constants
 * 0/-1/empty-string as recovered — see analysis):
 *   non-fastscan: service_id, -1, word10, word18, -1,
 *     word4c, word48, network_id, 0x100, 0, 0, mapped_type,
 *     network_type, flags
 *   fastscan: service_id, -1, word10, 0, word18, -1, -1,
 *     word4c, word48, network_id, mapped_type (later slot),
 *     network_type, flags (see analysis for full order)
 * The struct below carries the named values; reconstructing
 * the exact stock Service object is the caller's leg.
 *
 * Stock marks each source entry complete before building
 * its row (markServiceComplete); callers must do the same.
 */
typedef struct {
    uint32_t service_id;     /* +0x00 */
    uint32_t word04;         /* +0x04 */
    uint32_t word08;         /* +0x08 */
    uint32_t type_word;      /* +0x0c (low byte = mapType input) */
    int32_t word10;          /* +0x10 */
    uint8_t flag14;          /* +0x14 */
    uint8_t complete;        /* +0x15 */
    uint8_t flag16;          /* +0x16 */
    int32_t word18;          /* +0x18 */
    uint32_t polsat_id;      /* +0x1c */
    uint8_t polsat_locked;   /* +0x20 */
} oa_fastscan_service_entry;

/* SatelliteServiceInfoEntry ctors @0xa9f23c/@0xa9f1ec
 * (decompile + asm): words +0/+4/+8 from args (init) or 0
 * (default), +0xc = service_type arg (or 0), +0x10 = -1,
 * byte+0x14 = 1, byte+0x15 (complete) = 0, byte+0x16 = 0,
 * +0x18 = -1, +0x1c = 0, byte+0x20 = 0. Stock leaves byte
 * +0x17 uninitialized; not modeled (structs zeroed). */
void oa_fastscan_service_entry_default(oa_fastscan_service_entry *out);
void oa_fastscan_service_entry_init(oa_fastscan_service_entry *out,
                                    uint32_t word0, uint32_t word4,
                                    uint32_t word8, uint32_t service_type);

/* SatelliteTSEntry::markServiceComplete @0xa9f8f4 (asm):
 * first entry with complete==0 and service_id match ->
 * complete=1, TSEntry counter (+0x68) incremented, return.
 * Returns 1 when marked, else 0. completed_count may be
 * NULL. */
int oa_fastscan_mark_service_complete(oa_fastscan_service_entry *entries,
                                      size_t count, uint32_t service_id,
                                      int32_t *completed_count);

/* SatelliteTSEntry::getIncompleteServiceEntries
 * @0xaa0aa8: copies entries with complete==0, in order.
 * Returns rows written (<= out_cap). */
size_t oa_fastscan_get_incomplete(const oa_fastscan_service_entry *entries,
                                  size_t count,
                                  oa_fastscan_service_entry *out,
                                  size_t out_cap);

typedef struct {
    int enabled;             /* finder byte +0x19a gate */
    int32_t word48;          /* TSEntry +0x48 */
    int32_t word4c;          /* TSEntry +0x4c */
    int32_t network_id;      /* NIT::networkId */
    int32_t network_type;    /* TSA getNetworkType */
    int fastscan_network;    /* isFastScanNetwork() */
    int polsat_mode;         /* finder word +0x1ec == 0x16 */
    int param2;              /* bool arg -> 0x100 flag */
} oa_fastscan_default_ctx;

typedef struct {
    char name[64];
    uint32_t service_id;
    int32_t word10;
    int32_t word18;
    int32_t word48;
    int32_t word4c;
    int32_t network_id;
    int32_t network_type;
    int32_t mapped_type;
    int32_t flags;
    int fastscan_branch;
    int polsat_service;
    uint32_t polsat_id;
    int polsat_locked;
    /* Fransat rows (oa_fransat_use_default_details). */
    uint32_t onid;
    uint32_t tsid;
    int32_t ts_word;
    int32_t ecn;
    int fransat_service;
    /* SDT parse rows: CountryAvailabilityAccessor code. */
    int32_t country_code;
    int hevc_uhd;
    int tivibu_service;
} oa_fastscan_default_service;

/* Fransat variant (useDefaultFransatServiceDetails
 * @0xaa281c, decompile + asm): entries are 20-byte
 * FransatECNEntry records (getters asm-verified:
 * onid@+0, tsid@+4, sid@+8, ecn@+0xc, complete byte@+0x10;
 * markComplete sets +0x10=1). Stock loops per entry:
 * gate byte this+0x19a re-checked each iteration (zero ->
 * whole function returns); setCurrentTransportStream-
 * Address(onid, tsid) and getTSEntry(onid, tsid, &entry)
 * resolve a TSEntry word (+0x50, ldr [r7,#184] with entry
 * at r7+104 asm) or 0 on either failure; markComplete;
 * build Service("New program", "", sid, -1, ecn, -1, -1,
 * onid, tsid, ts_word, 0x100, 0, 0, 1, networkType, 7)
 * (ctor stack layout asm-verified @0xaa2942..aa2980);
 * setFransatService(true); push + broadcast per entry.
 * Our model: the ts_word resolution is a caller hook
 * (nonzero = found, *out_word set; NULL hook = always 0);
 * enabled is snapshotted (stock re-reads per entry);
 * markComplete/broadcast remain caller-side. */
typedef struct {
    uint32_t onid;       /* +0x00 */
    uint32_t tsid;       /* +0x04 */
    uint32_t sid;        /* +0x08 */
    int32_t ecn;         /* +0x0c */
    uint8_t complete;    /* +0x10 */
} oa_fransat_ecn_entry;

typedef int (*oa_fransat_ts_word_fn)(void *ud, uint32_t onid,
                                     uint32_t tsid, int32_t *out_word);

typedef struct {
    int enabled;             /* finder byte +0x19a gate */
    int32_t network_type;    /* TSA getNetworkType (this+0x80) */
} oa_fransat_default_ctx;

size_t oa_fransat_use_default_details(
    const oa_fransat_ecn_entry *entries, size_t count,
    const oa_fransat_default_ctx *ctx, oa_fransat_ts_word_fn ts_word,
    void *ud, oa_fastscan_default_service *out, size_t out_cap);

int oa_fastscan_is_fastscan_network(int32_t finder_word_1ec);
int32_t oa_service_map_type(uint8_t type_byte);

/* TSEntry update ops (@0xa9f694 updateService, @0xa9f808
 * updateServiceType, @0xa9f5dc findAndUpdateServiceWith-
 * Position, @0xa9f710 updatePolsatService, @0xa9f7a0
 * isPolsatServicePreviouslyUpdated, @0xa9f878
 * updateServiceHDSimulcastLCN, @0xa9f480 getService;
 * decompile + asm): all scan for the FIRST entry with a
 * matching service_id (+0x00) unless noted, stop there,
 * and are no-ops on miss. Stock returns are void for the
 * mutators; these wrappers return 1 when an entry was
 * updated/found (documented), which matches the in-stock
 * loop-exit conditions. */
int oa_fastscan_update_service(oa_fastscan_service_entry *entries,
                               size_t count, uint32_t service_id,
                               int32_t word10, int flag14);
int oa_fastscan_update_service_type(oa_fastscan_service_entry *entries,
                                    size_t count, uint32_t service_id,
                                    uint32_t type_word);
/* Type class for findAndUpdateServiceWithPosition:
 * 1 for {1,17,22,25,31,32,211,255}, 2 for {2,10,130},
 * else 0 (cmp chain asm-verified). */
int32_t oa_fastscan_service_type_class(uint32_t type_word);
/* First entry with word10 == position and class ==
 * wanted_class: sets byte +0x20 (polsat_locked) = 1.
 * Returns 1 when marked, else 0. */
int oa_fastscan_find_and_update_with_position(
    oa_fastscan_service_entry *entries, size_t count, int32_t position,
    int32_t wanted_class);
int oa_fastscan_update_polsat_service(oa_fastscan_service_entry *entries,
                                      size_t count, uint32_t service_id,
                                      uint32_t polsat_id, int32_t word10);
/* 1 when an entry with service_id and polsat_id has
 * word10 != -1 (scan continues past word10==-1 matches). */
int oa_fastscan_is_polsat_previously_updated(
    const oa_fastscan_service_entry *entries, size_t count,
    uint32_t service_id, uint32_t polsat_id);
int oa_fastscan_update_service_hd_simulcast_lcn(
    oa_fastscan_service_entry *entries, size_t count, uint32_t service_id,
    int32_t word18, int flag16);
/* getService @0xa9f480 (asm): first entry with word0 ==
 * arg1, word08 == arg2, word04 == arg3 (stock compares
 * +4 against the third arg and +8 against the second);
 * copies the 36-byte entry to *out. Returns 1/0. */
int oa_fastscan_get_service(const oa_fastscan_service_entry *entries,
                            size_t count, uint32_t word0,
                            uint32_t value_at_08, uint32_t value_at_04,
                            oa_fastscan_service_entry *out);

/* getPolsatServiceRequired @0xa9f524 (decompile + asm):
 * scans for entries matching (service_id, word08=onid,
 * word04=tsid); the match_index-th such entry (0-based
 * counter starting at -1, incremented per match) is copied
 * to *out. Stock call sites pass match_index 0. Returns
 * 1 found / 0 miss (out untouched). */
int oa_fastscan_get_polsat_service_required(
    const oa_fastscan_service_entry *entries, size_t count,
    int32_t match_index, uint32_t service_id, uint32_t onid,
    uint32_t tsid, oa_fastscan_service_entry *out);

/* processNIT LNB gating (@0xaa2ec0, decompile + asm):
 * polsat mode (finder word 0x16) or fastscan network ->
 * process only when lnb_id is in lnb_list and >= 0;
 * finder word 0x19 -> process with lnb_list[0] (stock
 * dereferences list begin unconditionally; empty list is
 * modeled as SKIP, documented deviation); otherwise
 * process only when lnb_id >= 0 equals configured_lnb_id
 * (finder word +0x1e8). Returns 1 process (*out_lnb_id
 * set) / 0 skip. */
int oa_fastscan_nit_lnb_gate(int32_t finder_word_1ec, int fastscan_network,
                             int32_t lnb_id, const int32_t *lnb_list,
                             size_t lnb_count, int32_t configured_lnb_id,
                             int32_t *out_lnb_id);

/* processNIT frequency substitution (@0xaa2ec0): when
 * |current - desc| in [3001, 6999] (unsigned
 * (diff-0xbb9) < 3999) and (desc_polarisation == 0) ==
 * current_is_horizontal, the current TSA frequency wins;
 * otherwise the descriptor frequency. */
int32_t oa_fastscan_nit_frequency(int32_t desc_freq, int32_t current_freq,
                                  int32_t desc_polarisation,
                                  int current_is_horizontal);

/* processNIT modulation code: isDVBS2 ? 0x20 : 0x22. */
int32_t oa_fastscan_nit_modulation_code(int is_dvbs2);

/* processTivibuBAT @0xaa10c4: finder LCN vector cleared
 * (end=begin) then all 12-byte bouquet records copied in
 * order. Modeled over plain arrays: copies
 * min(src_count, dst_cap) records (stock vector grows
 * unbounded; cap is the caller's), returns copied count.
 * NULL -> 0. */
typedef struct {
    uint32_t w[3];
} oa_tivibu_lcn_entry;

size_t oa_tivibu_replace_lcn_entries(oa_tivibu_lcn_entry *dst,
                                     size_t dst_cap,
                                     const oa_tivibu_lcn_entry *src,
                                     size_t src_count);

/* processNIT polsat channel step (@0xaa2ec0, polsat-mode
 * loop; decompile + asm): per PolsatChannelDescriptor
 * service (service_id, cp_service_id, channel_id):
 * - not previously updated (isPolsatServicePreviously-
 *   Updated == 0): if getPolsatServiceRequired(0, sid,
 *   onid, tsid) also misses, produce a fresh init entry
 *   (sid, tsid, onid, type 0); updatePolsatService(sid,
 *   cp, channel) is then always applied to the TSEntry.
 * - previously updated: if getPolsatServiceRequired hits,
 *   produce a copy of that entry with word10=channel_id,
 *   word18=-1, polsat_id=cp, flag14=1, complete=0,
 *   flag16=0, and set *out_finder_flag_1a9 = 1 (stock
 *   byte this+0x1a9, cleared at processNIT entry and
 *   sticky within the call; caller accumulates).
 * Returns 1 when an entry was produced (*out_entry set). */
int oa_fastscan_nit_polsat_channel_step(
    oa_fastscan_service_entry *entries, size_t count, uint32_t tsid,
    uint32_t onid, uint32_t service_id, uint32_t cp_service_id,
    int32_t channel_id, oa_fastscan_service_entry *out_entry,
    int *out_finder_flag_1a9);

/* processNIT tail TSEntry push condition (@0xaa2ec0):
 * stock pushes the built TSEntry only when its iVar6 is
 * nonzero, which is set by the service-list loop (any
 * entry) and by polsat fresh-entry pushes — NOT by
 * previously-updated polsat copies. */
int oa_fastscan_nit_tsentry_push_condition(int service_entries_produced,
                                           int polsat_fresh_produced);

/* LCN application loops (@0xaa2ec0): per (service_id,
 * lcn, visible) apply updateService (or the HD-simulcast
 * variant updateServiceHDSimulcastLCN). Returns the
 * number of updates that found an entry. Descriptor
 * parsing and the logical/nordig fallback selection are
 * caller-side (see analysis). */
typedef struct {
    uint32_t service_id;
    int32_t lcn;
    int visible;
} oa_fastscan_lcn_update;

size_t oa_fastscan_apply_lcn_updates(oa_fastscan_service_entry *entries,
                                     size_t count,
                                     const oa_fastscan_lcn_update *updates,
                                     size_t update_count);
size_t oa_fastscan_apply_hd_lcn_updates(
    oa_fastscan_service_entry *entries, size_t count,
    const oa_fastscan_lcn_update *updates, size_t update_count);

/* processNIT LCN fallback selection (@0xaa2ec0 else
 * branch; decompile + asm call sites): descriptor fetch
 * attempts in order — logical#1, nordig#1, nordig#2,
 * logical#2, logical#3(no-arg variant) — each succeeding
 * on nonzero descriptor length:
 *   L1 -> LOGICAL_PLAIN (lcn/visible with false arg)
 *   N1 -> NORDIG_PLAIN
 *   N2 -> NORDIG_REQUIRED (required-fetch loop with the
 *         3-char country gate below)
 *   L2 -> LOGICAL_PLAIN
 *   L3 -> LOGICAL_FASTSCAN_ARG (lcn/visible arg =
 *         isFastScanNetwork result)
 *   none -> NONE (HD simulcast leg still runs in stock;
 *         modeled caller-side)
 * Presence flags are nonzero = descriptor length != 0. */
typedef enum {
    OA_FASTSCAN_LCN_NONE = 0,
    OA_FASTSCAN_LCN_LOGICAL_PLAIN,
    OA_FASTSCAN_LCN_NORDIG_PLAIN,
    OA_FASTSCAN_LCN_NORDIG_REQUIRED,
    OA_FASTSCAN_LCN_LOGICAL_FASTSCAN_ARG,
} oa_fastscan_lcn_mode;

oa_fastscan_lcn_mode oa_fastscan_nit_select_lcn(int logical1_present,
                                                int nordig1_present,
                                                int nordig2_present,
                                                int logical2_present,
                                                int logical3_present);

/* Nordig required-loop country gate (asm/decompile):
 * both strings non-NULL and the first 3 chars match with
 * the descriptor side lowercased (tolower) against the
 * CountryIF string as-is. Short strings compare with
 * '\0' padding (stock reads raw bytes; modeled safely). */
int oa_fastscan_nordig_country_matches(const char *country_if_string,
                                       const char *descriptor_country);

/* Finder state surface (@0xaa00f4 checkSiComplete,
 * @0xaa009c checkSdtsComplete, @0xa9e730 setCountry,
 * @0xa9e9c8 setInScanning, @0xa9e968 setSDTVersion,
 * @0xa9e998 setNitRequiredFlag; decompile + asm):
 * - checkSdtsComplete: SDT wrapper vector (this+0x184)
 *   count == 1 and its SubtableAddress tid == 0x42.
 * - checkSiComplete: byte+0x19a = (NIT ptr this+0x16c
 *   != NULL); if byte+0x199 == 0, byte+0x199 =
 *   checkSdtsComplete() (sticky once set).
 * - setCountry: stores CountryCode word at +0x1a0.
 * - setInScanning(b): byte+0x1f0 = b; if b, words
 *   +0x34 and +0x5c cleared.
 * - setSDTVersion: stub, returns 1 always (asm movs r0,#1).
 * - setNitRequiredFlag: empty stub (no stores).
 * initialise/threadMain/lock* message sends remain
 * caller-side thread legs. */
typedef struct {
    uint8_t sdts_complete_199;
    uint8_t nit_present_gate_19a;
    uint8_t polsat_found_1a9;
    uint8_t in_scanning_1f0;
    int32_t country_1a0;
    int32_t word_34;
    int32_t word_5c;
    /* Constructor defaults (@0xaa144c decompile): */
    uint8_t byte_198;
    uint8_t byte_1a8;
    uint8_t byte_204;
    uint8_t byte_20c;
    uint8_t byte_214;
    int32_t finder_word_1ec;
    int32_t word_200;
    int32_t word_1b4;
    int32_t word_1ac;
    int32_t word_1b0;
    int32_t searched_lnb_id_1e8;
} oa_fastscan_finder_state;

/* Remaining small finder surface (decompile + asm):
 * - setSearchedLNBId @0xaa0144: word+0x1e8 = id (the
 *   configured LNB used by processNIT gating).
 * - getCurrentFSTVersion @0xa9ec38: returns word+0x200;
 *   setCurrentFSTVersion @0xa9ec04 stores it.
 * - setVersionControlRequired @0xa9ebd0: byte+0x204 = bool.
 * - clearNitVersionList @0xa9ecf4: byte+0x214 = 0, then
 *   keeper clear (caller-side).
 * - isPremiumLcnFound @0xa9eb10 (alias
 *   isServiceListUpdateWrittenToNVRAMRequired): returns 0
 *   always (asm movs r0,#0).
 * - setInstallationType @0xa9e938: returns 1, no stores.
 * - isOtherModeEnabled @0xa9eba0, setNITFilter @0xa9e8d8,
 *   lockInProgress @0xa9e908, setNitRequiredFlag
 *   @0xa9e998, setPreferredNetwork @0xa9ec6c,
 *   setStandardLCNNumbering @0xa9eb40: empty stubs
 *   (canary-only bodies; modeled as C no-ops below where
 *   a return value is observable). */
void oa_fastscan_state_set_searched_lnb_id(oa_fastscan_finder_state *state,
                                           int32_t lnb_id);
int32_t oa_fastscan_state_get_current_fst_version(
    const oa_fastscan_finder_state *state);
void oa_fastscan_state_set_current_fst_version(
    oa_fastscan_finder_state *state, uint32_t version);
void oa_fastscan_state_set_version_control_required(
    oa_fastscan_finder_state *state, int required);
void oa_fastscan_state_clear_nit_version_list(oa_fastscan_finder_state *state);
int oa_fastscan_is_premium_lcn_found(void);
int oa_fastscan_set_installation_type(int32_t installation_type);

/* Lock-event decisions (@0xaa1afc transportStreamLocked,
 * @0xaa0670 transportStreamLockFail, @0xaa0068
 * transportStreamLostLock; decompile): Locked copies TSA
 * to slots +0x80/+0xc8/+0x110 then starts looking; Fail
 * copies to +0x80/+0xc8 then broadcasts; LostLock only
 * stops looking (no TSA copy). TSA copies and
 * start/stop/broadcast are caller legs. */
typedef enum {
    OA_FINDER_LOCK_LOST = 0,
    OA_FINDER_LOCK_FAIL,
    OA_FINDER_LOCK_SUCCEEDED,
} oa_finder_lock_kind;

typedef struct {
    int copy_slot_80;
    int copy_slot_c8;
    int copy_slot_110;
    int start_looking;
    int stop_looking;
    int broadcast;
} oa_finder_lock_decision;

oa_finder_lock_decision oa_fastscan_lock_event_decision(int kind);

/* SatelliteFastScanServiceFinder ctor @0xaa144c
 * (decompile): all scalar state zeroed except
 * country +0x1a0 = -1, words +0x1ac/+0x1b0 = 1000,
 * byte+0x1a8 = 1, byte+0x1a9 = 1, word+0x1b4 = -1,
 * word+0x200 = -1; hub/keeper/processor pointers
 * wired at +0x30/+0x3c/+0x58/+0x158/+0x15c/+0x160/
 * +0x164/+0x168/+0x1d8/+0x208/+0x210 (caller-side). */
void oa_fastscan_finder_state_init(oa_fastscan_finder_state *state);

typedef int (*oa_fastscan_check_sdts_fn)(void *ud);

void oa_fastscan_state_set_country(oa_fastscan_finder_state *state,
                                   int32_t country_code);
void oa_fastscan_state_set_in_scanning(oa_fastscan_finder_state *state,
                                       int in_scanning);
/* Returns the new gate byte (0/1). NULL state -> 0. A NULL
 * check_sdts hook counts as incomplete (stock always calls
 * the method; the hook models it). */
int oa_fastscan_state_check_si_complete(
    oa_fastscan_finder_state *state, const void *nit_ptr,
    oa_fastscan_check_sdts_fn check_sdts, void *ud);
int oa_fastscan_check_sdts_complete(const int32_t *sdt_tids,
                                    size_t count);
int oa_fastscan_set_sdt_version(uint32_t a, uint32_t b, uint32_t c);

/* SatelliteTSEntry::addService @0xaa0a74: plain
 * push_back append onto the entry vector (this+0x5c) —
 * no dedup, no complete-state check. Stock vector grows
 * unbounded; cap is caller-side here. Returns 1 appended
 * / 0 on NULL or full. */
int oa_fastscan_tsentry_add_service(oa_fastscan_service_entry *entries,
                                    size_t *count_io, size_t cap,
                                    const oa_fastscan_service_entry *entry);

/* Thread-lifecycle legs (caller-side, documented from
 * asm/decompile @0xa9ec9c terminateThread, @0xa9f99c
 * waitForExit, @0xaa4dd8 threadMain): terminateThread
 * sends a 4-byte AnyMessage whose sole word is the
 * vtable/type pointer 0x13efbf0 to the queue at
 * this+0x1d4; waitForExit joins the FrostThread at
 * this+0x1d0; threadMain is a message loop with a
 * 20000-unit timeout recomputing elapsed via
 * FROST_TimeSubtract, bouquet processing for finder
 * words 0xd (Fransat) / 0x19 (Tivibu), linkage/incomplete
 * client updates, and per-entry broadcasts. Also noted
 * as empty stubs in this build (asm: canary-only bodies):
 * setNITFilter @0xa9e8d8 and lockInProgress @0xa9e908. */

/* threadMain dispatch (@0xaa4dd8; decompile + asm cmp
 * chain #18/#12/#17/#20/#47): message type from
 * vtable+8 call — 0x12 SDT, 0x11 transport-stream
 * status, 0x13 BAT, 0x14 NIT, 0x2f FST, 0xc and all
 * others ignored (loop continues). BAT/FST/SDT
 * processing additionally requires gate byte+0x19a and
 * locked flag (uVar11); SDT checkSiComplete runs when
 * uVar11 regardless of gate. The SDT version-keeper
 * sub-branch and the 20000-unit timeout selector remain
 * documented-open (see analysis). */
typedef enum {
    OA_FINDER_THREAD_IGNORE = 0,
    OA_FINDER_THREAD_SDT,
    OA_FINDER_THREAD_TS_STATUS,
    OA_FINDER_THREAD_BAT,
    OA_FINDER_THREAD_NIT,
    OA_FINDER_THREAD_FST,
} oa_fastscan_thread_msg_kind;

oa_fastscan_thread_msg_kind oa_fastscan_thread_dispatch(int32_t msg_type);

/* TS-status gate (type 0x11): (network_type & 0x22) set
 * and finder word neither 0x11 nor 0. */
int oa_fastscan_thread_ts_gate(uint32_t network_type, int32_t finder_word);

typedef enum {
    OA_FINDER_TS_NONE = 0,
    OA_FINDER_TS_LOCK_FAIL,
    OA_FINDER_TS_LOCKED,
    OA_FINDER_TS_STOP,
} oa_fastscan_ts_action;

/* status 1 -> lockFail (gate), 0 -> locked (gate, caller
 * resets timer/locked locals), 2 -> stopLooking (always),
 * else none. */
oa_fastscan_ts_action oa_fastscan_thread_ts_action(int32_t status,
                                                   int gate);

/* BAT (0x13) / FST (0x2f) acceptance: gate byte+0x19a and
 * locked flag both required. */
int oa_fastscan_thread_bat_fst_accepted(int gate_19a, int locked_uvar11);
/* SDT (0x12) processing requires both; checkSiComplete
 * afterwards runs whenever locked (either gate state). */
int oa_fastscan_thread_sdt_should_process(int gate_19a, int locked_uvar11);
int oa_fastscan_thread_sdt_should_check_si(int locked_uvar11);

/* NIT (0x14) acceptance (tid/finder-word rules; the
 * locked-uVar11 processing gate is the caller's):
 * tid 0xbc -> accept; word 5 -> accept iff a subtable
 * with onid 0x46 was found; word 0x16 -> accept iff
 * network_id == 0x71 or home_transponder_match;
 * word 0xd -> accept; word 0x19 -> accept iff
 * home_transponder_match; else reject. */
int oa_fastscan_thread_nit_accept(int32_t tid, int32_t finder_word,
                                  int home_transponder_match,
                                  int32_t network_id, int found_onid_46);

/* Thread exit after NIT processing (LAB_00aa5c10):
 * exits only on the non-fastscan path when the prior
 * locked flag was 0. */
int oa_fastscan_thread_nit_exits(int is_fastscan, int locked_before);

/* threadMain timeout selector (@0xaa4dd8; decompile +
 * asm cmp chain #25/#13): remaining = 20000 - elapsed.
 * timed_out = remaining < 0. Decision flags mirror the
 * stock label flow: NORMAL = updateClientsFromIncomplete-
 * Services(byte199==0), LINKAGE = LAB_00aa4f70 block,
 * COMPLETION = LAB_00aa4fec block, RESET = locals
 * 3f0/3f8 cleared (LAB_00aa4fe4 with local_3e4==0, or
 * the LAB_00aa4f64 !locked fallthrough). timeout_minus_one
 * selects receive timeout -1 vs the remaining budget.
 * Multiple actions can be set (NORMAL then LINKAGE then
 * COMPLETION run sequentially in stock). */
typedef struct {
    int normal_update;
    int linkage_update;
    int completion;
    int reset_locals;
    int timeout_minus_one;
} oa_fastscan_timeout_decision;

oa_fastscan_timeout_decision oa_fastscan_thread_timeout_decision(
    int timed_out, int local_3e4, int local_3f0, int local_3f8,
    int32_t finder_word, int byte45, int byte46, int byte1a5,
    int byte1a6, int locked_uvar11);

/* SDT (0x12) version sub-branch (@0xaa4dd8; decompile):
 * words 0x19/0xd with byte+0x198 set and byte+0x1f0 clear
 * take the version path; byte+0x1f0 set -> plain update;
 * byte+0x198 clear -> no update call; other words ->
 * plain updateClientsFromSDT. On the version path the
 * update runs when checkNewSdtVersion reports changed or
 * (byte45 && !byte46) or (byte1a5 && !byte1a6); the flag
 * reset (0x20c=0, 0x1a4=1, 0x214=0, timer reset) applies
 * only when that update returns nonzero and byte+0x1a8
 * is set with byte+0x45/0x1a5 clear. */
typedef enum {
    OA_FASTSCAN_SDT_NONE = 0,
    OA_FASTSCAN_SDT_PLAIN_UPDATE,
    OA_FASTSCAN_SDT_VERSION_UPDATE,
} oa_fastscan_sdt_mode;

typedef struct {
    oa_fastscan_sdt_mode mode;
    int reset_flags;
} oa_fastscan_sdt_decision;

oa_fastscan_sdt_decision oa_fastscan_thread_sdt_decision(
    int32_t finder_word, int byte198, int byte1f0, int version_changed,
    int byte45, int byte46, int byte1a5, int byte1a6, int byte1a8,
    int update_result);

/* Completion predicates (@0xa9f954 allServicesComplete,
 * @0xa9feec allFransatServicesComplete, @0xaa084c
 * allTivibuServicesComplete): completed counter ==
 * entry count (TSEntry counter +0x68; Fransat counter
 * +0x34; Tivibu compares selected-bouquet count against
 * finder word +0x5c). */
int oa_fastscan_tsentry_all_complete(int32_t completed_counter,
                                     size_t entry_count);
int oa_fransat_all_complete(size_t entry_count, int32_t completed_counter);
int oa_fastscan_tivibu_all_complete(size_t bouquet_count,
                                    int32_t finder_word_5c);

/* markAllFransatServicesComplete @0xa9fe78: counter :=
 * count, then markComplete on every incomplete entry. */
void oa_fransat_mark_all_complete(oa_fransat_ecn_entry *entries,
                                  size_t count, int32_t *counter);

/* updateClientsFromIncompleteServices @0xaa2b08 decision
 * (decompile): gate byte+0x19a first. Fransat word 0xd:
 * run defaults when byte+0x1f0 clear; broadcast iff
 * allFransatComplete && no incomplete linkage entries
 * && vt+0x84 == 0. Tivibu word 0x19: broadcast iff
 * allTivibuComplete && vt+0x84 == 0 (and clear LCN vec +
 * word+0x5c). Else: per incomplete TSEntry run defaults
 * and bump counter this+0x19c (byte+0x1a7 set when the
 * counter reaches total during the loop); broadcast iff
 * total > 0, final counter == total, vt+0x84 == 0.
 * tsentry_flags[i] is TSEntry i's allServicesComplete. */
typedef struct {
    int gate_19a;
    int32_t finder_word;
    int byte_1f0;
    int all_fransat_complete;
    int fransat_incomplete_nonzero;
    int all_tivibu_complete;
    int v84_result;
    const int *tsentry_flags;
    size_t tsentry_count;
    int32_t initial_counter;
} oa_finder_incomplete_input;

typedef struct {
    int run_fransat_defaults;
    int broadcast;
    int set_byte214;
    int clear_tivibu_lcn;
    size_t defaults_runs;
    int reached_total;
    int32_t final_counter;
} oa_finder_incomplete_decision;

oa_finder_incomplete_decision oa_finder_update_clients_from_incomplete(
    const oa_finder_incomplete_input *input);

/* updateClientsFromIncompleteLinkageServices @0xaa25dc
 * (decompile + asm): per Fransat ECN entry, resolve TS
 * via setCurrentTransportStreamAddress + getTSEntry
 * (hook: 1 found with word+optional name override,
 * 0 TSEntry-miss (word 0, default name "New program"),
 * -1 setCurrent failure -> entry skipped entirely).
 * Row: Service(name, "", sid, -1, 5000, -1, -1, onid,
 * tsid, ts_word, 0x100, 0, 0xc, 1, 0x22, 5) +
 * setFransatService(true), broadcast per entry. */
typedef int (*oa_finder_linkage_ts_fn)(void *ud, uint32_t onid,
                                       uint32_t tsid, int32_t *out_word,
                                       char *out_name, size_t name_cap);

size_t oa_finder_linkage_rows(const oa_fransat_ecn_entry *entries,
                              size_t count, oa_finder_linkage_ts_fn ts_resolve,
                              void *ud, oa_fastscan_default_service *out,
                              size_t out_cap);

/* Completion block (@0xaa4fec; decompile): local_3f8 :=
 * (counter == total); once-only sub-leg when byte199 &&
 * byte1a4 && !byte20c: byte20c=1, Fransat mark-all when
 * word==0xd, broadcast when vt+0x84==0 (with byte214=1);
 * timer reset when gate && !local_3f0 && counter != total. */
typedef struct {
    int local_3f8;
    int mark_all_fransat;
    int broadcast;
    int set_byte214;
    int timer_reset;
} oa_finder_completion_decision;

oa_finder_completion_decision oa_fastscan_thread_completion_decision(
    int32_t finder_word, int byte199, int byte1a4, int byte20c_in,
    int v84_result, int gate_19a, int local_3f0, int counter_eq_total);

/* updateClientsFromFST @0xaa1ea0 decisions (decompile):
 * gate byte+0x19a and TSEntry count>=1 required; on
 * fastscan networks version must be in [1,31] (unsigned
 * (version-1) > 0x1e rejects), with publisher notification
 * (byte+0x204: changed = version != word+0x200) and
 * version store when byte+0x1f0. Per TSEntry: parse runs
 * unconditionally; counter bumps only when the entry was
 * incomplete before and complete after; byte+0x1a7 set
 * when the counter reaches total mid-loop; broadcast
 * check (counter==total && vt+0x84==0) runs every
 * iteration after the increment step. */
typedef struct {
    int gate_19a;
    int is_fastscan;
    int32_t fst_version;
    int byte_204_publisher;
    int32_t prev_version_200;
    int byte_1f0;
    const int *was_complete_flags;
    const int *now_complete_flags;
    size_t tsentry_count;
    int32_t initial_counter;
    int v84_result;
} oa_finder_fst_input;

typedef struct {
    int early_return;
    int publish_search_state;
    int store_version;
    size_t parse_runs;
    int32_t final_counter;
    int reached_total_1a7;
    int broadcast_events;
    int set_byte214;
} oa_finder_fst_decision;

oa_finder_fst_decision oa_finder_update_clients_from_fst(
    const oa_finder_fst_input *input);

/* updateClientsFromSDT @0xaa4bc8 decisions (decompile):
 * gate byte+0x19a required. Word 0xd: parseFransat;
 * success broadcast path iff allFransatComplete && no
 * linkage entries && vt+0x84==0 (sets byte20c when
 * byte1a4 && !byte20c, byte46 when clear, byte214).
 * Word 0x19: parseTivibu; success iff allTivibuComplete
 * && vt+0x84==0 (sets byte46/byte1a6 when clear, clears
 * word+0x5c/Tivibu vec, byte214). Other words: per
 * TSEntry matching (tsid,onid) at entry+0x48/+0x4c parse
 * (polsat word 0x16 only when was-incomplete; generic
 * always), counter bump on incomplete->complete, and
 * broadcast check per match. Return value mirrors the
 * stock canary-arg (gate byte on handled paths, 0 on
 * early/gate-off/empty paths). */
typedef struct {
    int gate_19a;
    int32_t finder_word;
    int parse_result;
    int all_fransat_complete;
    int fransat_linkage_nonzero;
    int all_tivibu_complete;
    int v84_result;
    int byte1a4;
    int byte20c_in;
    int byte46_in;
    int byte1a6_in;
    int32_t sdt_tsid;
    int32_t sdt_onid;
    const uint32_t *entry_tsids;
    const uint32_t *entry_onids;
    const int *was_complete_flags;
    const int *now_complete_flags;
    size_t tsentry_count;
    int32_t initial_counter;
} oa_finder_sdt_input;

typedef struct {
    int return_value;
    int do_parse_fransat;
    int do_parse_tivibu;
    int do_parse_generic;
    int do_parse_polsat;
    int broadcast;
    int set_byte20c;
    int set_byte46;
    int set_byte1a6;
    int clear_tivibu;
    int set_byte214;
    size_t parse_runs;
    int32_t final_counter;
} oa_finder_sdt_decision;

oa_finder_sdt_decision oa_finder_update_clients_from_sdt(
    const oa_finder_sdt_input *input);

/* parseServiceDetailsFromSDT @0xaa375c /
 * parseServiceDetailsFromFST @0xaa1b50 entry-building
 * decisions (decompile + asm): gate byte+0x19a required.
 * Per parsed service: getService(sid, onid, tsid) lookup
 * (crossed args as in getService); miss skips. Hit ->
 * markServiceComplete(sid); word14 == 0 (flag14/complete/
 * flag16 all clear in the found copy) -> accessor type
 * mapped and stored via updateServiceType, ctor type =
 * mapType(mapped); otherwise ctor type =
 * mapType((uint8)word14). Flags: flag14 ? 7 : 5, FST adds
 * 0x8 when provider != "Free to air". SDT ctor passes
 * word10+word18+country; FST passes word10 only (word18
 * slot -1). Broadcast: rows>0 -> full (0,1); gate-on
 * with zero rows -> empty (4,1); gate-off -> none.
 * Name/provider/hevc/country parsing is caller-side. */
typedef struct {
    uint32_t service_id;
    uint32_t onid;
    uint32_t tsid;
    const char *name;
    const char *provider;
    uint8_t accessor_type;
    int hevc_uhd;
    int country_available;
    int32_t country_code;
} oa_fastscan_parse_service_input;

typedef struct {
    int broadcast_first_arg; /* -1 none, 0 full, 4 empty */
    size_t rows_produced;
} oa_fastscan_parse_outcome;

size_t oa_fastscan_parse_from_sdt(
    oa_fastscan_service_entry *entries, size_t count,
    const oa_fastscan_parse_service_input *services, size_t service_count,
    int gate_19a, int32_t network_id, int32_t network_type,
    oa_fastscan_default_service *out, size_t out_cap,
    oa_fastscan_parse_outcome *outcome);
size_t oa_fastscan_parse_from_fst(
    oa_fastscan_service_entry *entries, size_t count,
    const oa_fastscan_parse_service_input *services, size_t service_count,
    int gate_19a, int32_t network_id, int32_t network_type,
    oa_fastscan_default_service *out, size_t out_cap,
    oa_fastscan_parse_outcome *outcome);

/* SDT scrambled/EIT flags (Fransat/Tivibu parse,
 * @0xaa3f7c/@0xaa471c): base 0xf when scrambled
 * components present or a 0x53 descriptor exists, else
 * 7; EIT-present-following adds 0x2000. */
int32_t oa_fastscan_sdt_scrambled_flags(int scrambled, int desc53_present,
                                        int eit_present_following);

/* parsePolsatServiceDetailsFromSDT @0xaa3b60 decisions:
 * per SDT service, loop over getPolsatServiceRequired
 * matches (idx 0,1,...) while finder byte+0x1a9 is set
 * (do-while: at least one probe). Each required entry:
 * mark complete; flags flag14?7:5 (+0x10/+0x20 when
 * word18>0 by flag16, +8 scrambled, +0x2000 EIT);
 * word14==0 -> accessor type mapped + stored, else
 * mapType((uint8)word14); row skipped when the entry's
 * polsat_id == 0xffff (mark/type still applied).
 * Broadcast kinds as in oa_fastscan_parse_from_sdt. */
typedef struct {
    uint32_t service_id;
    uint32_t onid;
    uint32_t tsid;
    const char *name;
    const char *provider;
    uint8_t accessor_type;
    int scrambled;
    int eit_present_following;
    int country_available;
    int32_t country_code;
    int hevc_uhd;
} oa_fastscan_polsat_parse_input;

size_t oa_fastscan_parse_polsat_from_sdt(
    oa_fastscan_service_entry *entries, size_t count,
    const oa_fastscan_polsat_parse_input *services, size_t service_count,
    int gate_19a, int finder_flag_1a9, int32_t network_id,
    int32_t network_type, oa_fastscan_default_service *out, size_t out_cap,
    oa_fastscan_parse_outcome *outcome);

/* Fransat/Tivibu parse row builders (@0xaa3f7c /
 * @0xaa471c; ECN/LCN lookup, mark*Complete gating, and
 * linkage-descriptor handling are caller-side):
 * Fransat row word10 = ECN value, mapped = mapType(
 * accessor_type), flags via oa_fastscan_sdt_scrambled_
 * flags, setFransatService. Tivibu row (per marked LCN
 * entry) word10 = lcn, same flags, setTivibuService.
 * ts_word is caller-resolved (Fransat: TSEntry+0x50 or
 * 0; Tivibu: TSEntry+0x50 or networkId fallback). */
typedef struct {
    const char *name;
    const char *provider;
    uint32_t service_id;
    int32_t word10_value;
    uint32_t onid;
    uint32_t tsid;
    int32_t ts_word;
    int32_t network_id;
    int32_t network_type;
    uint8_t accessor_type;
    int scrambled;
    int desc53_present;
    int eit_present_following;
    int country_available;
    int32_t country_code;
    int hevc_uhd;
} oa_fastscan_operator_row_input;

int oa_fastscan_fransat_row(const oa_fastscan_operator_row_input *in,
                            oa_fastscan_default_service *out);
int oa_fastscan_tivibu_row(const oa_fastscan_operator_row_input *in,
                           oa_fastscan_default_service *out);

/* Parse-tail flag reset (Fransat/Tivibu broadcast tails):
 * byte1a8 set, byte1f0 clear, byte45 clear, and (Tivibu
 * only) byte1a5 clear -> byte20c=0, byte1a4=1. */
int oa_fastscan_parse_tail_reset(int byte1a8, int byte1f0, int byte45,
                                 int byte1a5, int require_1a5_clear);

/* markFransatServiceComplete @0xa9fdd0 /
 * markTivibuServiceComplete @0xaa0794 (decompile + asm):
 * first incomplete entry matching (sid,onid,tsid) resp.
 * (sid,lcn) is marked complete and the finder counter
 * (Fransat word+0x34 / Tivibu word+0x5c) increments.
 * TivibuLcnEntry layout (asm getters): +0 sid, +4 lcn,
 * +8 complete byte; ctor zeroes complete. */
void oa_tivibu_lcn_entry_init(oa_tivibu_lcn_entry *out, uint32_t sid,
                              int32_t lcn);
int oa_tivibu_lcn_is_complete(const oa_tivibu_lcn_entry *entry);
int oa_fransat_mark_service_complete(oa_fransat_ecn_entry *entries,
                                     size_t count, uint32_t sid,
                                     uint32_t onid, uint32_t tsid,
                                     int32_t *counter);
int oa_tivibu_mark_service_complete(oa_tivibu_lcn_entry *entries,
                                    size_t count, uint32_t sid,
                                    int32_t lcn, int32_t *word_5c_counter);

/* Fransat linkage leg (@0xaa3f7c type-5 descriptors):
 * setCurrent failure appends an init entry to the finder
 * +500 vector with word04=onid/word08=tsid (swapped vs
 * service-list convention) and type 1; success builds a
 * per-linkage Service row (5000/0xc/0x22/5 constants,
 * name = TSEntry name override or "New program").
 * Caller-side: descriptor iteration + broadcast. */
void oa_fransat_linkage_append_entry(oa_fastscan_service_entry *out,
                                     uint32_t link_sid, uint32_t link_onid,
                                     uint32_t link_tsid);
int oa_fransat_linkage_row(uint32_t link_sid, uint32_t link_onid,
                           uint32_t link_tsid, int32_t ts_word,
                           const char *name_override,
                           oa_fastscan_default_service *out);

/* initialise chain (@0xaa5ed8 asm): MessageQueue init
 * (queue this+0x1d4, size 256) -> FrostMutex init
 * (this+0x78, false) -> FrostThread init (thread
 * this+0x1d0, target this+0x14, stack 0x1000, prio 2,
 * name "SatelliteFastScanServiceFinder"), each step
 * short-circuiting on failure. Returns final bool. */
int oa_fastscan_initialise_chain(int queue_ok, int mutex_ok, int thread_ok);

/* BAT builder/clear semantics (@0x9bd794 buildFransat-
 * ECNArray, @0x9b34b0 buildTivibuLcnEntries, @0x9bd400
 * clearFransatECNEntries, @0x9b2f88 clearTivibuLcnEntries,
 * @0x9bdc80 buildECNEntryArray; decompile + asm):
 * - Fransat build: clear entries, store bouquetId (+0x40)
 *   and version (+0x4c), query name (+0x44), append each
 *   28-byte ECN descriptor until private-descriptor
 *   length 0. Clear resets only the descriptor count
 *   (id/version/name retained).
 * - buildECNEntryArray: entry vector reset, then append
 *   parsed (onid,tsid,sid,ecn) tuples with complete=0.
 * - Tivibu build: clear (id/version/name reset + count
 *   0), store bouquetId (+0x30) and version (+0x3c),
 *   query name (+0x34); per subtable append logical-CH
 *   entries then nordig-CH entries (both scans run).
 * Descriptor byte parsing/accessors remain caller-side. */
typedef struct {
    uint32_t w[7]; /* 28-byte FransatECNDescriptor record */
} oa_fransat_ecn_descriptor;

typedef struct {
    uint32_t bouquet_id;
    uint32_t version;
} oa_fransat_bat_state;

typedef struct {
    uint32_t bouquet_id;
    uint32_t version;
    char name[64];
} oa_tivibu_bat_state;

void oa_fransat_bat_clear(size_t *desc_count);
void oa_tivibu_bat_clear(oa_tivibu_bat_state *state, size_t *count);

/* Appends parsed ECN-entry tuples with complete forced
 * to 0 (buildECNEntryArray); returns appended count. */
size_t oa_fransat_build_ecn_array(oa_fransat_ecn_entry *out, size_t cap,
                                  const oa_fransat_ecn_entry *parsed,
                                  size_t count);

/* Fransat BAT build: sets id/version, clears, appends
 * descriptors verbatim. Returns appended count. */
size_t oa_fransat_bat_build(oa_fransat_bat_state *state,
                            oa_fransat_ecn_descriptor *out, size_t cap,
                            uint32_t bouquet_id, uint32_t version,
                            const oa_fransat_ecn_descriptor *descs,
                            size_t desc_count);

typedef struct {
    const oa_tivibu_lcn_entry *logical_entries;
    size_t logical_count;
    const oa_tivibu_lcn_entry *nordig_entries;
    size_t nordig_count;
} oa_tivibu_subtable_lcns;

/* Tivibu BAT build: clear+store id/version/name, then per
 * subtable append logical entries followed by nordig
 * entries. Returns appended count. */
size_t oa_tivibu_bat_build(oa_tivibu_bat_state *state,
                           oa_tivibu_lcn_entry *out, size_t cap,
                           uint32_t bouquet_id, uint32_t version,
                           const char *name,
                           const oa_tivibu_subtable_lcns *subtables,
                           size_t subtable_count);

/* FransatECNDescriptor byte accessors (@0x9bd8dc
 * numberOfECNDescriptors, @0x9bd914+ accessors; asm):
 * entries are 8 bytes starting at body+2, big-endian:
 * onid@+0, tsid@+2, sid@+4, ecn@+6 as 12-bit
 * ((b6<<4)|(b7>>4)); count = (length-2)/8. Length is
 * the descriptor length as returned by
 * Descriptor::length (stock computes (len-2)>>3
 * unsigned; here len<2 yields 0, documented safe
 * deviation). Out-of-range index -> 0. */
size_t oa_fransat_ecn_count(size_t descriptor_length);
int oa_fransat_ecn_entry_at(const uint8_t *body, size_t descriptor_length,
                            size_t index, oa_fransat_ecn_entry *out);

/* getFransatService @0xaa0d7c / getIncompleteFransat-
 * ServiceEntries @0xaa0e30 / TivibuBATProcessor::
 * getTivibuService @0x9b36a8 (decompile): collect ALL
 * matching entries in order (Fransat: triple sid/onid/
 * tsid match; incomplete filter: complete==0; Tivibu:
 * sid match). Returns rows copied. */
size_t oa_fransat_get_service(const oa_fransat_ecn_entry *entries,
                              size_t count, uint32_t sid, uint32_t onid,
                              uint32_t tsid, oa_fransat_ecn_entry *out,
                              size_t out_cap);
size_t oa_fransat_get_incomplete(const oa_fransat_ecn_entry *entries,
                                 size_t count, oa_fransat_ecn_entry *out,
                                 size_t out_cap);
size_t oa_tivibu_get_service(const oa_tivibu_lcn_entry *entries,
                             size_t count, uint32_t sid,
                             oa_tivibu_lcn_entry *out, size_t out_cap);

/* Home-transponder predicates (@0xaa0398 polsat,
 * @0xa9ff64 tivibu; decompile + asm): scan MHz values,
 * match when |mhz*1000 - freq_khz| < 1000. Polsat uses
 * the finder list at this+0x1b8..0x1bc; Tivibu uses a
 * hardcoded 4-entry table (11853, 11880, 12196, 11793
 * MHz at 0x13eeed0, stride 12) — predicate reads only
 * the first word of each entry. */
int oa_fastscan_is_polsat_home_frequency(const int32_t *mhz_list,
                                         size_t count, int32_t freq_khz);
int oa_fastscan_is_tivibu_home_frequency(int32_t freq_khz);

/* queryBouquetName (@0x9bcdf4 Fransat / @0x9b3134
 * Tivibu, identical logic): bouquet-name descriptor
 * length 0 -> out untouched, return 0. Present -> name
 * assigned to out (full copy; stock also truncates a
 * 64-char stack copy for the setTopbox call, caller
 * leg) and return 1. */
int oa_fastscan_query_bouquet_name(int descriptor_present,
                                   const char *descriptor_name, char *out,
                                   size_t out_cap);

/* processFransatNIT @0xaa2c94 (decompile + asm): per
 * subtable, delivery descriptor -> orbital LNB lookup;
 * gate is the finder LNB-list membership test alone
 * (found && >= 0 processes; break on first match either
 * way). TSEntry name defaults to "" (broken-pool
 * literal 0x12f5cda) overridden by the network-name
 * descriptor when present; modulation code is
 * isDVBS2 ? 0x20 : 2 (vs 0x22 in processNIT). Accepted
 * TSEntries push unconditionally (no service parse). */
int oa_fransat_nit_gate(int32_t lnb_id, const int32_t *lnb_list,
                        size_t lnb_count);
int32_t oa_fransat_nit_modulation_code(int is_dvbs2);

typedef struct {
    uint32_t tsid;
    uint32_t onid;
    uint32_t network_id;
    uint32_t frequency;
    int32_t polarisation;
    uint32_t symbol_rate;
    int32_t lnb_id;
    uint32_t fec;
    uint32_t modulation;
    int32_t modulation_code;
    char name[64];
} oa_fransat_nit_tsentry;

int oa_fransat_nit_build_tsentry(
    oa_fransat_nit_tsentry *out, uint32_t tsid, uint32_t onid,
    uint32_t network_id, uint32_t frequency, int32_t polarisation,
    uint32_t symbol_rate, int32_t lnb_id, uint32_t fec, uint32_t modulation,
    int is_dvbs2, int network_name_present, const char *network_name);

/* getLNBIDWithCorrespondingOrbitalPosition @0xa9fc24
 * (decompile): west positions negate the short orbital;
 * scan (lnb_id, orbital) pairs at finder +0x1c4 for the
 * first orbital match; miss -> -1. */
int32_t oa_fastscan_lnb_id_for_orbital(int16_t orbital, int east,
                                       const int32_t *pairs,
                                       size_t pair_count);

/* isVideoHevcUhd @0xaa0208 (decompile): only service
 * types 0x1f/0x20 proceed. Per component descriptor
 * (tag 0x50): content 9 + ext 0 -> param 0x20 matches
 * immediately, param 0x1f needs componentType 4;
 * content 11 + ext 15 -> param 0x1f matches on type 4,
 * either param matches on type 5 (fallthrough bVar4).
 * Exhaustion -> 0. Components are caller-parsed. */
typedef struct {
    uint8_t stream_content;
    uint8_t stream_content_ext;
    uint8_t component_type;
} oa_fastscan_component_info;

int oa_fastscan_is_video_hevc_uhd(const oa_fastscan_component_info *comps,
                                  size_t count, int32_t service_type);

/* Finder TSEntry-object lookup (@0xaa2544 getTSEntry,
 * @0xa9fd60 setCurrentTransportStreamAddress; decompile):
 * both scan the finder TSEntry vector (this+0x18,
 * 108-byte stride) for entry+0x4c==onid &&
 * entry+0x48==tsid. getTSEntry copies the whole entry
 * (TSA, words +0x48/+0x4c/+0x50, UString +0x54, entry
 * vector +0x5c, counter +0x68) to out. setCurrent
 * copies only the 56-byte TSA into finder current TSA
 * (this+0x80); modeled here as copying the identity
 * object (documented superset). Miss leaves outputs
 * untouched and returns 0. */
typedef struct {
    uint32_t tsid;             /* +0x48 */
    uint32_t onid;             /* +0x4c */
    int32_t word_50;           /* +0x50 */
    char name[64];             /* +0x54 UString (modeled) */
    int32_t completed_counter; /* +0x68 */
} oa_fastscan_tsentry_obj;

int oa_fastscan_get_tsentry(const oa_fastscan_tsentry_obj *entries,
                            size_t count, uint32_t onid, uint32_t tsid,
                            oa_fastscan_tsentry_obj *out);

/* SatelliteTSEntry ctors (@0xa9f2fc param / @0xa9f28c
 * default; decompile): TSA built from
 * (freq, pol==0, sym, lnb, fec, modulation, code) —
 * caller-side here; identity words +0x48/+0x4c/+0x50 and
 * name +0x54 stored, entry vector emptied, counter
 * +0x68 = 0. Default ctor zeroes identity words with
 * the empty broken-pool name. */
void oa_fastscan_tsentry_obj_init(oa_fastscan_tsentry_obj *out,
                                  uint32_t tsid, uint32_t onid,
                                  int32_t word_50, const char *name);
void oa_fastscan_tsentry_obj_default(oa_fastscan_tsentry_obj *out);
int oa_fastscan_set_current_tsaddr(const oa_fastscan_tsentry_obj *entries,
                                   size_t count, uint32_t onid,
                                   uint32_t tsid,
                                   oa_fastscan_tsentry_obj *current_out);

/* threadMain bouquet branch (@0xaa4dd8 head; decompile):
 * while byte+0x1f1 processed-flag is clear:
 * - word 0xd (Fransat): when locked, fetch selected
 *   bouquet; nonempty -> processFransatBAT + BAT keeper
 *   (0x22) + byte+0x198=1. byte+0x1f1=1 either way.
 * - word 0x19 (Tivibu) && locked: fetch bouquet;
 *   nonempty -> processTivibuBAT + keeper + byte+0x198=1.
 *   byte+0x1f1=1 (only inside the locked branch).
 * Other words / already-processed: nothing. */
typedef struct {
    int do_fransat;
    int do_tivibu;
    int keeper_process;
    int set_byte198;
    int set_byte1f1;
} oa_finder_bouquet_decision;

oa_finder_bouquet_decision oa_fastscan_thread_bouquet_decision(
    int byte_1f1_processed, int32_t finder_word, int locked_uvar11,
    int bouquet_entry_count_nonzero);

/* Fransat PMT-match leg (threadMain LAB_00aa4f70;
 * decompile): per PMT entry (16-byte stride, sid word
 * at +8), find the first incomplete ECN entry with
 * sid == pmt word+8, tsid == hub TSID, onid == 0x55f.
 * Gate byte+0x19a is re-checked at row build: clear ->
 * abort everything (thread exit leg). ts_word resolves
 * via the caller hook (failure -> 0, row still built).
 * Row: Service("New program","",sid,-1,ecn,-1,-1,onid,
 * tsid,ts_word,0x100,0,0,1,networkType,7) +
 * setFransatService — identical shape to the Fransat
 * useDefault row minus accessor country/type. Sets
 * *out_aborted (nullable) on the gate-off abort. */
size_t oa_finder_fransat_pmt_rows(
    const oa_fransat_ecn_entry *incomplete, size_t count,
    const uint32_t *pmt_word8s, size_t pmt_count, uint32_t hub_tsid,
    int gate_19a, oa_fransat_ts_word_fn ts_resolve, void *ud,
    int32_t network_type, oa_fastscan_default_service *out, size_t out_cap,
    int *out_aborted);

/* processFransatBAT @0xaa0eb4 (decompile): finder ECN
 * vector cleared (end=begin) and counter +0x34 zeroed,
 * then every bouquet descriptor's built entries are
 * appended in order (flattened). Entries are copied
 * verbatim (complete bytes preserved from the
 * descriptor build). Returns appended count. */
size_t oa_fransat_flatten_bat_entries(oa_fransat_ecn_entry *out,
                                      size_t cap,
                                      const oa_fransat_ecn_entry *entries,
                                      size_t count, int32_t *counter_out);

/* Bouquet selection predicates (@0x9bcd80 isFransat-
 * Bouquet, @0x9b30dc isTivibuBouquet; decompile + asm):
 * - Fransat: mode word+0x20 == 10 -> ids [0x70,0x7e]
 *   valid (id 0x71 also sets selected index := entry
 *   count); == 11 -> ids in [0x70,0x7e] U [0x130,0x13e]
 *   U [0x550,0x55e]; other modes -> invalid.
 *   selected_index_io may be NULL (side effect skipped).
 * - Tivibu: word+0x14 == 0x14 required; 4K-supported ->
 *   id 0x59 only, else id 0x58 only (is4kSupported is the
 *   EASI query leg, caller-supplied here). */
int oa_fransat_is_bouquet(int32_t mode_word_20, int32_t bouquet_id,
                          size_t entry_count, int32_t *selected_index_io);
int oa_tivibu_is_bouquet(int32_t word_14, int32_t bouquet_id,
                         int is4k_supported);
void oa_fransat_set_selected_bouquet_index(int32_t *selected_index_io,
                                           int32_t index);
int32_t oa_fransat_get_selected_bouquet_index(
    const int32_t *selected_index_io);

/* TivibuBATProcessor::update @0x9b3644 (decompile):
 * bouquet-id gate via isTivibuBouquet; on accept, a
 * nonzero word+0x28 first releases the old publisher
 * object (vtable+0xd0) and clears it, then LCN entries
 * build and foundTivibuBAT is notified. */
typedef struct {
    int release_first;
    int do_build;
    int do_found_notify;
} oa_tivibu_update_plan;

oa_tivibu_update_plan oa_tivibu_update_decision(int is_bouquet,
                                                int word_28_nonzero);

/* queryNameInBouquetEntries @0x9bcf78 /
 * getSelectedFransatBouquetName @0x9bcebc (decompile +
 * pool resolution): index into the BAT pointer vector
 * (count from (end-begin)>>3); out-of-range (incl.
 * negative as unsigned) or empty vector -> selected
 * name; in-range -> that BAT's queried name (caller-
 * side query). Selected name: static default "" (broken-
 * pool literal) replaced by the eclipse topbox name
 * when nonempty. Returns 1 per-bouquet, 0 selected
 * fallback, -1 on NULL inputs. */
int oa_fransat_query_name_in_bouquet(size_t bouquet_count, int32_t index,
                                     const char *per_bouquet_name,
                                     const char *selected_name, char *out,
                                     size_t out_cap);
const char *oa_fransat_selected_bouquet_name(const char *eclipse_name,
                                             const char *static_default);

/* Produces decided rows into out[0..out_cap); returns rows
 * produced (skipped polsat 0xffff rows excluded). NULL
 * inputs or disabled ctx -> 0. */
size_t oa_fastscan_use_default_details(
    const oa_fastscan_service_entry *entries, size_t count,
    const oa_fastscan_default_ctx *ctx, oa_fastscan_default_service *out,
    size_t out_cap);

#ifdef __cplusplus
}
#endif

#endif /* OPENAURORA_FASTSCAN_DEFAULTS_H */

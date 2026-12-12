/* NovoSatelliteInfo model.
 * Recovered from satellite_info_struct ctor @0xf52970, the
 * NovoSatelliteInfo ctor @0xfe692c and
 * SatelliteConfiguration::getSatelliteAtIndex @0xfe9240
 * (aurora MD5 64c252340d3af6c5d66072611b7bad7a). The object is
 * 0x6c bytes: word0 unmapped, four int32 fields at +0x04..+0x10,
 * an 80-byte serialized name blob at +0x14, and an 8-byte
 * UString header at +0x64. Default construction (as used for
 * the read template at @0xf5c834 and the index temp at
 * @0xfe66d4) sets id=-1, oad=-1, orbital=0, reference=-1.
 * getLNBIdWithSatelliteIndex @0xfe66d4 (asm) passes word +0x04
 * (m_id) to getLNBsWithSatelliteId. */
#ifndef OPENAURORA_SATELLITE_INFO_H
#define OPENAURORA_SATELLITE_INFO_H

#include <stddef.h>
#include <stdint.h>
#include <sys/types.h>

#define OA_SAT_NAME_SIZE 80
#define OA_SAT_OBJECT_SIZE 0x6c

typedef struct {
    uint32_t w[5];                 /* +0x00 words (id at +0x04) */
    char name[OA_SAT_NAME_SIZE];   /* +0x14 serialized blob */
    uint32_t tail[2];              /* +0x64 UString header */
} oa_satellite_info;

#define OA_SAT_OFF_ID 0x04u
#define OA_SAT_OFF_OAD 0x08u
#define OA_SAT_OFF_ORBITAL 0x0cu
#define OA_SAT_OFF_REFERENCE 0x10u
#define OA_SAT_OFF_NAME 0x14u

/* Default template: id=-1, oad=-1, orbital=0, reference=-1,
 * name zeroed, word0/tail zero in this model. */
void oa_satellite_apply_defaults(oa_satellite_info *out);

/* Word at a 4-byte-aligned offset < 0x6c; 0 when out of range. */
uint32_t oa_satellite_word(const oa_satellite_info *info,
                           unsigned byte_offset);

/* SQLite scalar columns (satellite_info_struct): 4 int32 columns
 * at +0x04..+0x10 plus the m_name_serialized blob column. */
#define OA_SAT_COLUMNS 4
const char *oa_satellite_column_name(int index);
int oa_satellite_column_offset(int index); /* byte offset, -1 invalid */
#define OA_SAT_NAME_COLUMN "m_name_serialized"

/* getSatelliteAtIndex semantics: error word 0 on hit (copy),
 * 7 out of range (output untouched). */
#define OA_SAT_ERR_OK 0
#define OA_SAT_ERR_BAD_INDEX 7
int oa_satellite_get_at_index(const oa_satellite_info *rows, size_t count,
                              int32_t index, oa_satellite_info *out);

/* Selected-satellite slots (UserPreferences
 * get/setSelectedSatellite @0xf80b74/@0xf80bac: unchecked
 * int32 array access at prefs+0x76c0; persisted as the
 * 64-byte m_selected_satellite blob, 16 slots). Out-of-range
 * access is a safe -1/no-op here (vendor reads/writes OOB).
 * adjust_after_remove mirrors the
 * SatelliteConfiguration::removeSatelliteWithId prefs loop:
 * for each of the 16 slots, when removed_index < slot the
 * slot decrements by one. */
#define OA_SAT_SELECTED_SLOTS 16
int32_t oa_satellite_selected_at(const int32_t *slots, size_t index);
void oa_satellite_selected_set(int32_t *slots, size_t index, int32_t value);
void oa_satellite_selected_adjust_after_remove(int32_t *slots,
                                               int32_t removed_index);
/* Blob <-> slots: little-endian words, missing tail = -1. */
void oa_satellite_selected_parse(const unsigned char *blob, size_t len,
                                 int32_t slots[OA_SAT_SELECTED_SLOTS]);
void oa_satellite_selected_serialize(
    const int32_t slots[OA_SAT_SELECTED_SLOTS],
    unsigned char out[OA_SAT_SELECTED_SLOTS * 4]);

/* With-id fetch (getIndexForSatelliteId @0xfe931c /
 * getSatelliteWithId @0xfe93e0): linear signed m_id search;
 * miss reports OA_SAT_ERR_NOT_FOUND (5) and leaves *out
 * untouched. */
ssize_t oa_satellite_find_index(const oa_satellite_info *rows,
                                size_t count, int32_t id);
int oa_satellite_get_with_id(const oa_satellite_info *rows, size_t count,
                             int32_t id, oa_satellite_info *out);

/* m_id at index, or -1 when out of range (the vendor temp keeps
 * its -1 default when getSatelliteAtIndex fails). */
int32_t oa_satellite_id_at(const oa_satellite_info *rows, size_t count,
                           size_t index);

/* With-id queries (getIndexForSatelliteId @0xfe931c,
 * getSatelliteWithId @0xfe93e0): linear signed m_id search;
 * miss reports error 5 here (LNB uses 6) and leaves output
 * untouched. satelliteAlreadyExists @0xfe94e8: substring match
 * gated at name length 19 — rows with length >18 match when
 * the row name contains the query, shorter rows match when
 * the query contains the row name; first match wins and its
 * m_id goes to *out_id (untouched on no match).
 * getSatelliteIdFromSatelliteName @0xfe95a4: exact strcmp on
 * the name, returning the m_id or -1 (vendor error 6 there). */
#define OA_SAT_ERR_NOT_FOUND 5
#define OA_SAT_ERR_FULL 2
/* getSatelliteIndexForSatelliteName @0xfe9628: first row whose
 * name exactly matches, returning its index or -1 (miss sets
 * config error 5 in stock). */
ssize_t oa_satellite_index_for_name(const oa_satellite_info *rows,
                                    size_t count, const char *name);

/* applyDefaultSatellitePreferences @0xfe42a0: country 44 ->
 * slot0 = index of "Turksat (42.0E)"; countries {9,29,42,11}
 * -> slot0 = index of "Thor (0.8W)"; matched branches then
 * set slots 1..15 to -1 (slot0 keeps the lookup result, even
 * -1). Other countries: slots untouched. Returns 1 when a
 * branch ran. */
int oa_satellite_apply_default_preferences(int32_t *slots, int32_t country,
                                           const oa_satellite_info *rows,
                                           size_t count);

/* NovoFastScanController::setDefaultFastScanSatellite-
 * Preferences @0xfebe00 (decompile + asm): antenna type 0
 * (helper vt+0x54 getSatelliteAntennaType) -> selected[0] =
 * index of "Astra 3 (23.5E)". Otherwise by country/language
 * (UserPreferences getCountry/getSystemLanguage charArray):
 * country 5 with language "fre"/"fra" -> slots [Hotbird,
 * Astra 1, Astra 3, Astra 2]; country in {8, 39, 13} ->
 * [Astra 1, Astra 3, Eutelsat 9B, Hotbird]; else -> [Astra 1,
 * Astra 3, Astra 2, Hotbird]. Names resolved via
 * getSatelliteIndexForSatelliteName @0xfe3e1c (index or -1).
 * Writes only selected[0..n-1]; returns n (1 or 4), or 0
 * for NULL selected. language NULL never matches. */
int oa_satellite_fastscan_default_preferences(int32_t *selected,
                                              int32_t antenna_type,
                                              int32_t country,
                                              const char *language,
                                              const oa_satellite_info *rows,
                                              size_t count);

/* finishSatelliteConfigurationSetup @0xfe460c fast-turn-on
 * bool (pure part): empty service list -> 0; current service
 * type 2 -> 1; else userData byte +0x48 flag. */
int oa_satellite_fast_turn_on(int service_list_empty,
                              int current_service_type,
                              int userdata_flag48);

int oa_satellite_exists_with_name(const oa_satellite_info *rows,
                                  size_t count, const char *name,
                                  int32_t *out_id);
int32_t oa_satellite_id_from_name(const oa_satellite_info *rows,
                                  size_t count, const char *name);

#endif /* OPENAURORA_SATELLITE_INFO_H */

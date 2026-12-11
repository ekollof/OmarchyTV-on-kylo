/* NovoLNBInfo defaults model.
 * Recovered from NovoLNBInfo::applyDefaultSettings @0xfdef84
 * (aurora MD5 64c252340d3af6c5d66072611b7bad7a). Word offsets in
 * the 0x60-byte struct; only fields read by recovered callers are
 * modelled: +0x04 band type, +0x08 =1, +0x1c/+0x30/+0x38 band-
 * type frequencies, +0x24/+0x3c = -1, +0x28/+0x2c = 1, +0x40 = 0,
 * +0x44/+0x48/+0x4c(=2)/+0x50/+0x54/+0x58/+0x5c. Band-type values:
 * 0 -> +0x1c=0, +0x30=5150, +0x38=0
 * 1 -> +0x1c=10600, +0x30=9750, +0x38=9550
 * 2 -> +0x1c=0, +0x30=21200, +0x38=0 (uVar3 stays 0)
 * else -> +0x1c=0, +0x30=0, +0x38=0
 * The satellite TS converter stores LNB word +0x3c (default -1
 * until a fetch overwrites it) into TS word7. */
#ifndef OPENAURORA_LNB_INFO_H
#define OPENAURORA_LNB_INFO_H

#include <stddef.h>
#include <stdint.h>
#include <sys/types.h>

#define OA_LNB_WORDS 24

typedef struct {
    uint32_t w[OA_LNB_WORDS];
} oa_lnb_info;

/* applyDefaultSettings(band_type) into out. */
void oa_lnb_apply_defaults(int band_type, oa_lnb_info *out);

/* Read one word offset (bytes) from an LNB info block; 0 when out
 * of range. */
uint32_t oa_lnb_word(const oa_lnb_info *lnb, unsigned byte_offset);

/* SQLite column mapping (lnb_info_struct ctor @0xf525b4, 23
 * columns in order). Column i lives at byte offset 4*(i+1). */
#define OA_LNB_COLUMNS 23
const char *oa_lnb_column_name(int index);
int oa_lnb_column_offset(int index); /* byte offset, -1 when invalid */

/* ApplicationLNBConfiguration lookup semantics
 * (getIndexForLNBId @0x1080108, getLNBWithId @0x1080170):
 * linear search for the signed m_id word at +0x24; a hit copies
 * the whole 0x60-byte row and reports error word 0, a miss
 * reports 6 and leaves the output untouched. */
#define OA_LNB_ERR_OK 0
#define OA_LNB_ERR_NOT_FOUND 6
ssize_t oa_lnb_find_index(const oa_lnb_info *rows, size_t count, int32_t id);
int oa_lnb_get_with_id(const oa_lnb_info *rows, size_t count, int32_t id,
                       oa_lnb_info *out);

#endif /* OPENAURORA_LNB_INFO_H */

/* NovoSatelliteLnbConfiguration model.
 * Recovered from applyDefaultSettings @0xfe4db0 (11 words,
 * all zero except word9 at +0x24 = 1),
 * NovoSatelliteHelper::setSatelliteLNBConfiguration
 * @0xfe6118 (defaults; word0 = satellite id, word1 =
 * diseqc switch type, word2 = selected diseqc version from
 * preferences; append to the helper's config vector) and
 * setUnicableSatelliteLNBConfiguration @0xfe6098 (defaults;
 * word0/word3..word7 from arguments, word8 = 4, word9 = 0,
 * word10 = unicable standard; append). */
#ifndef OPENAURORA_SATELLITE_LNB_CONFIG_H
#define OPENAURORA_SATELLITE_LNB_CONFIG_H

#include <stddef.h>
#include <stdint.h>

typedef struct {
    uint32_t w[11];
} oa_satellite_lnb_config;

typedef struct {
    oa_satellite_lnb_config *rows;
    size_t count;
    size_t capacity;
} oa_satellite_lnb_config_list;

void oa_satellite_lnb_config_apply_defaults(oa_satellite_lnb_config *out);

/* Returns 1 appended, 0 on null/OOM. */
int oa_satellite_lnb_config_add_diseqc(oa_satellite_lnb_config_list *list,
                                       int32_t satellite_id,
                                       int32_t diseqc_switch_type,
                                       int32_t diseqc_version);
int oa_satellite_lnb_config_add_unicable(oa_satellite_lnb_config_list *list,
                                         int32_t unicable_standard,
                                         int32_t word0, int32_t word3,
                                         int32_t word4, int32_t word5,
                                         int32_t word6, int32_t word7);
void oa_satellite_lnb_config_clear(oa_satellite_lnb_config_list *list);
void oa_satellite_lnb_config_list_free(oa_satellite_lnb_config_list *list);

#endif /* OPENAURORA_SATELLITE_LNB_CONFIG_H */

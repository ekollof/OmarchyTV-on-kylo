/* TransportStreamAddress provider model.
 * Recovered from NovoChannelScanConfiguration::
 * getChannelConfiguration @0xf0e888 and the four
 * get*ConfigurationFromRFChannelDetails converters
 * (@0xf0d92c terrestrial, @0xf0d104 cable, @0xf0d2d0 satellite,
 * @0xf0e808 analogue), aurora MD5 64c252340d3af6c5d66072611b7bad7a.
 * The current TS address comes from EASI
 * getCurrentTransportStreamAddress; RF details per TS come from
 * EASI getRFChannelDetails. Converter field maps (out words):
 *  common: w0=rf[0] freq, w1=rf[1] type flags.
 *  terrestrial: w4=rf[3]; name fromInt(freq) paths (UK index-map
 *    and fullband channel/band mapping deferred); w12=band type
 *    (-1 default), w13=channel number.
 *  cable: w4=rf+0xc, w5=rf+0x18, w8=modulation table
 *    {4,1,2,3,5,6,7,8,9,10,11,12}[(rf+0x24)-1] (0 out of range).
 *  satellite: w4=(rf+0xc)/1000, w5=rf+0x18, w6=(rf byte+0x1c)^1,
 *    w7=LNB word (fetch deferred, 0 here).
 *  analogue: w4=rf[3] (rf[4] when rf[3]==0), name =
 *    rfChannelNameToVerboseString (deferred: empty here),
 *    w9=rf[10], w10=rf[0xd], w11=TV system (caller-supplied).
 * RFChannelDetails is 60 bytes; only the words above are read. */
#ifndef OPENAURORA_TS_ADDRESS_H
#define OPENAURORA_TS_ADDRESS_H

#include <stddef.h>
#include <stdint.h>

#define OA_TS_RF_WORDS 15
#define OA_TS_NAME_MAX 32

typedef struct {
    uint32_t type;      /* w1 delivery-type bitflags */
    uint32_t freq_khz;  /* w0 */
    char name[OA_TS_NAME_MAX]; /* w2 UString (terrestrial/analog) */
    uint32_t w4;        /* +0x10 */
    uint32_t w5;        /* +0x14 */
    uint32_t pol;       /* +0x18 satellite pol^1 */
    uint32_t lnb_word;  /* +0x1c satellite LNB word */
    uint32_t modulation;/* +0x20 cable modulation enum */
    uint32_t w9;        /* +0x24 analogue rf[10] */
    uint32_t w10;       /* +0x28 analogue rf[0xd] */
    uint32_t tv_system; /* +0x2c analogue */
    uint32_t band_type; /* +0x30 terrestrial */
    uint32_t channel_num;/* +0x34 terrestrial */
} oa_ts_address;

/* RFChannelDetails words (15 x u32 / byte view at +0x1c). */
typedef struct {
    uint32_t w[OA_TS_RF_WORDS];
} oa_rf_details;

/* Convert per vendor branch logic. tv_system used only by the
 * analogue branch. Returns 0 on success. */
int oa_ts_from_rf_details(const oa_rf_details *rf, uint32_t tv_system,
                          oa_ts_address *out);

/* Parse config entries "type:freq:w4:w5:pol:modulation;..." into
 * TS addresses (provider seed until an EASI TS source exists). */
int oa_ts_list_parse(const char *config, oa_ts_address *out, unsigned max);

#endif /* OPENAURORA_TS_ADDRESS_H */

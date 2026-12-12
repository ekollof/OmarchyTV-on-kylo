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
 *    w7=LNB word +0x3c fetched by RF word +0x20 (see
 *    oa_ts_from_rf_details_lnb; plain converter defaults -1).
 *  analogue: w4=rf[3] (rf[4] when rf[3]==0), name =
 *    rfChannelNameToVerboseString (deferred: empty here),
 *    w9=rf[10], w10=rf[0xd], w11=TV system (caller-supplied).
 * RFChannelDetails is 60 bytes; only the words above are read. */
#ifndef OPENAURORA_TS_ADDRESS_H
#define OPENAURORA_TS_ADDRESS_H

#include <stddef.h>
#include <stdint.h>

#include "openaurora/lnb_info.h"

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

/* LNB-aware conversion: runs the base converter, then for the
 * satellite branch fetches the LNB row by signed RF word +0x20
 * (w[8]) through oa_lnb_get_with_id on the supplied snapshot
 * (e.g. a held settings.lnb list) and stores LNB word +0x3c into
 * w7. The vendor converter (@0xf0d2d0, asm-verified) ignores the
 * fetch error: on a miss its stack NovoLNBInfo stays at the
 * band-type-1 default, so w7 remains -1. Returns 0 (`-EINVAL`
 * only via the base converter for null rf/out). */
int oa_ts_from_rf_details_lnb(const oa_rf_details *rf, uint32_t tv_system,
                              const oa_lnb_info *lnb_rows, size_t lnb_count,
                              oa_ts_address *out);

/* Extended terrestrial conversion with the UK/fullband name paths
 * (mapIndexToChannelName @0xf0d5f4 / mapIndexToChannelAndBand
 * @0xf0d51c): country1 selects the UK range path (freq outside
 * [freq_lo,freq_hi] -> packed-name string, inside -> decimal);
 * fullband maps channel+band from RF word2 and names from the
 * channel number; otherwise decimal freq name. */
int oa_ts_from_rf_details_ex(const oa_rf_details *rf, uint32_t tv_system,
                             int country1, int fullband,
                             uint32_t freq_lo, uint32_t freq_hi,
                             oa_ts_address *out);

/* Production dispatcher (NovoChannelScanConfiguration::
 * getChannelConfiguration @0xf0e888): branch selection on RF
 * w[1] in vendor order — terrestrial when (type & 0x11), else
 * cable when type == 4, else satellite when (type & 0x22),
 * else analogue when type == 8, else the default-constructed
 * common-fields-only result. Terrestrial routes through the
 * ex converter (country/fullband name paths); satellite
 * through the LNB-aware fetch over the supplied snapshot.
 * Returns 0 (`-EINVAL` for null rf/out via the converters). */
int oa_ts_get_channel_configuration(const oa_rf_details *rf,
                                    uint32_t tv_system, int country1,
                                    int fullband, uint32_t freq_lo,
                                    uint32_t freq_hi,
                                    const oa_lnb_info *lnb_rows,
                                    size_t lnb_count,
                                    oa_ts_address *out);

/* Inverse producer (MultiNetworkHelper::
 * constructRFChannelDetails @0xa76900 via per-network helpers
 * behind AnyNetworkHelper; EASIControlTask::
 * setRFChannelDetailsFromAddress @0x98aea0): builds RFChannel-
 * Details from a TS address by inverting the converter maps —
 * common w0/w1; terrestrial w3=w4 plus packed w2 when the
 * fullband band/channel fields are present; cable w3=w4,
 * w6=w5, w9 = cable-table inverse index; satellite
 * w3=w4*1000, w6=w5, byte+0x1c = pol^1, w8 = m_id of the
 * first LNB whose m_satellite_id equals w7 (-1 when none);
 * analogue w3=w4, w10=w9, w13=w10. The concrete helper
 * implementations are not in aurora.elf, so this is the
 * converter-inverse model (roundtrip-consistent), not a
 * helper-verified fill. Returns 0 (`-EINVAL` for nulls). */
int oa_ts_rf_from_address(const oa_ts_address *addr,
                          const oa_lnb_info *lnb_rows, size_t lnb_count,
                          oa_rf_details *out);

/* Network-type validation + helper selection (Transport-
 * StreamAddress::getNetworkType @0x95b9c0: returns the type
 * word when it is one of {1,2,4,8,0x10,0x11,0x20,0x22,0x40,
 * 0x100}, else 0; MultiNetworkHelper::selectHelper @0xa76870
 * returns the first registered helper whose mask intersects:
 * registration order in EASIControlTask ctor asm is mask
 * 0x19 (terrestrial/analogue), 0x22 (satellite), 4 (cable)).
 * Operates on addr->type in this model (vendor reads the TS
 * +0x20 word of its TransportStreamAddress layout). */
#define OA_TS_HELPER_NONE 0
#define OA_TS_HELPER_TERR_ANALOG 1
#define OA_TS_HELPER_SATELLITE 2
#define OA_TS_HELPER_CABLE 3
uint32_t oa_ts_network_type(const oa_ts_address *addr);
int oa_ts_select_helper_kind(const oa_ts_address *addr);

/* TransportStreamAddress::getLNBConfigID @0x95b900 (asm:
 * ldr r0,[r0,#24]): returns the word at byte +0x18. In the
 * converter layout recovered from @0xf0d2d0 that word holds
 * satellite pol^1 (w6; the LNB word fetched into w7/+0x1c is
 * a different word), so in this model the getter returns
 * addr->pol — the vendor quirk is preserved bug-for-bug and
 * callers (ApplicationServiceList satellite legs) compare it
 * against LNB ids exactly as stock does. NULL -> 0. */
int32_t oa_ts_get_lnb_config_id(const oa_ts_address *addr);

/* TransportStreamAddress::channelNumber @0x95b720: returns
 * the TS word0 — in this model the channel_num field set by
 * the fullband terrestrial path (0 otherwise). The int-keyed
 * producer (MultiNetworkHelper::getRFChannelDetails
 * @0xa76a24) substitutes it for the service handle on the
 * terrestrial branch and defaults the network type to 0x11
 * when the ServiceList lookup fails; the ServiceList and the
 * per-helper slot-0x14 fills are external to aurora.elf. */
uint32_t oa_ts_channel_number(const oa_ts_address *addr);

/* Packed channel-designation formatting (RF word2 bytes
 * b2=bits16-23, b1=bits8-15, b0=bits0-7): "%c" / "%c%c" / "%c%c%c"
 * by which leading bytes are nonzero. */
void oa_ts_format_channel_name(uint32_t rf_word2, char *out, size_t len);

/* Channel+band extraction: returns 1 when channel was set.
 * Band letters D=0,S=1,K=2,Z=3; unmatched leaves *band untouched. */
int oa_ts_map_channel_and_band(uint32_t rf_word2, int *channel_out,
                               uint32_t *band_out);

/* Parse config entries "type:freq:w4:w5:pol:modulation;..." into
 * TS addresses (provider seed until an EASI TS source exists). */
int oa_ts_list_parse(const char *config, oa_ts_address *out, unsigned max);

#endif /* OPENAURORA_TS_ADDRESS_H */

/* LNBConfiguration (tuner-side) model.
 * Recovered from SatelliteTunerController::makeLNBConfiguration
 * @0xfea274 and the caller preset in setLNBConfigurations
 * @0xfea5ec (25 words; preset words +8/+0x10/+0x14 = 1, rest
 * zero). Field map (offsets from the make function):
 * +0x00 tone flag, +0x04 tone value, +0x08 voltage mode,
 * +0x0c voltage copy, +0x10 lnb_type, +0x18 low*1000,
 * +0x1c low_hb*1000, +0x20 = 0, +0x24 high*1000,
 * +0x28 high_hb*1000, +0x2c opaque literal (pool words
 * 0xb28720 / 0xa71570 selected by lnb_type and frequency
 * sign), +0x30 user_band_freq*1000, +0x34 user_band,
 * +0x38 second_user_band_freq*1000, +0x3c second_user_band,
 * +0x40 satellite_position (only 0/1/2 copied), +0x48 diseqc
 * mode (mapDiseqcSwitchTypeToMode @0xfdedd0: switch 0->0,
 * 1..18 -> +1, else untouched), +0x4c diseqc version (only
 * 0/1 copied), +0x50 motor mode, +0x54 usals angle,
 * +0x58 repeat count, +0x60 unicable standard. */
#ifndef OPENAURORA_LNB_CONFIGURATION_H
#define OPENAURORA_LNB_CONFIGURATION_H

#include <stddef.h>
#include <stdint.h>

#include "openaurora/lnb_info.h"

typedef struct {
    uint32_t w[25];
} oa_lnb_configuration;

/* Caller preset used by setLNBConfigurations. */
void oa_lnb_configuration_preset(oa_lnb_configuration *out);

/* makeLNBConfiguration core. apply_motor is the vendor bool
 * param (true skips the motor block); usals_angle/usals_ok
 * stand in for calculateUsalsAngle's external result. */
void oa_lnb_configuration_make(const oa_lnb_info *lnb, int apply_motor,
                               int32_t usals_angle, int usals_ok,
                               oa_lnb_configuration *out);

#endif /* OPENAURORA_LNB_CONFIGURATION_H */

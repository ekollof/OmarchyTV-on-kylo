#ifndef OPENAURORA_ADVANCED_SOUND_H
#define OPENAURORA_ADVANCED_SOUND_H

#include <stddef.h>

#ifdef __cplusplus
extern "C" {
#endif

/*
 * Stock advanced sound-settings dialog, recovered from
 * AdvancedSoundSettingsDialog::initialiseFields @0xe0ea24 (loop over
 * slots 0..9). Reached from the Geluid tab ADVANCE_SETTINGS row
 * (SoundSettingsDialog::onSelectPress id 0x6f opens this dialog modal).
 * Types: 2 = selection row, 4 = button row, 9 = slider row (HEADPHONE),
 * 10 = indicator slider row (BASS_GAIN, BALANCE; ranges from
 * NovoSoundSettings::getMinMaxLevelsForBassGain -6..6,
 * getMinMaxLevelsForHeadphoneVolume 0..100, balance via EASITV
 * getBalanceRange, clamp -50..50 per the SetBalance path). Labels are
 * the firmware string-pool literals/keys. No I/O.
 */
typedef struct {
    int value;
    const char *label;
} oa_adv_value;

typedef struct {
    int id;
    int type; /* 2 selection, 4 button, 9 slider, 10 indicator slider */
    const char *label;
    oa_adv_value values[4];
    unsigned value_count;
    int slider_min, slider_max; /* type 9/10 only */
} oa_adv_row;

typedef struct {
    int f_equalizer;       /* this+0x4c3 */
    int f_dynbass;         /* this+0x4c8 */
    int f_bassgain;        /* this+0x4c9 */
    int f_dtsdrc;          /* this+0x4bf */
    int f_soundmode;       /* this+0x4c6 */
    int f_soundmode_all;   /* this+0x4e5 != 0: per-flag value list */
    /* (== 0 in firmware selects the fixed STEREO/DUAL_I/DUAL_II list) */
    int f_mono;            /* this+0x4ce */
    int f_stereo;          /* this+0x4cf */
    int f_dual;            /* this+0x4d0 */
    int f_digitalout;      /* this+0x4ca */
    int f_lineoutrow;      /* this+0x4bc */
    int f_lineoutrow_alt;  /* this+0x4d5 == 0 */
    int f_headphone;       /* this+0x4c5 */
    int surround_alt;      /* NovoSoundSettings vt+0x114 != 0 (slot 3) */
    int soundmode_pred;    /* DemoApp vt+0xdc != 0 (slot 4) */
} oa_adv_flags;

#define OA_ADV_SLOTS 10
#define OA_ADV_TYPE_SELECTION 2
#define OA_ADV_TYPE_BUTTON 4
#define OA_ADV_TYPE_SLIDER 9
#define OA_ADV_TYPE_INDICATOR 10

/* Documented assumptions pending on-TV verification: every feature gate
 * present, surround_alt off (same predicate/default as the Geluid tab,
 * so DTS_DRC stays hidden), soundmode_all off (firmware ==0 branch:
 * fixed STEREO/DUAL_I/DUAL_II list), soundmode_pred on.
 * -EINVAL for NULL. */
int oa_adv_flags_default(oa_adv_flags *out);

/* Resolve one catalogue slot (0..9 in firmware loop order). 0 ok,
 * -EINVAL for bad arguments, -ENOENT when the gate/predicate fails. */
int oa_adv_resolve(int slot, const oa_adv_flags *flags, oa_adv_row *out);

/* Number of visible slots under the flags, or -EINVAL for NULL. */
int oa_adv_visible_count(const oa_adv_flags *flags);

/* Catalogue slot of the n-th visible row (0-based), or -1. */
int oa_adv_visible_slot(const oa_adv_flags *flags, unsigned visible_index);

#ifdef __cplusplus
}
#endif

#endif

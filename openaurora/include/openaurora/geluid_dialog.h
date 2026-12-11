#ifndef OPENAURORA_GELUID_DIALOG_H
#define OPENAURORA_GELUID_DIALOG_H

#include <stddef.h>

#ifdef __cplusplus
extern "C" {
#endif

/*
 * Stock sound-settings dialog ("Geluid", SettingsDialog tab 1), recovered
 * from SoundSettingsDialog::initialiseFields @0xe1a2f0 (loop over slots
 * 0..13 building SettingItem/SettingValue vectors) and the ctor @0xe19994.
 * SVG name 0xb3 (179). The item list starts empty and each slot pushes its
 * item only when its feature flag (this+0x518 struct bytes, registered in
 * the ctor) and predicate hold; slots 7/8 (AVL) and 3/4 (surround) are
 * alternate pairs. SettingItem types: 2 = selection row, 4 = button row,
 * 9 = slider row (AUDIO_DELAY carries trailing 0xfa,1,0 args).
 * Labels/values are the firmware string literals (some are slim_i18n keys
 * such as SOUND_OUTPUT, resolved by the vendor at render; localization of
 * the painted dialog is not modeled here). This helper performs no I/O.
 */
typedef struct {
    int value;
    const char *label;
} oa_geluid_value;

typedef struct {
    int id;
    int type; /* 2 selection, 4 button, 9 slider */
    const char *label;
    oa_geluid_value values[5];
    unsigned value_count;
    int slider_max; /* AUDIO_DELAY trailing arg 0xfa; 0 unless type 9 */
} oa_geluid_row;

/* Feature gates of initialiseFields, as explicit inputs. The this+0x518
 * flag bytes are filled by a DemoApp-registered provider at runtime; the
 * predicates are NovoSoundSettings/DemoApp virtuals. */
typedef struct {
    int f_dolby_atmos;        /* this+0x51e; !=0 also selects "MODE" label (slot 1) */
    int f_dolby;              /* this+0x51d */
    int f_dtsvtx;             /* this+0x51a */
    int f_strsrs;             /* this+0x51b */
    int f_avl;                /* this+0x51c */
    int f_bt;                 /* this+0x523 */
    int f_surround;           /* this+0x527 */
    int f_subwoofer;          /* this+0x529 */
    int f_ddprefer;           /* this+0x52e */
    int f_audio_delay;        /* this+0x52f */
    int f_digital_out;        /* this+0x530 */
    int f_sound_output;       /* this+0x531 */
    int surround_alt;         /* NovoSoundSettings vt+0x114 != 0 (slot 3 vs 4) */
    int dolby_mode_nonzero;   /* *(this+0x4ac) != 0 (slots 7 vs 8) */
    int bt_present;           /* Bluetooth iface vt+0x14 != 0 (slot 5) */
    int bt_naming;            /* getBluetoothNamingAvailability (slot 5 label) */
    int arc_present;          /* slot 6 HDMI_ARC value predicate */
    int tv_label;             /* slot 6 value 0 label: 1 = "TV", 0 = "DISPLAY" */
} oa_geluid_flags;

#define OA_GELUID_SLOTS 14
#define OA_GELUID_TYPE_SELECTION 2
#define OA_GELUID_TYPE_BUTTON 4
#define OA_GELUID_TYPE_SLIDER 9

/* Documented assumptions pending on-TV verification: every feature gate
 * present, dolby_mode_nonzero from the ctor default (*(this+0x4ac) = 1),
 * surround_alt off (slot 4 form), Bluetooth present without naming, ARC
 * present, sound-output value 0 labelled DISPLAY. -EINVAL for NULL. */
int oa_geluid_flags_default(oa_geluid_flags *out);

/* Resolve one catalogue slot (0..13 in firmware loop order; slot 0 is the
 * switch default) under the given flags. 0 ok, -EINVAL for bad arguments,
 * -ENOENT when the slot's gate/predicate fails. */
int oa_geluid_resolve(int slot, const oa_geluid_flags *flags,
                      oa_geluid_row *out);

/* Number of visible slots under the flags, or -EINVAL for NULL. */
int oa_geluid_visible_count(const oa_geluid_flags *flags);

/* Catalogue slot of the n-th visible row (0-based), or -1. */
int oa_geluid_visible_slot(const oa_geluid_flags *flags,
                           unsigned visible_index);

#ifdef __cplusplus
}
#endif

#endif

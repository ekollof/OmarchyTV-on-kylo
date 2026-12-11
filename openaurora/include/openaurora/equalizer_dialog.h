#ifndef OPENAURORA_EQUALIZER_DIALOG_H
#define OPENAURORA_EQUALIZER_DIALOG_H

#include <stddef.h>

#ifdef __cplusplus
extern "C" {
#endif

/*
 * Stock equalizer dialog, recovered from
 * EqualizerSettingsDialog::initialiseFields @0xec3555: slot 0 is the
 * MODE selection (MUSIC/MOVIE/SPEECH/FLAT_EQ/CLASSIC/USER), slots 1..5
 * are type-10 band sliders (120Hz/500Hz/1.5KHz/5.0KHz/10.0KHz, range
 * -12..+12 from the SettingItem args). Band currents: mode 5 (USER)
 * reads the user band array, mode 3 (FLAT_EQ) shows the Flat preset
 * (all zero), other modes read the hwprofile preset tables under
 * AudioSettings/EqualizerSettings/<Mode> (recovered values).
 * Band edits apply only in USER mode (updateBand @0xec346d gate).
 * Labels are firmware string-pool literals. No I/O.
 */
typedef struct {
    int value;
    const char *label;
} oa_eq_value;

typedef struct {
    int id;
    int type; /* 2 selection (mode), 10 indicator slider (bands) */
    const char *label;
    oa_eq_value values[6];
    unsigned value_count;
    int slider_min, slider_max; /* bands only */
} oa_eq_row;

#define OA_EQ_SLOTS 6
#define OA_EQ_TYPE_SELECTION 2
#define OA_EQ_TYPE_INDICATOR 10
#define OA_EQ_MODE_USER 5
#define OA_EQ_MODE_FLAT 3
#define OA_EQ_BAND_MIN (-12)
#define OA_EQ_BAND_MAX 12

/* Resolve one catalogue slot (0 = MODE, 1..5 = bands). 0 ok,
 * -EINVAL for bad arguments. */
int oa_eq_resolve(int slot, oa_eq_row *out);

/* Band display value for a mode: USER bands come from user[], other
 * modes from the recovered hwprofile preset tables. */
int oa_eq_band_display(int mode, const int user_bands[5], int band);

#ifdef __cplusplus
}
#endif

#endif

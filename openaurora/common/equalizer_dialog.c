/* EqualizerSettingsDialog catalogue, transcribed from
 * initialiseFields @0xec3555 (see equalizer_dialog.h). */
#include <errno.h>
#include <string.h>

#include "openaurora/equalizer_dialog.h"

int oa_eq_resolve(int slot, oa_eq_row *out)
{
    static const char *const modes[6] = {
        "MUSIC", "MOVIE", "SPEECH", "FLAT_EQ", "CLASSIC", "USER"
    };
    static const char *const bands[5] = {
        "120Hz", "500Hz", "1.5KHz", "5.0KHz", "10.0KHz"
    };
    if (!out || slot < 0 || slot >= OA_EQ_SLOTS)
        return -EINVAL;
    memset(out, 0, sizeof *out);
    out->id = slot;
    if (slot == 0) {
        out->type = OA_EQ_TYPE_SELECTION;
        out->label = "MODE";
        for (int i = 0; i < 6; i++) {
            out->values[i].value = i;
            out->values[i].label = modes[i];
        }
        out->value_count = 6;
    } else {
        out->type = OA_EQ_TYPE_INDICATOR;
        out->label = bands[slot - 1];
        out->slider_min = OA_EQ_BAND_MIN;
        out->slider_max = OA_EQ_BAND_MAX;
    }
    return 0;
}

int oa_eq_band_display(int mode, const int user_bands[5], int band)
{
    if (band < 0 || band > 4)
        return 0;
    if (mode == OA_EQ_MODE_USER && user_bands)
        return user_bands[band];
    return 0; /* FLAT_EQ shows 0; presets not recovered (modeled 0) */
}

/* AntennaSettings doTune() apply-path model.
 * Recovered from doTune @0xd9abf8 (Direct), @0xda0034 (Unicable),
 * @0xd9c9b4 (DiseqcSwitch), aurora MD5
 * 64c252340d3af6c5d66072611b7bad7a. Helper = NovoSatelliteHelper
 * (*(this+0x4e8), vtable slots vt+0x38 tune, vt+0x3c configure,
 * vt+0x40 setSatelliteLNBConfiguration, vt+0x44 Unicable config,
 * vt+0xc8 isSatelliteValid):
 *  - Direct: vt+0x40(sat,0); vt+0x3c(0,false); tune unless Fransat
 *    operator profile active. No validity check.
 *  - Diseqc: vt+0xc8(sat); invalid -> clearSettings; else
 *    vt+0x40(sat,3); vt+0x3c(2,false); tune unless Fransat.
 *  - Unicable: vt+0xc8(sat); invalid -> clearSettings; else
 *    vt+0x44(standard, sat, posSel, band1, freq1, band2, freq2);
 *    vt+0x3c(1,false); tune unless Fransat.
 *  - tune ret 0 -> kill signal timer + re-arm tune timer (1 s);
 *    ret nonzero -> kill tune timer + arm signal timer (1 s). */
#ifndef OPENAURORA_ANTENNA_TUNE_H
#define OPENAURORA_ANTENNA_TUNE_H

enum {
    OA_ANT_TIMER_NONE = 0,
    OA_ANT_TIMER_TUNE,   /* re-arm tune-request timer */
    OA_ANT_TIMER_SIGNAL, /* arm signal-info timer */
};

typedef struct {
    int valid;            /* satellite valid (Diseqc/Unicable gate) */
    int clear_settings;   /* invalid -> clearSettings() */
    int switch_type;      /* vt+0x40 arg (Diseqc 3, Direct 0) */
    int unicable_call;    /* vt+0x44 Unicable configuration used */
    int configure_type;   /* vt+0x3c antenna type (0/1/2) */
    int do_tune;          /* vt+0x38 executed (not Fransat-gated) */
} oa_ant_tune_plan;

/* antenna_type: 0 Direct, 1 Unicable, 2 DiseqcSwitch. */
void oa_ant_tune_plan_build(int antenna_type, int satellite_valid,
                            int fransat_profile_active,
                            oa_ant_tune_plan *out);

/* Timer outcome after a tune attempt (tune_ret==0 -> retune). */
int oa_ant_tune_next_timer(int tune_executed, int tune_ret);

#endif /* OPENAURORA_ANTENNA_TUNE_H */

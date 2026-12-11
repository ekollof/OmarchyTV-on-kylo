/* Signal-info label builder: vendor formats per delivery branch,
 * frequencyToString range/template behavior. Pure host test. */
#include <assert.h>
#include <stdio.h>
#include <string.h>

#include "openaurora/signal_info.h"

static const char *fake_lookup(void *ud, const char *key)
{
    (void)ud;
    static const struct { const char *key, *val; } dict[] = {
        { "DVB_T", "DVB-T" }, { "DVB_T2", "DVB-T2" },
        { "DVB_C", "DVB-C" }, { "DVB_S", "DVB-S" },
        { "DVB_S2", "DVB-S2" }, { "ANALOGUE_STR", "Analogue" },
        { "C_BAND_STR", "C" }, { "S_BAND_STR", "S" },
        { "I_STR", "I" }, { "DK_STR", "DK" }, { "LP_STR", "LP" },
        { "L_STR", "L" }, { "BG_STR", "BG" }, { "CHAN_NUM", "CH" },
        { "TRANSPONDER_HORIZONTAL_LABEL", "Horizontal" },
        { "TRANSPONDER_VERTICAL_LABEL", "Vertical" },
        { "TRANSPONDER_RIGHT_LABEL", "Right" },
        { "TRANSPONDER_LEFT_LABEL", "Left" },
    };
    for (unsigned i = 0; i < sizeof dict / sizeof dict[0]; i++)
        if (!strcmp(dict[i].key, key))
            return dict[i].val;
    return "";
}

static void expect(const oa_signal_ts *ts, const char *want)
{
    char out[256];
    assert(oa_signal_ts_text(ts, fake_lookup, NULL, out, sizeof out) == 0);
    if (strcmp(out, want)) {
        fprintf(stderr, "got '%s' want '%s'\n", out, want);
        assert(0);
    }
}

int main(void)
{
    char fbuf[24];
    oa_signal_ts ts;

    /* frequencyToString: range [40000,900000] kHz, template outside. */
    oa_signal_freq_string(474000, fbuf, sizeof fbuf);
    assert(!strcmp(fbuf, "474.00 MHz"));
    oa_signal_freq_string(40000, fbuf, sizeof fbuf);
    assert(!strcmp(fbuf, "040.00 MHz"));
    oa_signal_freq_string(900000, fbuf, sizeof fbuf);
    assert(!strcmp(fbuf, "900.00 MHz"));
    oa_signal_freq_string(39999, fbuf, sizeof fbuf);
    assert(!strcmp(fbuf, "000.00 MHz"));
    oa_signal_freq_string(900001, fbuf, sizeof fbuf);
    assert(!strcmp(fbuf, "000.00 MHz"));
    oa_signal_freq_string(0, fbuf, sizeof fbuf);
    assert(!strcmp(fbuf, "000.00 MHz"));

    memset(&ts, 0, sizeof ts);

    /* DVB-T: type text + trailing space, CH + number, band letter. */
    ts.type = OA_SIGNAL_TYPE_DVB_T;
    ts.freq_khz = 474000;
    ts.chan_num = 12;
    ts.band_letter = 0; /* D */
    ts.fullband = 1;
    expect(&ts, "DVB-T    474.00 MHz  CH12 D");
    ts.type = OA_SIGNAL_TYPE_DVB_T2;
    ts.band_letter = 3; /* Z */
    expect(&ts, "DVB-T2   474.00 MHz  CH12 Z");
    /* Name wins over number. */
    ts.name = "KIJK";
    ts.band_letter = 1; /* S */
    expect(&ts, "DVB-T2   474.00 MHz  CHKIJK S");
    /* chan_num 0 falls back to chan_fallback. */
    ts.name = NULL;
    ts.chan_num = 0;
    ts.chan_fallback = 7;
    expect(&ts, "DVB-T2   474.00 MHz  CH7 S");
    /* Not full-band: no letter, country suffix appended. */
    ts.fullband = 0;
    ts.chan_suffix = " (IT)";
    expect(&ts, "DVB-T2   474.00 MHz  CH7 (IT) ");

    /* DVB-C: 4-space format, "%u " frequency field, modulation. */
    memset(&ts, 0, sizeof ts);
    ts.type = OA_SIGNAL_TYPE_DVB_C;
    ts.freq_khz = 402000;
    ts.modulation = 9; /* 256 QAM */
    expect(&ts, "DVB-C    402.00 MHz  402000  256 QAM");
    ts.modulation = 12; /* AUTO */
    expect(&ts, "DVB-C    402.00 MHz  402000  AUTO");
    ts.modulation = 3; /* unknown -> empty, trailing space kept */
    expect(&ts, "DVB-C    402.00 MHz  402000  ");

    /* Analogue: band1 by 0/1, band2 switch with BG default. */
    memset(&ts, 0, sizeof ts);
    ts.type = OA_SIGNAL_TYPE_ANALOGUE;
    ts.freq_khz = 599250;
    ts.analog_band = 0;
    ts.name = "TV1";
    expect(&ts, "Analogue   599.25 MHz  C TV1 BG");
    ts.analog_band = 3; /* DK, band1 empty */
    expect(&ts, "Analogue   599.25 MHz   TV1 DK");
    ts.analog_band = 1; /* S band1, BG default band2 */
    expect(&ts, "Analogue   599.25 MHz  S TV1 BG");

    /* Satellite: MPa field, pol labels by flag, "%u " field, name. */
    memset(&ts, 0, sizeof ts);
    ts.type = OA_SIGNAL_TYPE_DVB_S2;
    ts.freq_mhz = 11494;
    ts.freq_khz = 27500;
    ts.polarization = 0;
    ts.satellite_flag = 1;
    ts.sat_name = "Astra 19.2E";
    expect(&ts, "DVB-S2   11494 MHz  Horizontal 27500  Astra 19.2E");
    ts.satellite_flag = 0;
    expect(&ts, "DVB-S2   11494 MHz  Right 27500  Astra 19.2E");
    ts.type = OA_SIGNAL_TYPE_DVB_S; /* trailing space in type text */
    ts.polarization = 1;
    ts.satellite_flag = 1;
    expect(&ts, "DVB-S    11494 MHz  Vertical 27500  Astra 19.2E");
    ts.polarization = 7; /* unknown -> empty pol */
    expect(&ts, "DVB-S    11494 MHz   27500  Astra 19.2E");

    /* Unknown type: empty label. */
    memset(&ts, 0, sizeof ts);
    ts.type = 0x40;
    expect(&ts, "");

    puts("ok signal info: freq template/range, T/T2/C/analog/S/S2 labels");
    return 0;
}

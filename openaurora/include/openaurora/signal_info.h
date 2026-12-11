/* Signal-information transport-stream labels.
 * Recovered from SignalInformationSelectionDialog::
 * getTransportStreamText @0xe17eac and frequencyToString @0xe17c38
 * (aurora MD5 64c252340d3af6c5d66072611b7bad7a). The selection dialog
 * (glyph 0x32f, title SIGNAL_INFORMATION) lists one row per transport
 * stream from the service list; each row's text is built by delivery
 * type bitflags (type word of TransportStreamAddress):
 *   0x01 DVB-T, 0x10 DVB-T2, 0x04 DVB-C, 0x08 analogue,
 *   0x02 DVB-S, 0x20 DVB-S2.
 * Branch order mirrors the firmware: (type & 0x11) -> terrestrial,
 * type==4 -> cable, type==8 -> analogue, (type & 0x22) -> satellite,
 * otherwise an empty label.
 *
 * Formats (sprintf patterns recovered from the binary):
 *   terrestrial: "%s   %s  %s %s"  (type text [DVB-T gets a trailing
 *     space], frequency, channel part, band letter)
 *   cable:       "%s    %s  %s %s" (DVB-C, frequency, "%u " of the
 *     frequency field, modulation literal)
 *   analogue:    "%s   %s  %s %s %s" (ANALOGUE_STR, frequency,
 *     band1, name, band2)
 *   satellite:   "%s   %d MHz  %s %s %s" (type text, MHz field,
 *     polarization label, "%u " field, satellite name)
 * Channel part: CHAN_NUM lookup + (name if nonempty else %u of
 * chan_num ?: chan_fallback) [+ country suffix when not full-band,
 * replacing the band letter]. Band letters by enum: 0=D, 1=S, 2=K,
 * 3=Z. Cable modulation literals: 5="16 QAM", 6="32 QAM", 7="64 QAM",
 * 8="128 QAM", 9="256 QAM", 12="AUTO", else empty. Analogue band2:
 * 2=I, 3=DK, 4=LP, 5=L, default BG (all *_STR lookups); band1:
 * 0=C_BAND_STR, 1=S_BAND_STR, else empty. Satellite polarization:
 * field 0 -> HORIZONTAL/RIGHT, field 1 -> VERTICAL/LEFT labels by
 * the satellite-info flag, else empty.
 *
 * frequencyToString: freq kHz in [40000, 900000] renders zero-padded
 * "XXX.XX MHz" (template "000.00 MHz"); out of range renders the
 * template unchanged. */
#ifndef OPENAURORA_SIGNAL_INFO_H
#define OPENAURORA_SIGNAL_INFO_H

#include <stddef.h>
#include <stdint.h>

#define OA_SIGNAL_TYPE_DVB_T 0x01u
#define OA_SIGNAL_TYPE_DVB_S 0x02u
#define OA_SIGNAL_TYPE_DVB_C 0x04u
#define OA_SIGNAL_TYPE_ANALOGUE 0x08u
#define OA_SIGNAL_TYPE_DVB_T2 0x10u
#define OA_SIGNAL_TYPE_DVB_S2 0x20u

typedef struct {
    uint32_t type;
    uint32_t freq_khz;       /* frequency field (also "%u " args) */
    uint32_t freq_mhz;       /* satellite "%d MHz" field */
    uint32_t modulation;     /* cable enum */
    uint32_t analog_band;    /* analogue enum */
    uint32_t polarization;   /* satellite field: 0 or 1 */
    uint32_t band_letter;    /* terrestrial enum 0..3 */
    uint32_t chan_num;       /* preferred channel number */
    uint32_t chan_fallback;  /* used when chan_num == 0 */
    const char *name;        /* TS name, may be NULL/empty */
    const char *sat_name;    /* satellite name, may be NULL */
    int satellite_flag;      /* vt+0x104 result (==1 selects H/V) */
    int fullband;            /* terrestrial full-band support */
    const char *chan_suffix; /* country channel-name suffix (!fullband) */
} oa_signal_ts;

/* Localized string lookup: key -> text ("" when unknown). */
typedef const char *(*oa_signal_lookup)(void *ud, const char *key);

/* frequencyToString equivalent. Writes NUL-terminated text. */
void oa_signal_freq_string(uint32_t freq_khz, char *out, size_t len);

/* Build one list-row label. Returns 0 on success. */
int oa_signal_ts_text(const oa_signal_ts *ts, oa_signal_lookup lookup,
                      void *ud, char *out, size_t len);

#endif /* OPENAURORA_SIGNAL_INFO_H */

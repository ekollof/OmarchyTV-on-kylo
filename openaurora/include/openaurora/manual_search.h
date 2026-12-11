/* ManualInstallationDialog catalogue + fine-tune entry gate.
 * Recovered from initialiseFields @0xe02c80 and
 * InstallationDialogNavigator::doNavigateFineTuneMenu @0xd26b54 /
 * doNavigateManualSearchMenu @0xd26388 (aurora MD5
 * 64c252340d3af6c5d66072611b7bad7a).
 *
 * The dialog has five SVGSelectionBoxes:
 *  A (+0x1dcc) signal/search type — gated; in fine-tune mode it holds
 *    only (3, SATELLITE_SEARCH). Labels: SEARCH_TYPE_TERRESTRIAL /
 *    SEARCH_TYPE_CABLE lookups become the literals "Digital Aerial" /
 *    "Digital Cable" for DIXONS-JVC/DIXONS-LOGIK customers on eng.
 *  B (+0x2178) satellite band: (0,C_BAND_STR),(1,S_BAND_STR).
 *  C (+0x2524) analogue standard: (1,BG_STR),(2,I_STR),(3,DK_STR),
 *    plus (4,L_STR),(5,LP_STR) for PHILIPS customers or MB100 boards.
 *  D (+0x1a20) cable modulation: (0xc,AUTO),(5,16 QAM),(6,32 QAM),
 *    (7,64 QAM),(8,128 QAM),(9,256 QAM) — literals, not lookups.
 *  E (+0x28d0) toggle: (0,DISABLED),(1,ENABLED) — always appended.
 * Boxes B-D are built only in non-fine-tune mode.
 *
 * Entry gate (fine-tune): the navigator opens the dialog only when
 * the (this+0x10) vt+0x48 state reads 0, the current service type
 * is 0xff (analogue) and (this+0x24) vt+0x8c(0) reads 0; otherwise
 * an AutoMessagePrompt is shown (plus menu reset on the inner path).
 * The two vt slots' exact semantics are not yet recovered; they are
 * modelled as opaque boolean inputs. */
#ifndef OPENAURORA_MANUAL_SEARCH_H
#define OPENAURORA_MANUAL_SEARCH_H

#include <stddef.h>

typedef struct {
    int id;
    const char *label; /* lookup key, or literal when is_literal */
    int is_literal;
} oa_manual_search_row;

typedef struct {
    int fine_tune;        /* this+0xa74f (ctor first bool) */
    int f_115;            /* this+0x115 */
    int f_116;            /* this+0x116 */
    int f_a6d7;           /* this+0xa6d7 */
    int f_a6d9;           /* this+0xa6d9 */
    int f_a6da;           /* this+0xa6da */
    int f_a705;           /* this+0xa705 */
    int dixons_eng;       /* customer DIXONS-* and language eng */
    int philips_or_mb100; /* customer PHILIPS or board MB100 */
} oa_manual_search_flags;

/* Box A rows in vendor append order (duplicates preserved, as the
 * firmware appends SATELLITE_SEARCH twice for f_116==0 && f_115 &&
 * f_a6d7). Returns row count, or -EINVAL for NULL. */
int oa_manual_search_box_a(const oa_manual_search_flags *flags,
                           oa_manual_search_row *out, unsigned max);
/* Boxes B-E (non-fine-tune B/C/D; E always). */
int oa_manual_search_box_b(oa_manual_search_row *out, unsigned max);
int oa_manual_search_box_c(const oa_manual_search_flags *flags,
                           oa_manual_search_row *out, unsigned max);
int oa_manual_search_box_d(oa_manual_search_row *out, unsigned max);
int oa_manual_search_box_e(oa_manual_search_row *out, unsigned max);

/* Initial selected id (this+0xa374) from the current channel
 * configuration type word, or -1 when initialiseFields leaves it
 * unset on this path. config_failed != 0 mirrors
 * getCurrentChannelConfiguration returning 0. */
int oa_manual_search_initial_selection(int type, int config_failed,
                                       const oa_manual_search_flags *flags);

/* Fine-tune entry gate: 1 when the manual dialog opens. */
int oa_manual_search_finetune_opens(int state48_is_zero,
                                    int service_type,
                                    int flag8c_is_zero);

#endif /* OPENAURORA_MANUAL_SEARCH_H */

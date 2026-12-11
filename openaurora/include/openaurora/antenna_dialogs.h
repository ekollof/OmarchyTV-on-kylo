/* AntennaSettingsDirect/Unicable/DiseqcSwitch dialog structure.
 * Recovered from initialiseFields @0xd9ad68 (Direct),
 * @0xda022c (Unicable) and @0xd9cb94 (DiseqcSwitch), aurora MD5
 * 64c252340d3af6c5d66072611b7bad7a.
 *
 * Direct: one type-2 row (SATELLITE_SEARCH) whose values are the
 * satellite names. When the tuner index (this+0x22c4) is < 18 and
 * its bit is set in mask 0x2b022, all satellites are offered with
 * the current index preselected; otherwise only the current
 * satellite is offered.
 *
 * DiseqcSwitch: one type-2 row per switch port (count this+0x25bc),
 * label = lookup(DISEQC_SWITCH) + (port+1) + ")". Values: with the
 * tuner-mask branch (index < 0x16, mask DAT_00d9cf00) all satellite
 * names plus NONE last; otherwise a single preset name or NONE.
 *
 * Unicable: >=7 dynamic slots keyed by tuner-index bitmasks
 * (DAT_00da0584/0878/087c) with labels extracted here in case
 * order; per-slot value construction is deferred (documented). */
#ifndef OPENAURORA_ANTENNA_DIALOGS_H
#define OPENAURORA_ANTENNA_DIALOGS_H

#include <stddef.h>

/* Direct-dialog mask branch: 1 when all satellites are offered. */
int oa_ant_direct_offer_all(unsigned tuner_index);

/* Diseqc port label: "<DISEQC_SWITCH lookup><n>)" — caller passes
 * the already-looked-up base text; out receives it + number + ')'. */
void oa_ant_diseqc_port_label(const char *base, int port_index, char *out,
                              size_t len);

/* Unicable slot labels in case order (1..4, 6); slot 0/5 dynamic. */
const char *oa_ant_unicable_slot_label(int slot);

#endif /* OPENAURORA_ANTENNA_DIALOGS_H */

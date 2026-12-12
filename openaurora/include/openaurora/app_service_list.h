#ifndef OPENAURORA_APP_SERVICE_LIST_H
#define OPENAURORA_APP_SERVICE_LIST_H

#include <stddef.h>
#include <stdint.h>

#include "openaurora/ts_address.h"

#ifdef __cplusplus
extern "C" {
#endif

/*
 * ApplicationServiceList satellite legs used by
 * NovoSatelliteHelper::removeSatelliteWithId @0xfe6784.
 *
 * Stock (aurora MD5 64c252340d3af6c5d66072611b7bad7a):
 * - isAnyServiceInstalledFromSatellite @0xefc804 (asm):
 *   iterate i = 0..size-1; handle = EASIServiceList::
 *   handle(i); queryServiceTransportStreamAddress(iface,
 *   handle, &tsa) — on a nonzero result whose
 *   TransportStreamAddress::getLNBConfigID (@0x95b900, word
 *   +0x18) equals the LNB id, return that query result
 *   (saved in r4, efc84a/efc862); exhaustion returns 0.
 * - removeServicesInstalledFromSatellite @0xefc898
 *   (asm): iterate i = size-1 down to 0 (reverse, so
 *   removals do not skip); same query/match test ->
 *   EASIServiceList::removeIndex(i). Return is void; the
 *   cascade ignores r0 (fe6840 mov r6,r4).
 *
 * This model operates on a caller-held handle array with
 * the EASI query supplied as a hook returning nonzero on
 * success (filling *out). NULL array/hook/count pointers
 * are safe no-ops (stock would dereference) — documented.
 */
typedef int (*oa_svc_query_tsa_fn)(void *ud, int32_t handle,
                                   oa_ts_address *out);

/* Returns the matching entry's nonzero query result, else
 * 0. The compared word is oa_ts_get_lnb_config_id (stock
 * +0x18 quirk preserved). */
int32_t oa_app_svc_is_any_installed_from_satellite(
    const int32_t *handles, size_t count, oa_svc_query_tsa_fn query,
    void *ud, int32_t lnb_id);

/* Reverse-order removal of matching handles; *count_io is
 * updated. Order of remaining handles is preserved. */
void oa_app_svc_remove_installed_from_satellite(
    int32_t *handles, size_t *count_io, oa_svc_query_tsa_fn query,
    void *ud, int32_t lnb_id);

#ifdef __cplusplus
}
#endif

#endif /* OPENAURORA_APP_SERVICE_LIST_H */

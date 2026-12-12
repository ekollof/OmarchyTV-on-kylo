/* ApplicationServiceList satellite legs; see
 * app_service_list.h. */
#include "openaurora/app_service_list.h"

#include <string.h>

int32_t oa_app_svc_is_any_installed_from_satellite(
    const int32_t *handles, size_t count, oa_svc_query_tsa_fn query,
    void *ud, int32_t lnb_id)
{
    size_t i;
    if (!handles || !query)
        return 0;
    for (i = 0; i < count; i++) {
        oa_ts_address tsa;
        int result = query(ud, handles[i], &tsa);
        if (result != 0 && oa_ts_get_lnb_config_id(&tsa) == lnb_id)
            return result;
    }
    return 0;
}

void oa_app_svc_remove_installed_from_satellite(
    int32_t *handles, size_t *count_io, oa_svc_query_tsa_fn query,
    void *ud, int32_t lnb_id)
{
    size_t i;
    if (!handles || !count_io || !query)
        return;
    i = *count_io;
    while (i > 0) {
        oa_ts_address tsa;
        i--;
        if (query(ud, handles[i], &tsa) != 0 &&
            oa_ts_get_lnb_config_id(&tsa) == lnb_id) {
            memmove(&handles[i], &handles[i + 1],
                    (*count_io - i - 1) * sizeof handles[0]);
            (*count_io)--;
        }
    }
}

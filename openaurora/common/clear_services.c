/* Clear-service-list flow; see clear_services.h. */
#include "openaurora/clear_services.h"

int oa_clear_services_entry_allowed(int recording)
{
    return !recording;
}

int oa_clear_services_action(int prompt_result)
{
    return prompt_result == 0x28 ? OA_CS_ACT_CLEAR : OA_CS_ACT_NONE;
}

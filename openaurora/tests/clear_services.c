/* Clear-service-list flow (doNavigateClearServiceList
 * @0xd11a54): recording gate + prompt-result dispatch. */
#include <assert.h>
#include <stdio.h>

#include "openaurora/clear_services.h"

int main(void)
{
    assert(oa_clear_services_entry_allowed(0) == 1);
    assert(oa_clear_services_entry_allowed(1) == 0);

    assert(oa_clear_services_action(0x28) == OA_CS_ACT_CLEAR);
    assert(oa_clear_services_action(0x32) == OA_CS_ACT_NONE);
    assert(oa_clear_services_action(0) == OA_CS_ACT_NONE);
    assert(oa_clear_services_action(0x29a) == OA_CS_ACT_NONE);

    puts("ok clear services: recording gate, prompt dispatch");
    return 0;
}

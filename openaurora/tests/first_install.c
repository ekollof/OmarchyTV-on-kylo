/* First-time-installation flow: prompt variants, PIN-gate and
 * confirm-result actions (doNavigateFirstTimeInstallationDialog
 * @0xd23d4c). */
#include <assert.h>
#include <stdio.h>
#include <string.h>

#include "openaurora/first_install.h"

int main(void)
{
    const char *l1 = NULL, *l2 = NULL;

    assert(oa_fti_variant(0, 0) == OA_FTI_VARIANT_NO_TUNER);
    assert(oa_fti_variant(0, 1) == OA_FTI_VARIANT_NO_TUNER);
    assert(oa_fti_variant(1, 0) == OA_FTI_VARIANT_STANDARD);
    assert(oa_fti_variant(1, 1) == OA_FTI_VARIANT_DVR);

    oa_fti_prompt_keys(OA_FTI_VARIANT_NO_TUNER, &l1, &l2);
    assert(!strcmp(l1, "FIRST_INSTALL_START_PROMPT_NO_TUNER") &&
           !strcmp(l2, "FTI_RESET_TV_MSG_NO_TUNER"));
    oa_fti_prompt_keys(OA_FTI_VARIANT_STANDARD, &l1, &l2);
    assert(!strcmp(l1, "FIRST_INSTALL_START_PROMPT") &&
           !strcmp(l2, "FTI_RESET_TV_MSG"));
    oa_fti_prompt_keys(OA_FTI_VARIANT_DVR, &l1, &l2);
    assert(!strcmp(l1, "FIRST_INSTALL_START_PROMPT_DVR") && l2 == NULL);

    assert(oa_fti_pin_action(1) == OA_FTI_PIN_PROCEED);
    assert(oa_fti_pin_action(3) == OA_FTI_PIN_ABORT_SILENT);
    assert(oa_fti_pin_action(0) == OA_FTI_PIN_ABORT_PARENT);
    assert(oa_fti_pin_action(0x29a) == OA_FTI_PIN_ABORT_PARENT);

    assert(oa_fti_confirm_action(0x28) == OA_FTI_CONFIRM_OK);
    assert(oa_fti_confirm_action(0x32) == OA_FTI_CONFIRM_CANCEL);
    assert(oa_fti_confirm_action(0) == OA_FTI_CONFIRM_OTHER);

    puts("ok first install: variants, prompt keys, pin/confirm actions");
    return 0;
}

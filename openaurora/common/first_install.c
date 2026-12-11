/* First-time-installation flow resolver; see first_install.h. */
#include "openaurora/first_install.h"

int oa_fti_variant(int demo_tuner_predicate, int navigator_flag_3b)
{
    if (!demo_tuner_predicate)
        return OA_FTI_VARIANT_NO_TUNER;
    return navigator_flag_3b ? OA_FTI_VARIANT_DVR : OA_FTI_VARIANT_STANDARD;
}

void oa_fti_prompt_keys(int variant, const char **line1, const char **line2)
{
    switch (variant) {
    case OA_FTI_VARIANT_NO_TUNER:
        *line1 = "FIRST_INSTALL_START_PROMPT_NO_TUNER";
        *line2 = "FTI_RESET_TV_MSG_NO_TUNER";
        break;
    case OA_FTI_VARIANT_DVR:
        *line1 = "FIRST_INSTALL_START_PROMPT_DVR";
        *line2 = 0;
        break;
    default:
        *line1 = "FIRST_INSTALL_START_PROMPT";
        *line2 = "FTI_RESET_TV_MSG";
        break;
    }
}

int oa_fti_pin_action(int password_result)
{
    if (password_result == 1)
        return OA_FTI_PIN_PROCEED;
    if (password_result == 3)
        return OA_FTI_PIN_ABORT_SILENT;
    return OA_FTI_PIN_ABORT_PARENT;
}

int oa_fti_confirm_action(int prompt_result)
{
    if (prompt_result == 0x28)
        return OA_FTI_CONFIRM_OK;
    if (prompt_result == 0x32)
        return OA_FTI_CONFIRM_CANCEL;
    return OA_FTI_CONFIRM_OTHER;
}

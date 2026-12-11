/* First-time-installation entry flow.
 * Recovered from doNavigateFirstTimeInstallationDialog @0xd23d4c
 * (aurora MD5 64c252340d3af6c5d66072611b7bad7a):
 *  1. PIN gate: when the parental object reports a PIN set
 *     (vt+0x30 byte != 0), a PasswordDialog runs; result 1
 *     proceeds, result 3 aborts silently, anything else aborts
 *     via openParentMenu(0x19, 9).
 *  2. Confirm prompt (AutoMessagePrompt, focus-left) text by
 *     variant: DemoApp vt+0xd8 == 0 ->
 *     FIRST_INSTALL_START_PROMPT_NO_TUNER + FTI_RESET_TV_MSG_NO_TUNER;
 *     else navigator flag this+0x3b == 0 ->
 *     FIRST_INSTALL_START_PROMPT + FTI_RESET_TV_MSG; else
 *     FIRST_INSTALL_START_PROMPT_DVR alone.
 *  3. Prompt result 0x28 (OK): moduleState 0x10 + system
 *     reinitialise (destructive reset — consumers must gate).
 *     Result 0x32: moduleState 0x18 only. Other: moduleState
 *     0x18 + parent menu (0x19, 9). */
#ifndef OPENAURORA_FIRST_INSTALL_H
#define OPENAURORA_FIRST_INSTALL_H

enum {
    OA_FTI_VARIANT_NO_TUNER = 0,
    OA_FTI_VARIANT_STANDARD,
    OA_FTI_VARIANT_DVR,
};

enum {
    OA_FTI_PIN_PROCEED = 0,
    OA_FTI_PIN_ABORT_SILENT, /* result 3 */
    OA_FTI_PIN_ABORT_PARENT, /* other results */
};

enum {
    OA_FTI_CONFIRM_OK = 0,     /* 0x28 */
    OA_FTI_CONFIRM_CANCEL,     /* 0x32 */
    OA_FTI_CONFIRM_OTHER,
};

int oa_fti_variant(int demo_tuner_predicate, int navigator_flag_3b);
void oa_fti_prompt_keys(int variant, const char **line1, const char **line2);
int oa_fti_pin_action(int password_result);
int oa_fti_confirm_action(int prompt_result);

#endif /* OPENAURORA_FIRST_INSTALL_H */

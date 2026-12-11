/* Clear-service-list flow.
 * Recovered from doNavigateClearServiceList @0xd11a54 (aurora MD5
 * 64c252340d3af6c5d66072611b7bad7a):
 *  - Bails silently while recording (checkRecordingState(false)).
 *  - AutoMessagePrompt(CLEAR_SERVICES_PROMPT, 1, 0x57, 1).
 *  - Result 0x28 (OK): EASI deselectService(true), favourite
 *    network config cleared, start-in-clear-service-mode set,
 *    fast-turn-on parameters cleared, then a second prompt
 *    SERVICE_LIST_CLEARED_PROMPT(..., 1, 0x57, 0).
 *  - Any other result: nothing. */
#ifndef OPENAURORA_CLEAR_SERVICES_H
#define OPENAURORA_CLEAR_SERVICES_H

enum {
    OA_CS_ACT_NONE = 0,
    OA_CS_ACT_CLEAR, /* result 0x28: run clear sequence + prompt 2 */
};

/* Entry gate: blocked while recording. */
int oa_clear_services_entry_allowed(int recording);
/* Prompt-1 result dispatch. */
int oa_clear_services_action(int prompt_result);

#endif /* OPENAURORA_CLEAR_SERVICES_H */

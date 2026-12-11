/* TransponderEditDialog model (initialiseFields @0xeb7c08,
 * saveChanges @0xeb87b4). */
#include <assert.h>
#include <stdio.h>
#include <string.h>

#include "openaurora/transponder_edit.h"

int main(void)
{
    int freq = -1, pol = -1, sym = -1;

    assert(!strcmp(oa_tp_pol_label_key(0, 1),
                   "TRANSPONDER_HORIZONTAL_LABEL"));
    assert(!strcmp(oa_tp_pol_label_key(1, 1),
                   "TRANSPONDER_VERTICAL_LABEL"));
    assert(!strcmp(oa_tp_pol_label_key(0, 0), "TRANSPONDER_RIGHT_LABEL"));
    assert(!strcmp(oa_tp_pol_label_key(1, 0), "TRANSPONDER_LEFT_LABEL"));

    oa_tp_edit_defaults(&freq, &pol, &sym);
    assert(freq == 0 && pol == 0 && sym == 0);
    oa_tp_edit_defaults(NULL, NULL, NULL);

    assert(oa_tp_edit_valid(11494, 27500) == 1);
    assert(oa_tp_edit_valid(0, 27500) == 0);
    assert(oa_tp_edit_valid(11494, 0) == 0);

    /* Edit mode: unchanged -> 0, changed -> 1 (Polsat or helper). */
    assert(oa_tp_save_action(0, 0, 0, 1) == OA_TP_SAVE_END_0);
    assert(oa_tp_save_action(0, 0, 1, 1) == OA_TP_SAVE_END_1);
    assert(oa_tp_save_action(0, 1, 1, 1) == OA_TP_SAVE_END_1);
    /* Add mode: helper always 1; Polsat failure -> 2. */
    assert(oa_tp_save_action(1, 0, 0, 0) == OA_TP_SAVE_END_1);
    assert(oa_tp_save_action(1, 1, 0, 0) == OA_TP_SAVE_END_2);
    assert(oa_tp_save_action(1, 1, 0, 1) == OA_TP_SAVE_END_1);

    /* Delete flow: last-entry refusal, confirm gate, reference second confirm. */
    assert(oa_tp_delete_action(1, 1, 0, 0) == OA_TP_DELETE_REFUSED_LAST);
    assert(oa_tp_delete_action(1, 1, 1, 0) == OA_TP_DELETE_REFUSED_LAST);
    assert(oa_tp_delete_action(0, 1, 0, 0) == OA_TP_DELETE_CONFIRM);
    assert(oa_tp_delete_action(1, 3, 0, 0) == OA_TP_DELETE_CONFIRM);
    assert(oa_tp_delete_action(1, 3, 1, 0) == OA_TP_DELETE_REMOVE);
    assert(oa_tp_delete_action(1, 3, 1, 1) ==
           OA_TP_DELETE_CONFIRM_REFERENCE);
    assert(oa_tp_delete_action(1, 0, 1, 0) == OA_TP_DELETE_NONE);

    puts("ok transponder edit: pol keys, defaults, validation, save dispatch");
    return 0;
}

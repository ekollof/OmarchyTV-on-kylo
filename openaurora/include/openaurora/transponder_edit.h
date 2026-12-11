/* TransponderEditDialog field/save model.
 * Recovered from initialiseFields @0xeb7c08 and saveChanges
 * @0xeb87b4 (aurora MD5 64c252340d3af6c5d66072611b7bad7a):
 *  - Fields: frequency numeric entry (max 5 chars), polarisation
 *    selection (items by satellite-info vt+0x104 flag: style1 ->
 *    TRANSPONDER_HORIZONTAL_LABEL/VERTICAL_LABEL, else
 *    TRANSPONDER_RIGHT_LABEL/LEFT_LABEL), symbol-rate numeric
 *    entry (max 5 chars).
 *  - Add mode defaults: freq 0, pol 0, symrate 0.
 *  - saveChanges: validation warning gate first (updateWarning-
 *    Message != 0 required); builds NovoTransponderInfo(satId,
 *    seed, freq, polSel, symrate). Edit mode: unchanged -> end 0;
 *    changed -> helper modify (vt+0x94) or Polsat
 *    modifyPolsatHomeTransponderList -> end 1. Add mode: helper
 *    vt+0x90 add -> end 1; Polsat addToPolsatHomeTransponderList
 *    failure -> end 2, success -> end 1. */
#ifndef OPENAURORA_TRANSPONDER_EDIT_H
#define OPENAURORA_TRANSPONDER_EDIT_H

#include <stddef.h>

enum {
    OA_TP_SAVE_NONE = 0,
    OA_TP_SAVE_END_1,       /* saved/added */
    OA_TP_SAVE_END_2,       /* Polsat add failed */
    OA_TP_SAVE_END_0,       /* edit unchanged */
};

/* Polarisation label keys for selection 0/1 by style flag. */
const char *oa_tp_pol_label_key(int selection, int style1);

/* Defaults for a fresh transponder (add mode): all zero. */
void oa_tp_edit_defaults(int *freq, int *pol_sel, int *symrate);

/* Validation gate model: freq and symrate must be positive. */
int oa_tp_edit_valid(int freq, int symrate);

/* saveChanges dispatch; add_result_ok used only for Polsat add. */
int oa_tp_save_action(int add_mode, int is_polsat, int changed,
                      int add_result_ok);

/* Delete flow (deleteTP @0xdab5b0 / removeCurrentEntry
 * @0xdab4f8): edit mode with exactly one entry refuses with
 * CAN_NOT_DELETE_LAST_TRANSPONDER; otherwise TRANSPONDER_CONFIRM_
 * DELETE prompt (result 0x28) gates removal. Non-edit helper path
 * may ask a second REFERENCE_TRANSPONDER_CONFIRM_DELETE when the
 * entry is the satellite reference transponder. */
enum {
    OA_TP_DELETE_NONE = 0,
    OA_TP_DELETE_REFUSED_LAST,
    OA_TP_DELETE_CONFIRM,
    OA_TP_DELETE_REMOVE,
    OA_TP_DELETE_CONFIRM_REFERENCE,
};
int oa_tp_delete_action(int edit_mode, int count, int confirm_ok,
                        int is_reference);

#endif /* OPENAURORA_TRANSPONDER_EDIT_H */

/* TransponderEditDialog model; see transponder_edit.h. */
#include "openaurora/transponder_edit.h"

const char *oa_tp_pol_label_key(int selection, int style1)
{
    if (selection == 0)
        return style1 ? "TRANSPONDER_HORIZONTAL_LABEL"
                      : "TRANSPONDER_RIGHT_LABEL";
    return style1 ? "TRANSPONDER_VERTICAL_LABEL"
                  : "TRANSPONDER_LEFT_LABEL";
}

void oa_tp_edit_defaults(int *freq, int *pol_sel, int *symrate)
{
    if (freq)
        *freq = 0;
    if (pol_sel)
        *pol_sel = 0;
    if (symrate)
        *symrate = 0;
}

int oa_tp_edit_valid(int freq, int symrate)
{
    return freq > 0 && symrate > 0;
}

int oa_tp_delete_action(int edit_mode, int count, int confirm_ok,
                        int is_reference)
{
    if (edit_mode && count == 1)
        return OA_TP_DELETE_REFUSED_LAST;
    if (count <= 0)
        return OA_TP_DELETE_NONE;
    if (!confirm_ok)
        return OA_TP_DELETE_CONFIRM;
    if (is_reference)
        return OA_TP_DELETE_CONFIRM_REFERENCE;
    return OA_TP_DELETE_REMOVE;
}

int oa_tp_save_action(int add_mode, int is_polsat, int changed,
                      int add_result_ok)
{
    if (add_mode) {
        if (is_polsat && !add_result_ok)
            return OA_TP_SAVE_END_2;
        return OA_TP_SAVE_END_1;
    }
    return changed ? OA_TP_SAVE_END_1 : OA_TP_SAVE_END_0;
}

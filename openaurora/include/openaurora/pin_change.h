/* PIN-change flow + PIN digit semantics.
 * Recovered from doCGVPasswordChange @0xd23c5c,
 * PasswordChangeDialog::initialiseFields @0xd45f70 /
 * comparePasswords @0xd45d4c, and PasswordDialog::checkPassword
 * @0xd4687c (aurora MD5 64c252340d3af6c5d66072611b7bad7a):
 *  - The change only runs when a parental PIN is already set
 *    (vt+0x30 byte); with no PIN set it is a silent no-op.
 *  - PasswordDialog results: 1 -> open PasswordChangeDialog;
 *    0x32 -> silent abort; anything else -> openParentMenu
 *    (0x41, 0xe). PasswordChangeDialog result 0x29a also returns
 *    via openParentMenu(0x41, 0xe).
 *  - PasswordChangeDialog rows: NEW_PIN then CONFIRM_PIN
 *    (type-0x14 text entries holding this+0xa2c / this+0xa34).
 *  - Digits are parsed per character with atoi() into byte
 *    arrays (4-digit space in PasswordDialog: compare over the
 *    4 entered digit bytes at +0x150). comparePasswords parses
 *    both buffers the same way and matches when the confirm
 *    digits equal the new digits over the new PIN's length. */
#ifndef OPENAURORA_PIN_CHANGE_H
#define OPENAURORA_PIN_CHANGE_H

#include <stddef.h>
#include <stdint.h>

enum {
    OA_PIN_FLOW_NOOP_NO_PIN = 0,
    OA_PIN_FLOW_OPEN_CHANGE,
    OA_PIN_FLOW_ABORT_SILENT, /* password result 0x32 */
    OA_PIN_FLOW_ABORT_PARENT, /* anything else */
};

/* Parse text into per-char atoi digit values (vendor semantics:
 * non-digit chars yield 0). Returns digit count (<= max). */
int oa_pin_parse_digits(const char *text, uint8_t *out, unsigned max);

/* 1 when confirm matches new over new's parsed length (and the
 * parsed lengths agree), else 0. */
int oa_pin_match(const char *new_text, const char *confirm_text);

/* PIN-change entry flow from (pin_set, password_result). When the
 * PIN is not set the result is ignored (no-op). */
int oa_pin_change_flow(int pin_set, int password_result);

#endif /* OPENAURORA_PIN_CHANGE_H */

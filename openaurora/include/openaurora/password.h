/* PasswordDialog verification model.
 * Recovered from init @0xd479dc, onDigitPress @0xd46c88,
 * onSelectKey @0xd46d74 and checkPassword @0xd4687c (aurora MD5
 * 64c252340d3af6c5d66072611b7bad7a):
 *  - 4-digit entry into an SVGTextEntryBox; per-digit timer
 *    600000 ms (id 1); the 4th digit (attempt counter already 3)
 *    closes the shortcut dialog if open and self-presses Select
 *    (key 0x20e) to submit.
 *  - checkPassword parses entered text char-by-char with atoi
 *    into 4 digit bytes and compares with the stored PIN:
 *    path A (both flag bytes zero): digits 0..2 pairwise, digit 3
 *    as char compare. Path B: all-equal -> stored flag byte
 *    (nonzero = pass); else first-int compare of the entered
 *    packed digits vs the int after the digit array.
 *  - Failure: WRONG_PIN warning shown, entry hidden, 2000 ms
 *    disappear timer; success ends dialog with result 1. */
#ifndef OPENAURORA_PASSWORD_H
#define OPENAURORA_PASSWORD_H

#include <stddef.h>
#include <stdint.h>

#define OA_PASSWORD_DIGITS 4
#define OA_PASSWORD_DIGIT_TIMER_MS 600000u
#define OA_PASSWORD_WARNING_TIMER_MS 2000u

/* Auto-submit on the digit press that reaches the 4th digit:
 * 1 when digits_before >= 3 (vendor counter <3 arms timer). */
int oa_password_should_submit(int digits_before);

/* Vendor checkPassword compare. entered/stored are 4 digit bytes;
 * flags_zero selects path A; stored_flag is the path-B pass byte;
 * next_int is the int32 at entered+4 compared in path B. */
int oa_password_match(const uint8_t entered[4], const uint8_t stored[4],
                      int flags_zero, uint8_t stored_flag,
                      uint32_t next_int);

/* Parse entered text into digit bytes (atoi-per-char semantics
 * shared with pin_change). Returns digit count (<=4 rows used). */
int oa_password_parse(const char *text, uint8_t out[4]);

#endif /* OPENAURORA_PASSWORD_H */

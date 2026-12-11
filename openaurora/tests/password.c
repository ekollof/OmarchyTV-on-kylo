/* PasswordDialog verification model (checkPassword @0xd4687c,
 * onDigitPress @0xd46c88). */
#include <assert.h>
#include <stdio.h>
#include <string.h>

#include "openaurora/password.h"

int main(void)
{
    uint8_t entered[4], stored[4], parsed[4];

    /* Auto-submit: 4th digit press (3 already entered). */
    assert(oa_password_should_submit(0) == 0);
    assert(oa_password_should_submit(2) == 0);
    assert(oa_password_should_submit(3) == 1);
    assert(oa_password_should_submit(4) == 1);

    assert(oa_password_parse("1234", parsed) == 4 &&
           parsed[0] == 1 && parsed[3] == 4);
    assert(oa_password_parse("12", parsed) == 2);
    assert(oa_password_parse("1x34", parsed) == 4 && parsed[1] == 0);
    assert(oa_password_parse(NULL, parsed) == -1);

    /* Path A (flags zero): pairwise compare. */
    memcpy(entered, (uint8_t[]){ 1, 2, 3, 4 }, 4);
    memcpy(stored, (uint8_t[]){ 1, 2, 3, 4 }, 4);
    assert(oa_password_match(entered, stored, 1, 0, 0) == 1);
    stored[3] = 9;
    assert(oa_password_match(entered, stored, 1, 0, 0) == 0);
    stored[3] = 4;
    stored[1] = 9;
    assert(oa_password_match(entered, stored, 1, 0, 0) == 0);

    /* Path B: all-equal -> stored_flag; else packed-int compare. */
    memcpy(stored, (uint8_t[]){ 1, 2, 3, 4 }, 4);
    assert(oa_password_match(entered, stored, 0, 1, 0) == 1);
    assert(oa_password_match(entered, stored, 0, 0, 0) == 0);
    stored[0] = 9;
    assert(oa_password_match(entered, stored, 0, 0,
                             0x04030201u) == 1); /* packed LE digits */
    assert(oa_password_match(entered, stored, 0, 0, 1234) == 0);
    assert(oa_password_match(NULL, stored, 1, 0, 0) == 0);

    puts("ok password: submit timing, parse, dual-path compare");
    return 0;
}

/* PIN-change flow + digit semantics (doCGVPasswordChange
 * @0xd23c5c, comparePasswords @0xd45d4c, checkPassword
 * @0xd4687c). */
#include <assert.h>
#include <stdio.h>
#include <string.h>

#include "openaurora/pin_change.h"

int main(void)
{
    uint8_t digits[8];

    assert(oa_pin_parse_digits("1234", digits, 8) == 4 &&
           digits[0] == 1 && digits[3] == 4);
    /* Vendor atoi-per-char: non-digits parse as 0. */
    assert(oa_pin_parse_digits("1x3", digits, 8) == 3 &&
           digits[1] == 0 && digits[2] == 3);
    assert(oa_pin_parse_digits("", digits, 8) == 0);
    assert(oa_pin_parse_digits(NULL, digits, 8) == -1);
    assert(oa_pin_parse_digits("123456789", digits, 8) == 8);

    assert(oa_pin_match("1234", "1234") == 1);
    assert(oa_pin_match("1234", "1235") == 0);
    assert(oa_pin_match("1234", "123") == 0);
    assert(oa_pin_match("123", "1234") == 0);
    assert(oa_pin_match("", "") == 0);
    assert(oa_pin_match(NULL, "1") == 0);

    /* Entry flow: no PIN set is a silent no-op regardless of result. */
    assert(oa_pin_change_flow(0, 1) == OA_PIN_FLOW_NOOP_NO_PIN);
    assert(oa_pin_change_flow(0, 0x32) == OA_PIN_FLOW_NOOP_NO_PIN);
    assert(oa_pin_change_flow(1, 1) == OA_PIN_FLOW_OPEN_CHANGE);
    assert(oa_pin_change_flow(1, 0x32) == OA_PIN_FLOW_ABORT_SILENT);
    assert(oa_pin_change_flow(1, 0) == OA_PIN_FLOW_ABORT_PARENT);
    assert(oa_pin_change_flow(1, 0x29a) == OA_PIN_FLOW_ABORT_PARENT);

    puts("ok pin change: digit parse, match, entry flow");
    return 0;
}

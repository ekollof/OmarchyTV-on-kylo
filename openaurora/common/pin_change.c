/* PIN-change flow resolver; see pin_change.h. */
#include "openaurora/pin_change.h"

#include <stdlib.h>
#include <string.h>

int oa_pin_parse_digits(const char *text, uint8_t *out, unsigned max)
{
    unsigned n = 0;
    if (!text || !out)
        return -1;
    while (text[n] && n < max) {
        char one[2] = { text[n], '\0' };
        out[n] = (uint8_t)atoi(one);
        n++;
    }
    return (int)n;
}

int oa_pin_match(const char *new_text, const char *confirm_text)
{
    uint8_t a[16], b[16];
    int na, nb;
    if (!new_text || !confirm_text)
        return 0;
    na = oa_pin_parse_digits(new_text, a, sizeof a);
    nb = oa_pin_parse_digits(confirm_text, b, sizeof b);
    if (na != nb || na == 0)
        return 0;
    return memcmp(a, b, (size_t)na) == 0;
}

int oa_pin_change_flow(int pin_set, int password_result)
{
    if (!pin_set)
        return OA_PIN_FLOW_NOOP_NO_PIN;
    if (password_result == 1)
        return OA_PIN_FLOW_OPEN_CHANGE;
    if (password_result == 0x32)
        return OA_PIN_FLOW_ABORT_SILENT;
    return OA_PIN_FLOW_ABORT_PARENT;
}

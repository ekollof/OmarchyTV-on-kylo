/* PasswordDialog verification; see password.h. */
#include "openaurora/password.h"

#include <stdlib.h>
#include <string.h>

int oa_password_should_submit(int digits_before)
{
    return digits_before >= 3;
}

int oa_password_match(const uint8_t entered[4], const uint8_t stored[4],
                      int flags_zero, uint8_t stored_flag,
                      uint32_t next_int)
{
    uint32_t packed;
    if (!entered || !stored)
        return 0;
    if (flags_zero) {
        if (entered[0] != stored[0] || entered[1] != stored[1] ||
            entered[2] != stored[2])
            return 0;
        return entered[3] == stored[3];
    }
    if (!memcmp(entered, stored, 4))
        return stored_flag != 0;
    packed = (uint32_t)entered[0] | ((uint32_t)entered[1] << 8) |
             ((uint32_t)entered[2] << 16) | ((uint32_t)entered[3] << 24);
    return packed == next_int;
}

int oa_password_parse(const char *text, uint8_t out[4])
{
    int n = 0;
    if (!text || !out)
        return -1;
    while (text[n] && n < OA_PASSWORD_DIGITS) {
        char one[2] = { text[n], '\0' };
        out[n] = (uint8_t)atoi(one);
        n++;
    }
    return n;
}

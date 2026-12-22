#define _POSIX_C_SOURCE 200809L
#include "openaurora/oa_util.h"

#include <ctype.h>
#include <errno.h>
#include <limits.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

/**
 * @brief Read an integer config value (strict parse).
 * @param api Host API (config_get may return NULL).
 * @param key Config key.
 * @param def Default when missing, empty, malformed, or out of range.
 * @return Parsed value or def.
 */
int oa_config_int(const oa_host_api *api, const char *key, int def)
{
    const char *s;
    char *end = NULL;
    long v;
    if (!api || !api->config_get)
        return def;
    s = api->config_get(api->priv, key, NULL);
    if (!s || !*s)
        return def;
    v = strtol(s, &end, 0);
    if (*end != '\0' || v < INT_MIN || v > INT_MAX)
        return def;
    return (int)v;
}

/**
 * @brief Monotonic clock in nanoseconds.
 * @return CLOCK_MONOTONIC time in ns.
 */
uint64_t oa_mono_ns(void)
{
    struct timespec ts;
    clock_gettime(CLOCK_MONOTONIC, &ts);
    return (uint64_t)ts.tv_sec * 1000000000ULL + (uint64_t)ts.tv_nsec;
}

/**
 * @brief Monotonic clock in milliseconds.
 * @return CLOCK_MONOTONIC time in ms.
 */
uint64_t oa_mono_ms(void)
{
    return oa_mono_ns() / 1000000ULL;
}

/**
 * @brief Sleep until a monotonic deadline.
 * @param deadline_ns Absolute CLOCK_MONOTONIC deadline in ns.
 */
void oa_sleep_until_ns(uint64_t deadline_ns)
{
    struct timespec dl;
    dl.tv_sec = (time_t)(deadline_ns / 1000000000ULL);
    dl.tv_nsec = (long)(deadline_ns % 1000000000ULL);
    while (clock_nanosleep(CLOCK_MONOTONIC, TIMER_ABSTIME, &dl, NULL) == EINTR) {
    }
}

/**
 * @brief Trim leading/trailing whitespace in place.
 * @param s Mutable NUL-terminated string.
 * @return s, shifted to the string start and NUL-terminated.
 */
char *oa_str_trim(char *s)
{
    size_t n, a = 0, b;
    if (!s)
        return NULL;
    n = strlen(s);
    b = n;
    while (a < b && isspace((unsigned char)s[a]))
        a++;
    while (b > a && isspace((unsigned char)s[b - 1]))
        b--;
    if (a > 0)
        memmove(s, s + a, b - a);
    s[b - a] = '\0';
    return s;
}

/**
 * @brief Single-quote a string for safe embedding in a shell command.
 * @param in Source string.
 * @param out Destination buffer.
 * @param cap Destination capacity in bytes.
 */
void oa_shell_quote(const char *in, char *out, size_t cap)
{
    size_t o = 0;

    if (o + 1 < cap)
        out[o++] = '\'';
    for (size_t i = 0; in[i] && o + 5 < cap; i++) {
        if (in[i] == '\'') {
            memcpy(out + o, "'\\''", 4);
            o += 4;
        } else {
            out[o++] = in[i];
        }
    }
    if (o + 1 < cap)
        out[o++] = '\'';
    out[o] = '\0';
}

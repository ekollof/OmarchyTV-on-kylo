/* Small shared utilities: config accessors, monotonic time,
 * and in-place string trimming. Extracted from duplicated
 * module-local copies (cfg_int in audio_source/network/
 * bluetooth, timespec math and trim loops in several files). */
#ifndef OPENAURORA_OA_UTIL_H
#define OPENAURORA_OA_UTIL_H

#include <stddef.h>
#include <stdint.h>

#include "openaurora/module.h"

/**
 * @brief Read an integer config value (strict parse).
 * @param api Host API (config_get may return NULL).
 * @param key Config key.
 * @param def Default when missing, empty, malformed, or out of range.
 * @return Parsed value or def.
 */
int oa_config_int(const oa_host_api *api, const char *key, int def);

/**
 * @brief Monotonic clock readings.
 * @return Nanoseconds / milliseconds since an arbitrary epoch.
 */
uint64_t oa_mono_ns(void);
uint64_t oa_mono_ms(void);

/**
 * @brief Sleep until a monotonic deadline.
 * @param deadline_ns Absolute CLOCK_MONOTONIC deadline in ns.
 */
void oa_sleep_until_ns(uint64_t deadline_ns);

/**
 * @brief Trim leading/trailing whitespace in place.
 * @param s Mutable NUL-terminated string.
 * @return s, shifted to the string start and NUL-terminated.
 */
char *oa_str_trim(char *s);

/**
 * @brief Single-quote a string for safe embedding in a shell command.
 * @param in Source string.
 * @param out Destination buffer.
 * @param cap Destination capacity in bytes.
 */
void oa_shell_quote(const char *in, char *out, size_t cap);

#endif

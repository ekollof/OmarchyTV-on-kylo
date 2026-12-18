/* Whole-file read helper shared by loaders that previously
 * hand-rolled the fseek/ftell/malloc/fread idiom. */
#ifndef OPENAURORA_OA_FILE_H
#define OPENAURORA_OA_FILE_H

#include <stddef.h>

/**
 * @brief Read an entire file into memory.
 * @param path File path.
 * @param len_out Receives byte length (may be NULL).
 * @param cap Maximum accepted size; 0 means unlimited.
 * @return Malloc'd buffer with an extra NUL appended (not counted
 *         in *len_out), or NULL on failure with errno set
 *         (ENOENT from open, EFBIG when over cap, EIO on
 *         seek/read error, ENOMEM on allocation failure).
 */
unsigned char *oa_file_read_all(const char *path, size_t *len_out, size_t cap);

#endif

#define _POSIX_C_SOURCE 200809L
#include "openaurora/oa_file.h"

#include <errno.h>
#include <stdio.h>
#include <stdlib.h>

/**
 * @brief Read an entire file into memory (see header).
 * @param path File path.
 * @param len_out Receives byte length (may be NULL).
 * @param cap Maximum accepted size; 0 means unlimited.
 * @return Malloc'd NUL-terminated buffer, or NULL (errno set).
 */
unsigned char *oa_file_read_all(const char *path, size_t *len_out, size_t cap)
{
    FILE *f = fopen(path, "rb");
    if (!f)
        return NULL;
    if (fseek(f, 0, SEEK_END) != 0) {
        fclose(f);
        errno = EIO;
        return NULL;
    }
    long size = ftell(f);
    if (size < 0) {
        fclose(f);
        errno = EIO;
        return NULL;
    }
    if (cap && (unsigned long)size > cap) {
        fclose(f);
        errno = EFBIG;
        return NULL;
    }
    if (fseek(f, 0, SEEK_SET) != 0) {
        fclose(f);
        errno = EIO;
        return NULL;
    }
    unsigned char *buf = malloc((size_t)size + 1);
    if (!buf) {
        fclose(f);
        errno = ENOMEM;
        return NULL;
    }
    if (size > 0 && fread(buf, 1, (size_t)size, f) != (size_t)size) {
        free(buf);
        fclose(f);
        errno = EIO;
        return NULL;
    }
    fclose(f);
    buf[size] = '\0';
    if (len_out)
        *len_out = (size_t)size;
    return buf;
}

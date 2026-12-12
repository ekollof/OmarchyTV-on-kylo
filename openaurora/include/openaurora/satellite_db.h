#ifndef OPENAURORA_SATELLITE_DB_H
#define OPENAURORA_SATELLITE_DB_H

#include <stddef.h>

#include "openaurora/satellite_info.h"

#ifdef __cplusplus
extern "C" {
#endif

/*
 * Read-only settingsDB SatTable adapter.
 *
 * Vendor chain: SatelliteConfiguration::readSatelliteTableFrom-
 * NVRAM -> NvramStorage::readSatelliteTableFromNVRAM @0xf5c834.
 * The table name is db_tables[26] at byte +104 ("SatTable",
 * NvramStorage ctor @0xf563d8). Rows map through
 * satellite_info_struct @0xf52970 (4 int32 columns at
 * +0x04..+0x10, one 80-byte text column) into a template
 * NovoSatelliteInfo default-constructed (-1, empty, 0, -1, -1)
 * and copied at the 0x6c stride. Unlike the LNB reader, the
 * satellite reader skips the query when the table did not exist
 * before its (mutating) sync. This companion is read-only: it
 * never syncs/creates, so a missing table/column is an error.
 * The name blob is zero-padded/truncated to 80 bytes here; the
 * vendor reuses one text buffer across rows (identical result
 * for the well-formed 80-byte blobs in the saved DB).
 */
struct oa_satellite_list {
    oa_satellite_info *rows;
    size_t count;
    size_t capacity;
};

/* The caller passes a zero-initialized or previously returned
 * list; existing rows are released first. On error the partial
 * list is freed and zeroed. Returns 0 or a negative errno. */
int oa_satellite_db_read_all(const char *path, struct oa_satellite_list *out,
                             char *error, size_t error_size);
void oa_satellite_db_free(struct oa_satellite_list *list);

#ifdef __cplusplus
}
#endif

#endif /* OPENAURORA_SATELLITE_DB_H */

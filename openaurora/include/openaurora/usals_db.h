#ifndef OPENAURORA_USALS_DB_H
#define OPENAURORA_USALS_DB_H

#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

/*
 * NovoUSALSInfo + USALS int-table persistence.
 *
 * NovoUSALSInfo(int lon10, int lat10) @0x109e5a8 stores the
 * pair at +0/+4 (USALSConfiguration ctor initializes (0,0);
 * SatelliteTunerController::setNovoUSALSConfiguration
 * @0xfea570 copies them to controller+0x10/+0x14, the
 * calculateUsalsAngle inputs). Storage is two single-column
 * int tables in db_tables[28]/[29] (+0x70/+0x74):
 * USALSLongitude / USALSLatitude, each `value INTEGER`
 * (SQLiteDB::writeIntTable @0xbd2918 creates them with
 * "create table if not exists %s(value INTEGER);" and
 * inserts one row; readIntTable @0xbd3394 SELECT * ...
 * ORDER BY ROWID). The NVRAM read @0xf5ab60 succeeds only
 * when BOTH tables exist with exactly one row each;
 * otherwise the output info is left untouched. The write
 * @0xf5c4ac clears both tables and writes one row each.
 */
typedef struct {
    int32_t longitude10;
    int32_t latitude10;
} oa_usals_info;

#define OA_USALS_DEFAULT_LON10 0
#define OA_USALS_DEFAULT_LAT10 0

/* Returns 1 loaded (*out set), 0 absent/malformed (*out
 * untouched), or a negative errno on open/prepare failure. */
int oa_usals_db_read(const char *path, oa_usals_info *out, char *error,
                     size_t error_size);

/* Creates tables when missing, replaces both single rows in
 * one transaction. Returns 0 or a negative errno (prior
 * contents intact on failure). */
int oa_usals_db_write(const char *path, const oa_usals_info *info,
                      char *error, size_t error_size);

#ifdef __cplusplus
}
#endif

#endif /* OPENAURORA_USALS_DB_H */

/* NovoTransponderInfo model (20-byte element).
 * Recovered from the ctor @0xfe8f10, TransponderConfiguration::
 * getTransponderWithId @0xfeaa60 (0x14 stride, miss error 4)
 * and the helper asm @0xfe4398 (word +8 passed as frequency
 * to getBand). Word layout: +0 id, +4 satellite id, +8
 * frequency, +0xc polarisation, +0x10 symbol rate (field
 * names for +0/+4 from the ctor argument order; frequency
 * position is asm-verified). The DB record mapping
 * (transponder_info_struct @0xf555b0) is a separate record
 * layout and is not modeled here. */
#ifndef OPENAURORA_TRANSPONDER_INFO_H
#define OPENAURORA_TRANSPONDER_INFO_H

#include <stddef.h>
#include <stdint.h>
#include <sys/types.h>

typedef struct {
    uint32_t w[5];
} oa_transponder_info;

#define OA_TX_OFF_ID 0x00u
#define OA_TX_OFF_SATELLITE_ID 0x04u
#define OA_TX_OFF_FREQUENCY 0x08u
#define OA_TX_OFF_POLARISATION 0x0cu
#define OA_TX_OFF_SYMBOL_RATE 0x10u

#define OA_TX_ERR_OK 0
#define OA_TX_ERR_NOT_FOUND 4

/* Default template as constructed at @0xfe4398:
 * (-1, -1, 0, 0, 0). */
void oa_transponder_apply_defaults(oa_transponder_info *out);

ssize_t oa_transponder_find_index(const oa_transponder_info *rows,
                                  size_t count, int32_t id);

/* getTransponderWithId semantics: 0 on hit (copy), 4 on miss
 * (output untouched). */
int oa_transponder_get_with_id(const oa_transponder_info *rows,
                               size_t count, int32_t id,
                               oa_transponder_info *out);

/* transponderAlreadyExists @0xfea8c4: matches when words
 * +4..+0x10 (satellite, frequency, polarisation, symbol
 * rate) all equal the probe's; first match -> *out_id = its
 * id word, return 1; else 0 with *out_id untouched. */
#define OA_TX_ERR_FULL 1
int oa_transponder_already_exists(const oa_transponder_info *rows,
                                  size_t count,
                                  const oa_transponder_info *probe,
                                  int32_t *out_id);

/* getOADTransponderWithSatelliteId @0xfeab7c: first row whose
 * satellite word (+4) matches is copied to *out and its index
 * returned; miss returns -1 with *out untouched. */
ssize_t oa_transponder_oad_get_with_satellite_id(
    const oa_transponder_info *rows, size_t count, int32_t satellite_id,
    oa_transponder_info *out);

/* getTranspondersWithSatelliteId @0xfeb03c: clears the output
 * pointer vector, then collects rows whose satellite word
 * (+4) matches, in row order, error word always 0. Our collect
 * returns the total match count and fills up to cap indexes. */
size_t oa_transponder_count_with_satellite_id(
    const oa_transponder_info *rows, size_t count, int32_t satellite_id);
size_t oa_transponder_collect_with_satellite_id(
    const oa_transponder_info *rows, size_t count, int32_t satellite_id,
    size_t *indexes, size_t cap);

/* DB column order (transponder_info_struct @0xf555b0 record
 * mapping): m_frequency, m_id, m_polarisation,
 * m_satellite_id, m_symbol_rate. The read loop @0xf5b3e0
 * converts record fields into info words (id->+0, sat->+4,
 * freq->+8, pol->+0xc, sym->+0x10). */
#define OA_TX_COLUMNS 5
const char *oa_transponder_column_name(int index);
int oa_transponder_column_info_offset(int index); /* -1 when invalid */

#endif /* OPENAURORA_TRANSPONDER_INFO_H */

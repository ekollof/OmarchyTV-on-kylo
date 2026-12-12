/* NovoSatelliteInfo defaults/columns/at-index (satellite_info_struct
 * @0xf52970, ctor @0xfe692c, getSatelliteAtIndex @0xfe9240). */
#include <assert.h>
#include <stdio.h>
#include <string.h>

#include "openaurora/satellite_info.h"

int main(void)
{
    oa_satellite_info sat, out;
    oa_satellite_info rows[2];

    oa_satellite_apply_defaults(&sat);
    assert(oa_satellite_word(&sat, 0x04) == 0xffffffffu); /* id */
    assert(oa_satellite_word(&sat, 0x08) == 0xffffffffu); /* oad */
    assert(oa_satellite_word(&sat, 0x0c) == 0);           /* orbital */
    assert(oa_satellite_word(&sat, 0x10) == 0xffffffffu); /* reference */
    assert(sat.name[0] == '\0');
    oa_satellite_apply_defaults(NULL);
    assert(oa_satellite_word(NULL, 0x04) == 0);
    assert(oa_satellite_word(&sat, 0x03) == 0);
    assert(oa_satellite_word(&sat, 0x6c) == 0);

    assert(oa_satellite_column_offset(0) == 0x04);
    assert(oa_satellite_column_offset(3) == 0x10);
    assert(oa_satellite_column_offset(4) == -1);
    assert(!strcmp(oa_satellite_column_name(0), "m_id"));
    assert(!strcmp(oa_satellite_column_name(1), "m_oad_transponder_id"));
    assert(!strcmp(oa_satellite_column_name(2), "m_orbital_position"));
    assert(!strcmp(oa_satellite_column_name(3),
                   "m_reference_transponder_id"));
    assert(!strcmp(OA_SAT_NAME_COLUMN, "m_name_serialized"));

    oa_satellite_apply_defaults(&rows[0]);
    rows[0].w[1] = 26;
    rows[0].w[3] = 192;
    oa_satellite_apply_defaults(&rows[1]);
    rows[1].w[1] = 19;
    rows[1].w[3] = 282;

    assert(oa_satellite_get_at_index(rows, 2, 1, &out) == OA_SAT_ERR_OK);
    assert(oa_satellite_word(&out, 0x04) == 19);
    memset(&out, 0xa5, sizeof out);
    assert(oa_satellite_get_at_index(rows, 2, 2, &out) ==
           OA_SAT_ERR_BAD_INDEX);
    assert(oa_satellite_get_at_index(rows, 2, -1, &out) ==
           OA_SAT_ERR_BAD_INDEX);
    assert(oa_satellite_get_at_index(NULL, 2, 0, &out) ==
           OA_SAT_ERR_BAD_INDEX);
    assert(out.w[0] == 0xa5a5a5a5u);

    assert(oa_satellite_id_at(rows, 2, 0) == 26);
    assert(oa_satellite_id_at(rows, 2, 1) == 19);
    assert(oa_satellite_id_at(rows, 2, 2) == -1);
    assert(oa_satellite_id_at(NULL, 2, 0) == -1);

    puts("ok satellite info: defaults, columns, at-index/id-at");
    return 0;
}

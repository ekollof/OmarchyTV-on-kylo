/* NovoSatelliteLnbConfiguration defaults + diseqc/unicable setters. */
#include <assert.h>
#include <stdio.h>
#include <string.h>

#include "openaurora/satellite_lnb_config.h"

int main(void)
{
    oa_satellite_lnb_config_list list = { 0 };
    oa_satellite_lnb_config one;
    int i;

    oa_satellite_lnb_config_apply_defaults(&one);
    for (i = 0; i < 11; i++)
        assert(one.w[i] == (i == 9 ? 1u : 0u));
    oa_satellite_lnb_config_apply_defaults(NULL);

    /* Diseqc setter: defaults + satellite/switch/version words. */
    assert(oa_satellite_lnb_config_add_diseqc(&list, 26, 3, 1) == 1);
    assert(list.count == 1);
    assert(list.rows[0].w[0] == 26 && list.rows[0].w[1] == 3 &&
           list.rows[0].w[2] == 1 && list.rows[0].w[9] == 1);
    assert(oa_satellite_lnb_config_add_diseqc(NULL, 26, 3, 1) == 0);

    /* Unicable setter: args land in words 0,3..7,10; w8=4, w9=0. */
    assert(oa_satellite_lnb_config_add_unicable(&list, 2, 192, 11, 22, 33,
                                                44, 55) == 1);
    assert(list.count == 2);
    assert(list.rows[1].w[0] == 192 && list.rows[1].w[3] == 11 &&
           list.rows[1].w[4] == 22 && list.rows[1].w[5] == 33 &&
           list.rows[1].w[6] == 44 && list.rows[1].w[7] == 55 &&
           list.rows[1].w[8] == 4 && list.rows[1].w[9] == 0 &&
           list.rows[1].w[10] == 2);
    assert(oa_satellite_lnb_config_add_unicable(NULL, 2, 0, 0, 0, 0, 0,
                                                0) == 0);

    oa_satellite_lnb_config_clear(&list);
    assert(list.count == 0);
    oa_satellite_lnb_config_clear(NULL);
    oa_satellite_lnb_config_list_free(&list);
    assert(!list.rows && list.count == 0);
    oa_satellite_lnb_config_list_free(NULL);

    puts("ok satellite lnb config: defaults, diseqc/unicable setters");
    return 0;
}

/* ARM probe: our common/network_bwl.c client over vendor libnpc against the
 * real ARM oa-nambroker BWL listener (--bwl-test). Test scaffolding only. */
#include <stdint.h>
#include <stdio.h>
#include <string.h>
#include "openaurora/network_bwl.h"

int main(void)
{
    oa_network_bwl *bwl = oa_network_bwl_create();
    if (!bwl) {
        puts("create failed");
        return 1;
    }
    int handle = -1, up = 0, link = 0, auth = 0;
    int rc = oa_network_bwl_init(bwl, &handle);
    printf("init rc=%d handle=%d\n", rc, handle);
    printf("up rc=%d\n", oa_network_bwl_up(bwl));
    printf("scan rc=%d\n", oa_network_bwl_scan(bwl));
    unsigned num = 0;
    rc = oa_network_bwl_get_ap_num(bwl, &num);
    printf("num rc=%d count=%u\n", rc, num);
    unsigned char raw[16 * OA_NETWORK_BWL_RECORD_SIZE];
    memset(raw, 0, sizeof raw);
    rc = oa_network_bwl_get_scan_results(bwl, raw,
                                         (size_t)num * OA_NETWORK_BWL_RECORD_SIZE);
    char ssid[40] = "";
    memcpy(ssid, raw + 121, 32);
    printf("results rc=%d ssid=%s\n", rc, ssid);
    rc = oa_network_bwl_is_up(bwl, &up);
    printf("is_up rc=%d up=%d\n", rc, up);
    rc = oa_network_bwl_get_link_status(bwl, &link);
    printf("link rc=%d status=%d\n", rc, link);
    int present = 0;
    char name[32] = "";
    rc = oa_network_bwl_is_present(bwl, &present, name, sizeof name);
    printf("present rc=%d present=%d name=%s\n", rc, present, name);
    unsigned char cred[OA_NETWORK_BWL_CRED_SIZE];
    memset(cred, 0x5a, sizeof cred);
    rc = oa_network_bwl_connect(bwl, cred);
    printf("connect rc=%d\n", rc);
    unsigned char c1[OA_NETWORK_BWL_CRED_SIZE], c2[64];
    rc = oa_network_bwl_get_credential(bwl, c1, sizeof c1, c2, sizeof c2,
                                       &num, &up);
    printf("cred rc=%d l1=%u l2=%d first=%02x\n", rc, num, up, c1[0]);
    rc = oa_network_bwl_get_sup_auth_status(bwl, &auth);
    printf("auth rc=%d status=%d\n", rc, auth);
    printf("disconnect rc=%d\n", oa_network_bwl_disconnect(bwl));
    oa_network_bwl_destroy(bwl);
    puts("done");
    return 0;
}

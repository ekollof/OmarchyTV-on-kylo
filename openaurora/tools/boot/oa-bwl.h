/* oa-bwl — userspace backend for the PRIVSERVER BWL NAM service.
 *
 * Replaces the WiFi control side of vendor com.nvt.privserver for the
 * commands our network module uses (common/network_bwl.c). Real mode drives
 * the existing kernel wireless interface through standard Linux wireless
 * extensions/sysfs without touching the vendor WiFi driver or its
 * association state; test mode is explicit scaffolding for the offline
 * broker wire test. */
#ifndef OPENAURORA_OA_BWL_H
#define OPENAURORA_OA_BWL_H

#include <stddef.h>
#include <stdint.h>

struct oa_bwl;

struct oa_bwl *oa_bwl_create(const char *iface, int test_mode);
void oa_bwl_destroy(struct oa_bwl *bwl);

int oa_bwl_init(struct oa_bwl *bwl, int *handle_out);
int oa_bwl_up(struct oa_bwl *bwl);
int oa_bwl_down(struct oa_bwl *bwl);
int oa_bwl_is_up(struct oa_bwl *bwl, int *up_out);
int oa_bwl_link_status(struct oa_bwl *bwl, int *status_out);
int oa_bwl_scan(struct oa_bwl *bwl);
unsigned oa_bwl_scan_num(struct oa_bwl *bwl);
int oa_bwl_scan_results(struct oa_bwl *bwl, void *buf, size_t len);
int oa_bwl_connect(struct oa_bwl *bwl, const void *cred, size_t len);
int oa_bwl_disconnect(struct oa_bwl *bwl);
int oa_bwl_is_present(struct oa_bwl *bwl, int *present, char *name,
                      size_t name_len);
int oa_bwl_connected_info(struct oa_bwl *bwl, void *buf, size_t len,
                          uint32_t *out_len);
int oa_bwl_credential(struct oa_bwl *bwl, void *buf1, size_t cap1, void *buf2,
                      size_t cap2, uint32_t *len1, uint32_t *len2);
int oa_bwl_sup_auth_status(struct oa_bwl *bwl, int *status_out);
int oa_bwl_wps_init(struct oa_bwl *bwl);
int oa_bwl_wps_start(struct oa_bwl *bwl, int type, const char *pin,
                     uint32_t *pin_out);
int oa_bwl_wps_abort(struct oa_bwl *bwl);
int oa_bwl_wps_connect_pb(struct oa_bwl *bwl, const char *a, char *out,
                          size_t out_len);
int oa_bwl_wps_connect_pin(struct oa_bwl *bwl, const char *a, const char *b,
                           int c, char *out, size_t out_len);
int oa_bwl_set_ap(struct oa_bwl *bwl, const void *blob1, uint32_t len1,
                  const void *blob2, uint32_t len2);

#endif

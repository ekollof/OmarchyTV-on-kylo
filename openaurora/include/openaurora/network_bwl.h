#ifndef OPENAURORA_NETWORK_BWL_H
#define OPENAURORA_NETWORK_BWL_H

#include <stddef.h>

#ifdef __cplusplus
extern "C" {
#endif

/*
 * PLAT_PRIVCTRL_BWL NPC client operations, recovered from
 * CNPCPrivCtrlClient in aurora.elf @0x8b32f8..0x8b75f8 on top of
 * libnpc.so NPCClientInterface::transact (NPCParam serialization:
 * raw concatenated CString (NUL-terminated) / Int32 / blob writes).
 * The client is constructed as NPCClientInterface("COM.NVT.PRIVSERVER",
 * 0) (vendor _getClient registry creation @0x8b3490). Symbols are
 * resolved with dlsym so host builds without libnpc still link;
 * resolution failure makes every op return -ENODEV.
 *
 * Ops (cmd id, request, reply):
 *  Init    0x15 "BrcmInit"        CString -> CString,Int32,Int32(handle)
 *  Up      0x16 "BwlUp"           CString -> CString,Int32
 *  Scan    0x1c "BwlScan" + ""    2xCString -> CString,Int32
 *  GetNum  0x1d "BwlGetApNum"     CString -> Int32,Int32(count)
 *  GetRes  0x1e "BwlGetScanResults" CString -> Int32,Int32,raw records
 *  IsUp    0x20 "BwlIsUp"         CString -> Int32,Int32(up)
 *  Down    0x21 "BwlDown"         CString -> Int32
 *  Connect 0x2d (binary)          Int32(132),Int32(6),blob132,blob6
 *                                 -> Int32
 * Scan reply records are 196-byte daemon records (word0 = RSSI int32;
 * SSID at byte 121, MAC at byte 160 — see analysis record).
 * All ops return 0 on vendor status 0 (first Int32 where present is
 * the status in Init-style replies; see per-op notes in the .c file),
 * a negative errno otherwise.
 */
typedef struct oa_network_bwl oa_network_bwl;

#define OA_NETWORK_BWL_RECORD_SIZE 196u
#define OA_NETWORK_BWL_CRED_SIZE 132u

/* Resolve libnpc symbols and construct+validate the client.
 * NULL when libnpc or the client is unavailable. */
oa_network_bwl *oa_network_bwl_create(void);
void oa_network_bwl_destroy(oa_network_bwl *bwl);

/* Daemon handle from Init (needed by Up/Scan/etc. in vendor flow:
 * the handle is stored in the ICE device ctx at +0x20). */
int oa_network_bwl_init(oa_network_bwl *bwl, int *handle_out);
int oa_network_bwl_up(oa_network_bwl *bwl);
int oa_network_bwl_down(oa_network_bwl *bwl);
int oa_network_bwl_is_up(oa_network_bwl *bwl, int *up_out);
int oa_network_bwl_scan(oa_network_bwl *bwl);
int oa_network_bwl_get_ap_num(oa_network_bwl *bwl, unsigned *num_out);
/* buf must hold num*OA_NETWORK_BWL_RECORD_SIZE bytes (query num first). */
int oa_network_bwl_get_scan_results(oa_network_bwl *bwl, void *buf,
                                    size_t len);
/* cred132 is the vendor BWL credential record (132 bytes). */
int oa_network_bwl_connect(oa_network_bwl *bwl, const void *cred132);

/* Remaining ops (cmd ids recovered per function):
 *  GetLinkStatus 0x22 "BwlGetLinkStatus" CString -> Int32,Int32(status)
 *  GetConnectedInfo 0x2b (empty) -> Int32,Int32(len),raw[len]
 *  GetCredential 0x2a (empty) -> Int32,Int32(len1),Int32(len2),raw,raw
 *  GetSupAuthStatus 0x23 "BwlGetSupAuthStatus" -> Int32,Int32(status)
 *  DisconnectAp 0x1f "BwlDisconnect" CString -> Int32
 *  IsPresent 0x27 Int32(nameCap) -> Int32,Int32(present),CString(name)
 *  WpsStart 0x2f Int32(handle),Int32(type),CString(pin|"")
 *             -> Int32,Int32(pinOut)
 *  WpsConnectByPb 0x25 CString(name),CString(a),Int32(c) -> Int32,CString
 *  WpsConnectByPin 0x26 CString(name),CString(a),CString(b),Int32,Int32
 *             -> Int32,CString
 *  SetAp 0x2e Int32(len1),Int32(len2),blob1,blob2 -> Int32 */
int oa_network_bwl_get_link_status(oa_network_bwl *bwl, int *status_out);
int oa_network_bwl_get_connected_info(oa_network_bwl *bwl, void *buf,
                                      size_t len, uint32_t *out_len);
int oa_network_bwl_get_credential(oa_network_bwl *bwl, void *buf1,
                                  size_t cap1, void *buf2, size_t cap2,
                                  uint32_t *len1_out, uint32_t *len2_out);
int oa_network_bwl_get_sup_auth_status(oa_network_bwl *bwl, int *status_out);
int oa_network_bwl_disconnect(oa_network_bwl *bwl);
int oa_network_bwl_is_present(oa_network_bwl *bwl, int *present_out,
                              char *name, size_t name_len);
int oa_network_bwl_wps_start(oa_network_bwl *bwl, int type,
                             const char *pin, uint32_t *pin_out);
/* WPS connect ops reply Int32(status) + CString copied (truncated)
 * into out/out_len (vendor memcpy(reply, out_len)). */
int oa_network_bwl_wps_connect_pb(oa_network_bwl *bwl, const char *a,
                                  char *out, size_t out_len);
int oa_network_bwl_wps_connect_pin(oa_network_bwl *bwl, const char *a,
                                   const char *b, int c, char *out,
                                   size_t out_len);
int oa_network_bwl_set_ap(oa_network_bwl *bwl, const void *blob1,
                          uint32_t len1, const void *blob2, uint32_t len2);
/* WpsInit 0x2c (empty request) -> Int32. Vendor BRCM flow calls this
 * before the WPS connect ops (ICE_WiFi_BRCM_StartWPS). */
int oa_network_bwl_wps_init(oa_network_bwl *bwl);

/* WpsAbort 0x24 "BwlWpsAbort" CString -> Int32 (session abort). */
int oa_network_bwl_wps_abort(oa_network_bwl *bwl);

/* Event server (daemon-initiated callbacks on "COM.NVT.PRIVSERVER.CB",
 * vendor CNPCPrivCtrlCBServer::onTransact @0x8b30f0):
 *  cmd 1: Int32, CString      -> cb(1, a, 0, s)   (MTK P2P state)
 *  cmd 2: CString, Int32      -> cb(2, a, 0, s)   (BCM P2P send)
 *  cmd 3: Int32, Int32        -> cb(3, a, b, NULL) (WiFi state change)
 *  cmd 4: Int32, Int32, CString -> cb(4, a, b, s) (WPS event)
 * Handled cmds ack-write Int32(flag) to the reply param, like the
 * vendor. Unknown cmds are ignored (no ack write). */
typedef void (*oa_network_bwl_event_fn)(void *ud, uint32_t cmd, int32_t a,
                                        int32_t b, const char *s);
typedef struct oa_network_bwl_server oa_network_bwl_server;

/* Construct the server (vendor: NPCServerInterface("COM.NVT.PRIVSERVER.CB", 5)
 * with onTransact slot replaced). NULL when libnpc is unavailable. */
oa_network_bwl_server *oa_network_bwl_server_create(
    oa_network_bwl_event_fn fn, void *ud);
void oa_network_bwl_server_destroy(oa_network_bwl_server *srv);

/* Test/diagnostic accessor: the NPCServerInterface subobject whose
 * first word is the (possibly shimmed) vtable pointer. */
void *oa_network_bwl_server_obj(oa_network_bwl_server *srv);

#ifdef __cplusplus
}
#endif

#endif

/* oa-viuctl - inspect/control the oa-viu kernel module (/dev/oa-viu).
 *
 * Commands:
 *   info                       resolved kernel entry points
 *   conn                       dump ndp_SRC_ConnectInfo (0x74 bytes)
 *   setconn <off> <hex-u32>    write one little-endian word (off % 4 == 0)
 *   desc <dev>                 dump kernel g_v4l2_drm desc for dev 0/1
 *   change <path> <source>     call NDP_ExtSrc_ChangeInput(path, source)
 *   call <fn> <a0> <a1>        direct-call table (see oa_viu_uapi.h)
 *   drmdp <file>               send raw 420-byte desc via card0 0xc1a46451
 */
#include <errno.h>
#include <fcntl.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/ioctl.h>
#include <unistd.h>

#include "openaurora/oa_viu_uapi.h"

static int open_viu(void)
{
    int fd = open("/dev/oa-viu", O_RDWR | O_CLOEXEC);
    if (fd < 0)
        fprintf(stderr, "oa-viuctl: open /dev/oa-viu: %s\n", strerror(errno));
    return fd;
}

int main(int argc, char **argv)
{
    if (argc < 2) {
        fprintf(stderr, "usage: oa-viuctl info|conn|setconn <off> <hex>|desc <dev>|change <path> <source>\n");
        return 2;
    }
    int fd = open_viu();
    if (fd < 0)
        return 1;
    int rc = 0;
    if (!strcmp(argv[1], "info")) {
        struct oa_viu_info info;
        memset(&info, 0, sizeof info);
        if (ioctl(fd, OA_VIU_IOC_INFO, &info) < 0) {
            perror("OA_VIU_IOC_INFO");
            rc = 1;
        } else {
            printf("magic=%08x version=%u change=%08x conn=%08x desc=%08x setdp=%08x conn_info=%08x\n",
                   info.magic, info.version, info.change_input_addr,
                   info.get_connect_addr, info.get_dp_desc_addr,
                   info.set_dp_source_addr, info.connect_info_addr);
        }
    } else if (!strcmp(argv[1], "conn")) {
        struct oa_viu_conn conn;
        memset(&conn, 0, sizeof conn);
        if (ioctl(fd, OA_VIU_IOC_GET_CONN, &conn) < 0) {
            perror("OA_VIU_IOC_GET_CONN");
            rc = 1;
        } else {
            const unsigned char *b = conn.data;
            for (unsigned i = 0; i < sizeof conn.data; i += 4) {
                uint32_t w;
                memcpy(&w, b + i, 4);
                printf("+%02x: %08x%s", i, w, (i % 16 == 12) ? "\n" : "  ");
            }
        }
    } else if (!strcmp(argv[1], "drmdp") && argc == 3) {
        unsigned char desc[0x1a4];
        FILE *f = fopen(argv[2], "rb");
        int dfd;
        if (!f) {
            perror("drmdp open desc");
            rc = 1;
        } else if (fread(desc, 1, sizeof desc, f) != sizeof desc) {
            fprintf(stderr, "drmdp: short desc file\n");
            fclose(f);
            rc = 1;
        } else {
            fclose(f);
            dfd = open("/dev/dri/card0", O_RDWR | O_CLOEXEC);
            if (dfd < 0) {
                perror("drmdp open card0");
                rc = 1;
            } else {
                int r = ioctl(dfd, 0xc1a46451UL, desc);
                int e = errno;
                close(dfd);
                if (r < 0) {
                    fprintf(stderr, "drmdp ioctl: %s\n", strerror(e));
                    rc = 1;
                } else {
                    printf("drmdp ok code=%u plane=%u\n",
                           (unsigned)(desc[0] | desc[1] << 8 | desc[2] << 16 |
                                      desc[3] << 24),
                           (unsigned)(desc[4] | desc[5] << 8 | desc[6] << 16 |
                                      desc[7] << 24));
                }
            }
        }
    } else if (!strcmp(argv[1], "setconn") && argc == 4) {
        struct oa_viu_conn conn;
        unsigned long off = strtoul(argv[2], NULL, 0);
        uint32_t val = (uint32_t)strtoul(argv[3], NULL, 16);
        if (off % 4 || off + 4 > sizeof conn.data) {
            fprintf(stderr, "setconn: bad offset\n");
            rc = 2;
        } else if (ioctl(fd, OA_VIU_IOC_GET_CONN, &conn) < 0) {
            perror("OA_VIU_IOC_GET_CONN");
            rc = 1;
        } else {
            memcpy(conn.data + off, &val, 4);
            if (ioctl(fd, OA_VIU_IOC_SET_CONN, &conn) < 0) {
                perror("OA_VIU_IOC_SET_CONN");
                rc = 1;
            } else {
                printf("conn+0x%lx = %08x\n", off, val);
            }
        }
    } else if (!strcmp(argv[1], "desc") && argc == 3) {
        struct oa_viu_desc d;
        memset(&d, 0, sizeof d);
        d.dev = (uint32_t)strtoul(argv[2], NULL, 0);
        if (ioctl(fd, OA_VIU_IOC_GET_DESC, &d) < 0) {
            perror("OA_VIU_IOC_GET_DESC");
            rc = 1;
        } else {
            const uint32_t *w = (const uint32_t *)(const void *)d.desc;
            for (unsigned i = 0; i < 0x69; i++)
                printf("w%02x=%08x\n", i, w[i]);
            printf("physY=%08x devctx=%08x w67=%08x tail=%08x\n",
                   w[0x1c], w[0x66], w[0x67], w[0x68]);
        }
    } else if (!strcmp(argv[1], "call") && (argc == 5 || argc == 7)) {
        struct oa_viu_call call;
        memset(&call, 0, sizeof call);
        call.fn = (int)strtol(argv[2], NULL, 0);
        call.a0 = (int)strtol(argv[3], NULL, 0);
        call.a1 = (int)strtol(argv[4], NULL, 0);
        if (argc == 7) {
            call.a2 = (int)strtol(argv[5], NULL, 0);
            call.a3 = (int)strtol(argv[6], NULL, 0);
        }
        if (ioctl(fd, OA_VIU_IOC_CALL, &call) < 0) {
            perror("OA_VIU_IOC_CALL");
            rc = 1;
        } else {
            printf("call fn=%d a0=%d a1=%d rc=%d\n",
                   call.fn, call.a0, call.a1, call.rc);
        }
    } else if (!strcmp(argv[1], "change") && argc == 4) {
        struct oa_viu_change ch;
        memset(&ch, 0, sizeof ch);
        ch.path = (int)strtol(argv[2], NULL, 0);
        ch.source = (int)strtol(argv[3], NULL, 0);
        if (ioctl(fd, OA_VIU_IOC_CHANGE_INPUT, &ch) < 0) {
            perror("OA_VIU_IOC_CHANGE_INPUT");
            rc = 1;
        } else {
            printf("change path=%d source=%d rc=%d\n", ch.path, ch.source, ch.rc);
        }
    } else {
        fprintf(stderr, "oa-viuctl: bad command\n");
        rc = 2;
    }
    close(fd);
    return rc;
}

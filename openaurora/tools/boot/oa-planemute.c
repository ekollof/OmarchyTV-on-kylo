/* oa-planemute: mute/unmute DRM plane 55 via the vendor mute ioctl
 * (Hal_Video_Drm_Set_Mute wire format: 0xc00c6455 {plane, enable, on}).
 * Used by takeover-full.sh at startup to cover the panel (black)
 * while the replacement stack loads, instead of leaving the last
 * HDMI source scanning on the video plane. mod_source unhides the
 * plane on HDMI signal lock. Usage: oa-planemute <0|1> */
#include <errno.h>
#include <fcntl.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/ioctl.h>
#include <unistd.h>

int main(int argc, char **argv)
{
    if (argc != 2 || (argv[1][0] != '0' && argv[1][0] != '1') ||
        argv[1][1] != '\0') {
        fprintf(stderr, "usage: %s <0|1>\n", argv[0]);
        return 2;
    }
    int on = argv[1][0] == '1';
    int fd = open("/dev/dri/card0", O_RDWR);
    if (fd < 0) {
        fprintf(stderr, "oa-planemute: open card0: %s\n", strerror(errno));
        return 1;
    }
    uint32_t req[3] = { 55, 1, on ? 1u : 0u };
    int rc = ioctl(fd, 0xc00c6455UL, req);
    printf("oa-planemute: plane55 %s rc=%d errno=%d\n",
           on ? "muted" : "unmuted", rc, errno);
    close(fd);
    return rc == 0 ? 0 : 1;
}

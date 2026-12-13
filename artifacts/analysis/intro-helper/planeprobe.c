/* planeprobe: scan plane ids against vendor ioctl 0xc03064b7. */
#define _GNU_SOURCE
#include <errno.h>
#include <fcntl.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>
#include <sys/ioctl.h>
#include <unistd.h>

int main(void)
{
    int fd = open("/dev/dri/card0", O_RDWR);
    if (fd < 0) {
        fprintf(stderr, "open card0: %s\n", strerror(errno));
        return 1;
    }
    printf("fd=%d\n", fd);
    for (uint32_t id = 0; id <= 100; id++) {
        uint32_t s[12] = { id, 0x1a, 0x3f, 0, 0, 0, 3840, 2160, 0, 0,
                           1080u << 16, 1920u << 16 };
        errno = 0;
        int rc = ioctl(fd, 0xc03064b7, s);
        int e = errno;
        if (rc == 0 || id == 0x37)
            printf("id=%u rc=%d errno=%d\n", id, rc, e);
    }
    printf("scan done\n");
    return 0;
}

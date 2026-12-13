#define _GNU_SOURCE
#include <errno.h>
#include <fcntl.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>
#include <sys/ioctl.h>
#include <unistd.h>
#include "/tmp/opencode/cap420.h"
int main(void)
{
    int fd = open("/dev/dri/card0", O_RDWR);
    if (fd < 0) { printf("open fail %s\n", strerror(errno)); return 1; }
    uint32_t s[12] = { 0x37, 0x1a, 0x3f, 0, 0, 0, 3840, 2160, 0, 0,
                       1080u << 16, 1920u << 16 };
    for (int i = 0; i < 3; i++) {
        errno = 0;
        int rc1 = ioctl(fd, 0xc1a46451, (void *)cap420);
        int e1 = errno;
        errno = 0;
        int rc2 = ioctl(fd, 0xc03064b7, s);
        int e2 = errno;
        printf("iter%d rc51=%d e=%d rcB7=%d e=%d\n", i, rc1, e1, rc2, e2);
        fflush(stdout);
    }
    return 0;
}

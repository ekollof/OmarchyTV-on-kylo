/* planeprobe4: repeated B7 id55 calls, rc distribution over time. */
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
        printf("open fail %s\n", strerror(errno));
        return 1;
    }
    uint32_t s[12] = { 0x37, 0x1a, 0x3f, 0, 0, 0, 3840, 2160, 0, 0,
                       1080u << 16, 1920u << 16 };
    int ok = 0, fault = 0, other = 0;
    for (int i = 0; i < 200; i++) {
        errno = 0;
        int rc = ioctl(fd, 0xc03064b7, s);
        if (rc == 0)
            ok++;
        else if (errno == 14)
            fault++;
        else
            other++;
        usleep(10000);
    }
    printf("B7 x200: ok=%d EFAULT=%d other=%d\n", ok, fault, other);
    return 0;
}

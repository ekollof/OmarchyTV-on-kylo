/* Temporary diagnostic: STBC GetGpioState ext ctrl 0xf170f10 on video24.
 * Framing from common/amp_stbc.c exchange(): count=4, same id, size=1 each. */
#include <errno.h>
#include <fcntl.h>
#include <linux/videodev2.h>
#include <stdint.h>
#include <stdio.h>
#include <sys/ioctl.h>
#include <unistd.h>

int main(void)
{
    int fd = open("/dev/video24", O_RDWR | O_CLOEXEC);
    if (fd < 0) {
        printf("open failed errno=%d\n", errno);
        return 1;
    }
    uint8_t bytes[4] = { 0, 8, 0, 0 };
    struct v4l2_ext_control controls[4] = {0};
    for (unsigned i = 0; i < 4; i++) {
        controls[i].id = UINT32_C(0x0f170f10);
        controls[i].size = 1;
        controls[i].ptr = bytes + i;
    }
    struct v4l2_ext_controls list = {0};
    list.ctrl_class = UINT32_C(0x0f170000);
    list.count = 4;
    list.controls = controls;
    int rc = ioctl(fd, UINT32_C(0xc0185648), &list);
    printf("f10 query ioctl rc=%d errno=%d bytes=%u,%u,%u,%u\n", rc, errno,
           bytes[0], bytes[1], bytes[2], bytes[3]);
    close(fd);
    return 0;
}

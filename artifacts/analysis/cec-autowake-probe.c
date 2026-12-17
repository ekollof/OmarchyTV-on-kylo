/* Temporary diagnostic: STBC CEC auto-wake arm/disarm on /dev/video24.
 * Mirrors oa_cec_device_set_auto_wake framing (2 controls: result, value). */
#include <errno.h>
#include <fcntl.h>
#include <linux/videodev2.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>
#include <sys/ioctl.h>
#include <unistd.h>

static int xfer(int fd, int on, int *result_out)
{
    uint8_t result = 0, value = on ? 1 : 0;
    struct v4l2_ext_control controls[2] = {0};
    controls[0].id = UINT32_C(0x0f170f21);
    controls[0].size = 1;
    controls[0].ptr = &result;
    controls[1].id = UINT32_C(0x0f170f21);
    controls[1].size = 1;
    controls[1].ptr = &value;
    struct v4l2_ext_controls list = {0};
    list.ctrl_class = UINT32_C(0x0f170000);
    list.count = 2;
    list.controls = controls;
    int rc = ioctl(fd, UINT32_C(0xc0185648), &list);
    if (result_out)
        *result_out = result;
    if (rc < 0)
        return -errno;
    return result == 1 ? 0 : -5; /* -EIO marker: driver result != 1 */
}

int main(int argc, char **argv)
{
    const char *path = argc > 1 ? argv[1] : "/dev/video24";
    int flags = O_RDWR | O_CLOEXEC;
    if (argc > 2 && !strcmp(argv[2], "nonblock"))
        flags |= O_NONBLOCK;
    int fd = open(path, flags);
    if (fd < 0) {
        printf("open %s failed errno=%d\n", path, errno);
        return 1;
    }
    int res = -1;
    int rc = xfer(fd, 1, &res);
    printf("arm %s: rc=%d result=%d errno=%d\n", path, rc, res, errno);
    res = -1;
    rc = xfer(fd, 0, &res);
    printf("disarm %s: rc=%d result=%d errno=%d\n", path, rc, res, errno);
    close(fd);
    return 0;
}

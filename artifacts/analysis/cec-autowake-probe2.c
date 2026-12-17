/* Temporary diagnostic variant 2:
 * A) open+lock /proc/nvtstbcipc, then ext-ctrl arm on /dev/video24.
 * B) direct proc packet with reply-flag byte4=0 (fire-and-forget). */
#include <errno.h>
#include <fcntl.h>
#include <linux/videodev2.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>
#include <sys/ioctl.h>
#include <sys/syscall.h>
#include <unistd.h>

static int ext_arm(int fd, int on, int *result_out)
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
    return result == 1 ? 0 : -5;
}

int main(void)
{
    int pfd = open("/proc/nvtstbcipc", O_RDWR);
    printf("proc open fd=%d errno=%d\n", pfd, errno);
    if (pfd >= 0) {
        struct flock fl;
        memset(&fl, 0, sizeof fl);
        fl.l_type = F_WRLCK;
        fl.l_whence = SEEK_SET;
        int lrc = syscall(SYS_fcntl, pfd, F_SETLK, &fl);
        printf("proc lock rc=%d errno=%d\n", lrc, errno);
    }
    int vfd = open("/dev/video24", O_RDWR | O_CLOEXEC);
    int res = -1;
    int rc = vfd >= 0 ? ext_arm(vfd, 1, &res) : -errno;
    printf("ext arm with proc held: rc=%d result=%d\n", rc, res);
    res = -1;
    rc = vfd >= 0 ? ext_arm(vfd, 0, &res) : -errno;
    printf("ext disarm with proc held: rc=%d result=%d\n", rc, res);
    if (vfd >= 0)
        close(vfd);
    if (pfd >= 0) {
        unsigned char pkt[6] = { 0, 0xa6, 0, 0, 0, 0xa6 };
        ssize_t n = write(pfd, pkt, sizeof pkt);
        printf("proc fire-and-forget a6: n=%zd errno=%d\n", n, errno);
        unsigned char pkt2[6] = { 0, 0xa7, 0, 0, 0, 0xa7 };
        n = write(pfd, pkt2, sizeof pkt2);
        printf("proc fire-and-forget a7: n=%zd errno=%d\n", n, errno);
        close(pfd);
    }
    return 0;
}

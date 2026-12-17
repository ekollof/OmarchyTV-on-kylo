/* Temporary diagnostic: direct STBC IPC via /proc/nvtstbcipc.
 * Packet framing from oa-wdtfeed: {0, cmd, arg_hi, arg_lo, 1, cmd}.
 * CecAutoOn cmd 0xa6 / CecAutoOff cmd 0xa7 (DRV_STBC_CecAutoOn/Off asm). */
#include <errno.h>
#include <fcntl.h>
#include <stdio.h>
#include <string.h>
#include <sys/syscall.h>
#include <unistd.h>

static int send_cmd(int fd, unsigned char cmd)
{
    unsigned char pkt[6] = { 0, cmd, 0, 0, 1, cmd };
    ssize_t n = write(fd, pkt, sizeof pkt);
    if (n != (ssize_t)sizeof pkt) {
        printf("write cmd=0x%02x n=%zd errno=%d (%s)\n", cmd, n, errno,
               n < 0 ? strerror(errno) : "short");
        return -1;
    }
    printf("write cmd=0x%02x ok\n", cmd);
    return 0;
}

int main(void)
{
    int fd = open("/proc/nvtstbcipc", O_RDWR);
    if (fd < 0) {
        printf("open failed errno=%d\n", errno);
        return 1;
    }
    struct flock fl;
    memset(&fl, 0, sizeof fl);
    fl.l_type = F_WRLCK;
    fl.l_whence = SEEK_SET;
    int lrc = syscall(SYS_fcntl, fd, F_SETLK, &fl);
    printf("lock rc=%d errno=%d\n", lrc, errno);
    int rc1 = send_cmd(fd, 0xa6); /* CecAutoOn */
    int rc2 = send_cmd(fd, 0xa7); /* CecAutoOff (restore) */
    close(fd);
    printf("done on=%d off=%d\n", rc1, rc2);
    return 0;
}

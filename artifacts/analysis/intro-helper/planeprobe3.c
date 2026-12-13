/* planeprobe3: B7 ioctl from worker thread vs main thread. */
#define _GNU_SOURCE
#include <errno.h>
#include <fcntl.h>
#include <pthread.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>
#include <sys/ioctl.h>
#include <unistd.h>

static int g_fd;
static uint32_t s[12] = { 0x37, 0x1a, 0x3f, 0, 0, 0, 3840, 2160, 0, 0,
                          1080u << 16, 1920u << 16 };

static void *worker(void *v)
{
    (void)v;
    for (int i = 0; i < 5; i++) {
        errno = 0;
        int rc = ioctl(g_fd, 0xc03064b7, s);
        printf("worker iter%d rc=%d errno=%d\n", i, rc, errno);
        fflush(stdout);
        usleep(100000);
    }
    return NULL;
}

int main(void)
{
    g_fd = open("/dev/dri/card0", O_RDWR);
    if (g_fd < 0) {
        printf("open fail %s\n", strerror(errno));
        return 1;
    }
    errno = 0;
    int rc = ioctl(g_fd, 0xc03064b7, s);
    printf("main rc=%d errno=%d\n", rc, errno);
    pthread_t th;
    pthread_create(&th, NULL, worker, NULL);
    pthread_join(th, NULL);
    errno = 0;
    rc = ioctl(g_fd, 0xc03064b7, s);
    printf("main2 rc=%d errno=%d\n", rc, errno);
    return 0;
}

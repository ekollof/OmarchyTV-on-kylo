#include <stdio.h>
#include <fcntl.h>
#include <unistd.h>
#include <sys/ioctl.h>
#include <linux/fb.h>

/* Print framebuffer phys/len/line_length/id: "<phys> <len> <line>x<rows> <id>" */
int main(int argc, char **argv)
{
    int fd = open(argc > 1 ? argv[1] : "/dev/fb1", O_RDWR);
    struct fb_fix_screeninfo f;
    if (fd < 0) { perror("open"); return 1; }
    if (ioctl(fd, FBIOGET_FSCREENINFO, &f) < 0) { perror("ioctl"); return 1; }
    printf("%lx %lu %ux%u %s\n", (unsigned long)f.smem_start,
           (unsigned long)f.smem_len, f.line_length,
           (unsigned)(f.smem_len / (f.line_length ? f.line_length : 1)),
           f.id);
    return 0;
}

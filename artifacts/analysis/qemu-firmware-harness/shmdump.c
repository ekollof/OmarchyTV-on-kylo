/* Read-only dump of the NDAL DRM share segment (key 0x1cd6, 440B)
 * that nvtvideosink's read_drm_share_mem consumes. View-only:
 * attaches read-only (SHM_RDONLY), prints nonzero u32 words. */
#include <stdio.h>
#include <sys/shm.h>
#include <string.h>

int main(void)
{
    int id = shmget(0x1cd6, 440, 0666);
    if (id < 0) {
        perror("shmget");
        return 1;
    }
    const unsigned char *p = shmat(id, (void *)0, SHM_RDONLY);
    if (p == (const void *)-1) {
        perror("shmat");
        return 1;
    }
    unsigned int nonzero = 0;
    for (int off = 0; off < 440; off += 4) {
        unsigned int v;
        memcpy(&v, p + off, 4);
        if (v) {
            printf("+%d (0x%x): 0x%08x (%u)\n", off, off, v, v);
            nonzero++;
        }
    }
    printf("nonzero words: %u\n", nonzero);
    shmdt((void *)p);
    return 0;
}

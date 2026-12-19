/* oa-planeprobe: dump the vendor NDAL plane records after
 * Hal_Video_DrmInit discovery (experiment; see oa-splash). */
#include <stdint.h>
#include <stdio.h>
#include <string.h>

extern void Hal_Video_DrmInit(int enable);
extern int Hal_Video_Get_DrmPlaneInfo(int index, void *out48);
extern void Hal_Video_Print_DrmPlaneInfo(int index);

int main(void)
{
    Hal_Video_DrmInit(1);
    for (int i = 0; i < 9; i++) {
        uint32_t rec[12];
        memset(rec, 0, sizeof rec);
        int rc = Hal_Video_Get_DrmPlaneInfo(i, rec);
        printf("idx=%d rc=%d plane=%u crtc=%u fb=%u w3=0x%x "
               "crtcxywh=%u,%u,%u,%u srcxy=%u,%u src_hw=%u,%u\n",
               i, rc, rec[0], rec[1], rec[2], rec[3],
               rec[4], rec[5], rec[6], rec[7], rec[8], rec[9],
               rec[11], rec[10]);
        fflush(stdout);
    }
    for (int i = 0; i < 9; i++)
        Hal_Video_Print_DrmPlaneInfo(i);
    return 0;
}

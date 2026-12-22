#ifndef OPENAURORA_TEST_SOURCE_FAKE_H
#define OPENAURORA_TEST_SOURCE_FAKE_H

#include <stdint.h>

enum source_fake_kind {
    SF_OPEN = 1, SF_CLOSE, SF_SELECT, SF_START, SF_AUDIO, SF_VPLT,
    SF_INFO_GET, SF_INFO_SET, SF_DRM_GET, SF_FD_GET, SF_FD_SET,
    SF_DRM_DEV, SF_PLANE, SF_PLANE_INFO, SF_DP, SF_EXT, SF_SD, SF_IOCTL,
    SF_INFO_RESET, SF_DEC_STOP, SF_DEC_CLOSE, SF_COLOR, SF_DP_DESC,
    SF_HDR_GET, SF_HDR_SET, SF_HDMI_CLR, SF_HDMI_EXTRA, SF_HDMI_RXCLK,
    SF_GPIO_DESC, SF_GPIO_LEVEL, SF_DELAY, SF_DRM_MUTE,
    SF_PQ_IPCSC, SF_PQ_HDPC
};

struct source_fake_event {
    int kind;
    int64_t a, b, c, d, e, f, g, h, i;
};

void source_fake_reset(void);
void source_fake_set_drm_dev(int dev);
void source_fake_set_drm_timing(const uint32_t words[7]); /* desc words 2..8 */
void source_fake_vin_set(const uint32_t words[5]);
int source_fake_vin_opens(void);
int source_fake_vin_reads(void);
int source_fake_vin_closes(void);
void source_fake_set_earphone_level(int level);
void source_fake_set_hdmi_extra_b2(int on);
void source_fake_pq_ipcsc(int path);
void source_fake_pq_hdmi_pc(int on);
int source_fake_count(void);
const struct source_fake_event *source_fake_at(int index);
const char *source_fake_log_text(void);

#endif

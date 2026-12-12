/* ui_omarchy saved state: script-derived colors/layout, the last painted
 * screen size, and (v2) the user's app display order + hidden apps, by
 * name. The control probe decodes the same blob the reload handoff
 * carries; it is project diagnostic data, not a service contract. */
#ifndef OPENAURORA_UI_OMARCHY_H
#define OPENAURORA_UI_OMARCHY_H
#include <stdint.h>

#define OA_OMARCHY_STATE_MAGIC 0x4f414f53u /* "OAOS" */
#define OA_OMARCHY_STATE_VERSION 2u

typedef struct {
    uint32_t magic;
    uint32_t version;
    int32_t have_colors;
    int32_t bg[4];
    int32_t accent[3];
    int32_t have_layout;
    int32_t layout[4];
    int32_t have_screen;
    int32_t screen[2];
    /* v2: app display order + hidden apps, by name (24 slots). */
    int32_t order_n;
    char order[24][64];
    int32_t hidden_n;
    char hidden[24][64];
} oa_omarchy_state;

#define OA_OMARCHY_ORDER_MAX 24
/* v1 blob size (pre order/hidden); m_restore migrates v1 -> v2. */
#define OA_OMARCHY_STATE_V1_SIZE 72u

#endif

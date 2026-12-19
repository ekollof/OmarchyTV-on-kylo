/* ui_omarchy saved state: script-derived colors/layout, the last painted
 * screen size, and (v2) the user's app display order + hidden apps, by
 * name. The control probe decodes the same blob the reload handoff
 * carries; it is project diagnostic data, not a service contract. */
#ifndef OPENAURORA_UI_OMARCHY_H
#define OPENAURORA_UI_OMARCHY_H
#include <stdint.h>

#define OA_OMARCHY_STATE_MAGIC 0x4f414f53u /* "OAOS" */
#define OA_OMARCHY_STATE_VERSION 9u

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
    /* v3: text scale index (TEXT_SCALES permille table in ui_omarchy). */
    int32_t text_scale_idx;
    /* v4: wallpaper pick (-2 follow theme, -1 plain, >=0 global asset
     * index into the WALLPAPERS table) and dimming level (0,1,2 =
     * 0%, 25%, 50% black overlay, pre-darkened asset variants). */
    int32_t wp_pick;
    int32_t wp_dim;
    /* v5: screensaver idle index (60s/150s/300s/600s/never). */
    int32_t saver_idle_idx;
    /* v6: boot screen mode (0 at start, 1 start+wake, 2 off). */
    int32_t boot_mode;
    /* v7: vendor launcher.db apps seeded into hidden[] once (first
     * apps load that saw DB apps); 0 = not yet seeded. The Omarchy
     * skin hides the vendor portal junk by default without deleting
     * anything: unhide via Hidden apps, own apps come from our map. */
    int32_t junk_seeded;
    /* v8: persisted theme index into the module THEMES table;
     * -1 = follow ui.omarchy.theme config (the default). */
    int32_t theme_idx;
    /* v9: transient navigation snapshot for reload handoff
     * (screen/zone/focus/menu as left at unload; clamped in
     * state_sanitize, applied in m_start). */
    int32_t nav_screen;
    int32_t nav_zone;
    int32_t nav_focus;
    int32_t nav_bar_focus;
    int32_t nav_app_focus;
    int32_t nav_settings_focus;
    int32_t nav_lm_open;
    int32_t nav_lm_kind;
    int32_t nav_lm_sel;
    int32_t nav_lm_detail;
    int32_t nav_source_external;
    int32_t nav_tv_active;
    int32_t nav_source_overlay_type;
} oa_omarchy_state;

#define OA_OMARCHY_ORDER_MAX 24
/* Older blob sizes; m_restore migrates v1..v6 -> v7. */
#define OA_OMARCHY_STATE_V8_SIZE 3180u
#define OA_OMARCHY_STATE_V7_SIZE 3176u
#define OA_OMARCHY_STATE_V6_SIZE 3172u
#define OA_OMARCHY_STATE_V5_SIZE 3168u
#define OA_OMARCHY_STATE_V1_SIZE 72u
#define OA_OMARCHY_STATE_V2_SIZE 3152u
#define OA_OMARCHY_STATE_V3_SIZE 3156u
#define OA_OMARCHY_STATE_V4_SIZE 3164u

#endif

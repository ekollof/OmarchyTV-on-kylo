/*
 * mod_ui_vendor — the native home screen, drawn from the set's own content.
 *
 * It only talks to the `display` service (clear / fill / blit / blit_scaled / present), so it never
 * touches fbdev, and it never decodes PNG: every image is a flat "OAI1" blob built by
 * tools/mk-ui.py out of
 *
 *   - the rail glyphs   cut from the device's own portal framebuffer (artifacts/protocol/shot-launcher.png)
 *   - the app cards     /buffer/downloaded_images/launcher_app_thumb<N>, the PNGs the stock portal
 *                       downloaded for its LauncherItem rows
 *   - the title text    rendered with a font out of /vendor/fonts
 *
 * Geometry is the stock portal's, measured off that same capture:
 *
 *   background   rgba(36,38,40,153), from the shipped unnamed rectangle
 *   title        "Startpagina" at 28,80
 *   icon rail    x 24..145, five 121x126 tiles from y 211, colours orange -> dark red,
 *                white line glyph centred, the focused tile has a lighter backdrop
 *   card row     nine 171x95 cards from x 209, 190 pitch, y 478
 *
 *   ui.dir     directory holding the .rgba blobs   (default /buffer/openaurora/ui)
 *   ui.paint   1 = draw on start                   (default 1)
 *   ui.focus   index of the highlighted rail item  (default 2)
 *   ui.cards   comma separated card blob names     (default the LauncherItem home row)
 *
 * Remote ids are the profile RC codes mod_ir emits when the frame's A1 byte is
 * one of those codes (IR-KEYMAP): Up 20, Down 19, Left 21, Right 22, Select 53,
 * Exit 10. NEC command 0x8a is Select as well: the UART driver symbol is 0x0d.
 * The live byte that carries the RC code is still unconfirmed, so this module
 * binds the ids the parser already publishes. Release and repeat are ignored.
 */
#include <errno.h>
#include <fcntl.h>
#include <inttypes.h>
#include <pthread.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#include <unistd.h>

#include "openaurora/events.h"
#include "openaurora/filter_text_box.h"
#include "openaurora/lua_skin.h"
#include "openaurora/source_map.h"
#include "openaurora/module.h"
#include "openaurora/services.h"
#include "openaurora/channels.h"
#include "openaurora/langprofile.h"
#include "openaurora/menu_model.h"
#include "openaurora/ui_engine.h"
#include "openaurora/ui_time.h"
#include "openaurora/canvas.h"
#include "openaurora/svg_scrollbar.h"
#include "openaurora/font_bitmap.h"
#include "openaurora/font_draw.h"
#include "openaurora/font_pack.h"
#include "openaurora/font_text.h"
#include "openaurora/apps_label.h"
#include "openaurora/channel_layout.h"
#include "openaurora/channel_filter.h"
#include "openaurora/geluid_dialog.h"
#include "openaurora/advanced_sound.h"
#include "openaurora/system_menu.h"
#include "openaurora/installation_menu.h"
#include "openaurora/signal_info.h"
#include "openaurora/manual_search.h"
#include "openaurora/installation_settings.h"
#include "openaurora/auto_search.h"
#include "openaurora/network_search.h"
#include "openaurora/first_install.h"
#include "openaurora/tkgs_settings.h"
#include "openaurora/fransat.h"
#include "openaurora/pin_change.h"
#include "openaurora/satellite_settings.h"
#include "openaurora/satellite_list.h"
#include "openaurora/antenna_type.h"
#include "openaurora/sat_cable.h"
#include "openaurora/satcodx.h"
#include "openaurora/transponder_list.h"
#include "openaurora/transponder_edit.h"
#include "openaurora/password.h"
#include "openaurora/manual_tune.h"
#include "openaurora/antenna_tune.h"
#include "openaurora/signal_info.h"
#include "openaurora/signal_stats.h"
#include "openaurora/clear_services.h"
#include "openaurora/usb_channel_list.h"
#include "openaurora/antenna_dialogs.h"
#include "openaurora/satellite_autosearch.h"
#include "openaurora/ts_address.h"
#include "openaurora/equalizer_dialog.h"
#include "openaurora/network_dialog.h"
#include "openaurora/channel_edit.h"
#include "openaurora/pvr_layout.h"
#include "openaurora/epg_layout.h"
#include "openaurora/guide_options.h"
#include "openaurora/goto_service.h"
#include "openaurora/pvr_space.h"
#include "openaurora/broadcast.h"
#include "openaurora/font_box.h"

#define MAX_CARDS 12
#define MAX_GRID 64
/* Full-screen apps grid: DialogFullScreenPortal.svg appsGrid 183,180,1554x720,
 * 5x3 cells of 310x230, scrollbar 1750,180,8x720 (APPS-GRID). */
#define APPS_X 183
#define APPS_Y 180
#define APPS_COLS 5
#define APPS_ROWS 3
#define APPS_CELL_W 310
#define APPS_CELL_H 230
#define APPS_TRACK_X 1750
#define APPS_TRACK_Y 180
#define APPS_TRACK_W 8
#define APPS_TRACK_H 720
#define APPS_CAP_TOP 20
#define APPS_CAP_BOTTOM 16
#define APPS_VISIBLE (APPS_COLS * APPS_ROWS)
/* Provisional channel list over the stored service inventory. The order is
 * stored channel_no/name only; runtime EASI LCN/visibility is not available
 * offline. The red strip and its label make that non-parity state visible. */
#define CH_ROW_Y 236
#define CH_ROW_H 64
#define CH_ROWS 10
#define CH_X 80
#define CH_W 1760
#define CH_MARKER_H 60

/* Nine picture-settings rows; row 6 is disabled in the capture. Defined here
 * because ctx stores per-row live-text canvases. */
#define SETTINGS_ROW_COUNT 9
#define SETTINGS_TEXT_MAX 152

/* stock portal palette, top to bottom (sampled from the portal capture, corrected for the
 * layer's BGRA byte order — the raw capture reads as blue->purple only because the capture
 * tool used to swap red and blue; the portal itself is orange -> dark red) */
static const struct {
    int r, g, b;
    const char *glyph;
} RAIL[5] = {
    { 247, 148, 30, "rail1" },
    { 241, 90, 41, "rail2" },
    { 190, 30, 45, "rail3" },
    { 129, 25, 36, "rail4" },
    { 72, 23, 48, "rail5" },
};

static const char *DEFAULT_CARDS[MAX_CARDS] = {
    "card_netflix",     "card_prime",  "card_youtube", "card_tabii",   "card_canaldigitaal",
    "card_tvvlaanderen", "card_telesat", "card_digiturk", "card_gain",   NULL,
};

/* Vendor p0/06 capture: ink origin and size of each source-row label. Row 0
 * carries the focused (larger) text; rows 1..8 the unfocused text. The module
 * scales between the two observed sizes when the focus moves. */
#define MAX_SOURCES 9
static const struct {
    int x, y, w, h;
} SRC_TEXT[MAX_SOURCES] = {
    { 89, 174, 67, 28 },
    { 85, 251, 166, 28 },
    { 85, 326, 124, 28 },
    { 85, 401, 131, 28 },
    { 86, 476, 132, 28 },
    { 86, 550, 123, 29 },
    { 85, 621, 146, 38 },
    { 86, 700, 273, 37 },
    { 84, 775, 264, 29 },
};

/* Bronlijst row -> m_current_source. Rows are TV, BACK AV, HDMI1..HDMI3,
 * YPbPr, VGA/PC, Wireless Display, AV share. The ICE descriptor table puts
 * CVBS at index2, HDMI1..3 at4..6, YPbPr at8, PC at9, WiDi at11, APM at12;
 * setCurrentSource/current picture index is descriptor index + 1, TV is 0. */
static const int SRC_PICTURE_INDEX[MAX_SOURCES] = {
    0, 3, 5, 6, 7, 9, 10, 12, 13
};

/* Bronlijst row -> ICE video device used by plat_vin_slot_connect /
 * Hal_Vin_SelectInput. Descriptor video-device IDs: CVBS 15, HDMI1 17,
 * HDMI2 18, HDMI3 19, YPbPr 20, VGA 16; TV is 0. WiDi/APM (29/30) have no
 * VIN slot in the decoded switch and are marked -1. */
static const int SRC_SOURCE_TYPE[MAX_SOURCES] = {
    0, 15, 17, 18, 19, 20, 16, -1, -1
};

enum { BAND_RAIL = 0, BAND_CARDS = 1 };

/* Vendor source-selection panel (DialogSourceSelection.svg 185) and the nine
 * rows measured from the p0/06 capture. The text blobs are the vendor's own
 * ink extracted by tools/extract-source-selection.py; the panel and focus bar
 * are the capture's flat colours. Row text positions are the capture's ink
 * origins; the bar is the listBox row at 18,152 with a 75 px pitch. */
#define SRC_PANEL_W 780
#define SRC_BAR_X 18
#define SRC_BAR_Y 152
#define SRC_BAR_W 748
#define SRC_BAR_H 66
#define SRC_ROW_PITCH 75


/* Vendor mainlauncher_item_highlight_animated: 11 frames, 30 ms each, num_plays 0 (loop).
 * The image is created at the 160x160 button window from DialogMainMenu.svg; the measured focused
 * tile is 150x150 at (x,y), so the window is (x-5, y+10). The bar sits at the image's left edge. */
#define OA_RAIL_HL_FRAMES 11
#define OA_RAIL_HL_MS 30
/* PngImageDecoder::threadMain polls its decoder list every 10 ms and decodes a frame when
 * now - last >= fcTL delay (isReadyToDecode 0xb2fc84); the delay numerator is used directly as
 * milliseconds (updateFrameProperties 0xb2f918 stores it at +0x34). */
#define OA_RAIL_HL_POLL_MS 10
#define OA_RAIL_HL_W 160
#define OA_RAIL_HL_H 160
/* Title + five glyphs + the configured card limit + the entire APNG +
 * the source title and two focus variants for each of the nine source labels. */
#define MAX_ICONS (1 + 5 + MAX_CARDS + OA_RAIL_HL_FRAMES + 1 + 2 * MAX_SOURCES)

struct text_canvas {
    unsigned char *rgba;
    unsigned char *rgba_focus;   /* same glyphs in focused-row ink (#7E000A) */
    int w, h, x, y;
};

struct sub_text_canvas {
    unsigned char *rgba;
    int w, h;
};

struct vendor_cleanup {
    struct oa_font_pack pack;
    struct text_canvas text[SETTINGS_TEXT_MAX];
    struct text_canvas title;
    struct sub_text_canvas sub_text[3];
    unsigned char *font_data, *font_num_data, *font_bold_data, *app_font_data, *font_title_data;
    unsigned char *sub_font_data, *sub_value_data;
    unsigned char *slide_buf;
};

struct ctx {
    const oa_host_api *api;
    const oa_ui_engine_iface *d;     /* ui.engine: display/assets/present/ack */
    int scene_painted;
    char cards[MAX_CARDS][48];
    int nc;
    char grid_cards[MAX_GRID][48];
    int grid_count;
    int grid_sel;
    int band;
    int rail;
    int card;
    int src;                         /* source-selection row, 0..MAX_SOURCES-1 */
    int sel;                         /* picture-settings row, -1 = none */
    int settings_tab;                /* settings-list tab: 0 Beeld, 1 Geluid */
    oa_geluid_flags geluid_flags;    /* Geluid catalogue gates (config mask) */
    int geluid_delay;                /* AUDIO_DELAY slider value 0..250 */
    int geluid_value[OA_GELUID_SLOTS]; /* live current int per Geluid slot */
    int geluid_ai_latch;             /* dialog+0x542 AI-sound latch (assumed 1) */
    int geluid_prompt_slot;          /* >=0 while AI confirm modal is armed */
    int geluid_prompt_dir;
    oa_adv_flags adv_flags;          /* Advanced Sound catalogue gates */
    int adv_value[OA_ADV_SLOTS];     /* live current int per adv slot */
    oa_system_menu_flags sys_flags;  /* System tab (4) catalogue gates */
    oa_installation_menu_flags inst_flags; /* Installation tab (3) gates */
    oa_network_flags net_flags;    /* Netwerk tab (2) resolver flags */
    int bt_mode;                   /* BT select mode: 0 audio, 1 remote */
    struct text_canvas bt_name[16];
    unsigned bt_name_count;
    struct text_canvas sig_name[16];
    unsigned sig_count;
    struct text_canvas ms_name[16];
    char ms_freq[16];
    char ms_sym[16];
    int ms_fine;
    unsigned ms_boxa_count;
    int ms_mode;
    unsigned ms_count;
    int ms_built;
    int ms_ids[8];
    oa_installation_settings_flags is_flags;
    int is_cur[2];
    struct text_canvas as_name[8];
    unsigned as_count;
    int as_built;
    int as_ids[8];
    struct text_canvas ns_name[8];
    unsigned ns_count;
    int ns_built;
    int ns_ids[8];
    oa_network_search_flags ns_flags;
    int tkgs_mode;
    char tkgs_pref[64];
    char tkgs_version[16];
    char pin_new[8];
    char pin_conf[8];
    oa_satellite_settings_flags sat_flags;
    struct text_canvas sl_name[16];
    unsigned sl_count;
    int sl_built;
    oa_antenna_type_flags ant_flags;
    int sc_dual;
    struct text_canvas tp_name[16];
    unsigned tp_count;
    int tp_built;
    oa_transponder_entry tp_entries[OA_TP_LIST_MAX];
    char tpe_freq[8];
    char tpe_sym[8];
    int tpe_pol;
    int tpe_add;
    int tpe_index;
    int tp_confirm;
    char pw_digits[8];
    int pw_return; /* 0 = FTI, 1 = PIN change */
    int usb_import;
    struct text_canvas ad_name[16];
    unsigned ad_count;
    int ad_built;
    oa_unicable_state uni_state;
    int uni_sat_count;
    int eq_mode;                   /* equalizer mode 0..5 (dated DB 5) */
    int eq_band[5];                /* user bands (m_equalizer_band blob) */
    int sub_sel;                     /* JSON sub-launcher card, -1 = none */
    int pvr_sel;                     /* stock PVR list focus */
    int epg_sel;                     /* stock EPG selected service row */
    int epg_event;                   /* focused event index in that row */
    int epg_synopsis;                /* record-102 synopsis view is shown */
    int epg_opt_open;                /* record-151 event options overlay */
    int epg_opt_sel;
    int64_t epg_window;              /* stock EPG window start ms, 0 = now */
    float sub_progress;              /* lab capture progress 0..1 */
    int sub_anim_live;               /* runtime key animation is running */
    uint32_t sub_anim_start;         /* ui.clock timestamp */
    uint64_t sub_tick;               /* 10 ms repaint timer */
    int chan_sel;                    /* provisional channel-list selection */
    int chan_tab;                    /* stock channel tab: 0 watch, 1 edit, 2 filter */
    int chan_filter_open;            /* record-636 filter/sort popup is open */
    oa_channel_filter chan_filter;
    int chan_edit_open;              /* record-100 edit-options pane is open */
    int chan_edit_sel;
    oa_channel_edit_inputs chan_edit_in;
    int chan_goto_open;              /* record-116 goto-service overlay is open */
    oa_goto_entry chan_goto;
    uint64_t goto_tick;              /* 1500 ms auto-resolve timer */
    struct oa_bitmap_font goto_font; /* record-116 number font (18: the
                                   * vendor default-path finder selects 18) */
    unsigned char *goto_font_data;
    int goto_font_on;
    int text_on;                     /* live labels/values loaded (ui.text=1) */
    struct oa_font_pack font_pack;
    unsigned char *font_data, *font_num_data, *font_bold_data;
    struct oa_bitmap_font font;      /* font7: row labels and text values */
    struct oa_bitmap_font font_num;  /* font16: slider digits and disabled label */
    int font_num_on;
    struct oa_bitmap_font font_bold; /* font20: focused filter row (bold set) */
    int font_bold_on;
    struct oa_bitmap_font app_font;  /* font4: focused apps-grid label */
    unsigned char *app_font_data;
    int app_font_on;
    char grid_labels[MAX_GRID][64];
    struct oa_bitmap_font font_title; /* font18: tab title/focused channel row */
    unsigned char *font_title_data;
    struct oa_bitmap_font stock_tab_font, stock_marker_font; /* channel 12/1 */
    struct oa_bitmap_font stock_subtitle_font;              /* channel 5 */
    unsigned char *stock_tab_data, *stock_marker_data, *stock_subtitle_data;
    int stock_fonts_on;              /* channel stock mode fonts loaded */
    struct oa_bitmap_font tab_font;  /* EPG/PVR tab labels (font12) */
    unsigned char *tab_font_data;
    int tab_font_on;
    struct text_canvas text[SETTINGS_TEXT_MAX];
    struct text_canvas title; /* live tab title blob (no focus variant) */
    /* Sub-launcher live text: font3 labels + font12 values, localized through
     * ui.i18n. Each blob is one card-sized transparent text surface. */
    const oa_i18n_iface *i18n;
    struct oa_bitmap_font sub_font, sub_value_font;
    unsigned char *sub_font_data, *sub_value_data;
    int sub_fonts_on;
    struct sub_text_canvas sub_text[3];
    int sub_text_ready;
    char sub_text_locale[8];
    /* Selected value index per SUB_CARDS item, in branch item order. -1 means
     * an item may still use a firmware source marker instead of a list. The
     * defaults reproduce the p0/03 capture. picture.settings reads/writes the
     * firmware's per-source PictureSettingConfiguration (0x240 bytes) from
     * settingsDB.m_picture_setting_configuration. The source index is the
     * persisted m_current_source (firmware: external interface index + 1,
     * 0 for the tuner); picture.source is a diagnostic override only. */
    int sub_value[3];
    const oa_picture_settings_iface *picture;
    int picture_source;
    /* Lab value editing (ui.edit=1): per-process shadow values for the four
     * slider rows 1..4. Range 0..100 is an INVENTED placeholder (per-setting
     * bounds come from runtime provider virtuals, not decodable statically);
     * step 1 matches the slidebar ctor default and setSliderStep has no
     * caller. Slider graphics follow these same shadow values. Never
     * touches the settings database; no set_int call exists on this path. */
    int edit_val[4];
    int screen;
    int restored;
    const oa_settings_iface *settings;
    const oa_ui_theme_iface *theme; /* held; resolve/copy policy, never retain borrowed views */
    const oa_lua_iface *lua;        /* optional ui.lua; hooks only, pixels stay vendor */
    const oa_ui_anim_iface *anim;
    const oa_ui_anim_iface *anim2;   /* v2 lookup: adds the text-slide helpers */
    int fs_type;                     /* full-screen transition type, ui.fs_type (0 = off) */
    const oa_ui_clock_iface *clock;
    oa_slide slide;                  /* title text slide, vendor AnimationHelper rules */
    int slide_box;                   /* usable width in px; 0 disables the effect */
    int title_w;
    unsigned char *slide_buf;        /* clipped-title scratch: slide_box x title_h x 4 */
    uint64_t slide_tick;             /* 10 ms sampler while the slide runs */
    uint64_t slide_repeat;           /* single 2000 ms shot, armed at progress > 0.99 */
    uint64_t rebind_tick;            /* deferred service rebind (timer owner = this module) */
    uint32_t mod_key;                /* module/changed subscription */
    uint32_t svc_key;                /* service/removed subscription */
    uint32_t src_key;                /* source/state subscription */
    int suspended;
    int rebind_pending;              /* a relevant event arrived while suspended */
    /* Main-launcher focus highlight: vendor mainlauncher_item_highlight_animated, 11 frames at
     * 30 ms, drawn at the 160x160 button window (focused tile + (-5, +10)). */
    int rail_hl_n;
    int rail_hl_frame;
    int rail_hl_play;                /* one-shot per focus; the last frame is held */
    int rail_hl_late;                /* previous paint overran its 30 ms slot */
    uint64_t rail_hl_next;           /* next frame due, host monotonic ms */
    uint64_t rail_hl_tick;
    int portal_on;
    int fps;
    uint32_t sub_key;
    uint32_t ready_key;              /* ui.engine bound the display: repaint */
    uint64_t tick;    /* repaint timer, when ui.fps > 0 */
    uint64_t settle_tick;            /* delayed portal repaints while assets settle */
    unsigned settle_ms;
    int settle_left;
    /* ABI 3 quiesce: logical teardown is synchronous; the large font/text
     * buffers are detached and freed on a worker. */
    pthread_t cleanup_thread;
    int cleanup_running;
    unsigned cleanup_delay_ms;
    struct vendor_cleanup *cleanup_heavy;
};

static struct ctx *g_ctx;
static void paint(struct ctx *c);
static const oa_ui_skin g_skin;
static void skin_dispatch(void *ud)
{
    struct ctx *c = ud;
    if (c && c->d && !c->suspended) c->d->dispatch_skin();
}

static uint64_t now_ms(void)
{
    struct timespec ts;
    if (clock_gettime(CLOCK_MONOTONIC, &ts) != 0)
        return 0;
    return (uint64_t)ts.tv_sec * 1000u + (uint64_t)ts.tv_nsec / 1000000u;
}

/* SVGDialog::create copies the constant mode table 57..64 and starts the first mode whose standard
 * animation widget exists in the dialog description. The widget names recovered from
 * SVGWindow::getWidgetStandardName (0xeee798, literals via 0xeeea84..0xeeeae8) are:
 *   57 animation_flip_fade_in       58 animation_slide_right_fade_in
 *   59 animation_slide_left_fade_in 60 animation_slide_up_fade_in
 *   61 animation_slide_down_fade_in 62 animation_fade_in
 *   63 animation_grow_fade_in       64 animation_bounce_fade_in
 * DialogLauncher.svg (resource 129, as DialogMainMenu3/4/Tall) declares only
 * animation_slide_up_fade_in, so the first-present rule selects mode 60 = HAL type 4
 * (y -= (1-p)/6, a slide up). */
/* DemoApp::checkUIDesign constructs SVGDesignChecker and calls
 * UIFramework::setAnimationEnable(checkAnimation()). checkAnimation returns the
 * flag set by checkUsabilityStyle when DesignStyle.svg (resource 79) contains a
 * rectangle named "animation"; this TV's resource 79 does. The explicit
 * ui.anim_enable lever remains for tests/other themes. */
static int theme_has_animation(struct ctx *c)
{
    struct oa_binsvg resource;
    struct oa_binsvg_rect rect;
    return c->theme && !c->theme->named("DesignStyle.svg", &resource) &&
           !oa_binsvg_find_rect(&resource, NULL, "animation", &rect);
}

static void apply_anim_policy(struct ctx *c)
{
    if (!c || !c->anim) return;
    const char *override = c->api->config_get(c->api->priv, "ui.anim_enable", "");
    if (override[0]) {
        int enabled = atoi(override) == 1;
        (void)c->anim->set_enabled(enabled);
        c->api->log(c->api->priv, OA_LOG_INFO,
                    "animations %s (ui.anim_enable override)",
                    enabled ? "enabled" : "disabled");
        return;
    }
    /* No theme is not a policy source: leave the controller state untouched
     * for tests/consumers that enabled it directly. */
    if (!c->theme) return;
    int enabled = theme_has_animation(c);
    (void)c->anim->set_enabled(enabled);
    c->api->log(c->api->priv, OA_LOG_INFO, "animations %s (%s)",
                enabled ? "enabled" : "disabled",
                enabled ? "DesignStyle.svg animation marker" :
                "no DesignStyle animation marker");
}

static int dialog_fs_type(struct ctx *c)
{
    const char *override = c->api->config_get(c->api->priv, "ui.fs_type", "");
    if (override[0]) {
        int type = atoi(override); /* existing explicit lab override */
        return type >= 0 && type <= 8 ? type : 0;
    }
    /* Compatibility fallback for setups without the optional provider: the
     * previously verified DialogLauncher resource has only mode60/type4.
     * An available provider with no resource/marker instead means no effect. */
    if (!c->theme) return 4;
    struct oa_binsvg resource;
    if (c->theme->named("DialogLauncher.svg", &resource)) return 0;
    static const char *const markers[] = {
        "animation_flip_fade_in", "animation_slide_right_fade_in",
        "animation_slide_left_fade_in", "animation_slide_up_fade_in",
        "animation_slide_down_fade_in", "animation_fade_in",
        "animation_grow_fade_in", "animation_bounce_fade_in"
    };
    struct oa_binsvg_rect rect;
    for (unsigned i = 0; i < sizeof markers / sizeof *markers; ++i)
        if (!oa_binsvg_find_rect(&resource, NULL, markers[i], &rect)) return (int)i + 1;
    return 0;
}

/* Text-slide runner: implemented below, but paint() above it samples the margin. */
static uint32_t slide_elapsed(const struct ctx *c, uint32_t now);
static int slide_margin_now(const struct ctx *c, uint32_t now);
static int slide_is_running(const struct ctx *c, uint32_t now);
static float slide_progress_now(const struct ctx *c, uint32_t now);
static void rebind_tick_cb(void *ud);
static void on_anim(int id, int kind, const oa_anim_rect *rect, float eased, int done, void *ud);
static void rail_hl_sync(struct ctx *c);
static void rail_hl_tick_cb(void *ud);
static void paint_rail_hl(struct ctx *c);

/* ---------------------------------------------------------------- loading */

static const oa_ui_icon *find_icon(struct ctx *c, const char *name)
{
    return c && c->d ? c->d->icon(name) : NULL;
}

/* ------------------------------------------------------------------ geometry */

enum { SCREEN_PORTAL = 0, SCREEN_OPEN = 1, SCREEN_SOURCES = 2, SCREEN_SETTINGS = 3,
       SCREEN_SETTINGS_LIST = 4, SCREEN_APPS = 5, SCREEN_CHANNELS = 6,
       SCREEN_SUBLAUNCHER = 7, SCREEN_PVR = 8, SCREEN_EPG = 9,
       SCREEN_ADVANCED_SOUND = 10, SCREEN_EQUALIZER = 11,
       SCREEN_BLUETOOTH_SELECT = 12, SCREEN_SIGNAL_INFO = 13,
       SCREEN_MANUAL_SEARCH = 14, SCREEN_INSTALLATION_SETTINGS = 15,
       SCREEN_AUTO_SEARCH = 16, SCREEN_NETWORK_SEARCH = 17,
       SCREEN_FIRST_INSTALL = 18, SCREEN_TKGS = 19,
       SCREEN_FRANSAT = 20, SCREEN_PIN_CHANGE = 21,
       SCREEN_SATELLITE = 22, SCREEN_SATELLITE_LIST = 23,
       SCREEN_ANTENNA = 24, SCREEN_SATCABLE = 25,
       SCREEN_SATCODX = 26, SCREEN_TRANSPONDER_LIST = 27,
       SCREEN_TP_EDIT = 31, SCREEN_PASSWORD = 32,
       SCREEN_CLEAR_SERVICES = 28, SCREEN_USB_OP = 29,
       SCREEN_ANT_DIALOG = 30,
       ANIM_DIALOG = 1, ANIM_GOTO = 2 };

/* Picture-settings rows: 66 px FA bar content on the 70 px pitch, text
 * centered (row 4 centre 496). Row 6 ("Beeld zoomen") is disabled in the
 * capture and is skipped by navigation. The bar Y0=186 is firmware-derived:
 * resource 179 listBox (20,170,770,996) + top inset 16 + 70-step rows
 * (SVGListBoxBase::getRowPosition), rows created with those rects
 * (createListItems → setWindowRect) and the row surface resized to the row
 * rect. The 66 px bar content sits top-aligned (HorizontalMaskScaleTransform
 * translates y only); the bottom 4 px strip keeps surface content. The old
 * fitted Y0=183 is superseded. */
#define SETTINGS_ROW_X 20
#define SETTINGS_ROW_W 750
#define SETTINGS_ROW_H 66
#define SETTINGS_ROW_Y0 186
#define SETTINGS_ROW_PITCH 70
#define SETTINGS_ROW_DISABLED 6

/* Live settings text: font7 for row labels/text values, font16 for the larger
 * slider digits and the disabled "Beeld zoomen" label. Origins come from
 * fitting each string against the corrected panel capture (labels IoU ~0.98,
 * values 0.85..0.95). Text values are centered around x=577, digits around
 * x=682; the origins below are the fitted text-box top-lefts. */
#define SETTINGS_TEXT_MARGIN 4
#define SETTINGS_TEXT_HEIGHT 72
#define FONT_ROW 7
#define FONT_LARGE 16
enum { TEXT_LABEL = 0, TEXT_VALUE = 1 };
/* tab 0 = Beeld (capture-fitted origins above), tab 1 = Geluid: entries
 * follow the catalogue's default-flag visible order (rows 0..11). Label
 * x uses the shared row-rect rule (49 type-2/4, 79 slider), y = row_y-2;
 * type-2 values are centered at x=577 by font7 advance (x = 577 -
 * advance/2, measured on the shipped pack; "Uit" advance 48 reproduces
 * the fitted Beeld x=553 exactly), y = row_y-3; slider digits font16 at
 * x=659, y = row_y-6. Strings are the dut langprofile resolutions;
 * initial values are the dated settingsDB currents (atmos 0, sound
 * mode digital 1, dtsvx 0, surround 0, sound output 1, AVL mode 1,
 * subwoofer 1, digital out 1, delay 0). Non-default ui.geluid_flags
 * masks shift visible rows and misalign these static blobs (documented
 * limitation; structural paint follows the resolver). */
static const struct settings_text_entry {
    unsigned char row, kind, font;
    unsigned char r, g, b;
    const char *text;
    int x, y;
    unsigned char tab;
} SETTINGS_TEXT[] = {
    { 0, TEXT_LABEL, FONT_ROW, 255, 255, 255, "Modus", 49, 184, 0 },
    { 1, TEXT_LABEL, FONT_ROW, 255, 255, 255, "Contrast", 79, 254, 0 },
    { 2, TEXT_LABEL, FONT_ROW, 255, 255, 255, "Helderheid", 79, 324, 0 },
    { 3, TEXT_LABEL, FONT_ROW, 255, 255, 255, "Scherpte", 79, 394, 0 },
    { 4, TEXT_LABEL, FONT_ROW, 255, 255, 255, "Kleur", 79, 464, 0 },
    { 5, TEXT_LABEL, FONT_ROW, 255, 255, 255, "Energiebesparing", 49, 534, 0 },
    { 6, TEXT_LABEL, FONT_LARGE, 170, 170, 170, "Beeld zoomen", 51, 602, 0 },
    { 7, TEXT_LABEL, FONT_ROW, 255, 255, 255, "Virtual HDR", 49, 674, 0 },
    { 8, TEXT_LABEL, FONT_ROW, 255, 255, 255, "Geavanceerde instellinge", 49, 744, 0 },
    { 0, TEXT_VALUE, FONT_ROW, 255, 255, 255, "Natuurlijk", 493, 183, 0 },
    { 1, TEXT_VALUE, FONT_LARGE, 255, 255, 255, "95", 659, 250, 0 },
    { 2, TEXT_VALUE, FONT_LARGE, 255, 255, 255, "50", 659, 320, 0 },
    { 3, TEXT_VALUE, FONT_LARGE, 255, 255, 255, "50", 659, 390, 0 },
    { 4, TEXT_VALUE, FONT_LARGE, 255, 255, 255, "60", 659, 460, 0 },
    { 5, TEXT_VALUE, FONT_ROW, 255, 255, 255, "Uit", 553, 533, 0 },
    { 6, TEXT_VALUE, FONT_ROW, 170, 170, 170, "Auto", 536, 605, 0 },
    { 7, TEXT_VALUE, FONT_ROW, 255, 255, 255, "Aan", 545, 673, 0 },
    /* Geluid tab (tab 1): labels in visible-row order. */
    { 0, TEXT_LABEL, FONT_ROW, 255, 255, 255, "Dolby Atmos", 49, 184, 1 },
    { 1, TEXT_LABEL, FONT_ROW, 255, 255, 255, "Modus", 49, 254, 1 },
    { 2, TEXT_LABEL, FONT_ROW, 255, 255, 255, "DTS Virtual:X", 49, 324, 1 },
    { 3, TEXT_LABEL, FONT_ROW, 255, 255, 255, "Surround Sound", 49, 394, 1 },
    { 4, TEXT_LABEL, FONT_ROW, 255, 255, 255, "Audio-link", 49, 464, 1 },
    { 5, TEXT_LABEL, FONT_ROW, 255, 255, 255, "Geluidsuitgang", 49, 534, 1 },
    { 6, TEXT_LABEL, FONT_ROW, 255, 255, 255, "AVL", 49, 604, 1 },
    { 7, TEXT_LABEL, FONT_ROW, 255, 255, 255, "Subwoofer", 49, 674, 1 },
    { 8, TEXT_LABEL, FONT_ROW, 255, 255, 255, "Dolby Digital Prefer", 49, 744, 1 },
    { 9, TEXT_LABEL, FONT_ROW, 255, 255, 255, "Audio Delay", 79, 814, 1 },
    { 10, TEXT_LABEL, FONT_ROW, 255, 255, 255, "Digital Audio Output", 49, 884, 1 },
    { 11, TEXT_LABEL, FONT_ROW, 255, 255, 255, "Geavanceerde instellinge", 49, 954, 1 },
    /* Geluid current values (dated settingsDB currents, dut). */
    { 0, TEXT_VALUE, FONT_ROW, 255, 255, 255, "Uit", 553, 183, 1 },
    { 1, TEXT_VALUE, FONT_ROW, 255, 255, 255, "Smart", 526, 253, 1 },
    { 2, TEXT_VALUE, FONT_ROW, 255, 255, 255, "Uit", 553, 323, 1 },
    { 3, TEXT_VALUE, FONT_ROW, 255, 255, 255, "Uit", 553, 393, 1 },
    { 5, TEXT_VALUE, FONT_ROW, 255, 255, 255, "S/PDIF", 521, 533, 1 },
    { 6, TEXT_VALUE, FONT_ROW, 255, 255, 255, "Normaal", 503, 603, 1 },
    { 7, TEXT_VALUE, FONT_ROW, 255, 255, 255, "Aan", 544, 673, 1 },
    { 8, TEXT_VALUE, FONT_ROW, 255, 255, 255, "Uit", 553, 743, 1 },
    { 10, TEXT_VALUE, FONT_ROW, 255, 255, 255, "Dolby D", 508, 883, 1 },
    { 9, TEXT_VALUE, FONT_LARGE, 255, 255, 255, "0", 659, 810, 1 },
    /* Advanced Sound tab (tab 2): labels in default-flag visible order
     * (slots 0,1,2,4,5,6,7,8,9). Origins follow the same shared-row
     * rules as Geluid; currents are the dated-DB defaults above,
     * re-rendered centered at text load (adv_apply_currents). The
     * slot-6 label is the firmware's HEADPHONE_LINEOUT+LINEOUT concat;
     * only the first component's dut text is static here (concat
     * unresolved, re-rendered values carry the full selection). */
    { 0, TEXT_LABEL, FONT_ROW, 255, 255, 255, "Equalizer", 49, 184, 2 },
    { 1, TEXT_LABEL, FONT_ROW, 255, 255, 255, "Dynamic Bass", 49, 254, 2 },
    { 2, TEXT_LABEL, FONT_ROW, 255, 255, 255, "Bass Gain", 79, 324, 2 },
    { 3, TEXT_LABEL, FONT_ROW, 255, 255, 255, "Geluidsmode", 49, 394, 2 },
    { 4, TEXT_LABEL, FONT_ROW, 255, 255, 255, "Digitaal uit", 49, 464, 2 },
    { 5, TEXT_LABEL, FONT_ROW, 255, 255, 255, "Hoofdtelefoon volume", 49, 534, 2 },
    { 6, TEXT_LABEL, FONT_ROW, 255, 255, 255, "Hoofdtelefoon volume", 79, 604, 2 },
    { 7, TEXT_LABEL, FONT_ROW, 255, 255, 255, "Balans", 79, 674, 2 },
    { 8, TEXT_LABEL, FONT_ROW, 255, 255, 255, "Standaard", 49, 744, 2 },
    { 1, TEXT_VALUE, FONT_ROW, 255, 255, 255, "Uit", 553, 253, 2 },
    { 3, TEXT_VALUE, FONT_ROW, 255, 255, 255, "Stereo", 522, 393, 2 },
    { 4, TEXT_VALUE, FONT_ROW, 255, 255, 255, "Automatisch", 468, 463, 2 },
    { 5, TEXT_VALUE, FONT_ROW, 255, 255, 255, "Hoofdtelefoon volume", 382, 533, 2 },
    { 2, TEXT_VALUE, FONT_LARGE, 255, 255, 255, "0", 659, 320, 2 },
    { 6, TEXT_VALUE, FONT_LARGE, 255, 255, 255, "20", 659, 600, 2 },
    { 7, TEXT_VALUE, FONT_LARGE, 255, 255, 255, "0", 659, 670, 2 },
    /* System tab (tab 3): menu labels in default-flag visible order.
     * ACCESSIBILITY dut truncated to the 446px label box (adv 433),
     * mirroring the picture row-8 truncation precedent. */
    { 0, TEXT_LABEL, FONT_ROW, 255, 255, 255, "CI Module", 49, 184, 3 },
    { 1, TEXT_LABEL, FONT_ROW, 255, 255, 255, "Taal", 49, 254, 3 },
    { 2, TEXT_LABEL, FONT_ROW, 255, 255, 255, "Privacy", 49, 324, 3 },
    { 3, TEXT_LABEL, FONT_ROW, 255, 255, 255, "Ouderlijk toezicht", 49, 394, 3 },
    { 4, TEXT_LABEL, FONT_ROW, 255, 255, 255, "Datum/tijd", 49, 464, 3 },
    { 5, TEXT_LABEL, FONT_ROW, 255, 255, 255, "Bronnen", 49, 534, 3 },
    { 6, TEXT_LABEL, FONT_ROW, 255, 255, 255, "Instellingen voor gehandi", 49, 604, 3 },
    { 7, TEXT_LABEL, FONT_ROW, 255, 255, 255, "Netflix", 49, 674, 3 },
    { 8, TEXT_LABEL, FONT_ROW, 255, 255, 255, "Interactieve Samba TV", 49, 744, 3 },
    { 9, TEXT_LABEL, FONT_ROW, 255, 255, 255, "Apparaatinstellingen", 49, 814, 3 },
    { 10, TEXT_LABEL, FONT_ROW, 255, 255, 255, "Voice Assistant", 49, 884, 3 },
    { 11, TEXT_LABEL, FONT_ROW, 255, 255, 255, "Meer...", 49, 954, 3 },
    /* Installation tab (tab 4): menu labels in default visible order
     * (16 rows; rows past the panel bottom overflow — list scrolling
     * is the existing deferred navigation item). */
    { 0, TEXT_LABEL, FONT_ROW, 255, 255, 255, "TKGS Installation", 49, 184, 4 },
    { 1, TEXT_LABEL, FONT_ROW, 255, 255, 255, "Fransat", 49, 254, 4 },
    { 2, TEXT_LABEL, FONT_ROW, 255, 255, 255, "Automatische kanaalscan", 49, 324, 4 },
    { 3, TEXT_LABEL, FONT_ROW, 255, 255, 255, "Manuele Kanaalscan", 49, 394, 4 },
    { 4, TEXT_LABEL, FONT_ROW, 255, 255, 255, "Netwerk Zoeken", 49, 464, 4 },
    { 5, TEXT_LABEL, FONT_ROW, 255, 255, 255, "Analoge fijnafstemming", 49, 534, 4 },
    { 6, TEXT_LABEL, FONT_ROW, 255, 255, 255, "Satellietinstellingen", 49, 604, 4 },
    { 7, TEXT_LABEL, FONT_ROW, 255, 255, 255, "Installatie-instellingen", 49, 674, 4 },
    { 8, TEXT_LABEL, FONT_ROW, 255, 255, 255, "Wis dienstenlijst", 49, 744, 4 },
    { 9, TEXT_LABEL, FONT_ROW, 255, 255, 255, "Het PIN-nummer wijzigen", 49, 814, 4 },
    { 10, TEXT_LABEL, FONT_ROW, 255, 255, 255, "Actief netwerk selecteren", 49, 884, 4 },
    { 11, TEXT_LABEL, FONT_ROW, 255, 255, 255, "Zenderlijst exporteren naar USB", 49, 954, 4 },
    { 12, TEXT_LABEL, FONT_ROW, 255, 255, 255, "Zenderlijst importeren van USB", 49, 1024, 4 },
    { 13, TEXT_LABEL, FONT_ROW, 255, 255, 255, "Polsat Home Transponder", 49, 1094, 4 },
    { 14, TEXT_LABEL, FONT_ROW, 255, 255, 255, "Signaalinformatie", 49, 1164, 4 },
    { 15, TEXT_LABEL, FONT_ROW, 255, 255, 255, "Eerste Installatie", 49, 1234, 4 },
    /* Equalizer dialog (tab 5): MODE label/value + five band sliders. */
    { 0, TEXT_LABEL, FONT_ROW, 255, 255, 255, "Modus", 49, 184, 5 },
    { 1, TEXT_LABEL, FONT_ROW, 255, 255, 255, "120Hz", 79, 254, 5 },
    { 2, TEXT_LABEL, FONT_ROW, 255, 255, 255, "500Hz", 79, 324, 5 },
    { 3, TEXT_LABEL, FONT_ROW, 255, 255, 255, "1.5KHz", 79, 394, 5 },
    { 4, TEXT_LABEL, FONT_ROW, 255, 255, 255, "5.0KHz", 79, 464, 5 },
    { 5, TEXT_LABEL, FONT_ROW, 255, 255, 255, "10.0KHz", 79, 534, 5 },
    { 0, TEXT_VALUE, FONT_ROW, 255, 255, 255, "Gebruiker", 492, 183, 5 },
    { 1, TEXT_VALUE, FONT_LARGE, 255, 255, 255, "0", 659, 250, 5 },
    { 2, TEXT_VALUE, FONT_LARGE, 255, 255, 255, "0", 659, 320, 5 },
    { 3, TEXT_VALUE, FONT_LARGE, 255, 255, 255, "0", 659, 390, 5 },
    { 4, TEXT_VALUE, FONT_LARGE, 255, 255, 255, "0", 659, 460, 5 },
    { 5, TEXT_VALUE, FONT_LARGE, 255, 255, 255, "0", 659, 530, 5 },
    /* AI-sound confirmation prompt (tab 6): dut text, adv 892 on the
     * shipped font7; painted over a plain panel-red box (reconstruction
     * scaffolding, vendor AutoMessagePrompt pixels not recovered). */
    { 0, TEXT_VALUE, FONT_ROW, 255, 255, 255,
      "AI on Sound wordt uitgeschakeld. Wilt u doorgaan ?", 0, 560, 6 },
    /* Netwerk tab (tab 7): labels in the default-provider visible
     * order (state wireless, no saved profile/WPS/wake: slots
     * 0,1,4,5). Other provider states shift rows and misalign these
     * static blobs (documented limitation, same class as flags). */
    { 0, TEXT_LABEL, FONT_ROW, 255, 255, 255, "Uitzending type", 49, 184, 7 },
    { 1, TEXT_LABEL, FONT_ROW, 255, 255, 255, "Draadloosnetwerk zoeken", 49, 254, 7 },
    { 2, TEXT_LABEL, FONT_ROW, 255, 255, 255, "Snelheidstest internet", 49, 324, 7 },
    { 3, TEXT_LABEL, FONT_ROW, 255, 255, 255, "Geavanceerde instellinge", 49, 394, 7 },
    { 0, TEXT_VALUE, FONT_ROW, 255, 255, 255, "Draadloos", 490, 183, 7 },
    /* Bluetooth select (tab 8): mode label + DISABLED/ENABLED value
     * (re-rendered centered on toggle; device names are dynamic
     * canvases rendered at screen enter). */
    { 0, TEXT_LABEL, FONT_ROW, 255, 255, 255, "Audio-link", 49, 184, 8 },
    { 0, TEXT_VALUE, FONT_ROW, 255, 255, 255, "Uitgeschakeld", 455, 183, 8 },
    /* Installation settings (tab 11): standby search + dynamic
     * channel update, binary values re-rendered centered on edit. */
    { 0, TEXT_LABEL, FONT_ROW, 255, 255, 255, "Stand-bymodus zoekopdracht", 49, 184, 11 },
    { 0, TEXT_VALUE, FONT_ROW, 255, 255, 255, "Uit", 455, 183, 11 },
    { 0, TEXT_LABEL, FONT_ROW, 255, 255, 255, "Dynamische kanaal update", 49, 254, 11 },
    { 0, TEXT_VALUE, FONT_ROW, 255, 255, 255, "Uitgeschakeld", 455, 253, 11 },
    /* First-time installation confirm prompt (tab 14, STANDARD
     * variant texts; DVR/NO_TUNER variants deferred). */
    { 0, TEXT_LABEL, FONT_ROW, 255, 255, 255, "Wilt u alle kanalen en instellingen voor eerste installatie wissen?", 49, 184, 14 },
    { 0, TEXT_LABEL, FONT_ROW, 255, 255, 255, "De TV wordt gereset", 49, 254, 14 },
    /* TKGS settings (tab 15): dut profile carries the English
     * strings for these keys. */
    { 0, TEXT_LABEL, FONT_ROW, 255, 255, 255, "Start Update", 49, 184, 15 },
    { 0, TEXT_LABEL, FONT_ROW, 255, 255, 255, "Operating Mode", 49, 254, 15 },
    { 0, TEXT_VALUE, FONT_ROW, 255, 255, 255, "Automatic", 455, 253, 15 },
    { 0, TEXT_LABEL, FONT_ROW, 255, 255, 255, "Update Frequency", 49, 324, 15 },
    { 0, TEXT_LABEL, FONT_ROW, 255, 255, 255, "Preferred List", 49, 394, 15 },
    { 0, TEXT_VALUE, FONT_ROW, 255, 255, 255, "-", 455, 393, 15 },
    { 0, TEXT_LABEL, FONT_ROW, 255, 255, 255, "Reset List Version", 49, 464, 15 },
    { 0, TEXT_VALUE, FONT_ROW, 255, 255, 255, "0", 455, 463, 15 },
    /* Fransat menu (tab 16). */
    { 0, TEXT_LABEL, FONT_ROW, 255, 255, 255, "Ouderlijk toezicht", 49, 184, 16 },
    { 0, TEXT_LABEL, FONT_ROW, 255, 255, 255, "Systeeminformatie", 49, 254, 16 },
    { 0, TEXT_LABEL, FONT_ROW, 255, 255, 255, "Ontvangst informatie", 49, 324, 16 },
    { 0, TEXT_LABEL, FONT_ROW, 255, 255, 255, "CAS-module", 49, 394, 16 },
    { 0, TEXT_LABEL, FONT_ROW, 255, 255, 255, "Upgrade", 49, 464, 16 },
    /* PIN change (tab 17): new + confirm masked entries. */
    { 0, TEXT_LABEL, FONT_ROW, 255, 255, 255, "Nieuwe PIN", 49, 184, 17 },
    { 0, TEXT_VALUE, FONT_ROW, 255, 255, 255, "-", 455, 183, 17 },
    { 0, TEXT_LABEL, FONT_ROW, 255, 255, 255, "Bevestigen", 49, 254, 17 },
    { 0, TEXT_VALUE, FONT_ROW, 255, 255, 255, "-", 455, 253, 17 },
    /* Satellite settings (tab 18). */
    { 0, TEXT_LABEL, FONT_ROW, 255, 255, 255, "Satellietlijst", 49, 184, 18 },
    { 0, TEXT_LABEL, FONT_ROW, 255, 255, 255, "Antenne installatie", 49, 254, 18 },
    { 0, TEXT_LABEL, FONT_ROW, 255, 255, 255, "Sat Omroeplijst", 49, 324, 18 },
    { 0, TEXT_LABEL, FONT_ROW, 255, 255, 255, "Tuner configuratie", 49, 394, 18 },
    /* Antenna type (tab 20). */
    { 0, TEXT_LABEL, FONT_ROW, 255, 255, 255, "Antennetype", 49, 184, 20 },
    { 0, TEXT_VALUE, FONT_ROW, 255, 255, 255, "Direct", 455, 183, 20 },
    { 0, TEXT_LABEL, FONT_ROW, 255, 255, 255, "Versie", 49, 254, 20 },
    { 0, TEXT_VALUE, FONT_ROW, 255, 255, 255, "DiSEqC v1.0", 455, 253, 20 },
    /* Dual satellite cable (tab 21). */
    { 0, TEXT_LABEL, FONT_ROW, 255, 255, 255, "Tuner configuratie", 49, 184, 21 },
    { 0, TEXT_VALUE, FONT_ROW, 255, 255, 255, "Enkel", 455, 183, 21 },
    { 0, TEXT_VALUE, FONT_ROW, 255, 255, 255, "-", 455, 253, 21 },
    /* SatcoDX (tab 22). */
    { 0, TEXT_LABEL, FONT_ROW, 255, 255, 255, "Sat Omroeplijst opslaan", 49, 184, 22 },
    { 0, TEXT_LABEL, FONT_ROW, 255, 255, 255, "Sat Omroeplijst vernieuwen", 49, 254, 22 },
    /* Clear service list (tab 24): confirm prompt + result line. */
    { 0, TEXT_LABEL, FONT_ROW, 255, 255, 255, "Bent u er zeker van dat u alle kanalen wilt wissen?", 49, 184, 24 },
    { 0, TEXT_VALUE, FONT_ROW, 255, 255, 255, "-", 455, 253, 24 },
    /* Channel-list USB (tab 25): prompt line + result line. */
    { 0, TEXT_LABEL, FONT_ROW, 255, 255, 255, "Wachten a.u.b. ...", 49, 184, 25 },
    { 0, TEXT_VALUE, FONT_ROW, 255, 255, 255, "-", 455, 253, 25 },
    /* Transponder edit (tab 26). */
    { 0, TEXT_LABEL, FONT_ROW, 255, 255, 255, "Frequentie", 49, 184, 26 },
    { 0, TEXT_VALUE, FONT_ROW, 255, 255, 255, "0", 455, 183, 26 },
    { 0, TEXT_LABEL, FONT_ROW, 255, 255, 255, "Polarisatie", 49, 254, 26 },
    { 0, TEXT_VALUE, FONT_ROW, 255, 255, 255, "Horizontaal", 455, 253, 26 },
    { 0, TEXT_LABEL, FONT_ROW, 255, 255, 255, "Symboolfrequentie", 49, 324, 26 },
    { 0, TEXT_VALUE, FONT_ROW, 255, 255, 255, "0", 455, 323, 26 },
    /* Password dialog (tab 27): ENTER_PIN + entry + warning. */
    { 0, TEXT_LABEL, FONT_ROW, 255, 255, 255, "Voer PIN in", 49, 184, 27 },
    { 0, TEXT_VALUE, FONT_ROW, 255, 255, 255, "-", 455, 183, 27 },
    { 0, TEXT_VALUE, FONT_ROW, 255, 255, 255, "-", 455, 253, 27 },
};
#define SETTINGS_TEXT_COUNT (sizeof SETTINGS_TEXT / sizeof SETTINGS_TEXT[0])
_Static_assert(SETTINGS_TEXT_COUNT == SETTINGS_TEXT_MAX, "settings text table size");

/* Live tab title. The vendor picture-settings screen shows "Instellingen"
 * (SETTINGS default), not "Beeld": per-tab keys from updateGlyphAndTitle
 * apply on tab switches, which are not implemented — the freshly opened
 * dialog carries the SETTINGS default (verified against the corrected
 * capture: title ink x120..388, same per-glyph advance as our font-18
 * render, confirming the font choice). The string is the verified Dutch
 * profile entry for SETTINGS. Box (108,5,691,95) h90, font 18, white ink,
 * left aligned, as composed (tests/textbox_layout.c corpus). The dialog is
 * assumed at screen origin (panel records start at 0,0); the runtime
 * dynamic-center-align override is not modeled. Glyph ink inside the box
 * comes from the real font-18 bearings. */
#define SETTINGS_TITLE_TEXT "Instellingen"
#define SETTINGS_TITLE_X 108
#define SETTINGS_TITLE_Y 5
#define SETTINGS_TITLE_W 583
#define SETTINGS_TITLE_H 90

static int settings_row_y(int sel)
{
    return SETTINGS_ROW_Y0 + SETTINGS_ROW_PITCH * sel;
}

/* Geluid tab navigation over visible catalogue rows: sel is the visible
 * index (-1 = none), clamped at both ends. */
static int geluid_row_next(int sel, int dir, int count)
{
    int i;
    if (count <= 0)
        return -1;
    i = sel < 0 ? (dir > 0 ? 0 : count - 1) : sel + dir;
    if (i < 0)
        i = 0;
    if (i >= count)
        i = count - 1;
    return i;
}

/* ui.geluid_flags bitmask over oa_geluid_flags fields in declaration
 * order (bits 0..11 gates, 12 surround_alt, 13 dolby_mode_nonzero,
 * 14 bt_present, 15 bt_naming, 16 arc_present, 17 tv_label). Absent or
 * empty config keeps oa_geluid_flags_default(). */
static void geluid_flags_from_config(struct ctx *c)
{
    const char *s;
    unsigned mask;
    int *fields[] = {
        &c->geluid_flags.f_dolby_atmos, &c->geluid_flags.f_dolby,
        &c->geluid_flags.f_dtsvtx, &c->geluid_flags.f_strsrs,
        &c->geluid_flags.f_avl, &c->geluid_flags.f_bt,
        &c->geluid_flags.f_surround, &c->geluid_flags.f_subwoofer,
        &c->geluid_flags.f_ddprefer, &c->geluid_flags.f_audio_delay,
        &c->geluid_flags.f_digital_out, &c->geluid_flags.f_sound_output,
        &c->geluid_flags.surround_alt,
        &c->geluid_flags.dolby_mode_nonzero, &c->geluid_flags.bt_present,
        &c->geluid_flags.bt_naming, &c->geluid_flags.arc_present,
        &c->geluid_flags.tv_label,
    };
    (void)oa_geluid_flags_default(&c->geluid_flags);
    s = c->api->config_get(c->api->priv, "ui.geluid_flags", "");
    if (!s || !*s)
        return;
    mask = (unsigned)strtoul(s, NULL, 0);
    for (unsigned i = 0; i < sizeof fields / sizeof fields[0]; i++)
        *fields[i] = (mask >> i) & 1u;
}

static int settings_row_next(int sel, int dir)
{
    int i = sel < 0 ? (dir > 0 ? 0 : SETTINGS_ROW_COUNT - 1) : sel;
    if (sel >= 0) {
        do {
            i += dir;
        } while (i >= 0 && i < SETTINGS_ROW_COUNT && i == SETTINGS_ROW_DISABLED);
    }
    if (i < 0) i = 0;
    if (i >= SETTINGS_ROW_COUNT) i = SETTINGS_ROW_COUNT - 1;
    if (i == SETTINGS_ROW_DISABLED) i = sel < 0 ? 0 : sel;
    return i;
}

static void rail_slot(int focus, int i, int *x, int *y, int *w, int *h)
{
    int y0 = 211;
    for (int k = 0; k <= i; k++) {
        int focused = focus == k;
        int ww = focused ? 150 : 121;
        int hh = focused ? 150 : 120;
        int xx = focused ? 11 : 24;
        if (k == i) {
            *x = xx;
            *y = y0;
            *w = ww;
            *h = hh;
            return;
        }
        y0 += hh;
    }
}
static void card_slot(int i, int *x, int *y, int *w, int *h)
{
    *x = 209 + i * 190;
    *y = 478;
    *w = 171;
    *h = 95;
}
static int focus_rail(const struct ctx *c)
{
    return c->band == BAND_RAIL ? c->rail : -1;
}
static int inside(int x, int y, int rx, int ry, int rw, int rh)
{
    return x >= rx && y >= ry && x < rx + rw && y < ry + rh;
}
static int hit_at(struct ctx *c, int x, int y, int *band, int *index)
{
    int focus = focus_rail(c);
    for (int i = 0; i < 5; i++) {
        int rx = 0, ry = 0, rw = 0, rh = 0;
        rail_slot(focus, i, &rx, &ry, &rw, &rh);
        if (inside(x, y, rx, ry, rw, rh)) {
            if (band) *band = BAND_RAIL;
            if (index) *index = i;
            return 1;
        }
    }
    for (int i = 0; i < c->nc; i++) {
        int rx = 0, ry = 0, rw = 0, rh = 0;
        card_slot(i, &rx, &ry, &rw, &rh);
        if (inside(x, y, rx, ry, rw, rh)) {
            if (band) *band = BAND_CARDS;
            if (index) *index = i;
            return 1;
        }
    }
    return 0;
}

/* ------------------------------------------------------------------ paint */

static void paint_sources(struct ctx *c)
{
    const oa_ui_engine_iface *d = c->d;
    int W = 0, H = 0;
    if (!c || !d || d->info(&W, &H, NULL, NULL) != 0 || W <= 0 || H <= 0)
        return;
    /* DialogSourceSelection.svg 185 panel (0,0,780,1080) and the capture's
     * focused row at (18,152) with a 75 px pitch. Resource colours: the panel
     * is #BE1E2D (main_rectangle) and the row highlight #FE9419 (listboxrowFA);
     * p0/06 shows those with R/B swapped. The area outside the panel is
     * transparent so the video underneath stays visible, as on the set. */
    int cleared = d->clear_rgba(0, 0, 0, 0);
    if (cleared) return;
    d->fill(0, 0, SRC_PANEL_W, H, 190, 30, 45);
    d->fill(SRC_BAR_X, SRC_BAR_Y + c->src * SRC_ROW_PITCH, SRC_BAR_W, SRC_BAR_H,
            254, 148, 25);
    const oa_ui_icon *t = find_icon(c, "src_title");
    if (t)
        d->blit(62, 64, t->w, t->h, t->rgba);
    for (int i = 0; i < MAX_SOURCES; i++) {
        char name[16], focused_name[18];
        snprintf(name, sizeof name, "src_%d", i);
        snprintf(focused_name, sizeof focused_name, "src_%d_f", i);
        const oa_ui_icon *u = find_icon(c, name);
        const oa_ui_icon *f = find_icon(c, focused_name);
        const oa_ui_icon *g = i == c->src ? f : u;
        if (!g)
            continue;
        int x = SRC_TEXT[i].x, y = SRC_TEXT[i].y;
        /* The focused capture is 34/28 larger and the vendor keeps the text
         * bottom aligned, so the extra height grows upward. */
        if (i == c->src && u && f)
            y = SRC_TEXT[i].y + u->h - f->h;
        d->blit(x, y, g->w, g->h, g->rgba);
    }
    c->scene_painted = 1;
    if (d->present() != 0) {
        c->api->log(c->api->priv, OA_LOG_ERROR, "source-selection present failed");
        return;
    }
    c->api->log(c->api->priv, OA_LOG_INFO, "painted source selection: row %d", c->src);
}

static void paint_settings(struct ctx *c)
{
    const oa_ui_engine_iface *d = c->d;
    if (!c || !d)
        return;
    /* Captured Beeld state from p0/03, R/B-corrected: rail 0,180,176,660; top
     * setting tiles 0,240,1920,180; category row and the selected "Beeld"
     * caption 0,440,1920,260. The capture's (14,14,13) background is the
     * video plane/empty canvas, not a painted rect: keep the rest transparent
     * over the underlying layer, exactly like the vendor dialog. */
    if (d->clear_rgba(0, 0, 0, 0)) {
        c->api->log(c->api->priv, OA_LOG_ERROR, "settings clear failed");
        return;
    }
    const oa_ui_icon *top = find_icon(c, "settings_top");
    if (top)
        d->blit(0, 240, top->w, top->h, top->rgba);
    const oa_ui_icon *cat = find_icon(c, "settings_cat");
    if (cat)
        d->blit(0, 440, cat->w, cat->h, cat->rgba);
    const oa_ui_icon *rail = find_icon(c, "settings_rail");
    if (rail)
        d->blit(0, 180, rail->w, rail->h, rail->rgba);
    c->scene_painted = 1;
    if (d->present() != 0) {
        c->api->log(c->api->priv, OA_LOG_ERROR, "settings present failed");
        return;
    }
    c->api->log(c->api->priv, OA_LOG_INFO, "painted captured picture-settings state");
}

/* p0/03 picture-shortcut row, driven by the JSON ui.menu picture branch.
 * The card cutouts are the vendor's own pixels; the row origin/pitch and the
 * 300 ms scale come from the checked JSON layout and launcher_anim. The lab
 * ui.sub_sel/ui.sub_progress knobs select a card and sample the animation. */
static const struct {
    const char *key, *asset, *clean;
} SUB_CARDS[] = {
    { "MODE", "sublauncher_card_0", "sublauncher_card_0_bg" },
    { "ENERGY_SAVING", "sublauncher_card_1", "sublauncher_card_1_bg" },
    { "PICTURE_ZOOM", "sublauncher_card_2", "sublauncher_card_2_bg" },
};

/* The p0/03 picture-shortcut state is also the fallback when the persisted
 * state has no valid index. Vendor values visible in the oracle capture. */
static int sub_card_for_item(const char *key)
{
    for (unsigned i = 0; i < sizeof SUB_CARDS / sizeof SUB_CARDS[0]; i++)
        if (!strcmp(SUB_CARDS[i].key, key)) return (int)i;
    return -1;
}

/* A string-valued "values" field is a firmware source marker, not a value
 * list: system rows -> sleep_timer_values etc. Those lists are decoded
 * elsewhere; do not render or cycle the marker itself. MODE's list is now
 * explicit (the PictureModeNameProvider table), but old documents may still
 * carry the picture_modes marker. */
static int sub_values_dynamic(const struct oa_menu_item *item)
{
    if (item->dynamic) return 1;
    if (item->value_count != 1) return 0;
    const char *v = item->values[0].key;
    return !strcmp(v, "picture_modes") || !strcmp(v, "sleep_timer_values") ||
           !strcmp(v, "auto_tv_off_values") || !strcmp(v, "languages") ||
           !strcmp(v, "favourite_lists");
}

static int sub_default_value_index(const struct oa_menu_item *item)
{
    const char *want = NULL;
    if (!strcmp(item->key, "ENERGY_SAVING")) want = "MAXIMUM_STR";
    else if (!strcmp(item->key, "PICTURE_ZOOM")) want = "ZOOM_MODE_16_9";
    if (!want) return -1;
    for (unsigned i = 0; i < item->value_count; i++)
        if (!strcmp(item->values[i].key, want)) return (int)i;
    return item->value_count ? 0 : -1;
}

/* Stored picture/zoom/energy values are the vendor SettingValue ids, not
 * the JSON array position. Map both ways; an absent id falls back to the
 * array position for old documents that predate the ids. */
static int sub_index_for_id(const struct oa_menu_item *item, int id)
{
    if (!item || id < 0) return -1;
    for (unsigned i = 0; i < item->value_count; i++)
        if (item->values[i].id == id) return (int)i;
    return -1;
}

static int sub_stored_id(const struct oa_menu_item *item, int index)
{
    if (!item || index < 0 || (unsigned)index >= item->value_count)
        return -1;
    return item->values[index].id >= 0 ? item->values[index].id : index;
}

static const struct oa_menu_item *sub_item_for_key(
    const struct oa_menu_branch *b, const char *key)
{
    if (!b) return NULL;
    for (unsigned i = 0; i < b->item_count; i++)
        if (!strcmp(b->items[i].key, key)) return &b->items[i];
    return NULL;
}

static int sub_value_index(struct ctx *c, const struct oa_menu_item *item,
                           int card)
{
    if (!item || !item->value_count || card < 0 ||
        sub_values_dynamic(item))
        return -1;
    int index = c->sub_value[card];
    if (index < 0 || (unsigned)index >= item->value_count) {
        index = sub_default_value_index(item);
        if (index < 0) index = 0;
        c->sub_value[card] = index;
    }
    return index;
}

static const char *sub_value_key(struct ctx *c,
                                 const struct oa_menu_item *item, int card)
{
    int index = sub_value_index(c, item, card);
    if (index >= 0) return item->values[index].key;
    /* An old document may still carry the picture_modes marker; the p0/03
     * capture value remains the fallback. */
    if (!strcmp(item->key, "MODE")) return "NATURAL";
    return NULL;
}

static void sub_values_default(struct ctx *c)
{
    c->sub_value[0] = 1;  /* NATURAL, picture_modes index 1 */
    c->sub_value[1] = 3;  /* MAXIMUM_STR */
    c->sub_value[2] = 1;  /* ZOOM_MODE_16_9 */
}

static void sub_text_free(struct ctx *c);

/* Firmware identity: InputManager::setCurrentExtSrc stores the external
 * interface index and calls UserPreferences::setCurrentSource(index+1);
 * NovoPictureSettings::getPictureSettingsIndexForCurrentSource returns the
 * same index+1 for external sources and 0 for the tuner. So the persisted
 * m_current_source is the picture-configuration index. An explicit
 * picture.source config value is a diagnostic override only. */
static int picture_source_now(struct ctx *c)
{
    const char *override = c->api->config_get(c->api->priv,
                                              "picture.source", "");
    if (override && override[0]) {
        int v = atoi(override);
        if (v >= 0 && v < 20) return v;
    }
    int source = -1;
    if (c->settings &&
        c->settings->get_int("m_current_source", &source) == 0 &&
        source >= 0 && source < 20)
        return source;
    return 0; /* TV/tuner fallback */
}

/* Refresh the card values for an explicit picture-configuration index. The
 * stored fields are vendor SettingValue ids; use the JSON menu branch as the
 * id->index map and keep the current default when an id is unknown. */
static void picture_sync_index(struct ctx *c, int source,
                               const struct oa_menu_branch *held_branch)
{
    if (!c->picture || source < 0 || source >= 20) return;
    c->picture_source = source;
    const oa_ui_menu_iface *menu = NULL;
    const struct oa_menu_branch *b = held_branch;
    if (!b) {
        menu = c->api->lookup(c->api->priv, OA_SVC_UI_MENU, 1);
        const struct oa_menu_dialog *md =
            menu ? menu->dialog("sub_launcher") : NULL;
        b = md ? menu->branch(md, 2) : NULL;
    }
    const struct oa_menu_item *mi = sub_item_for_key(b, "MODE");
    const struct oa_menu_item *me = sub_item_for_key(b, "ENERGY_SAVING");
    const struct oa_menu_item *mz = sub_item_for_key(b, "PICTURE_ZOOM");
    int v;
    if (c->picture->get_mode(c->picture_source, &v) == 0) {
        int index = mi ? sub_index_for_id(mi, v) : -1;
        if (index >= 0) c->sub_value[0] = index;
    }
    if (c->picture->get_zoom(c->picture_source, &v) == 0) {
        int index = mz ? sub_index_for_id(mz, v) : -1;
        if (index >= 0) c->sub_value[2] = index;
    }
    int mode = c->sub_value[0] >= 0 ? c->sub_value[0] : 1;
    int mode_id = mi ? sub_stored_id(mi, mode) : mode;
    if (c->picture->get_energy(c->picture_source, mode_id, 0, &v) == 0) {
        int index = me ? sub_index_for_id(me, v) : -1;
        if (index >= 0) c->sub_value[1] = index;
    }
    if (menu) c->api->release(c->api->priv, OA_SVC_UI_MENU);
    sub_text_free(c);
}

/* Refresh using the persisted current source. */
static void picture_sync(struct ctx *c)
{
    if (c->picture) picture_sync_index(c, picture_source_now(c), NULL);
}

/* Persist one card's vendor SettingValue id through NovoPictureSettings'
 * UserPreferences picture-configuration store. The UI keeps the new value
 * even when the database is read-only; the write failure is logged. */
static void picture_commit(struct ctx *c, int card, int value,
                           const struct oa_menu_branch *held_branch)
{
    if (!c->picture) return;
    if (c->picture_source < 0 || c->picture_source >= 20)
        c->picture_source = picture_source_now(c);
    int rc;
    if (card == 0) {
        rc = c->picture->set_mode(c->picture_source, value);
        if (rc == 0)
            picture_sync_index(c, c->picture_source, held_branch);
    } else if (card == 1) {
        int mode_index = c->sub_value[0] >= 0 ? c->sub_value[0] : 1;
        const struct oa_menu_item *mi =
            sub_item_for_key(held_branch, "MODE");
        int mode = mi ? sub_stored_id(mi, mode_index) : mode_index;
        rc = c->picture->set_energy(c->picture_source, mode, 0, value);
    } else if (card == 2) {
        rc = c->picture->set_zoom(c->picture_source, value);
    } else {
        return;
    }
    if (rc)
        c->api->log(c->api->priv, OA_LOG_WARN,
                    "picture: write card %d value %d failed (%d)",
                    card, value, rc);
}

static const uint8_t sub_white[4] = { 255, 255, 255, 255 };

/* Ink bounds relative to the pen, with a margin so negative bearings do not
 * clip. Font3/font12 are the vendor card fonts (ink boxes match p0/03). */
static int sub_text_ink(const struct oa_bitmap_font *font, const char *text,
                        int *x0, int *y0, int *w, int *h)
{
    unsigned char *scratch = calloc(1024u * 200u, 4);
    if (!scratch) return ENOMEM;
    oa_canvas cv = { scratch, 1024, 200 };
    int rc = oa_font_text_draw(&cv, font, text, 60, 60, sub_white, 0, NULL);
    if (rc) {
        free(scratch);
        return rc;
    }
    int minx = 1024, miny = 200, maxx = -1, maxy = -1;
    for (int y = 0; y < 200; y++)
        for (int x = 0; x < 1024; x++)
            if (scratch[((size_t)y * 1024 + x) * 4 + 3]) {
                if (x < minx) minx = x;
                if (y < miny) miny = y;
                if (x > maxx) maxx = x;
                if (y > maxy) maxy = y;
            }
    free(scratch);
    if (maxx < 0) return ENOENT;
    *x0 = minx - 60;
    *y0 = miny - 60;
    *w = maxx - minx + 1;
    *h = maxy - miny + 1;
    return 0;
}

static int sub_text_draw(oa_canvas *cv, const struct oa_bitmap_font *font,
                         const char *text, int pen_y)
{
    /* Center the rendered ink in the card. This is language-neutral: a longer
     * translation grows symmetrically and clips at both card edges instead of
     * using a Dutch-fitted offset. */
    int x0 = 0, y0 = 0, w = 0, h = 0;
    int rc = sub_text_ink(font, text, &x0, &y0, &w, &h);
    if (rc) return rc;
    int pen_x = (cv->width - w) / 2 - x0;
    return oa_font_text_draw(cv, font, text, pen_x, pen_y, sub_white, 0, NULL);
}

static int sub_text_localized(oa_canvas *cv, const struct oa_bitmap_font *font,
                              const oa_i18n_iface *i18n, const char *key,
                              const char *locale, int pen_y)
{
    char clean[256], visual[256];
    const char *loc = locale ? locale : i18n->current_locale();
    const char *text = i18n->translate(key, loc);
    if (oa_langprofile_sanitize(text, clean, sizeof clean) != 0) return EINVAL;
    /* The Hebrew profile values are already stored in visual order (e.g.
     * MODE is 'בצמ', the display form of 'מצב'). Dictionary::ArabicShaping
     * converts them to logical order for the vendor's RTL text engine, whose
     * layout restores the stored visual order. This renderer draws LTR, so it
     * must use the stored order directly and must not reverse it again.
     * Arabic/Persian values are stored logical and pre-shaped, so those need
     * the run reorder before LTR drawing. */
    text = clean;
    if (loc && (!strcmp(loc, "ara") || !strcmp(loc, "per")) &&
        oa_langprofile_visual_order(clean, visual, sizeof visual) == 0)
        text = visual;
    return sub_text_draw(cv, font, text, pen_y);
}

/* Render the three localized label/value pairs into card-sized transparent
 * blobs. The label/value pen lines are fixed from the captured reference
 * strings; localized ink heights then vary with the font exactly like the
 * vendor. A missing glyph falls back to English, then the ASCII key. */
static int sub_text_build(struct ctx *c, const struct oa_menu_branch *b)
{
    if (!c->i18n || !c->sub_fonts_on || !b || b->item_count < 3)
        return EINVAL;
    const char *locale = c->i18n->current_locale();
    if (!locale) return EINVAL;
    int x0, y0, w, h;
    if (sub_text_ink(&c->sub_font, "Modus", &x0, &y0, &w, &h))
        return EINVAL;
    int label_pen = 19 - y0;
    if (sub_text_ink(&c->sub_value_font, "Natuurlijk", &x0, &y0, &w, &h))
        return EINVAL;
    int value_pen = 76 - y0;
    unsigned char *blobs[3] = { NULL, NULL, NULL };
    for (unsigned i = 0; i < 3; i++) {
        const char *key = b->items[i].key;
        int card = sub_card_for_item(key);
        if (card < 0) goto fail;
        const char *value_key = sub_value_key(c, &b->items[i], card);
        if (!value_key) goto fail;
        unsigned char *rgba = calloc(240u * 130u, 4);
        if (!rgba) goto fail;
        oa_canvas cv = { rgba, 240, 130 };
        int rc = sub_text_localized(&cv, &c->sub_font, c->i18n, key, locale,
                                    label_pen);
        if (rc) rc = sub_text_localized(&cv, &c->sub_font, c->i18n, key, "eng",
                                        label_pen);
        if (rc) rc = sub_text_draw(&cv, &c->sub_font, key, label_pen);
        if (rc) { free(rgba); goto fail; }
        rc = sub_text_localized(&cv, &c->sub_value_font, c->i18n, value_key,
                                locale, value_pen);
        if (rc) rc = sub_text_localized(&cv, &c->sub_value_font, c->i18n,
                                        value_key, "eng", value_pen);
        if (rc) rc = sub_text_draw(&cv, &c->sub_value_font, value_key,
                                   value_pen);
        if (rc) { free(rgba); goto fail; }
        blobs[i] = rgba;
    }
    sub_text_free(c);
    for (unsigned i = 0; i < 3; i++) {
        c->sub_text[i].rgba = blobs[i];
        c->sub_text[i].w = 240;
        c->sub_text[i].h = 130;
    }
    snprintf(c->sub_text_locale, sizeof c->sub_text_locale, "%s", locale);
    c->sub_text_ready = 1;
    return 0;
fail:
    for (unsigned i = 0; i < 3; i++) free(blobs[i]);
    return EINVAL;
}

static uint32_t sub_now(struct ctx *c)
{
    return c->clock ? c->clock->now_ms() : (uint32_t)now_ms();
}

static uint32_t sub_elapsed(struct ctx *c, uint32_t now, uint32_t before)
{
    return c->clock ? c->clock->elapsed(now, before) : now - before;
}

static void sub_tick_cb(void *ud)
{
    struct ctx *c = ud;
    if (!c) return;
    if (c->screen != SCREEN_SUBLAUNCHER || !c->d) {
        c->sub_anim_live = 0;
        if (c->sub_tick) {
            c->api->timer_del(c->api->priv, c->sub_tick);
            c->sub_tick = 0;
        }
        return;
    }
    uint32_t elapsed = sub_elapsed(c, sub_now(c), c->sub_anim_start);
    if (elapsed >= 300) {
        c->sub_anim_live = 0;
        c->sub_progress = 1.0f;
        if (c->sub_tick) {
            c->api->timer_del(c->api->priv, c->sub_tick);
            c->sub_tick = 0;
        }
        paint(c);
        return;
    }
    paint(c);
}

static void sub_tick_start(struct ctx *c)
{
    if (c->sub_tick) return;
    c->sub_tick = c->api->timer_add(c->api->priv, 10, 10, sub_tick_cb, c);
}

static void paint_sub_launcher(struct ctx *c)
{
    if (!c || !c->d) return;
    const oa_ui_engine_iface *d = c->d;
    d->clear(13, 14, 14);
    const oa_ui_icon *top = find_icon(c, "settings_top");
    if (top) d->blit(0, 240, top->w, top->h, top->rgba);
    const oa_ui_icon *cat = find_icon(c, "settings_cat");
    if (cat) d->blit(0, 440, cat->w, cat->h, cat->rgba);
    const oa_ui_icon *rail = find_icon(c, "settings_rail");
    if (rail) d->blit(0, 180, rail->w, rail->h, rail->rgba);

    const oa_ui_menu_iface *menu =
        c->api->lookup(c->api->priv, OA_SVC_UI_MENU, 1);
    const struct oa_menu_dialog *md = menu ? menu->dialog("sub_launcher") : NULL;
    const struct oa_menu_branch *mb = md ? menu->branch(md, 2) : NULL;
    if (!mb || mb->item_count == 0) {
        if (menu) c->api->release(c->api->priv, OA_SVC_UI_MENU);
        c->scene_painted = 1;
        (void)d->present();
        return;
    }
    unsigned count = mb->item_count > 3 ? 3 : mb->item_count;
    int sel = c->sub_sel;
    if (sel >= (int)count) sel = (int)count - 1;
    float progress = sel >= 0 ? c->sub_progress : 0.0f;
    if (c->sub_anim_live && sel >= 0) {
        uint32_t elapsed = sub_elapsed(c, sub_now(c), c->sub_anim_start);
        progress = elapsed >= 300 ? 1.0f : (float)elapsed / 300.0f;
    }
    if (progress < 0) progress = 0;
    if (progress > 1) progress = 1;

    c->api->log(c->api->priv, OA_LOG_DEBUG,
                "sub-row md=%p items=%u card=%d,%d %dx%d pitch=%d sel=%d p=%.2f",
                (void *)md, count, md->card_x, md->card_y, md->card_w,
                md->card_h, md->card_pitch, sel, progress);
    if (sel >= 0) {
        /* The unfocused row is the captured vendor row itself; do not repaint
         * its gaps. Only the focused card's original+scaled union needs
         * clearing before the scaled card is drawn over it. */
        oa_launcher_rect base, scaled;
        oa_menu_card_rect(md, (unsigned)sel, 0.0f, &base, NULL);
        oa_menu_card_rect(md, (unsigned)sel, progress, &scaled, NULL);
        int x1 = base.x1 < scaled.x1 ? base.x1 : scaled.x1;
        int y1 = base.y1 < scaled.y1 ? base.y1 : scaled.y1;
        int x2 = base.x2 > scaled.x2 ? base.x2 : scaled.x2;
        int y2 = base.y2 > scaled.y2 ? base.y2 : scaled.y2;
        d->fill(x1, y1, x2 - x1, y2 - y1, 13, 14, 14);
    }
    if (!c->sub_text_ready && c->i18n && c->sub_fonts_on)
        (void)sub_text_build(c, mb);
    int live = c->sub_text_ready;
    for (int pass = 0; pass < 2; pass++) {
        for (unsigned i = 0; i < count; i++) {
            if ((pass == 0 && (int)i == sel) || (pass == 1 && (int)i != sel))
                continue;
            const char *asset = NULL, *clean = NULL;
            for (unsigned j = 0; j < sizeof SUB_CARDS / sizeof SUB_CARDS[0]; j++)
                if (!strcmp(mb->items[i].key, SUB_CARDS[j].key)) {
                    asset = SUB_CARDS[j].asset;
                    clean = SUB_CARDS[j].clean;
                }
            int use_text = live && clean && c->sub_text[i].rgba;
            const oa_ui_icon *card =
                find_icon(c, use_text ? clean : asset);
            if (!card && use_text) {
                use_text = 0;
                card = find_icon(c, asset);
            }
            c->api->log(c->api->priv, OA_LOG_DEBUG,
                        "sub-card i=%u key=%s asset=%s text=%d icon=%p", i,
                        mb->items[i].key, asset ? asset : "(none)", use_text,
                        (void *)card);
            if (!card) continue;
            oa_launcher_rect r;
            oa_menu_card_rect(md, i, (int)i == sel ? progress : 0.0f, &r,
                              NULL);
            int w = r.x2 - r.x1, h = r.y2 - r.y1;
            if (w == card->w && h == card->h)
                d->blit(r.x1, r.y1, w, h, card->rgba);
            else
                d->blit_scaled(r.x1, r.y1, w, h, card->w, card->h,
                               card->rgba);
            if (use_text) {
                /* Text is independent of the scalerect: keep it at the
                 * unscaled card origin so only the card surface grows. */
                int tx = md->runtime_item_x + (int)i * md->card_pitch;
                int ty = md->card_y;
                d->blit(tx, ty, c->sub_text[i].w, c->sub_text[i].h,
                        c->sub_text[i].rgba);
            }
        }
    }
    c->api->release(c->api->priv, OA_SVC_UI_MENU);
    c->scene_painted = 1;
    if (d->present() != 0)
        c->api->log(c->api->priv, OA_LOG_ERROR, "sub-launcher present failed");
}

static void sub_text_free(struct ctx *c)
{
    for (int i = 0; i < 3; i++) {
        free(c->sub_text[i].rgba);
        memset(&c->sub_text[i], 0, sizeof c->sub_text[i]);
    }
    c->sub_text_ready = 0;
    c->sub_text_locale[0] = '\0';
}

static void settings_text_free(struct ctx *c)
{
    for (int i = 0; i < SETTINGS_TEXT_MAX; i++) {
        free(c->text[i].rgba);
        free(c->text[i].rgba_focus);
        memset(&c->text[i], 0, sizeof c->text[i]);
    }
    free(c->font_data);
    free(c->font_num_data);
    free(c->font_bold_data);
    c->font_data = c->font_num_data = c->font_bold_data = NULL;
    c->font_bold_on = 0;
    free(c->app_font_data);
    c->app_font_data = NULL;
    c->app_font_on = 0;
    free(c->title.rgba);
    free(c->font_title_data);
    c->title.rgba = NULL;
    c->font_title_data = NULL;
    free(c->stock_tab_data);
    c->stock_tab_data = NULL;
    free(c->stock_marker_data);
    c->stock_marker_data = NULL;
    free(c->stock_subtitle_data);
    c->stock_subtitle_data = NULL;
    c->stock_fonts_on = 0;
    free(c->tab_font_data);
    c->tab_font_data = NULL;
    c->tab_font_on = 0;
    free(c->goto_font_data);
    c->goto_font_data = NULL;
    c->goto_font_on = 0;
    oa_font_pack_free(&c->font_pack);
    c->text_on = 0;
    c->font_num_on = 0;
    free(c->sub_font_data);
    free(c->sub_value_data);
    c->sub_font_data = c->sub_value_data = NULL;
    c->sub_fonts_on = 0;
    sub_text_free(c);
}

static int settings_font_open(struct oa_font_pack *pack, int id,
                              struct oa_bitmap_font *font, unsigned char **data)
{
    unsigned char *buf = NULL;
    size_t size = 0;
    int rc = oa_font_pack_read(pack, (unsigned)id, &buf, &size);
    if (rc) return rc;
    rc = oa_bitmap_font_open(font, buf, size);
    if (rc) {
        free(buf);
        return rc;
    }
    *data = buf;
    return 0;
}

/* The stock apps grid draws the focused application name in the orange strip
 * with the same EF41 font as the Markt label (record 4 in this theme pack). */
static int app_label_open(struct ctx *c)
{
    if (!c || c->app_font_on) return 0;
    if (!c->font_pack.count) {
        const char *index_path = c->api->config_get(c->api->priv, "ui.font_index",
            "/vendor2/dynamic_ui/telefunken18_font_byte_data.txt");
        const char *pack_path = c->api->config_get(c->api->priv, "ui.font_pack",
            "/vendor2/dynamic_ui/telefunken18_font_byte_data.bin");
        int rc = oa_font_pack_init(&c->font_pack, index_path, pack_path);
        if (rc) return rc;
    }
    int id = atoi(c->api->config_get(c->api->priv, "ui.app_font_id", "4"));
    int rc = settings_font_open(&c->font_pack, id, &c->app_font,
        &c->app_font_data);
    if (rc) return rc;
    c->app_font_on = 1;
    return 0;
}

/* Stock channel-list fonts: font18 (focused row/title), font12 (selected tab,
 * subtitle), font4 (unselected tabs, via app_font_open) and font1 (type
 * marker). Records were identified by matching the p0/04 captured ink boxes:
 * Zenders 138x32 -> 7, Alleen TV 132x26 -> 12, Bewerken 114x22 -> 4,
 * C07 73x35 -> 16, C12 72x41 -> 18, ATV 27x12 -> 1. Requires the pack and
 * font7/16 already open from ui.text=1; otherwise stock mode falls back. */
static int stock_channel_fonts(struct ctx *c)
{
    if (!c || !c->text_on || !c->font_num_on || !c->font_pack.count)
        return -ENOTSUP;
    if (!c->font_title_data) {
        int id = atoi(c->api->config_get(c->api->priv, "ui.font_title_id", "18"));
        if (id < 0 ||
            settings_font_open(&c->font_pack, id, &c->font_title,
                               &c->font_title_data) != 0)
            return -ENOTSUP;
    }
    if (!c->stock_fonts_on) {
        int tab = atoi(c->api->config_get(c->api->priv,
                                          "ui.channel_tab_font_id", "12"));
        int marker = atoi(c->api->config_get(c->api->priv,
                                             "ui.channel_marker_font_id", "1"));
        int subtitle = atoi(c->api->config_get(c->api->priv,
                                               "ui.channel_subtitle_font_id", "5"));
        if (tab < 0 || marker < 0 || subtitle < 0 ||
            settings_font_open(&c->font_pack, tab, &c->stock_tab_font,
                               &c->stock_tab_data) != 0)
            return -ENOTSUP;
        if (settings_font_open(&c->font_pack, marker, &c->stock_marker_font,
                               &c->stock_marker_data) != 0) {
            free(c->stock_tab_data);
            c->stock_tab_data = NULL;
            return -ENOTSUP;
        }
        if (settings_font_open(&c->font_pack, subtitle,
                               &c->stock_subtitle_font,
                               &c->stock_subtitle_data) != 0) {
            free(c->stock_tab_data);
            free(c->stock_marker_data);
            c->stock_tab_data = c->stock_marker_data = NULL;
            return -ENOTSUP;
        }
        c->stock_fonts_on = 1;
    }
    /* Optional font4: a missing small font leaves the tab labels on font12. */
    (void)app_label_open(c);
    return 0;
}

/* Optional live text (ui.text=1): load font7 and font16 and render every
 * settings label/value once. On any failure keep the captured panel working. */
static int render_text_blob_at(struct ctx *c, size_t i, const char *text,
                               int x_override);

static int render_text_blob(struct ctx *c, size_t i, const char *text)
{
    return render_text_blob_at(c, i, text, -1);
}

static int render_text_blob_at(struct ctx *c, size_t i, const char *text,
                               int x_override)
{
    const struct settings_text_entry *entry = &SETTINGS_TEXT[i];
    const struct oa_bitmap_font *font =
        entry->font == FONT_LARGE ? &c->font_num : &c->font;
    int advance = 0;
    int rc = oa_font_text_measure(font, text, 0, &advance);
    if (rc) {
        c->api->log(c->api->priv, OA_LOG_WARN,
                    "settings text: '%s' unavailable (%d); using capture", text, rc);
        return rc;
    }
    int w = advance + 2 * SETTINGS_TEXT_MARGIN;
    int h = SETTINGS_TEXT_HEIGHT;
    if (w < 1) w = 1;
    unsigned char *rgba = calloc((size_t)w * (size_t)h * 4u, 1);
    unsigned char *focus = calloc((size_t)w * (size_t)h * 4u, 1);
    if (!rgba || !focus) {
        free(rgba);
        free(focus);
        return ENOMEM;
    }
    oa_canvas canvas = { rgba, w, h };
    const uint8_t ink[4] = { entry->r, entry->g, entry->b, 255 };
    rc = oa_font_text_draw(&canvas, font, text, SETTINGS_TEXT_MARGIN,
                           SETTINGS_TEXT_MARGIN, ink, 0, NULL);
    if (!rc) {
        /* Focused rows paint on the #FE9419 bar, which carries #7E000A ink
         * (row textboxes 488/496/504 and the reconstructed overlay agree). */
        oa_canvas fcanvas = { focus, w, h };
        const uint8_t fink[4] = { 126, 0, 10, 255 };
        rc = oa_font_text_draw(&fcanvas, font, text, SETTINGS_TEXT_MARGIN,
                               SETTINGS_TEXT_MARGIN, fink, 0, NULL);
    }
    if (rc) {
        free(rgba);
        free(focus);
        return rc;
    }
    free(c->text[i].rgba);
    free(c->text[i].rgba_focus);
    c->text[i].rgba = rgba;
    c->text[i].rgba_focus = focus;
    c->text[i].w = w;
    c->text[i].h = h;
    c->text[i].x = (x_override >= 0 ? x_override : entry->x) -
                   SETTINGS_TEXT_MARGIN;
    c->text[i].y = entry->y - SETTINGS_TEXT_MARGIN;
    return 0;
}

/* dut resolutions of Geluid catalogue value labels (langprofile probe,
 * artifacts/analysis/geluid-dialog-2026-12-11/probe.c). Unknown labels
 * pass through unchanged (literals). */
static const char *geluid_dut_value(const char *raw)
{
    static const struct { const char *raw, *dut; } map[] = {
        { "OFF", "Uit" }, { "ON", "Aan" }, { "AUTO", "Automatisch" },
        { "SMART", "Smart" }, { "MOVIE", "Film" }, { "MUSIC", "Muziek" },
        { "GENRE_CODE_NEWS", "Nieuws" }, { "SPORT", "Sport" },
        { "CINEMA", "Cinema" }, { "DISPLAY", "Scherm" }, { "TV", "TV" },
        { "SPDIF", "S/PDIF" }, { "HDMI_ARC", "HDMI ARC" },
        { "HEADPHONE_ONLY", "Enkel hoofdtelefoon" },
        { "LINEOUT", "Lijn-uit" }, { "NORMAL", "Normaal" },
        { "NIGHT", "Nacht" }, { "LPCM", "lpcm" }, { "DOLBY_D", "Dolby D" },
        { "MONO", "Mono" }, { "STEREO", "Stereo" },
        { "DUAL_I", "Dual_I" }, { "DUAL_II", "Dual_II" },
        { "PCM", "PCM" }, { "PASSTHROUGH", "Passthrough" },
        { "HEADPHONE_LINEOUT", "Hoofdtelefoon volume" },
        { "SPEECH", "Spraak" }, { "FLAT_EQ", "Normaal" },
        { "CLASSIC", "Klassiek" }, { "USER", "Gebruiker" },
        { "ENABLED", "Ingeschakeld" }, { "BT_AUDIO_LINK", "Audio-link" },
        { "IP_WIRED_DEVICE", "Bedraad" },
        { "IP_WIRELESS_DEVICE", "Draadloos" },
        { "WIFI_DIRECT", "Wifi-direct" }, { "DISABLED", "Uitgeschakeld" },
    };
    for (unsigned i = 0; i < sizeof map / sizeof map[0]; i++)
        if (!strcmp(raw, map[i].raw))
            return map[i].dut;
    return raw;
}

/* Settings column per Geluid slot (dated settingsDB Settings table);
 * NULL where no column is known (slots 3, 5, 10, 11, 13). */
static const char *geluid_settings_column(int slot)
{
    switch (slot) {
    case 0: return "m_atmos_mode";
    case 1: return "m_sound_mode_digital";
    case 2: return "m_dts_virtual_x_mode";
    case 4: return "m_surround_mode_on";
    case 6: return "m_sound_output_mode";
    case 7: return "m_dap_avl_mode";
    case 8: return "m_avl_on";
    case 9: return "m_sound_sub_woofer";
    case 12: return "m_digital_audio_out";
    default: return NULL;
    }
}

static int geluid_value_valid(int slot, const oa_geluid_flags *f, int v)
{
    oa_geluid_row row;
    if (oa_geluid_resolve(slot, f, &row) != 0)
        return 0;
    for (unsigned i = 0; i < row.value_count; i++)
        if (row.values[i].value == v)
            return 1;
    return 0;
}

/* Live currents: dated-DB defaults, overridden by the settings service
 * when available (validated against the catalogue). */
static void geluid_init_currents(struct ctx *c)
{
    static const int defaults[OA_GELUID_SLOTS] = {
        0, 1, 0, 0, 0, 0, 1, 1, 0, 1, 0, 0, 1, 0
    };
    const oa_settings_iface *s = NULL;
    for (int i = 0; i < OA_GELUID_SLOTS; i++)
        c->geluid_value[i] = defaults[i];
    if (c->api->lookup)
        s = c->api->lookup(c->api->priv, OA_SVC_SETTINGS, 1);
    if (s && s->get_int) {
        for (int slot = 0; slot < OA_GELUID_SLOTS; slot++) {
            const char *col = geluid_settings_column(slot);
            int v;
            if (col && s->get_int(col, &v) == 0 &&
                geluid_value_valid(slot, &c->geluid_flags, v))
                c->geluid_value[slot] = v;
        }
    }
    if (s)
        c->api->release(c->api->priv, OA_SVC_SETTINGS);
}

/* Re-render one Geluid type-2 value blob centered at x=577 by measured
 * font7 advance (the rule validated against the fitted Beeld entries). */
static int geluid_render_value(struct ctx *c, int slot)
{
    oa_geluid_row row;
    const oa_geluid_value *cur = NULL;
    const char *dut;
    int advance = 0, vi = -1;
    if (oa_geluid_resolve(slot, &c->geluid_flags, &row) != 0 ||
        row.type != OA_GELUID_TYPE_SELECTION)
        return -1;
    for (unsigned i = 0; i < row.value_count; i++)
        if (row.values[i].value == c->geluid_value[slot])
            cur = &row.values[i];
    if (!cur && row.value_count)
        cur = &row.values[0];
    if (!cur)
        return -1;
    for (int v = 0; v < OA_GELUID_SLOTS; v++) {
        if (oa_geluid_visible_slot(&c->geluid_flags, (unsigned)v) == slot) {
            vi = v;
            break;
        }
    }
    if (vi < 0)
        return -1;
    dut = geluid_dut_value(cur->label);
    for (size_t i = 0; i < SETTINGS_TEXT_COUNT; i++) {
        const struct settings_text_entry *e = &SETTINGS_TEXT[i];
        if (e->tab == 1 && e->kind == TEXT_VALUE && e->font == FONT_ROW &&
            e->row == vi) {
            if (oa_font_text_measure(&c->font, dut, 0, &advance) != 0)
                return render_text_blob_at(c, i, dut, e->x);
            return render_text_blob_at(c, i, dut, 577 - advance / 2);
        }
    }
    return -1;
}

/* Apply live currents after settings_text_load rendered the statically
 * defaulted blobs: re-render each visible Geluid value plus the delay
 * digits. Best-effort: failures keep the static blob. */
static void geluid_apply_currents(struct ctx *c)
{
    char digits[8];
    if (!c->text_on)
        return;
    geluid_init_currents(c);
    for (int slot = 0; slot < OA_GELUID_SLOTS; slot++) {
        oa_geluid_row row;
        if (oa_geluid_resolve(slot, &c->geluid_flags, &row) == 0 &&
            row.type == OA_GELUID_TYPE_SELECTION)
            (void)geluid_render_value(c, slot);
    }
    snprintf(digits, sizeof digits, "%d", c->geluid_delay);
    for (size_t i = 0; i < SETTINGS_TEXT_COUNT; i++) {
        const struct settings_text_entry *e = &SETTINGS_TEXT[i];
        if (e->tab == 1 && e->kind == TEXT_VALUE && e->font == FONT_LARGE)
            (void)render_text_blob(c, i, digits);
    }
}

/* Best-effort persist of one edited Geluid current (vendor:
 * NovoSoundSettings stores the preference before applying). */
static void geluid_persist(struct ctx *c, int slot)
{
    const char *col = geluid_settings_column(slot);
    const oa_settings_iface *s;
    if (!col || !c->api->lookup)
        return;
    s = c->api->lookup(c->api->priv, OA_SVC_SETTINGS, 1);
    if (s && s->set_int)
        (void)s->set_int(col, c->geluid_value[slot]);
    if (s)
        c->api->release(c->api->priv, OA_SVC_SETTINGS);
}

/* Cycle one Geluid type-2 value (wrap), persist and re-render. */
static void geluid_cycle_value(struct ctx *c, int slot, int dir)
{
    oa_geluid_row row;
    unsigned idx = 0;
    if (oa_geluid_resolve(slot, &c->geluid_flags, &row) != 0 ||
        row.type != OA_GELUID_TYPE_SELECTION || !row.value_count)
        return;
    for (unsigned i = 0; i < row.value_count; i++)
        if (row.values[i].value == c->geluid_value[slot])
            idx = i;
    idx = (unsigned)((int)idx + dir + (int)row.value_count) %
          row.value_count;
    c->geluid_value[slot] = row.values[idx].value;
    geluid_persist(c, slot);
    if (c->text_on)
        (void)geluid_render_value(c, slot);
    c->api->log(c->api->priv, OA_LOG_INFO, "geluid row %d (id %d) value %d",
                slot, row.id, c->geluid_value[slot]);
}

/* Netwerk resolver flags from the network provider service when
 * present (config-driven until a HAL exists), else the documented
 * defaults. FTI/customer predicates come from config directly. */
static void network_build_flags(struct ctx *c, oa_network_flags *f)
{
    const oa_network_iface *net = NULL;
    (void)oa_network_flags_default(f);
    f->fti_incomplete =
        atoi(c->api->config_get(c->api->priv, "ui.fti_completed", "1")) == 0;
    f->customer_tpvision =
        atoi(c->api->config_get(c->api->priv, "network.customer_tpvision",
                                "0")) != 0;
    if (c->api->lookup)
        net = c->api->lookup(c->api->priv, OA_SVC_NETWORK, 1);
    if (net) {
        int dc = net->device_count ? net->device_count() : 0;
        if (net->state)
            f->state = net->state();
        f->device_count = 0;
        for (int i = 0; i < dc && f->device_count < 16; i++) {
            int t = net->device_type ? net->device_type(i) : -1;
            if (t >= 0)
                f->devices[f->device_count++] = t;
        }
        if (net->any_profile_saved)
            f->any_profile_saved = net->any_profile_saved();
        if (net->wps_available)
            f->wps_available = net->wps_available();
        if (net->wake_on_enabled)
            f->wake_enabled = net->wake_on_enabled();
        if (net->wake_on)
            f->wake_on = net->wake_on();
        c->api->release(c->api->priv, OA_SVC_NETWORK);
    }
}

/* Advanced Sound currents: dated defaults overridden by the settings
 * service on the mapped columns (catalogue-validated). */
static const char *adv_settings_column(int slot)
{
    switch (slot) {
    case 1: return "m_dynamic_bass_on";
    case 2: return "m_bass_gain";
    case 3: return "m_dtsdrc_enabled";
    case 5: return "m_digital_audio_out";
    case 6: return "m_audio_lineout_headphone";
    case 7: return "m_headphone_volume";
    case 8: return "m_balance";
    default: return NULL;
    }
}

static void adv_init_currents(struct ctx *c)
{
    static const int defaults[OA_ADV_SLOTS] = {
        0, 0, 0, 0, 1, 1, 0, 20, 0, 0
    };
    const oa_settings_iface *s = NULL;
    for (int i = 0; i < OA_ADV_SLOTS; i++)
        c->adv_value[i] = defaults[i];
    if (c->api->lookup)
        s = c->api->lookup(c->api->priv, OA_SVC_SETTINGS, 1);
    if (s && s->get_int) {
        for (int slot = 0; slot < OA_ADV_SLOTS; slot++) {
            const char *col = adv_settings_column(slot);
            oa_adv_row row;
            int v;
            if (!col || s->get_int(col, &v) != 0)
                continue;
            if (oa_adv_resolve(slot, &c->adv_flags, &row) != 0)
                continue;
            if (row.type == OA_ADV_TYPE_SELECTION) {
                int ok = 0;
                for (unsigned i = 0; i < row.value_count; i++)
                    if (row.values[i].value == v)
                        ok = 1;
                if (ok)
                    c->adv_value[slot] = v;
            } else if (row.type == OA_ADV_TYPE_SLIDER ||
                       row.type == OA_ADV_TYPE_INDICATOR) {
                if (v >= row.slider_min && v <= row.slider_max)
                    c->adv_value[slot] = v;
            }
        }
    }
    if (s)
        c->api->release(c->api->priv, OA_SVC_SETTINGS);
}

static int adv_render_value(struct ctx *c, int slot)
{
    oa_adv_row row;
    const oa_adv_value *cur = NULL;
    const char *dut;
    int advance = 0, vi = -1;
    if (oa_adv_resolve(slot, &c->adv_flags, &row) != 0 ||
        row.type != OA_ADV_TYPE_SELECTION)
        return -1;
    for (unsigned i = 0; i < row.value_count; i++)
        if (row.values[i].value == c->adv_value[slot])
            cur = &row.values[i];
    if (!cur && row.value_count)
        cur = &row.values[0];
    if (!cur)
        return -1;
    for (int v = 0; v < OA_ADV_SLOTS; v++) {
        if (oa_adv_visible_slot(&c->adv_flags, (unsigned)v) == slot) {
            vi = v;
            break;
        }
    }
    if (vi < 0)
        return -1;
    dut = geluid_dut_value(cur->label);
    for (size_t i = 0; i < SETTINGS_TEXT_COUNT; i++) {
        const struct settings_text_entry *e = &SETTINGS_TEXT[i];
        if (e->tab == 2 && e->kind == TEXT_VALUE && e->font == FONT_ROW &&
            e->row == vi) {
            if (oa_font_text_measure(&c->font, dut, 0, &advance) != 0)
                return render_text_blob_at(c, i, dut, e->x);
            return render_text_blob_at(c, i, dut, 577 - advance / 2);
        }
    }
    return -1;
}

static void adv_render_digits(struct ctx *c, int slot)
{
    oa_adv_row row;
    char digits[8];
    int vi = -1;
    if (oa_adv_resolve(slot, &c->adv_flags, &row) != 0)
        return;
    for (int v = 0; v < OA_ADV_SLOTS; v++) {
        if (oa_adv_visible_slot(&c->adv_flags, (unsigned)v) == slot) {
            vi = v;
            break;
        }
    }
    if (vi < 0)
        return;
    snprintf(digits, sizeof digits, "%d", c->adv_value[slot]);
    for (size_t i = 0; i < SETTINGS_TEXT_COUNT; i++) {
        const struct settings_text_entry *e = &SETTINGS_TEXT[i];
        if (e->tab == 2 && e->kind == TEXT_VALUE && e->font == FONT_LARGE &&
            e->row == vi)
            (void)render_text_blob(c, i, digits);
    }
}

static void adv_apply_currents(struct ctx *c)
{
    if (!c->text_on)
        return;
    adv_init_currents(c);
    for (int slot = 0; slot < OA_ADV_SLOTS; slot++) {
        oa_adv_row row;
        if (oa_adv_resolve(slot, &c->adv_flags, &row) != 0)
            continue;
        if (row.type == OA_ADV_TYPE_SELECTION)
            (void)adv_render_value(c, slot);
        else if (row.type == OA_ADV_TYPE_SLIDER ||
                 row.type == OA_ADV_TYPE_INDICATOR)
            adv_render_digits(c, slot);
    }
}

static void adv_persist(struct ctx *c, int slot)
{
    const char *col = adv_settings_column(slot);
    const oa_settings_iface *s;
    if (!col || !c->api->lookup)
        return;
    s = c->api->lookup(c->api->priv, OA_SVC_SETTINGS, 1);
    if (s && s->set_int)
        (void)s->set_int(col, c->adv_value[slot]);
    if (s)
        c->api->release(c->api->priv, OA_SVC_SETTINGS);
}

/* Equalizer currents: mode from the settings service (dated default
 * USER=5); user bands live in the m_equalizer_band blob, which the int
 * settings API cannot read/write, so they stay at the dated zeros in
 * memory (persist deferred, documented). */
static void eq_init_currents(struct ctx *c)
{
    const oa_settings_iface *s = NULL;
    c->eq_mode = OA_EQ_MODE_USER;
    for (int i = 0; i < 5; i++)
        c->eq_band[i] = 0;
    if (c->api->lookup)
        s = c->api->lookup(c->api->priv, OA_SVC_SETTINGS, 1);
    if (s && s->get_int) {
        int v;
        if (s->get_int("m_equalizer_mode", &v) == 0 && v >= 0 && v <= 5)
            c->eq_mode = v;
    }
    if (s)
        c->api->release(c->api->priv, OA_SVC_SETTINGS);
}

static int eq_render_mode(struct ctx *c)
{
    oa_eq_row row;
    const char *dut;
    int advance = 0;
    if (oa_eq_resolve(0, &row) != 0 || c->eq_mode < 0 ||
        (unsigned)c->eq_mode >= row.value_count)
        return -1;
    dut = geluid_dut_value(row.values[c->eq_mode].label);
    for (size_t i = 0; i < SETTINGS_TEXT_COUNT; i++) {
        const struct settings_text_entry *e = &SETTINGS_TEXT[i];
        if (e->tab == 5 && e->kind == TEXT_VALUE && e->font == FONT_ROW &&
            e->row == 0) {
            if (oa_font_text_measure(&c->font, dut, 0, &advance) != 0)
                return render_text_blob_at(c, i, dut, e->x);
            return render_text_blob_at(c, i, dut, 577 - advance / 2);
        }
    }
    return -1;
}

static void eq_render_digits(struct ctx *c, int band)
{
    char digits[8];
    int v = oa_eq_band_display(c->eq_mode, c->eq_band, band);
    snprintf(digits, sizeof digits, "%d", v);
    for (size_t i = 0; i < SETTINGS_TEXT_COUNT; i++) {
        const struct settings_text_entry *e = &SETTINGS_TEXT[i];
        if (e->tab == 5 && e->kind == TEXT_VALUE && e->font == FONT_LARGE &&
            e->row == band + 1)
            (void)render_text_blob(c, i, digits);
    }
}

static void eq_apply_currents(struct ctx *c)
{
    if (!c->text_on)
        return;
    eq_init_currents(c);
    (void)eq_render_mode(c);
    for (int b = 0; b < 5; b++)
        eq_render_digits(c, b);
}

/* Bluetooth select helpers: provider lookup, dynamic device-name
 * canvases (rendered at enter, freed on exit), mode value blob. */
static const oa_bluetooth_iface *bt_lookup(struct ctx *c)
{
    if (!c->api->lookup)
        return NULL;
    return c->api->lookup(c->api->priv, OA_SVC_BLUETOOTH, 1);
}

static int bt_paired_count(struct ctx *c)
{
    const oa_bluetooth_iface *bt = bt_lookup(c);
    int n = 0;
    if (bt && bt->paired_count)
        n = bt->paired_count(c->bt_mode);
    if (bt)
        c->api->release(c->api->priv, OA_SVC_BLUETOOTH);
    return n < 0 ? 0 : n;
}

static int bt_enabled_now(struct ctx *c)
{
    const oa_bluetooth_iface *bt = bt_lookup(c);
    int on = 0;
    if (bt) {
        on = c->bt_mode == 0
                 ? (bt->audio_link_enabled && bt->audio_link_enabled())
                 : (bt->remote_enabled && bt->remote_enabled());
        c->api->release(c->api->priv, OA_SVC_BLUETOOTH);
    }
    return on;
}

static void bt_free_names(struct ctx *c)
{
    for (unsigned i = 0; i < c->bt_name_count; i++) {
        free(c->bt_name[i].rgba);
        free(c->bt_name[i].rgba_focus);
        memset(&c->bt_name[i], 0, sizeof c->bt_name[i]);
    }
    c->bt_name_count = 0;
}

static void bt_render_names(struct ctx *c)
{
    const oa_bluetooth_iface *bt;
    int count;
    bt_free_names(c);
    if (!c->text_on)
        return;
    bt = bt_lookup(c);
    if (!bt || !bt->paired_name) {
        if (bt)
            c->api->release(c->api->priv, OA_SVC_BLUETOOTH);
        return;
    }
    count = bt_paired_count(c);
    if (count > 16)
        count = 16;
    for (int i = 0; i < count; i++) {
        char name[32];
        int advance = 0, w, h = SETTINGS_TEXT_HEIGHT;
        unsigned char *rgba, *focus;
        oa_canvas cv, fcv;
        static const uint8_t ink[4] = { 255, 255, 255, 255 };
        static const uint8_t fink[4] = { 126, 0, 10, 255 };
        if (bt->paired_name(c->bt_mode, i, name, sizeof name) != 0)
            continue;
        if (oa_font_text_measure(&c->font, name, 0, &advance) != 0)
            continue;
        w = advance + 2 * SETTINGS_TEXT_MARGIN;
        if (w < 1)
            w = 1;
        rgba = calloc((size_t)w * (size_t)h * 4u, 1);
        focus = calloc((size_t)w * (size_t)h * 4u, 1);
        if (!rgba || !focus) {
            free(rgba);
            free(focus);
            continue;
        }
        cv.pixels = rgba; cv.width = w; cv.height = h;
        fcv.pixels = focus; fcv.width = w; fcv.height = h;
        if (oa_font_text_draw(&cv, &c->font, name, SETTINGS_TEXT_MARGIN,
                              SETTINGS_TEXT_MARGIN, ink, 0, NULL) == 0)
            (void)oa_font_text_draw(&fcv, &c->font, name,
                                    SETTINGS_TEXT_MARGIN,
                                    SETTINGS_TEXT_MARGIN, fink, 0, NULL);
        c->bt_name[c->bt_name_count].rgba = rgba;
        c->bt_name[c->bt_name_count].rgba_focus = focus;
        c->bt_name[c->bt_name_count].w = w;
        c->bt_name[c->bt_name_count].h = h;
        c->bt_name[c->bt_name_count].x = 45;
        c->bt_name[c->bt_name_count].y =
            settings_row_y(i + 1) - 2 - SETTINGS_TEXT_MARGIN;
        c->bt_name_count++;
    }
    c->api->release(c->api->priv, OA_SVC_BLUETOOTH);
}

static void bt_render_mode_value(struct ctx *c)
{
    const char *dut = bt_enabled_now(c) ? "Ingeschakeld" : "Uitgeschakeld";
    int advance = 0;
    if (!c->text_on)
        return;
    for (size_t i = 0; i < SETTINGS_TEXT_COUNT; i++) {
        const struct settings_text_entry *e = &SETTINGS_TEXT[i];
        if (e->tab == 8 && e->kind == TEXT_VALUE) {
            if (oa_font_text_measure(&c->font, dut, 0, &advance) != 0)
                (void)render_text_blob_at(c, i, dut, e->x);
            else
                (void)render_text_blob_at(c, i, dut, 577 - advance / 2);
        }
    }
}

static void bt_toggle(struct ctx *c)
{
    const oa_bluetooth_iface *bt = bt_lookup(c);
    int on = !bt_enabled_now(c);
    if (bt) {
        if (c->bt_mode == 0) {
            if (bt->set_audio_link_enabled)
                (void)bt->set_audio_link_enabled(on);
        } else if (bt->set_remote_enabled) {
            (void)bt->set_remote_enabled(on);
        }
        c->api->release(c->api->priv, OA_SVC_BLUETOOTH);
    }
    bt_render_names(c);
    bt_render_mode_value(c);
    c->api->log(c->api->priv, OA_LOG_INFO, "bluetooth %s %s",
                c->bt_mode == 0 ? "audio link" : "remote",
                on ? "enabled" : "disabled");
    if (c->d)
        paint(c);
}

static void bt_enter(struct ctx *c, int mode)
{
    c->bt_mode = mode;
    c->screen = SCREEN_BLUETOOTH_SELECT;
    c->sel = -1;
    bt_render_names(c);
    bt_render_mode_value(c);
    c->api->log(c->api->priv, OA_LOG_INFO,
                "bluetooth device select (%s mode)",
                mode == 0 ? "audio link" : "remote");
    if (c->d)
        paint(c);
}

/* Signal information (SignalInformationSelectionDialog): rows are
 * transport streams grouped from the channels snapshot by
 * (onid,tsid). No TS-address provider exists in this tree yet, so
 * frequency/chan values are placeholders (000.00 MHz, CH<tsid>);
 * live SignalInfoWindow stats remain deferred. Labels are built by
 * the recovered vendor formats (common/signal_info.c) with the dut
 * string map below. */
static const char *sig_lookup_dut(void *ud, const char *key)
{
    static const struct { const char *key, *dut; } map[] = {
        { "DVB_T", "DVB-T" }, { "DVB_T2", "DVB-T2" },
        { "DVB_C", "DVB-C" }, { "DVB_S", "DVB-S" },
        { "DVB_S2", "DVB-S2" }, { "ANALOGUE_STR", "Analoog" },
        { "C_BAND_STR", "C" }, { "S_BAND_STR", "S" },
        { "I_STR", "I" }, { "DK_STR", "DK" }, { "LP_STR", "LP" },
        { "L_STR", "L" }, { "BG_STR", "BG" }, { "CHAN_NUM", "CH" },
        { "TRANSPONDER_HORIZONTAL_LABEL", "Horizontaal" },
        { "TRANSPONDER_VERTICAL_LABEL", "Verticaal" },
        { "TRANSPONDER_RIGHT_LABEL", "Rechts" },
        { "TRANSPONDER_LEFT_LABEL", "L\xc4\xb1nks" },
    };
    (void)ud;
    for (unsigned i = 0; i < sizeof map / sizeof map[0]; i++)
        if (!strcmp(map[i].key, key))
            return map[i].dut;
    return "";
}

static void sig_free_names(struct ctx *c)
{
    for (unsigned i = 0; i < c->sig_count; i++) {
        free(c->sig_name[i].rgba);
        free(c->sig_name[i].rgba_focus);
        memset(&c->sig_name[i], 0, sizeof c->sig_name[i]);
    }
    c->sig_count = 0;
}

static void sig_add_row(struct ctx *c, const char *label)
{
    int advance = 0, w, h = SETTINGS_TEXT_HEIGHT;
    unsigned char *rgba, *focus;
    oa_canvas cv, fcv;
    static const uint8_t ink[4] = { 255, 255, 255, 255 };
    static const uint8_t fink[4] = { 126, 0, 10, 255 };
    unsigned slot = c->sig_count;
    if (slot >= 16)
        return;
    if (oa_font_text_measure(&c->font, label, 0, &advance) != 0)
        return;
    w = advance + 2 * SETTINGS_TEXT_MARGIN;
    if (w < 1)
        w = 1;
    rgba = calloc((size_t)w * (size_t)h * 4u, 1);
    focus = calloc((size_t)w * (size_t)h * 4u, 1);
    if (!rgba || !focus) {
        free(rgba);
        free(focus);
        return;
    }
    cv.pixels = rgba; cv.width = w; cv.height = h;
    fcv.pixels = focus; fcv.width = w; fcv.height = h;
    if (oa_font_text_draw(&cv, &c->font, label, SETTINGS_TEXT_MARGIN,
                          SETTINGS_TEXT_MARGIN, ink, 0, NULL) == 0)
        (void)oa_font_text_draw(&fcv, &c->font, label, SETTINGS_TEXT_MARGIN,
                                SETTINGS_TEXT_MARGIN, fink, 0, NULL);
    c->sig_name[slot].rgba = rgba;
    c->sig_name[slot].rgba_focus = focus;
    c->sig_name[slot].w = w;
    c->sig_name[slot].h = h;
    c->sig_name[slot].x = 45;
    c->sig_name[slot].y =
        settings_row_y((int)slot) - 2 - SETTINGS_TEXT_MARGIN;
    c->sig_count++;
}

static void sig_build_rows(struct ctx *c)
{
    uint16_t seen_onid[16], seen_tsid[16];
    unsigned seen = 0;
    sig_free_names(c);
    if (!c->text_on)
        return;
    {
        /* TS-address provider entries win when configured. */
        oa_ts_address ts_entries[16];
        const char *ts_cfg = c->api->config_get(
            c->api->priv, "transport_streams", "");
        int nts = oa_ts_list_parse(ts_cfg, ts_entries, 16);
        if (nts > 0) {
            for (int i = 0; i < nts; i++) {
                oa_signal_ts ts;
                char label[256];
                memset(&ts, 0, sizeof ts);
                ts.type = ts_entries[i].type;
                ts.freq_khz = (ts.type & 0x22u) ? ts_entries[i].w5
                                                : ts_entries[i].freq_khz;
                ts.freq_mhz = (ts.type & 0x22u) ? ts_entries[i].w4 : 0;
                ts.modulation = ts_entries[i].modulation;
                ts.polarization = ts_entries[i].pol;
                ts.chan_num = ts_entries[i].freq_khz;
                ts.fullband = 1;
                ts.name = ts_entries[i].name[0] ? ts_entries[i].name : NULL;
                if (oa_signal_ts_text(&ts, sig_lookup_dut, NULL, label,
                                      sizeof label) == 0)
                    sig_add_row(c, label);
            }
            return;
        }
    }
    {
        const oa_channel_iface *channels =
            c->api->lookup(c->api->priv, OA_SVC_CHANNELS, 1);
        const struct oa_channel_snapshot *snap =
            channels ? channels->snapshot() : NULL;
        if (snap) {
            for (size_t s = 0; s < snap->count && seen < 16; s++) {
                const struct oa_channel_entry *e = &snap->entries[s];
                oa_signal_ts ts;
                char label[256];
                unsigned slot = seen;
                int dup = 0;
                for (unsigned i = 0; i < seen; i++)
                    if (seen_onid[i] == e->onid && seen_tsid[i] == e->tsid)
                        dup = 1;
                if (dup)
                    continue;
                seen_onid[seen] = e->onid;
                seen_tsid[seen] = e->tsid;
                seen++;
                memset(&ts, 0, sizeof ts);
                ts.type = oa_channel_type_is_analog(e->type)
                              ? OA_SIGNAL_TYPE_ANALOGUE
                              : OA_SIGNAL_TYPE_DVB_T;
                ts.chan_fallback = e->tsid;
                ts.fullband = 1;
                ts.name = e->name;
                if (oa_signal_ts_text(&ts, sig_lookup_dut, NULL, label,
                                      sizeof label) != 0)
                    continue;
                (void)slot;
                sig_add_row(c, label);
            }
        }
        if (channels)
            c->api->release(c->api->priv, OA_SVC_CHANNELS);
    }
}

static void sig_enter(struct ctx *c)
{
    sig_build_rows(c);
    c->screen = SCREEN_SIGNAL_INFO;
    c->sel = c->sig_count > 0 ? 0 : -1;
    c->api->log(c->api->priv, OA_LOG_INFO,
                "signal information: %u transport streams (values deferred, no TS provider)",
                c->sig_count);
    if (c->d)
        paint(c);
}

/* Manual search / fine tune (ManualInstallationDialog): Box A
 * (signal/search type) rows from the recovered catalogue; the
 * frequency textbox, slidebar and live tuning are deferred. Gate
 * flags default to all-present (documented assumption, as with the
 * other catalogues); the navigator's two unidentified vt state
 * checks are assumed pass, the analogue-service requirement is
 * approximated by any analogue snapshot entry. */
static const char *ms_label_dut(const oa_manual_search_row *row)
{
    static const struct { const char *key, *dut; } map[] = {
        { "SEARCH_TYPE_TERRESTRIAL", "Digitale antenne" },
        { "SEARCH_TYPE_CABLE", "Digitale kabel" },
        { "DIGITAL_STR", "Digitaal" },
        { "SATELLITE_SEARCH", "Satelliet" },
        { "ANALOGUE_STR", "Analoog" },
    };
    if (row->is_literal)
        return row->label;
    for (unsigned i = 0; i < sizeof map / sizeof map[0]; i++)
        if (!strcmp(map[i].key, row->label))
            return map[i].dut;
    return row->label;
}

static void ms_free_names(struct ctx *c)
{
    for (unsigned i = 0; i < c->ms_count; i++) {
        free(c->ms_name[i].rgba);
        free(c->ms_name[i].rgba_focus);
        memset(&c->ms_name[i], 0, sizeof c->ms_name[i]);
    }
    c->ms_count = 0;
    c->ms_built = 0;
}

static void ms_add_row(struct ctx *c, const char *label)
{
    int advance = 0, w, h = SETTINGS_TEXT_HEIGHT;
    unsigned char *rgba, *focus;
    oa_canvas cv, fcv;
    static const uint8_t ink[4] = { 255, 255, 255, 255 };
    static const uint8_t fink[4] = { 126, 0, 10, 255 };
    if (c->ms_count >= 16)
        return;
    if (oa_font_text_measure(&c->font, label, 0, &advance) != 0)
        return;
    w = advance + 2 * SETTINGS_TEXT_MARGIN;
    if (w < 1)
        w = 1;
    rgba = calloc((size_t)w * (size_t)h * 4u, 1);
    focus = calloc((size_t)w * (size_t)h * 4u, 1);
    if (!rgba || !focus) {
        free(rgba);
        free(focus);
        return;
    }
    cv.pixels = rgba; cv.width = w; cv.height = h;
    fcv.pixels = focus; fcv.width = w; fcv.height = h;
    if (oa_font_text_draw(&cv, &c->font, label, SETTINGS_TEXT_MARGIN,
                          SETTINGS_TEXT_MARGIN, ink, 0, NULL) == 0)
        (void)oa_font_text_draw(&fcv, &c->font, label, SETTINGS_TEXT_MARGIN,
                                SETTINGS_TEXT_MARGIN, fink, 0, NULL);
    c->ms_name[c->ms_count].rgba = rgba;
    c->ms_name[c->ms_count].rgba_focus = focus;
    c->ms_name[c->ms_count].w = w;
    c->ms_name[c->ms_count].h = h;
    c->ms_name[c->ms_count].x = 45;
    c->ms_name[c->ms_count].y =
        settings_row_y((int)c->ms_count) - 2 - SETTINGS_TEXT_MARGIN;
    c->ms_count++;
}

static void ms_build_rows(struct ctx *c, int fine_tune)
{
    oa_manual_search_flags flags;
    oa_manual_search_row rows[8];
    int n;
    ms_free_names(c);
    c->ms_built = 1;
    if (!c->text_on)
        return;
    memset(&flags, 0, sizeof flags);
    flags.fine_tune = fine_tune;
    flags.f_115 = 1;
    flags.f_a6d7 = 1;
    flags.f_a6d9 = 1;
    flags.f_a6da = 1;
    flags.f_a705 = 1;
    n = oa_manual_search_box_a(&flags, rows, 8);
    if (n < 0)
        return;
    for (int i = 0; i < n; i++) {
        const char *label = ms_label_dut(&rows[i]);
        unsigned before = c->ms_count;
        ms_add_row(c, label);
        if (c->ms_count > before)
            c->ms_ids[before] = rows[i].id;
    }
    c->ms_boxa_count = c->ms_count;
    /* Tuning widget rows: frequency entry, fine-tune slidebar
     * value, symbol-rate entry (vendor widget order tail). */
    {
        char freqtxt[32], label[160];
        oa_signal_freq_string(
            (uint32_t)oa_manual_string_to_frequency(c->ms_freq),
            freqtxt, sizeof freqtxt);
        snprintf(label, sizeof label, "Frequentie  %s",
                 c->ms_freq[0] ? freqtxt : "-");
        ms_add_row(c, label);
        snprintf(label, sizeof label, "Fijnafstemmen  %+d", c->ms_fine);
        ms_add_row(c, label);
        snprintf(label, sizeof label, "Symbool Waarde  %s",
                 c->ms_sym[0] ? c->ms_sym : "-");
        ms_add_row(c, label);
    }
}

static int ms_has_analogue(struct ctx *c)
{
    const oa_channel_iface *channels =
        c->api->lookup(c->api->priv, OA_SVC_CHANNELS, 1);
    const struct oa_channel_snapshot *snap =
        channels ? channels->snapshot() : NULL;
    int found = 0;
    if (snap)
        for (size_t i = 0; i < snap->count; i++)
            if (oa_channel_type_is_analog(snap->entries[i].type))
                found = 1;
    if (channels)
        c->api->release(c->api->priv, OA_SVC_CHANNELS);
    return found;
}

static void ms_enter(struct ctx *c, int fine_tune)
{
    c->ms_mode = fine_tune;
    ms_build_rows(c, fine_tune);
    c->screen = SCREEN_MANUAL_SEARCH;
    c->sel = c->ms_count > 0 ? 0 : -1;
    c->api->log(c->api->priv, OA_LOG_INFO,
                fine_tune ? "analogue fine tune (ManualInstallationDialog)"
                          : "manual search (ManualInstallationDialog)");
    if (c->d)
        paint(c);
}

/* Installation settings (InstallationSettingsMenuDialog): binary
 * rows persisted through the settings service (vendor vt setters'
 * DB keys unrecovered; our keys documented in the catalogue). */
static void is_init_currents(struct ctx *c)
{
    const oa_settings_iface *s = NULL;
    c->is_cur[0] = 0;
    c->is_cur[1] = 0;
    if (c->api->lookup)
        s = c->api->lookup(c->api->priv, OA_SVC_SETTINGS, 1);
    if (s && s->get_int) {
        int v;
        if (s->get_int("m_standby_search", &v) == 0)
            c->is_cur[0] = v != 0;
        if (s->get_int("m_dynamic_channel_update", &v) == 0)
            c->is_cur[1] = v != 0;
    }
    if (s)
        c->api->release(c->api->priv, OA_SVC_SETTINGS);
}

static const char *is_value_dut(int slot, int value)
{
    static const char *const dut[2][2] = {
        { "Uit", "Aan" },
        { "Uitgeschakeld", "Ingeschakeld" },
    };
    return dut[slot][value ? 1 : 0];
}

static void is_render_values(struct ctx *c)
{
    int visible = 0;
    if (!c->text_on)
        return;
    for (int slot = 0; slot < OA_INSTALLATION_SETTINGS_SLOTS; slot++) {
        oa_installation_settings_row row;
        if (oa_installation_settings_resolve(
                slot, &c->is_flags, c->is_cur[0], c->is_cur[1], &row) != 0)
            continue;
        {
            const char *dut = is_value_dut(slot, row.current);
            int adv = 0, nth_value = 0;
            for (size_t i = 0; i < SETTINGS_TEXT_COUNT; i++) {
                const struct settings_text_entry *e = &SETTINGS_TEXT[i];
                if (e->tab != 11 || e->kind != TEXT_VALUE)
                    continue;
                if (nth_value++ != visible)
                    continue;
                if (oa_font_text_measure(&c->font, dut, 0, &adv) != 0)
                    (void)render_text_blob_at(c, i, dut, e->x);
                else
                    (void)render_text_blob_at(c, i, dut, 577 - adv / 2);
            }
        }
        visible++;
    }
}

static void is_enter(struct ctx *c)
{
    c->screen = SCREEN_INSTALLATION_SETTINGS;
    c->sel = oa_installation_settings_visible_count(&c->is_flags) > 0 ? 0 : -1;
    is_render_values(c);
    c->api->log(c->api->priv, OA_LOG_INFO,
                "installation settings (InstallationSettingsMenuDialog)");
    if (c->d)
        paint(c);
}

static void is_toggle(struct ctx *c)
{
    int slot = oa_installation_settings_visible_slot(
        &c->is_flags, (unsigned)c->sel);
    oa_installation_settings_row row;
    const oa_settings_iface *s = NULL;
    if (slot < 0 ||
        oa_installation_settings_resolve(slot, &c->is_flags, c->is_cur[0],
                                         c->is_cur[1], &row) != 0)
        return;
    c->is_cur[slot] = !row.current;
    if (c->api->lookup)
        s = c->api->lookup(c->api->priv, OA_SVC_SETTINGS, 1);
    if (s && s->set_int)
        (void)s->set_int(row.persist_key, c->is_cur[slot]);
    if (s)
        c->api->release(c->api->priv, OA_SVC_SETTINGS);
    is_render_values(c);
    c->api->log(c->api->priv, OA_LOG_INFO, "installation setting %s = %d",
                row.persist_key, c->is_cur[slot]);
    if (c->d)
        paint(c);
}

/* Auto search (AutoInstallationMenuDialog): type-button rows from
 * the recovered catalogue (all-feature defaults); Select maps to
 * the navigator SearchType (tuning deferred). The vendor
 * checkActiveVcrTimer gate is modelled as pass. */
static const char *as_label_dut(const oa_auto_search_row *row)
{
    static const struct { const char *key, *dut; } map[] = {
        { "SEARCH_TYPE_TERRESTRIAL", "Digitale antenne" },
        { "SEARCH_TYPE_CABLE", "Digitale kabel" },
        { "DIGITAL_STR", "Digitaal" },
        { "ANALOGUE_STR", "Analoog" },
        { "SATELLITE_SEARCH", "Satelliet" },
    };
    if (row->is_literal)
        return row->label;
    for (unsigned i = 0; i < sizeof map / sizeof map[0]; i++)
        if (!strcmp(map[i].key, row->label))
            return map[i].dut;
    return row->label;
}

static void as_free_names(struct ctx *c)
{
    for (unsigned i = 0; i < c->as_count; i++) {
        free(c->as_name[i].rgba);
        free(c->as_name[i].rgba_focus);
        memset(&c->as_name[i], 0, sizeof c->as_name[i]);
    }
    c->as_count = 0;
    c->as_built = 0;
}

static void as_build_rows(struct ctx *c)
{
    oa_auto_search_flags flags;
    oa_auto_search_row rows[8];
    int n;
    as_free_names(c);
    c->as_built = 1;
    if (!c->text_on)
        return;
    (void)oa_auto_search_flags_default(&flags);
    n = oa_auto_search_resolve(&flags, rows, 8);
    if (n < 0)
        return;
    for (int i = 0; i < n; i++) {
        const char *label = as_label_dut(&rows[i]);
        int advance = 0, w, h = SETTINGS_TEXT_HEIGHT;
        unsigned char *rgba, *focus;
        oa_canvas cv, fcv;
        static const uint8_t ink[4] = { 255, 255, 255, 255 };
        static const uint8_t fink[4] = { 126, 0, 10, 255 };
        if (oa_font_text_measure(&c->font, label, 0, &advance) != 0)
            continue;
        w = advance + 2 * SETTINGS_TEXT_MARGIN;
        if (w < 1)
            w = 1;
        rgba = calloc((size_t)w * (size_t)h * 4u, 1);
        focus = calloc((size_t)w * (size_t)h * 4u, 1);
        if (!rgba || !focus) {
            free(rgba);
            free(focus);
            continue;
        }
        cv.pixels = rgba; cv.width = w; cv.height = h;
        fcv.pixels = focus; fcv.width = w; fcv.height = h;
        if (oa_font_text_draw(&cv, &c->font, label, SETTINGS_TEXT_MARGIN,
                              SETTINGS_TEXT_MARGIN, ink, 0, NULL) == 0)
            (void)oa_font_text_draw(&fcv, &c->font, label,
                                    SETTINGS_TEXT_MARGIN,
                                    SETTINGS_TEXT_MARGIN, fink, 0, NULL);
        c->as_name[c->as_count].rgba = rgba;
        c->as_name[c->as_count].rgba_focus = focus;
        c->as_name[c->as_count].w = w;
        c->as_name[c->as_count].h = h;
        c->as_name[c->as_count].x = 45;
        c->as_name[c->as_count].y =
            settings_row_y((int)c->as_count) - 2 - SETTINGS_TEXT_MARGIN;
        c->as_ids[c->as_count] = rows[i].id;
        c->as_count++;
    }
}

static void as_enter(struct ctx *c)
{
    as_build_rows(c);
    c->screen = SCREEN_AUTO_SEARCH;
    c->sel = c->as_count > 0 ? 0 : -1;
    c->api->log(c->api->priv, OA_LOG_INFO,
                "auto installation (AutoInstallationMenuDialog)");
    if (c->d)
        paint(c);
}

/* Network search (NetworkInstallationMenuDialog): three type
 * rows from the recovered catalogue; satellite row gated on both
 * satellite-info flags (defaults on, documented assumption). */
static const char *ns_label_dut(const oa_network_search_row *row)
{
    static const struct { const char *key, *dut; } map[] = {
        { "SEARCH_TYPE_TERRESTRIAL", "Digitale antenne" },
        { "SEARCH_TYPE_CABLE", "Digitale kabel" },
        { "SATELLITE", "Satelliet" },
    };
    if (row->is_literal && strcmp(row->label, "SATELLITE"))
        return row->label;
    for (unsigned i = 0; i < sizeof map / sizeof map[0]; i++)
        if (!strcmp(map[i].key, row->label))
            return map[i].dut;
    return row->label;
}

static void ns_free_names(struct ctx *c)
{
    for (unsigned i = 0; i < c->ns_count; i++) {
        free(c->ns_name[i].rgba);
        free(c->ns_name[i].rgba_focus);
        memset(&c->ns_name[i], 0, sizeof c->ns_name[i]);
    }
    c->ns_count = 0;
    c->ns_built = 0;
}

static void ns_build_rows(struct ctx *c)
{
    oa_network_search_row rows[8];
    int n;
    ns_free_names(c);
    c->ns_built = 1;
    if (!c->text_on)
        return;
    n = oa_network_search_resolve(&c->ns_flags, rows, 8);
    if (n < 0)
        return;
    for (int i = 0; i < n; i++) {
        const char *label = ns_label_dut(&rows[i]);
        int advance = 0, w, h = SETTINGS_TEXT_HEIGHT;
        unsigned char *rgba, *focus;
        oa_canvas cv, fcv;
        static const uint8_t ink[4] = { 255, 255, 255, 255 };
        static const uint8_t fink[4] = { 126, 0, 10, 255 };
        if (oa_font_text_measure(&c->font, label, 0, &advance) != 0)
            continue;
        w = advance + 2 * SETTINGS_TEXT_MARGIN;
        if (w < 1)
            w = 1;
        rgba = calloc((size_t)w * (size_t)h * 4u, 1);
        focus = calloc((size_t)w * (size_t)h * 4u, 1);
        if (!rgba || !focus) {
            free(rgba);
            free(focus);
            continue;
        }
        cv.pixels = rgba; cv.width = w; cv.height = h;
        fcv.pixels = focus; fcv.width = w; fcv.height = h;
        if (oa_font_text_draw(&cv, &c->font, label, SETTINGS_TEXT_MARGIN,
                              SETTINGS_TEXT_MARGIN, ink, 0, NULL) == 0)
            (void)oa_font_text_draw(&fcv, &c->font, label,
                                    SETTINGS_TEXT_MARGIN,
                                    SETTINGS_TEXT_MARGIN, fink, 0, NULL);
        c->ns_name[c->ns_count].rgba = rgba;
        c->ns_name[c->ns_count].rgba_focus = focus;
        c->ns_name[c->ns_count].w = w;
        c->ns_name[c->ns_count].h = h;
        c->ns_name[c->ns_count].x = 45;
        c->ns_name[c->ns_count].y =
            settings_row_y((int)c->ns_count) - 2 - SETTINGS_TEXT_MARGIN;
        c->ns_ids[c->ns_count] = rows[i].id;
        c->ns_count++;
    }
}

static void ns_enter(struct ctx *c)
{
    ns_build_rows(c);
    c->screen = SCREEN_NETWORK_SEARCH;
    c->sel = c->ns_count > 0 ? 0 : -1;
    c->api->log(c->api->priv, OA_LOG_INFO,
                "network search (NetworkInstallationMenuDialog)");
    if (c->d)
        paint(c);
}

/* First-time installation confirm (AutoMessagePrompt): STANDARD
 * variant texts via tab-14 entries; PIN gate and the destructive
 * reinitialise on OK are modelled as log-only (never executed). */
static void fti_enter(struct ctx *c)
{
    c->screen = SCREEN_FIRST_INSTALL;
    c->sel = 0;
    c->api->log(c->api->priv, OA_LOG_INFO,
                "first time installation prompt (STANDARD variant; PIN gate modelled pass)");
    if (c->d)
        paint(c);
}

/* TKGS settings (TkgsSettingsMenuDialog): five rows; operating
 * mode persists via settings, preferred-list/version values are
 * config-driven placeholders until a TKGS controller exists. */
static void tkgs_render_values(struct ctx *c)
{
    static const char *const modes[] = { "Automatic", "Customizable",
                                         "Tkgs Off" };
    int nth_value = 0;
    if (!c->text_on)
        return;
    for (size_t i = 0; i < SETTINGS_TEXT_COUNT; i++) {
        const struct settings_text_entry *e = &SETTINGS_TEXT[i];
        const char *text = NULL;
        int adv = 0;
        if (e->tab != 15 || e->kind != TEXT_VALUE)
            continue;
        if (nth_value == 0)
            text = modes[c->tkgs_mode];
        else if (nth_value == 1)
            text = c->tkgs_pref;
        else if (nth_value == 2)
            text = c->tkgs_version;
        nth_value++;
        if (!text)
            continue;
        if (oa_font_text_measure(&c->font, text, 0, &adv) != 0)
            (void)render_text_blob_at(c, i, text, e->x);
        else
            (void)render_text_blob_at(c, i, text, 577 - adv / 2);
    }
}

static void tkgs_enter(struct ctx *c)
{
    const oa_settings_iface *s = NULL;
    const char *pref =
        c->api->config_get(c->api->priv, "tkgs.preferred_list", "");
    const char *ver =
        c->api->config_get(c->api->priv, "tkgs.list_version", "0");
    c->tkgs_mode = 0;
    if (c->api->lookup)
        s = c->api->lookup(c->api->priv, OA_SVC_SETTINGS, 1);
    if (s && s->get_int) {
        int v;
        if (s->get_int("m_tkgs_operating_mode", &v) == 0 && v >= 0 && v <= 2)
            c->tkgs_mode = v;
    }
    if (s)
        c->api->release(c->api->priv, OA_SVC_SETTINGS);
    snprintf(c->tkgs_pref, sizeof c->tkgs_pref, "%s", pref ? pref : "");
    snprintf(c->tkgs_version, sizeof c->tkgs_version, "%s",
             ver && *ver ? ver : "0");
    c->screen = SCREEN_TKGS;
    c->sel = 0;
    tkgs_render_values(c);
    c->api->log(c->api->priv, OA_LOG_INFO,
                "tkgs settings (TkgsSettingsMenuDialog)");
    if (c->d)
        paint(c);
}

/* Fransat menu (FransatMenuDialog): five button rows; Select
 * dispatch targets are deferred sub-dialogs, logged here. The
 * recording bail is modelled as pass. */
static void fr_enter(struct ctx *c)
{
    c->screen = SCREEN_FRANSAT;
    c->sel = 0;
    c->api->log(c->api->priv, OA_LOG_INFO,
                "fransat menu (FransatMenuDialog)");
    if (c->d)
        paint(c);
}

/* PIN change (PasswordChangeDialog): NEW_PIN/CONFIRM_PIN masked
 * digit entry (goto-digit-base key ids, Left = backspace
 * approximation); entry is a no-op unless a PIN is set (config
 * pin.set, default set — vendor parental-object byte unrecovered).
 * PasswordDialog verification of the old PIN is modelled pass. */
static void pin_render_values(struct ctx *c)
{
    int nth_value = 0;
    if (!c->text_on)
        return;
    for (size_t i = 0; i < SETTINGS_TEXT_COUNT; i++) {
        const struct settings_text_entry *e = &SETTINGS_TEXT[i];
        const char *src;
        char masked[8];
        int adv = 0;
        size_t len;
        if (e->tab != 17 || e->kind != TEXT_VALUE)
            continue;
        src = nth_value == 0 ? c->pin_new : c->pin_conf;
        nth_value++;
        len = strlen(src);
        if (len >= sizeof masked)
            len = sizeof masked - 1;
        memset(masked, '*', len);
        masked[len] = '\0';
        if (len == 0)
            snprintf(masked, sizeof masked, "-");
        if (oa_font_text_measure(&c->font, masked, 0, &adv) != 0)
            (void)render_text_blob_at(c, i, masked, e->x);
        else
            (void)render_text_blob_at(c, i, masked, 577 - adv / 2);
    }
}

static void pin_enter(struct ctx *c)
{
    const char *set =
        c->api->config_get(c->api->priv, "pin.set", "1");
    if (set && !strcmp(set, "0")) {
        c->api->log(c->api->priv, OA_LOG_INFO,
                    "pin change refused (no PIN set; vendor no-op)");
        return;
    }
    c->pin_new[0] = '\0';
    c->pin_conf[0] = '\0';
    c->screen = SCREEN_PIN_CHANGE;
    c->sel = 0;
    pin_render_values(c);
    c->api->log(c->api->priv, OA_LOG_INFO,
                "change PIN (PasswordChangeDialog; old-PIN check modelled pass)");
    if (c->d)
        paint(c);
}

/* Satellite settings (SatelliteSettingsDialog): four rows;
 * Select dispatch targets (navmsg dialogs) deferred, logged. */
static void sat_enter(struct ctx *c)
{
    c->screen = SCREEN_SATELLITE;
    c->sel = oa_satellite_settings_visible_count(&c->sat_flags) > 0 ? 0 : -1;
    c->api->log(c->api->priv, OA_LOG_INFO,
                "satellite settings (SatelliteSettingsDialog)");
    if (c->d)
        paint(c);
}

/* Satellite list (SatelliteListDialog): fullscreen list, columns
 * Name/Position/Reference TP; entries config-driven until a tuner
 * configuration provider exists. */
static const char *sl_lookup_dut(void *ud, const char *key)
{
    static const struct { const char *key, *dut; } map[] = {
        { "WEST", "Westen" }, { "EAST", "Oosten" },
        { "POLARISATION_HORIZONTAL", "H" },
        { "POLARISATION_VERTICAL", "V" },
        { "TRANSPONDER_RIGHT_SHORT", "R" },
        { "TRANSPONDER_LEFT_SHORT", "L" },
        { "TRANSPONDER_NOT_DEFINED", "Niet gedefinieerd" },
    };
    (void)ud;
    for (unsigned i = 0; i < sizeof map / sizeof map[0]; i++)
        if (!strcmp(map[i].key, key))
            return map[i].dut;
    return "";
}

static void sl_free_names(struct ctx *c)
{
    for (unsigned i = 0; i < c->sl_count; i++) {
        free(c->sl_name[i].rgba);
        free(c->sl_name[i].rgba_focus);
        memset(&c->sl_name[i], 0, sizeof c->sl_name[i]);
    }
    c->sl_count = 0;
    c->sl_built = 0;
}

static void sl_build_rows(struct ctx *c)
{
    oa_satellite_entry entries[OA_SAT_LIST_MAX];
    const char *cfg =
        c->api->config_get(c->api->priv, "satellites", "");
    const char *flag =
        c->api->config_get(c->api->priv, "satellites.flag", "1");
    int n, sat_flag = flag && !strcmp(flag, "1") ? 1 : 0;
    sl_free_names(c);
    c->sl_built = 1;
    if (!c->text_on)
        return;
    n = oa_satellite_list_parse(cfg, entries, OA_SAT_LIST_MAX);
    if (n < 0)
        return;
    for (int i = 0; i < n; i++) {
        char label[192];
        int advance = 0, w, h = SETTINGS_TEXT_HEIGHT;
        unsigned char *rgba, *focus;
        oa_canvas cv, fcv;
        static const uint8_t ink[4] = { 255, 255, 255, 255 };
        static const uint8_t fink[4] = { 126, 0, 10, 255 };
        oa_satellite_row_text(&entries[i], sat_flag, sl_lookup_dut, NULL,
                              label, sizeof label);
        if (oa_font_text_measure(&c->font, label, 0, &advance) != 0)
            continue;
        w = advance + 2 * SETTINGS_TEXT_MARGIN;
        if (w < 1)
            w = 1;
        rgba = calloc((size_t)w * (size_t)h * 4u, 1);
        focus = calloc((size_t)w * (size_t)h * 4u, 1);
        if (!rgba || !focus) {
            free(rgba);
            free(focus);
            continue;
        }
        cv.pixels = rgba; cv.width = w; cv.height = h;
        fcv.pixels = focus; fcv.width = w; fcv.height = h;
        if (oa_font_text_draw(&cv, &c->font, label, SETTINGS_TEXT_MARGIN,
                              SETTINGS_TEXT_MARGIN, ink, 0, NULL) == 0)
            (void)oa_font_text_draw(&fcv, &c->font, label,
                                    SETTINGS_TEXT_MARGIN,
                                    SETTINGS_TEXT_MARGIN, fink, 0, NULL);
        c->sl_name[c->sl_count].rgba = rgba;
        c->sl_name[c->sl_count].rgba_focus = focus;
        c->sl_name[c->sl_count].w = w;
        c->sl_name[c->sl_count].h = h;
        c->sl_name[c->sl_count].x = 45;
        c->sl_name[c->sl_count].y =
            settings_row_y((int)c->sl_count) - 2 - SETTINGS_TEXT_MARGIN;
        c->sl_count++;
    }
}

static void sl_enter(struct ctx *c)
{
    sl_build_rows(c);
    c->screen = SCREEN_SATELLITE_LIST;
    c->sel = c->sl_count > 0 ? 0 : -1;
    c->api->log(c->api->priv, OA_LOG_INFO,
                "satellite list (SatelliteListDialog): %u entries (config-driven)",
                c->sl_count);
    if (c->d)
        paint(c);
}

/* Antenna type (InstallationAntennaTypeDialog): ANTENNA_TYPE +
 * VERSION choice rows, Left/Right cycles with persistence. */
static const char *ant_value_dut(const char *key)
{
    static const struct { const char *key, *dut; } map[] = {
        { "ANTENNA_TYPE_DIRECT", "Direct" },
        { "ANTENNA_TYPE_UNICABLE", "Enkelvoudige satellietkabel" },
        { "ANTENNA_TYPE_DISEQC_SWITCH", "DiSEqC-schakelaar" },
        { "DISEQC_VERSION_1_0", "DiSEqC v1.0" },
        { "DISEQC_VERSION_1_1", "DiSEqC v1.1" },
    };
    for (unsigned i = 0; i < sizeof map / sizeof map[0]; i++)
        if (!strcmp(map[i].key, key))
            return map[i].dut;
    return key;
}

static void ant_render_values(struct ctx *c)
{
    int nth_value = 0;
    if (!c->text_on)
        return;
    for (int slot = 0; slot < OA_ANTENNA_SLOTS; slot++) {
        oa_antenna_type_row row;
        const char *dut;
        int adv = 0;
        if (oa_antenna_type_resolve(slot, &c->ant_flags, &row) != 0)
            continue;
        dut = ant_value_dut(row.values[row.current]);
        for (size_t i = 0; i < SETTINGS_TEXT_COUNT; i++) {
            const struct settings_text_entry *e = &SETTINGS_TEXT[i];
            if (e->tab != 20 || e->kind != TEXT_VALUE)
                continue;
            if (nth_value++ != slot)
                continue;
            if (oa_font_text_measure(&c->font, dut, 0, &adv) != 0)
                (void)render_text_blob_at(c, i, dut, e->x);
            else
                (void)render_text_blob_at(c, i, dut, 577 - adv / 2);
        }
    }
}

static void ant_enter(struct ctx *c)
{
    c->screen = SCREEN_ANTENNA;
    c->sel = 0;
    ant_render_values(c);
    c->api->log(c->api->priv, OA_LOG_INFO,
                "antenna type (InstallationAntennaTypeDialog)");
    if (c->d)
        paint(c);
}

/* Dual satellite cable (InstallationDualSatelliteCableSelection-
 * Dialog): SINGLE/DUAL choice with following info text; Select
 * persists the pref (tuner network-type enable deferred). The
 * multi-tuner entry gate is config-driven (default supported). */
static void sc_render_values(struct ctx *c)
{
    static const char *const modes[] = { "Enkel", "Dubbel" };
    static const char *const infos[] = {
        "E\xc3\xa9n opname per keer.",
        "Een opname per keer, satellietzender navigatie is "
        "toegelaten tijdens sat. zender opname",
    };
    int nth_value = 0;
    if (!c->text_on)
        return;
    for (size_t i = 0; i < SETTINGS_TEXT_COUNT; i++) {
        const struct settings_text_entry *e = &SETTINGS_TEXT[i];
        const char *text;
        int adv = 0;
        if (e->tab != 21 || e->kind != TEXT_VALUE)
            continue;
        text = nth_value == 0 ? modes[c->sc_dual] : infos[c->sc_dual];
        nth_value++;
        if (oa_font_text_measure(&c->font, text, 0, &adv) != 0)
            (void)render_text_blob_at(c, i, text, e->x);
        else
            (void)render_text_blob_at(c, i, text, 577 - adv / 2);
    }
}

static void sc_enter(struct ctx *c)
{
    const char *mt =
        c->api->config_get(c->api->priv, "satellite.multi_tuner", "1");
    const oa_settings_iface *s = NULL;
    if (!oa_sat_cable_entry_allowed(mt && strcmp(mt, "0"))) {
        c->api->log(c->api->priv, OA_LOG_INFO,
                    "satellite cable refused (no multi-tuner support)");
        return;
    }
    c->sc_dual = 0;
    if (c->api->lookup)
        s = c->api->lookup(c->api->priv, OA_SVC_SETTINGS, 1);
    if (s && s->get_int) {
        int v;
        if (s->get_int("m_dual_satellite_cable", &v) == 0)
            c->sc_dual = v != 0;
    }
    if (s)
        c->api->release(c->api->priv, OA_SVC_SETTINGS);
    c->screen = SCREEN_SATCABLE;
    c->sel = 0;
    sc_render_values(c);
    c->api->log(c->api->priv, OA_LOG_INFO,
                "dual satellite cable selection (title %s)",
                oa_sat_cable_title_key(0));
    if (c->d)
        paint(c);
}

/* SatcoDX (SatcoDxDialog): UPLOAD/DOWNLOAD rows; Select dispatch
 * (upload/display-list) deferred to the helper, logged here. The
 * vt+0x50 ready gate is config-driven (satellite.ready). */
static void sx_enter(struct ctx *c)
{
    const char *ready =
        c->api->config_get(c->api->priv, "satellite.ready", "1");
    if (oa_satcodx_action(0, ready && strcmp(ready, "0")) ==
        OA_SATCODX_ACT_PROMPT) {
        c->api->log(c->api->priv, OA_LOG_WARN,
                    "satcodx refused (not ready; vendor prompt)");
        return;
    }
    c->screen = SCREEN_SATCODX;
    c->sel = 0;
    c->api->log(c->api->priv, OA_LOG_INFO, "satcodx (SatcoDxDialog)");
    if (c->d)
        paint(c);
}

/* Transponder list (TransponderListEditDialog, Polsat home
 * transponders): Frequency/Polarisation/SymbolRate rows from the
 * transponders config until a Polsat controller exists. */
static void tp_free_names(struct ctx *c)
{
    for (unsigned i = 0; i < c->tp_count; i++) {
        free(c->tp_name[i].rgba);
        free(c->tp_name[i].rgba_focus);
        memset(&c->tp_name[i], 0, sizeof c->tp_name[i]);
    }
    c->tp_count = 0;
    c->tp_built = 0;
}

/* Load TP entries: settings ints (tp_count/tp_N_*) win over the
 * transponders config string. */
static int tp_load_entries(struct ctx *c, oa_transponder_entry *out,
                           unsigned max)
{
    const oa_settings_iface *s = NULL;
    int count = -1;
    if (c->api->lookup)
        s = c->api->lookup(c->api->priv, OA_SVC_SETTINGS, 1);
    if (s && s->get_int && s->get_int("tp_count", &count) == 0 &&
        count > 0) {
        int got = 0;
        for (int i = 0; i < count && (unsigned)got < max; i++) {
            char key[24];
            int f, p, sr;
            snprintf(key, sizeof key, "tp_%d_freq", i);
            if (s->get_int(key, &f) != 0)
                continue;
            snprintf(key, sizeof key, "tp_%d_pol", i);
            p = 0;
            (void)s->get_int(key, &p);
            snprintf(key, sizeof key, "tp_%d_sym", i);
            sr = 0;
            (void)s->get_int(key, &sr);
            out[got].freq_mhz = f;
            out[got].pol = p;
            out[got].symrate = sr;
            got++;
        }
        c->api->release(c->api->priv, OA_SVC_SETTINGS);
        if (got > 0)
            return got;
        count = -1;
    }
    if (s)
        c->api->release(c->api->priv, OA_SVC_SETTINGS);
    return oa_transponder_list_parse(
        c->api->config_get(c->api->priv, "transponders", ""), out, max);
}

static void tp_save_entries(struct ctx *c, const oa_transponder_entry *in,
                            unsigned count)
{
    const oa_settings_iface *s = NULL;
    if (c->api->lookup)
        s = c->api->lookup(c->api->priv, OA_SVC_SETTINGS, 1);
    if (s && s->set_int) {
        char key[24];
        (void)s->set_int("tp_count", (int)count);
        for (unsigned i = 0; i < count; i++) {
            snprintf(key, sizeof key, "tp_%u_freq", i);
            (void)s->set_int(key, in[i].freq_mhz);
            snprintf(key, sizeof key, "tp_%u_pol", i);
            (void)s->set_int(key, in[i].pol);
            snprintf(key, sizeof key, "tp_%u_sym", i);
            (void)s->set_int(key, in[i].symrate);
        }
    }
    if (s)
        c->api->release(c->api->priv, OA_SVC_SETTINGS);
}

static void tp_build_rows(struct ctx *c)
{
    oa_transponder_entry *entries = c->tp_entries;
    const char *flag =
        c->api->config_get(c->api->priv, "satellites.flag", "1");
    int n, sat_flag = flag && !strcmp(flag, "1") ? 1 : 0;
    tp_free_names(c);
    c->tp_built = 1;
    if (!c->text_on)
        return;
    n = tp_load_entries(c, entries, OA_TP_LIST_MAX);
    if (n < 0)
        return;
    for (int i = 0; i < n; i++) {
        char label[128];
        int advance = 0, w, h = SETTINGS_TEXT_HEIGHT;
        unsigned char *rgba, *focus;
        oa_canvas cv, fcv;
        static const uint8_t ink[4] = { 255, 255, 255, 255 };
        static const uint8_t fink[4] = { 126, 0, 10, 255 };
        oa_transponder_row_text(&entries[i], sat_flag, sl_lookup_dut, NULL,
                                label, sizeof label);
        if (oa_font_text_measure(&c->font, label, 0, &advance) != 0)
            continue;
        w = advance + 2 * SETTINGS_TEXT_MARGIN;
        if (w < 1)
            w = 1;
        rgba = calloc((size_t)w * (size_t)h * 4u, 1);
        focus = calloc((size_t)w * (size_t)h * 4u, 1);
        if (!rgba || !focus) {
            free(rgba);
            free(focus);
            continue;
        }
        cv.pixels = rgba; cv.width = w; cv.height = h;
        fcv.pixels = focus; fcv.width = w; fcv.height = h;
        if (oa_font_text_draw(&cv, &c->font, label, SETTINGS_TEXT_MARGIN,
                              SETTINGS_TEXT_MARGIN, ink, 0, NULL) == 0)
            (void)oa_font_text_draw(&fcv, &c->font, label,
                                    SETTINGS_TEXT_MARGIN,
                                    SETTINGS_TEXT_MARGIN, fink, 0, NULL);
        c->tp_name[c->tp_count].rgba = rgba;
        c->tp_name[c->tp_count].rgba_focus = focus;
        c->tp_name[c->tp_count].w = w;
        c->tp_name[c->tp_count].h = h;
        c->tp_name[c->tp_count].x = 45;
        c->tp_name[c->tp_count].y =
            settings_row_y((int)c->tp_count) - 2 - SETTINGS_TEXT_MARGIN;
        c->tp_count++;
    }
}

static void tp_enter(struct ctx *c)
{
    tp_build_rows(c);
    c->screen = SCREEN_TRANSPONDER_LIST;
    c->sel = c->tp_count > 0 ? 0 : -1;
    c->api->log(c->api->priv, OA_LOG_INFO,
                "polsat home transponders (TransponderListEditDialog): %u entries (config-driven)",
                c->tp_count);
    if (c->d)
        paint(c);
}

/* Clear service list (two AutoMessagePrompts): confirm screen;
 * the destructive clear sequence is logged, not executed. */
static void cs_render_result(struct ctx *c)
{
    static const char *const cleared =
        "De dienstenlijst werd leeggemaakt.";
    if (!c->text_on)
        return;
    for (size_t i = 0; i < SETTINGS_TEXT_COUNT; i++) {
        const struct settings_text_entry *e = &SETTINGS_TEXT[i];
        if (e->tab == 24 && e->kind == TEXT_VALUE)
            (void)render_text_blob_at(c, i, cleared, e->x);
    }
}

static void cs_enter(struct ctx *c)
{
    const char *rec =
        c->api->config_get(c->api->priv, "recording.active", "0");
    if (!oa_clear_services_entry_allowed(rec && !strcmp(rec, "1"))) {
        c->api->log(c->api->priv, OA_LOG_INFO,
                    "clear service list refused (recording in progress)");
        return;
    }
    c->screen = SCREEN_CLEAR_SERVICES;
    c->sel = 0;
    c->api->log(c->api->priv, OA_LOG_INFO,
                "clear service list prompt (CLEAR_SERVICES_PROMPT)");
    if (c->d)
        paint(c);
}

/* Channel-list USB export/import prompts: the file writes and
 * systemReset are logged, never executed here. */
static void usb_render_result(struct ctx *c, const char *text)
{
    if (!c->text_on)
        return;
    for (size_t i = 0; i < SETTINGS_TEXT_COUNT; i++) {
        const struct settings_text_entry *e = &SETTINGS_TEXT[i];
        if (e->tab == 25 && e->kind == TEXT_VALUE)
            (void)render_text_blob_at(c, i, text, e->x);
    }
}

static void usb_enter(struct ctx *c, int import_mode)
{
    const char *drive =
        c->api->config_get(c->api->priv, "usb.drive", "1");
    const char *present =
        c->api->config_get(c->api->priv, "installation.usb_present", "0");
    c->usb_import = import_mode;
    if (!import_mode &&
        oa_usb_export_gate(1, drive && !strcmp(drive, "1") ? 1 : 0, 1) ==
            OA_USB_EXPORT_NO_DRIVE) {
        c->api->log(c->api->priv, OA_LOG_WARN,
                    "channel list export refused (no drive)");
        return;
    }
    (void)present; /* resolver already gated on the device probe */
    c->screen = SCREEN_USB_OP;
    c->sel = 0;
    c->api->log(c->api->priv, OA_LOG_INFO,
                import_mode ? "import channel list from USB"
                            : "export channel list to USB");
    if (c->d)
        paint(c);
}

/* Antenna settings sub-dialogs (Direct/Unicable/DiseqcSwitch):
 * mode rows by antenna type; values/tuning deferred. */
static void ad_free_names(struct ctx *c)
{
    for (unsigned i = 0; i < c->ad_count; i++) {
        free(c->ad_name[i].rgba);
        free(c->ad_name[i].rgba_focus);
        memset(&c->ad_name[i], 0, sizeof c->ad_name[i]);
    }
    c->ad_count = 0;
    c->ad_built = 0;
}

static void ad_add_row(struct ctx *c, const char *label)
{
    int advance = 0, w, h = SETTINGS_TEXT_HEIGHT;
    unsigned char *rgba, *focus;
    oa_canvas cv, fcv;
    static const uint8_t ink[4] = { 255, 255, 255, 255 };
    static const uint8_t fink[4] = { 126, 0, 10, 255 };
    if (c->ad_count >= 16)
        return;
    if (oa_font_text_measure(&c->font, label, 0, &advance) != 0)
        return;
    w = advance + 2 * SETTINGS_TEXT_MARGIN;
    if (w < 1)
        w = 1;
    rgba = calloc((size_t)w * (size_t)h * 4u, 1);
    focus = calloc((size_t)w * (size_t)h * 4u, 1);
    if (!rgba || !focus) {
        free(rgba);
        free(focus);
        return;
    }
    cv.pixels = rgba; cv.width = w; cv.height = h;
    fcv.pixels = focus; fcv.width = w; fcv.height = h;
    if (oa_font_text_draw(&cv, &c->font, label, SETTINGS_TEXT_MARGIN,
                          SETTINGS_TEXT_MARGIN, ink, 0, NULL) == 0)
        (void)oa_font_text_draw(&fcv, &c->font, label, SETTINGS_TEXT_MARGIN,
                                SETTINGS_TEXT_MARGIN, fink, 0, NULL);
    c->ad_name[c->ad_count].rgba = rgba;
    c->ad_name[c->ad_count].rgba_focus = focus;
    c->ad_name[c->ad_count].w = w;
    c->ad_name[c->ad_count].h = h;
    c->ad_name[c->ad_count].x = 45;
    c->ad_name[c->ad_count].y =
        settings_row_y((int)c->ad_count) - 2 - SETTINGS_TEXT_MARGIN;
    c->ad_count++;
}

static const char *as_lookup_dut(void *ud, const char *key)
{
    static const struct { const char *key, *dut; } map[] = {
        { "AUTO_SEARCH", "Automatische kanaalscan" },
        { "SATELLITE", "Satelliet" },
        { "SCANNING_TRANSPONDER", "Transponder scannen: " },
        { "POLARISATION_HORIZONTAL", "H" },
        { "POLARISATION_VERTICAL", "V" },
        { "TRANSPONDER_RIGHT_SHORT", "R" },
        { "TRANSPONDER_LEFT_SHORT", "L" },
    };
    (void)ud;
    for (unsigned i = 0; i < sizeof map / sizeof map[0]; i++)
        if (!strcmp(map[i].key, key))
            return map[i].dut;
    return "";
}

static void ad_build_rows(struct ctx *c)
{
    int kind = oa_antenna_type_dialog_for(c->ant_flags.current_type);
    ad_free_names(c);
    c->ad_built = 1;
    if (!c->text_on)
        return;
    if (kind == OA_ANTENNA_DIALOG_UNICABLE) {
        static const char *const dut[] = {
            "Standaard",          "Satellietpositie 1",
            "Satellietpositie 2", "Gebruikersband",
            "Bandfrequentie",     "Gebruikersband (2)",
            "Bandfrequentie (2)",
        };
        oa_satellite_entry sats[OA_SAT_LIST_MAX];
        const char *scfg =
            c->api->config_get(c->api->priv, "satellites", "");
        int nsat = oa_satellite_list_parse(scfg, sats, OA_SAT_LIST_MAX);
        c->uni_sat_count = nsat > 0 ? nsat : 0;
        for (int slot = 0; slot <= 6; slot++) {
            oa_unicable_slot row;
            char label[192];
            const char *val = "";
            char numbuf[32];
            if (oa_ant_unicable_resolve(slot, 1, 1, 0, &row) != 0)
                continue;
            switch (slot) {
            case 0:
                val = c->uni_state.standard ? "Versie 2" : "Versie 1";
                break;
            case 1:
            case 2: {
                int p = slot == 1 ? c->uni_state.pos1 : c->uni_state.pos2;
                val = (p >= 0 && p < nsat) ? sats[p].name : "Geen";
                break;
            }
            case 3:
                snprintf(numbuf, sizeof numbuf, "%d", c->uni_state.band1);
                val = numbuf;
                break;
            case 4:
                snprintf(numbuf, sizeof numbuf, "%d", c->uni_state.freq1);
                val = numbuf;
                break;
            case 5:
                snprintf(numbuf, sizeof numbuf, "%d", c->uni_state.band2);
                val = numbuf;
                break;
            default:
                snprintf(numbuf, sizeof numbuf, "%d", c->uni_state.freq2);
                val = numbuf;
                break;
            }
            snprintf(label, sizeof label, "%s  %s", dut[slot], val);
            ad_add_row(c, label);
        }
    } else if (kind == OA_ANTENNA_DIALOG_DISEQC) {
        const char *ports_cfg =
            c->api->config_get(c->api->priv, "diseqc.ports", "4");
        int ports = ports_cfg ? atoi(ports_cfg) : 4;
        if (ports < 1)
            ports = 1;
        if (ports > 16)
            ports = 16;
        for (int i = 0; i < ports; i++) {
            char label[64];
            /* vendor appends number directly after lookup text */
            oa_ant_diseqc_port_label("DiSEqC", i, label, sizeof label);
            ad_add_row(c, label);
        }
    } else if (kind == OA_ANTENNA_DIALOG_AUTOSEARCH) {
        /* Scan-progress rows (no SettingItems in the vendor dialog):
         * welcome text, wait label, percentage. */
        char welcome[160], pct[16];
        oa_sat_autosearch_welcome(0, as_lookup_dut, NULL, welcome,
                                  sizeof welcome);
        ad_add_row(c, welcome);
        ad_add_row(c, "Wachten. Dit kan een paar minuten duren");
        if (oa_sat_autosearch_percentage(0, 0, pct, sizeof pct))
            ad_add_row(c, pct);
    } else {
        oa_satellite_entry entries[OA_SAT_LIST_MAX];
        const char *cfg =
            c->api->config_get(c->api->priv, "satellites", "");
        int n = oa_satellite_list_parse(cfg, entries, OA_SAT_LIST_MAX);
        for (int i = 0; i < n; i++)
            ad_add_row(c, entries[i].name);
        if (kind == OA_ANTENNA_DIALOG_DIRECT) {
            /* SignalInfoWindow stats (config-driven until a tuner
             * signal source exists; vendor polls every 1000 ms). */
            oa_signal_params raw, applied;
            char label[128], pct[16];
            memset(&raw, 0, sizeof raw);
            raw.quality = (uint32_t)atoi(c->api->config_get(
                c->api->priv, "signal.quality", "0"));
            raw.strength = (uint32_t)atoi(c->api->config_get(
                c->api->priv, "signal.strength", "0"));
            oa_signal_params_apply(1, &raw, &applied);
            oa_signal_pct_text(applied.quality, pct, sizeof pct);
            snprintf(label, sizeof label, "Signaalkwaliteit (%%): %s", pct);
            ad_add_row(c, label);
            oa_signal_pct_text(applied.strength, pct, sizeof pct);
            snprintf(label, sizeof label, "Signaalniveau (%%): %s", pct);
            ad_add_row(c, label);
        }
    }
}

static void uni_load_state(struct ctx *c)
{
    const oa_settings_iface *s = NULL;
    memset(&c->uni_state, 0, sizeof c->uni_state);
    c->uni_state.pos_sel = 1;
    if (c->api->lookup)
        s = c->api->lookup(c->api->priv, OA_SVC_SETTINGS, 1);
    if (s && s->get_int) {
        int v;
        if (s->get_int("uni_standard", &v) == 0)
            c->uni_state.standard = v != 0;
        if (s->get_int("uni_pos1", &v) == 0)
            c->uni_state.pos1 = v;
        if (s->get_int("uni_pos2", &v) == 0)
            c->uni_state.pos2 = v;
        if (s->get_int("uni_band1", &v) == 0)
            c->uni_state.band1 = v;
        if (s->get_int("uni_freq1", &v) == 0)
            c->uni_state.freq1 = v;
        if (s->get_int("uni_band2", &v) == 0)
            c->uni_state.band2 = v;
        if (s->get_int("uni_freq2", &v) == 0)
            c->uni_state.freq2 = v;
        if (s->get_int("uni_dirty", &v) == 0)
            c->uni_state.freq1_dirty = v != 0;
    }
    if (s)
        c->api->release(c->api->priv, OA_SVC_SETTINGS);
    if (c->uni_state.freq1 == 0 && c->uni_state.band1 >= 1)
        c->uni_state.freq1 =
            oa_ant_unicable_default_freq(c->uni_state.band1);
    if (c->uni_state.freq2 == 0 && c->uni_state.band2 >= 1)
        c->uni_state.freq2 =
            oa_ant_unicable_default_freq(c->uni_state.band2);
}

static void uni_save_state(struct ctx *c)
{
    const oa_settings_iface *s = NULL;
    if (c->api->lookup)
        s = c->api->lookup(c->api->priv, OA_SVC_SETTINGS, 1);
    if (s && s->set_int) {
        (void)s->set_int("uni_standard", c->uni_state.standard);
        (void)s->set_int("uni_pos1", c->uni_state.pos1);
        (void)s->set_int("uni_pos2", c->uni_state.pos2);
        (void)s->set_int("uni_band1", c->uni_state.band1);
        (void)s->set_int("uni_freq1", c->uni_state.freq1);
        (void)s->set_int("uni_band2", c->uni_state.band2);
        (void)s->set_int("uni_freq2", c->uni_state.freq2);
        (void)s->set_int("uni_dirty", c->uni_state.freq1_dirty);
    }
    if (s)
        c->api->release(c->api->priv, OA_SVC_SETTINGS);
}

static void ad_enter(struct ctx *c)
{
    static const char *const names[] = { "none", "direct", "unicable",
                                         "diseqc-switch", "auto-search" };
    int kind = oa_antenna_type_dialog_for(c->ant_flags.current_type);
    if (kind == OA_ANTENNA_DIALOG_UNICABLE)
        uni_load_state(c);
    ad_build_rows(c);
    c->screen = SCREEN_ANT_DIALOG;
    c->sel = c->ad_count > 0 ? 0 : -1;
    c->api->log(c->api->priv, OA_LOG_INFO,
                "antenna settings dialog (%s): %u rows", names[kind],
                c->ad_count);
    if (c->d)
        paint(c);
}

/* Transponder edit (TransponderEditDialog): freq/pol/symrate
 * fields; save persists via settings ints (vendor helper/Polsat
 * writes deferred). */
static void tpe_render_values(struct ctx *c)
{
    static const char *const pol_dut[2][2] = {
        { "Horizontaal", "Verticaal" },
        { "Rechts", "Links" },
    };
    static const char *const pol_cur[2] = { "Horizontaal", "Verticaal" };
    int nth_value = 0;
    (void)pol_dut;
    if (!c->text_on)
        return;
    for (size_t i = 0; i < SETTINGS_TEXT_COUNT; i++) {
        const struct settings_text_entry *e = &SETTINGS_TEXT[i];
        const char *text = NULL;
        int adv = 0;
        if (e->tab != 26 || e->kind != TEXT_VALUE)
            continue;
        if (nth_value == 0)
            text = c->tpe_freq[0] ? c->tpe_freq : "0";
        else if (nth_value == 1)
            text = pol_cur[c->tpe_pol];
        else if (nth_value == 2)
            text = c->tpe_sym[0] ? c->tpe_sym : "0";
        nth_value++;
        if (!text)
            continue;
        if (oa_font_text_measure(&c->font, text, 0, &adv) != 0)
            (void)render_text_blob_at(c, i, text, e->x);
        else
            (void)render_text_blob_at(c, i, text, 577 - adv / 2);
    }
}

static void tpe_enter(struct ctx *c, int add_mode, int index)
{
    int freq = 0, pol = 0, sym = 0;
    if (!add_mode && index >= 0 && (unsigned)index < c->tp_count) {
        freq = c->tp_entries[index].freq_mhz;
        pol = c->tp_entries[index].pol != 0;
        sym = c->tp_entries[index].symrate;
    } else {
        oa_tp_edit_defaults(&freq, &pol, &sym);
    }
    c->tpe_add = add_mode;
    c->tpe_index = add_mode ? -1 : index;
    c->tpe_pol = pol;
    snprintf(c->tpe_freq, sizeof c->tpe_freq, "%d", freq);
    snprintf(c->tpe_sym, sizeof c->tpe_sym, "%d", sym);
    if (!add_mode && freq == 0)
        c->tpe_freq[0] = '\0';
    if (!add_mode && sym == 0)
        c->tpe_sym[0] = '\0';
    c->screen = SCREEN_TP_EDIT;
    c->sel = 0;
    tpe_render_values(c);
    c->api->log(c->api->priv, OA_LOG_INFO,
                add_mode ? "add transponder (TransponderEditDialog)"
                         : "edit transponder (TransponderEditDialog)");
    if (c->d)
        paint(c);
}

/* PasswordDialog verification: 4-digit entry (auto-submit on the
 * 4th digit), stored PIN from settings m_parental_pin (digits
 * unpacked decimally); mismatch shows WRONG_PIN and clears. */
static int pw_stored_pin(struct ctx *c)
{
    const oa_settings_iface *s = NULL;
    int v = -1;
    if (c->api->lookup)
        s = c->api->lookup(c->api->priv, OA_SVC_SETTINGS, 1);
    if (s && s->get_int && s->get_int("m_parental_pin", &v) != 0)
        v = -1;
    if (s)
        c->api->release(c->api->priv, OA_SVC_SETTINGS);
    return v;
}

static void pw_render(struct ctx *c, int warn)
{
    int nth_value = 0;
    if (!c->text_on)
        return;
    for (size_t i = 0; i < SETTINGS_TEXT_COUNT; i++) {
        const struct settings_text_entry *e = &SETTINGS_TEXT[i];
        char masked[32];
        size_t len;
        int adv = 0;
        if (e->tab != 27 || e->kind != TEXT_VALUE)
            continue;
        if (nth_value == 0) {
            len = strlen(c->pw_digits);
            if (len >= sizeof masked)
                len = sizeof masked - 1;
            memset(masked, '*', len);
            masked[len] = '\0';
            if (len == 0)
                snprintf(masked, sizeof masked, "-");
        } else {
            snprintf(masked, sizeof masked, "%s",
                     warn ? "Onjuiste PIN" : "-");
        }
        nth_value++;
        if (oa_font_text_measure(&c->font, masked, 0, &adv) != 0)
            (void)render_text_blob_at(c, i, masked, e->x);
        else
            (void)render_text_blob_at(c, i, masked, 577 - adv / 2);
    }
}

static void pw_submit(struct ctx *c)
{
    uint8_t entered[4], stored[4];
    int pin = pw_stored_pin(c);
    int ok;
    memset(entered, 0, sizeof entered);
    memset(stored, 0, sizeof stored);
    (void)oa_password_parse(c->pw_digits, entered);
    if (pin >= 0) {
        stored[0] = (uint8_t)(pin / 1000 % 10);
        stored[1] = (uint8_t)(pin / 100 % 10);
        stored[2] = (uint8_t)(pin / 10 % 10);
        stored[3] = (uint8_t)(pin % 10);
    }
    ok = oa_password_match(entered, stored, 1, 0, 0);
    if (!ok) {
        c->pw_digits[0] = '\0';
        pw_render(c, 1);
        c->api->log(c->api->priv, OA_LOG_WARN,
                    "password mismatch (WRONG_PIN)");
        if (c->d)
            paint(c);
        return;
    }
    c->api->log(c->api->priv, OA_LOG_INFO, "password accepted");
    if (c->pw_return == 1)
        pin_enter(c);
    else
        fti_enter(c);
}

static void pw_enter(struct ctx *c, int return_to)
{
    c->pw_return = return_to;
    c->pw_digits[0] = '\0';
    c->screen = SCREEN_PASSWORD;
    c->sel = 0;
    pw_render(c, 0);
    c->api->log(c->api->priv, OA_LOG_INFO,
                "password dialog (PasswordDialog, ENTER_PIN)");
    if (c->d)
        paint(c);
}

/* Advanced RESET (resetSoundSettings): modeled sound currents return
 * to the dated defaults and persist best-effort per column. */
static void sound_reset_defaults(struct ctx *c)
{
    static const int adv_defaults[OA_ADV_SLOTS] = {
        0, 0, 0, 0, 1, 1, 0, 20, 0, 0
    };
    static const int gel_defaults[OA_GELUID_SLOTS] = {
        0, 1, 0, 0, 0, 0, 1, 1, 0, 1, 0, 0, 1, 0
    };
    for (int i = 0; i < OA_ADV_SLOTS; i++) {
        c->adv_value[i] = adv_defaults[i];
        adv_persist(c, i);
        if (c->text_on) {
            oa_adv_row row;
            if (oa_adv_resolve(i, &c->adv_flags, &row) == 0) {
                if (row.type == OA_ADV_TYPE_SELECTION)
                    (void)adv_render_value(c, i);
                else if (row.type == OA_ADV_TYPE_SLIDER ||
                         row.type == OA_ADV_TYPE_INDICATOR)
                    adv_render_digits(c, i);
            }
        }
    }
    for (int i = 0; i < OA_GELUID_SLOTS; i++) {
        c->geluid_value[i] = gel_defaults[i];
        geluid_persist(c, i);
        if (c->text_on)
            (void)geluid_render_value(c, i);
    }
    c->eq_mode = OA_EQ_MODE_USER;
    for (int b = 0; b < 5; b++)
        c->eq_band[b] = 0;
    if (c->api->lookup) {
        const oa_settings_iface *s =
            c->api->lookup(c->api->priv, OA_SVC_SETTINGS, 1);
        if (s && s->set_int)
            (void)s->set_int("m_equalizer_mode", c->eq_mode);
        if (s)
            c->api->release(c->api->priv, OA_SVC_SETTINGS);
    }
    if (c->text_on) {
        (void)eq_render_mode(c);
        for (int b = 0; b < 5; b++)
            eq_render_digits(c, b);
    }
    c->api->log(c->api->priv, OA_LOG_INFO,
                "advanced sound reset to dated defaults (modeled prefs)");
}

/* Live tab title blob: white SETTINGS_TITLE_TEXT in font18 at the composed
 * box origin. No focus variant (the title never sits on the orange bar) and
 * no margins: the box (108,5,691,95) is already the surface-space text
 * surface; alignment4 applies start/center layout before glyph bearings. A
 * wider-than-box advance fails closed (fallback to the captured title). */
static int render_title_blob(struct ctx *c)
{
    int advance = 0;
    int rc = oa_font_text_measure(&c->font_title, SETTINGS_TITLE_TEXT, 0, &advance);
    if (rc) {
        c->api->log(c->api->priv, OA_LOG_WARN,
                    "settings title unavailable (%d); using capture", rc);
        return rc;
    }
    if (advance < 1)
        advance = 1;
    if (advance > SETTINGS_TITLE_W)
        return EOVERFLOW;
    unsigned char *rgba = calloc((size_t)SETTINGS_TITLE_W * (size_t)SETTINGS_TITLE_H * 4u, 1);
    if (!rgba)
        return ENOMEM;
    oa_canvas canvas = { rgba, SETTINGS_TITLE_W, SETTINGS_TITLE_H };
    static const uint8_t ink[4] = { 255, 255, 255, 255 };
    rc = oa_font_text_draw_box(&canvas, &c->font_title, SETTINGS_TITLE_TEXT, 4, 0, ink, NULL);
    if (rc) {
        free(rgba);
        return rc;
    }
    free(c->title.rgba);
    c->title.rgba = rgba;
    c->title.rgba_focus = NULL;
    c->title.w = SETTINGS_TITLE_W;
    c->title.h = SETTINGS_TITLE_H;
    c->title.x = SETTINGS_TITLE_X;
    c->title.y = SETTINGS_TITLE_Y;
    return 0;
}

/* Strict bounded decimal parse: digits only, at most `max`, advancing *pp.
 * Returns 0 on success. Rejects empty, non-digit and out-of-range tokens, so a
 * malformed lab preset cannot silently become a valid value. */
static int parse_bounded_int(const char **pp, int max, int *out)
{
    const char *p = *pp;
    int v = 0, n = 0;
    while (*p >= '0' && *p <= '9') {
        v = v * 10 + (*p - '0');
        if (v > max)
            return -1;
        p++;
        n++;
    }
    if (n == 0)
        return -1;
    *pp = p;
    *out = v;
    return 0;
}

/* Lab preset for captures without key injection: "r=v,r=v" with rows 1..4
 * and values 0..100. Malformed or out-of-range tokens are ignored. */
static void apply_edit_init(struct ctx *c)
{
    if (atoi(c->api->config_get(c->api->priv, "ui.edit", "0")) != 1)
        return;
    const char *spec = c->api->config_get(c->api->priv, "ui.edit_init", "");
    while (*spec) {
        while (*spec == ' ' || *spec == ',')
            spec++;
        if (!*spec)
            break;
        int row = 0, val = 0;
        if (parse_bounded_int(&spec, 4, &row) != 0 || *spec != '=' ||
            (spec++, parse_bounded_int(&spec, 100, &val) != 0) || row < 1) {
            while (*spec && *spec != ',')
                spec++;
            continue;
        }
        if (*spec && *spec != ',') {   /* trailing junk, e.g. "49junk" */
            while (*spec && *spec != ',')
                spec++;
            continue;
        }
        c->edit_val[row - 1] = val;
        if (c->text_on) {
            char text[16];
            snprintf(text, sizeof text, "%d", val);
            size_t idx = 9u + (unsigned)row;
            if (idx < SETTINGS_TEXT_COUNT &&
                SETTINGS_TEXT[idx].kind == TEXT_VALUE &&
                render_text_blob(c, idx, text) != 0)
                settings_text_free(c);
        }
        while (*spec && *spec != ',')
            spec++;
    }
}

/* Sub-launcher card text uses the vendor item fonts: font3 for the label and
 * font12 for the value (ink boxes match the p0/03 capture). The font pack is
 * already open from settings_text_load. */
static int sub_text_fonts_load(struct ctx *c)
{
    if (!c || !c->text_on || c->sub_fonts_on) return EINVAL;
    int label_id = atoi(c->api->config_get(c->api->priv, "ui.sub_font_id", "3"));
    int value_id = atoi(c->api->config_get(c->api->priv, "ui.sub_value_font_id", "12"));
    if (label_id < 0 || value_id < 0) return EINVAL;
    int rc = settings_font_open(&c->font_pack, label_id, &c->sub_font,
                                &c->sub_font_data);
    if (rc) {
        c->api->log(c->api->priv, OA_LOG_WARN,
                    "sub text: font %d unavailable (%d)", label_id, rc);
        return rc;
    }
    rc = settings_font_open(&c->font_pack, value_id, &c->sub_value_font,
                            &c->sub_value_data);
    if (rc) {
        c->api->log(c->api->priv, OA_LOG_WARN,
                    "sub text: font %d unavailable (%d)", value_id, rc);
        free(c->sub_font_data);
        c->sub_font_data = NULL;
        return rc;
    }
    c->sub_fonts_on = 1;
    return 0;
}

static int settings_text_load(struct ctx *c)
{
    const char *index_path = c->api->config_get(c->api->priv, "ui.font_index",
                                                "/vendor2/dynamic_ui/telefunken18_font_byte_data.txt");
    const char *pack_path = c->api->config_get(c->api->priv, "ui.font_pack",
                                               "/vendor2/dynamic_ui/telefunken18_font_byte_data.bin");
    int font_id = atoi(c->api->config_get(c->api->priv, "ui.font_id", "7"));
    int num_id = atoi(c->api->config_get(c->api->priv, "ui.font_num_id", "16"));
    int bold_id = atoi(c->api->config_get(c->api->priv, "ui.font_bold_id", "20"));
    int rc = oa_font_pack_init(&c->font_pack, index_path, pack_path);
    if (rc) {
        c->api->log(c->api->priv, OA_LOG_WARN,
                    "settings text: font pack unavailable (%d); using capture", rc);
        return rc;
    }
    if (font_id < 0 || num_id < 0 || bold_id < 0) {
        settings_text_free(c);
        return EINVAL;
    }
    rc = settings_font_open(&c->font_pack, font_id, &c->font, &c->font_data);
    if (rc) {
        c->api->log(c->api->priv, OA_LOG_WARN,
                    "settings text: font %d unavailable (%d); using capture", font_id, rc);
        settings_text_free(c);
        return rc;
    }
    rc = settings_font_open(&c->font_pack, num_id, &c->font_num, &c->font_num_data);
    if (rc) {
        c->api->log(c->api->priv, OA_LOG_WARN,
                    "settings text: font %d unavailable (%d); using capture", num_id, rc);
        settings_text_free(c);
        return rc;
    }
    /* Bold (type-1) font for the focused filter row; non-fatal when the
     * pack lacks it (synthetic fixtures), painter falls back to font16. */
    if (settings_font_open(&c->font_pack, bold_id, &c->font_bold,
                           &c->font_bold_data) == 0)
        c->font_bold_on = 1;
    else
        c->api->log(c->api->priv, OA_LOG_WARN,
                    "settings text: bold font %d unavailable; focused row uses font16",
                    bold_id);
    c->font_num_on = 1;
    for (size_t i = 0; i < SETTINGS_TEXT_COUNT; i++) {
        rc = render_text_blob(c, i, SETTINGS_TEXT[i].text);
        if (rc) {
            settings_text_free(c);
            return rc;
        }
    }
    c->text_on = 1;
    /* The title is an independent enhancement: a missing/unusable title font
     * keeps the verified row text live and falls back to the captured title. */
    /* The title is lab-gated (ui.title=1, default 0). Box/font/string are
     * firmware-derived and the draw origin follows the recovered global
     * bearing/centering rule (FONT-X-OFFSET): no fitted offset. Full raster
     * parity is still open (core pixels differ), and this path uses the
     * boxed renderer, not the complete vendor drawText/GPU policy. Keep
     * default-off; fitting an offset to the capture is forbidden. */
    int title_on = atoi(c->api->config_get(c->api->priv, "ui.title", "0"));
    int title_id = atoi(c->api->config_get(c->api->priv, "ui.font_title_id", "18"));
    if (title_on && title_id >= 0 &&
        !settings_font_open(&c->font_pack, title_id, &c->font_title, &c->font_title_data) &&
        render_title_blob(c) == 0)
        c->api->log(c->api->priv, OA_LOG_INFO, "live settings title: font %d '%s'",
                    title_id, SETTINGS_TITLE_TEXT);
    else {
        free(c->title.rgba);
        free(c->font_title_data);
        c->title.rgba = NULL;
        c->font_title_data = NULL;
    }
    for (int r = 1; r <= 4; r++) {
        size_t idx = 9u + (unsigned)r;
        c->edit_val[r - 1] = atoi(SETTINGS_TEXT[idx].text);
    }
    apply_edit_init(c);
    geluid_apply_currents(c);
    adv_apply_currents(c);
    eq_apply_currents(c);
    c->api->log(c->api->priv, OA_LOG_INFO, "live settings text: fonts %d+%d, %u items",
                font_id, num_id, (unsigned)SETTINGS_TEXT_COUNT);
    return 0;
}

/* Captured picture-panel reconstruction, NOT the general SVGSlideBar renderer.
 * Firmware: rowItems460 slidebar(510,1,180,49), mask(0,-17,813,66),
 * supplied row client749px -> window(489,rowY+18,165,49). SVGSlideBar ctor
 * 10c4530 selects528FA/530UFA. renderBackground10c41ec leaves11px end
 * masks and stretches the210px middle: track(500,rowY+30,143,6).
 * renderSlider10c4af0 uses24px mSlider, hence141px travel. The PNG matrix
 * (46,54) relative to mask(47,52) contributes(-1,+2). Position10c4a80
 * divides travel by range before multiplying the offset (double, truncation).
 * The explicit0..100 shadow range remains a lab/capture input, not a native
 * settings-provider result. Both normal/focused states redraw, so editing
 * cannot leave the captured knob at an obsolete position. */
static void paint_settings_sliders(struct ctx *c, int focus_row,
                                    const oa_ui_icon *fa, const oa_ui_icon *ufa)
{
    for (int row = 1; row <= 4; ++row) {
        int y = settings_row_y(row);
        int focused = row == focus_row;
        const oa_ui_icon *knob = focused ? fa : ufa;
        /* The child window extends one pixel below the66px focus bar.
         * Keep that pixel in panel red: the focused background was already
         * drawn by the parent, and must not be extended by this child. */
        if (!focused) c->d->fill(489, y + 18, 165, 49, 190, 30, 45);
        c->d->fill(500, y + 30, 143, 6, focused ? 255 : 155,
                    focused ? 0 : 155, focused ? 20 : 155);
        int position = (int)((141.0 / 100.0) * c->edit_val[row - 1]);
        c->d->blit(488 + position, y + 20, knob->w, knob->h, knob->rgba);
    }
}

/* Geluid tab widgets at the sliders step: AUDIO_DELAY slider rebuilt
 * with the picture slider geometry (range arg 0xfa), selection
 * chevrons on the focused type-2 row at the shared selectionbox coords
 * (399,rowY+22)/(743,rowY+22). Focus bar, erase and text blits are
 * shared with the Beeld path (tab-filtered entries). */
static void paint_geluid_widgets(struct ctx *c, int focus_row,
                                 const oa_ui_icon *slider_fa,
                                 const oa_ui_icon *slider_ufa,
                                 const oa_ui_icon *select_left,
                                 const oa_ui_icon *select_right)
{
    const oa_ui_engine_iface *d = c->d;
    int count = oa_geluid_visible_count(&c->geluid_flags);
    for (int vi = 0; vi < count; vi++) {
        int slot = oa_geluid_visible_slot(&c->geluid_flags, (unsigned)vi);
        oa_geluid_row row;
        int y;
        if (slot < 0 ||
            oa_geluid_resolve(slot, &c->geluid_flags, &row) != 0)
            continue;
        y = settings_row_y(vi);
        if (row.type == OA_GELUID_TYPE_SLIDER) {
            int focused = vi == focus_row;
            const oa_ui_icon *knob = focused ? slider_fa : slider_ufa;
            int position;
            if (!focused)
                d->fill(489, y + 18, 165, 49, 190, 30, 45);
            d->fill(500, y + 30, 143, 6, focused ? 255 : 155,
                    focused ? 0 : 155, focused ? 20 : 155);
            position = (int)((141.0 / 250.0) * c->geluid_delay);
            d->blit(488 + position, y + 20, knob->w, knob->h, knob->rgba);
        } else if (row.type == OA_GELUID_TYPE_SELECTION && vi == focus_row) {
            d->blit(399, y + 22, select_left->w, select_left->h,
                    select_left->rgba);
            d->blit(743, y + 22, select_right->w, select_right->h,
                    select_right->rgba);
        }
    }
}

/* Advanced Sound widgets at the sliders step: type-9/10 rows rebuilt
 * with the picture slider geometry (knob by (val-min)/(max-min) over
 * the 141px travel), selection chevrons on the focused type-2 row. */
static void paint_adv_widgets(struct ctx *c, int focus_row,
                              const oa_ui_icon *slider_fa,
                              const oa_ui_icon *slider_ufa,
                              const oa_ui_icon *select_left,
                              const oa_ui_icon *select_right)
{
    const oa_ui_engine_iface *d = c->d;
    int count = oa_adv_visible_count(&c->adv_flags);
    for (int vi = 0; vi < count; vi++) {
        int slot = oa_adv_visible_slot(&c->adv_flags, (unsigned)vi);
        oa_adv_row row;
        int y;
        if (slot < 0 || oa_adv_resolve(slot, &c->adv_flags, &row) != 0)
            continue;
        y = settings_row_y(vi);
        if (row.type == OA_ADV_TYPE_SLIDER ||
            row.type == OA_ADV_TYPE_INDICATOR) {
            int focused = vi == focus_row;
            const oa_ui_icon *knob = focused ? slider_fa : slider_ufa;
            int span = row.slider_max - row.slider_min;
            int position = 0;
            if (!focused)
                d->fill(489, y + 18, 165, 49, 190, 30, 45);
            d->fill(500, y + 30, 143, 6, focused ? 255 : 155,
                    focused ? 0 : 155, focused ? 20 : 155);
            if (span > 0)
                position = (int)((141.0 / (double)span) *
                                 (double)(c->adv_value[slot] -
                                          row.slider_min));
            if (position < 0)
                position = 0;
            if (position > 141)
                position = 141;
            d->blit(488 + position, y + 20, knob->w, knob->h, knob->rgba);
        } else if (row.type == OA_ADV_TYPE_SELECTION && vi == focus_row) {
            d->blit(399, y + 22, select_left->w, select_left->h,
                    select_left->rgba);
            d->blit(743, y + 22, select_right->w, select_right->h,
                    select_right->rgba);
        }
    }
}

/* Equalizer widgets at the sliders step: five band sliders at the
 * picture geometry (knob by (disp+12)/24 over the travel), selection
 * chevrons on the focused MODE row. */
static void paint_eq_widgets(struct ctx *c, int focus_row,
                             const oa_ui_icon *slider_fa,
                             const oa_ui_icon *slider_ufa,
                             const oa_ui_icon *select_left,
                             const oa_ui_icon *select_right)
{
    const oa_ui_engine_iface *d = c->d;
    for (int band = 0; band < 5; band++) {
        int vi = band + 1;
        int y = settings_row_y(vi);
        int focused = vi == focus_row;
        const oa_ui_icon *knob = focused ? slider_fa : slider_ufa;
        int disp = oa_eq_band_display(c->eq_mode, c->eq_band, band);
        int position = (int)((141.0 / 24.0) * (double)(disp + 12));
        if (!focused)
            d->fill(489, y + 18, 165, 49, 190, 30, 45);
        d->fill(500, y + 30, 143, 6, focused ? 255 : 155,
                focused ? 0 : 155, focused ? 20 : 155);
        if (position < 0)
            position = 0;
        if (position > 141)
            position = 141;
        d->blit(488 + position, y + 20, knob->w, knob->h, knob->rgba);
    }
    if (focus_row == 0) {
        int y = settings_row_y(0) + 22;
        d->blit(399, y, select_left->w, select_left->h, select_left->rgba);
        d->blit(743, y, select_right->w, select_right->h, select_right->rgba);
    }
}

static void paint_settings_list(struct ctx *c)
{
    if (!c || !c->d)
        return;
    const oa_ui_engine_iface *d = c->d;
    const oa_ui_icon *slider_fa = NULL, *slider_ufa = NULL;
    const oa_ui_icon *select_left = NULL, *select_right = NULL;
    if (c->text_on) {
        slider_fa = find_icon(c, "slidebarfa");
        slider_ufa = find_icon(c, "slidebarufa");
        select_left = find_icon(c, "select_left");
        select_right = find_icon(c, "select_right");
        if (!slider_fa || !slider_ufa || slider_fa->w != 24 || slider_fa->h != 24 ||
            slider_ufa->w != 24 || slider_ufa->h != 24 ||
            !select_left || !select_right || select_left->w != 18 || select_left->h != 24 ||
            select_right->w != 18 || select_right->h != 24) {
            c->api->log(c->api->priv, OA_LOG_ERROR,
                        "live settings requires exported slider and selection assets");
            return; /* Never acknowledge a panel with its focused widget missing. */
        }
    }
    /* Vertical picture-settings panel from shot-settings.png, R/B-corrected:
     * 780x1080 at 0,0. The dialog's full-screen "background" record is a named
     * description, not a painted rectangle (UI-TRANSPARENCY-2026-11-01); the
     * unnamed 780x1080 rect is the panel. Keep the rest of the OSD transparent
     * so the video plane stays visible, exactly like the source panel. The
     * capture's black right side is an empty canvas, not opaque black. */
    int cleared = d->clear_rgba(0, 0, 0, 0);
    if (cleared) {
        c->api->log(c->api->priv, OA_LOG_ERROR, "settings panel clear failed");
        return;
    }
    const oa_ui_icon *panel = find_icon(c, "settings_panel");
    if (panel)
        d->blit(0, 0, panel->w, panel->h, panel->rgba);
    /* Focused row. Record 479's three fills are all solid #FE9419, so a flat
     * bar is equivalent to the composed 3-slice background. The reconstructed
     * settings_focus_N assets are NOT used with live text: they bake the
     * captured glyphs plus grey widget shapes into the band, which owner
     * observation (2026-11-02) reported as "red widgets on a bar" and doubled,
     * misaligned numbers. SETTINGS_ROW_Y0 now follows firmware listBox top170
     * + inset16 and the verified70px pitch. Live geometry confirms that row
     * frame; complete focused-widget/font parity is still open. */
    int focus_row = -1;
    int want_tab = c->screen == SCREEN_PASSWORD
                       ? 27
                       : c->screen == SCREEN_TP_EDIT
                       ? 26
                       : c->screen == SCREEN_ANT_DIALOG
                       ? 26
                       : c->screen == SCREEN_USB_OP
                       ? 25
                       : c->screen == SCREEN_CLEAR_SERVICES
                       ? 24
                       : c->screen == SCREEN_TRANSPONDER_LIST
                       ? 23
                       : c->screen == SCREEN_SATCODX
                       ? 22
                       : c->screen == SCREEN_SATCABLE
                       ? 21
                       : c->screen == SCREEN_ANTENNA
                       ? 20
                       : c->screen == SCREEN_SATELLITE_LIST
                       ? 19
                       : c->screen == SCREEN_SATELLITE
                       ? 18
                       : c->screen == SCREEN_PIN_CHANGE
                       ? 17
                       : c->screen == SCREEN_FRANSAT
                       ? 16
                       : c->screen == SCREEN_TKGS
                       ? 15
                       : c->screen == SCREEN_FIRST_INSTALL
                       ? 14
                       : c->screen == SCREEN_NETWORK_SEARCH
                       ? 13
                       : c->screen == SCREEN_AUTO_SEARCH
                       ? 12
                       : c->screen == SCREEN_INSTALLATION_SETTINGS
                       ? 11
                       : c->screen == SCREEN_MANUAL_SEARCH
                       ? 10
                       : c->screen == SCREEN_SIGNAL_INFO
                       ? 9
                       : c->screen == SCREEN_BLUETOOTH_SELECT
                       ? 8
                       : c->screen == SCREEN_EQUALIZER
                       ? 5
                       : c->screen == SCREEN_ADVANCED_SOUND
                       ? 2
                       : c->settings_tab == 4 ? 3
                       : c->settings_tab == 3 ? 4
                       : c->settings_tab == 2 ? 7
                                              : c->settings_tab;
    if (c->settings_tab == 2 && c->screen != SCREEN_EQUALIZER &&
        c->screen != SCREEN_ADVANCED_SOUND)
        network_build_flags(c, &c->net_flags);
    int focus_ok = c->screen == SCREEN_PASSWORD
        ? (c->sel >= 0 && c->sel < 2)
        : c->screen == SCREEN_TP_EDIT
        ? (c->sel >= 0 && c->sel < 3)
        : c->screen == SCREEN_ANT_DIALOG
        ? (c->sel >= 0 && (unsigned)c->sel < c->ad_count)
        : c->screen == SCREEN_USB_OP
        ? (c->sel >= 0 && c->sel < 2)
        : c->screen == SCREEN_CLEAR_SERVICES
        ? (c->sel >= 0 && c->sel < 2)
        : c->screen == SCREEN_TRANSPONDER_LIST
        ? (c->sel >= 0 && (unsigned)c->sel < c->tp_count)
        : c->screen == SCREEN_SATCODX
        ? (c->sel >= 0 && c->sel < OA_SATCODX_SLOTS)
        : c->screen == SCREEN_SATCABLE
        ? (c->sel >= 0 && c->sel < 2)
        : c->screen == SCREEN_ANTENNA
        ? (c->sel >= 0 &&
           c->sel < oa_antenna_type_visible_count(&c->ant_flags))
        : c->screen == SCREEN_SATELLITE_LIST
        ? (c->sel >= 0 && (unsigned)c->sel < c->sl_count)
        : c->screen == SCREEN_SATELLITE
        ? (c->sel >= 0 &&
           c->sel < oa_satellite_settings_visible_count(&c->sat_flags))
        : c->screen == SCREEN_PIN_CHANGE
        ? (c->sel >= 0 && c->sel < 2)
        : c->screen == SCREEN_FRANSAT
        ? (c->sel >= 0 && c->sel < OA_FRANSAT_SLOTS)
        : c->screen == SCREEN_TKGS
        ? (c->sel >= 0 && c->sel < OA_TKGS_SLOTS)
        : c->screen == SCREEN_FIRST_INSTALL
        ? (c->sel >= 0 && c->sel < 2)
        : c->screen == SCREEN_NETWORK_SEARCH
        ? (c->sel >= 0 && (unsigned)c->sel < c->ns_count)
        : c->screen == SCREEN_AUTO_SEARCH
        ? (c->sel >= 0 && (unsigned)c->sel < c->as_count)
        : c->screen == SCREEN_INSTALLATION_SETTINGS
        ? (c->sel >= 0 &&
           c->sel < oa_installation_settings_visible_count(&c->is_flags))
        : c->screen == SCREEN_MANUAL_SEARCH
        ? (c->sel >= 0 && (unsigned)c->sel < c->ms_count)
        : c->screen == SCREEN_SIGNAL_INFO
        ? (c->sel >= 0 && (unsigned)c->sel < c->sig_count)
        : c->screen == SCREEN_BLUETOOTH_SELECT
        ? (c->sel >= 0 && c->sel <= bt_paired_count(c))
        : c->screen == SCREEN_EQUALIZER
        ? (c->sel >= 0 && c->sel < OA_EQ_SLOTS)
        : c->screen == SCREEN_ADVANCED_SOUND
        ? (c->sel >= 0 && c->sel < oa_adv_visible_count(&c->adv_flags))
        : c->settings_tab == 2
        ? (c->sel >= 0 &&
           c->sel < oa_network_visible_count(&c->net_flags))
        : c->settings_tab == 4
        ? (c->sel >= 0 &&
           c->sel < oa_system_menu_visible_count(&c->sys_flags))
        : c->settings_tab == 3
        ? (c->sel >= 0 &&
           c->sel < oa_installation_menu_visible_count(&c->inst_flags))
        : c->settings_tab == 1
        ? (c->sel >= 0 &&
           c->sel < oa_geluid_visible_count(&c->geluid_flags))
        : (c->sel >= 0 && c->sel < SETTINGS_ROW_COUNT &&
           c->sel != SETTINGS_ROW_DISABLED);
    if (focus_ok) {
        focus_row = c->sel;
        if (c->text_on) {
            d->fill(SETTINGS_ROW_X, settings_row_y(focus_row), 750, 66, 254, 148, 25);
        } else {
            char name[32];
            snprintf(name, sizeof name, "settings_focus_%d", focus_row);
            const oa_ui_icon *row = find_icon(c, name);
            if (row)
                d->blit(SETTINGS_ROW_X, settings_row_y(focus_row), row->w, row->h, row->rgba);
        }
    }
    if (c->text_on) {
        /* No firmware erase step exists: the vendor draws opaque bar content
         * then text on top, and row surfaces clip to their own frames. Our
         * screen-space erases are reconstruction scaffolding for the captured
         * panel's baked glyphs, so they must not stomp another row's bar:
         * unfocused erases are clipped against the focused bar rect (row
         * surfaces cannot paint outside their frame). The focused row only
         * erases the above-bar blob strip with panel red; the bar interior
         * needs no erase since the flat fill just laid it. */
        int bar_x = SETTINGS_ROW_X, bar_w = 750, bar_y = -1, bar_h = 66;
        if (focus_row >= 0)
            bar_y = settings_row_y(focus_row);
        for (size_t i = 0; i < SETTINGS_TEXT_COUNT; i++) {
            const struct settings_text_entry *entry = &SETTINGS_TEXT[i];
            int x, w, y, h = 64;
            if (entry->tab != want_tab)
                continue;
            y = entry->y - 6;
            if (entry->kind == TEXT_LABEL) {
                x = 40;
                w = 446;
            } else if (entry->font == FONT_LARGE) {
                x = 648;
                w = 90;
            } else {
                x = 480;
                w = 200;
            }
            if (entry->row == focus_row) {
                if (bar_y > y)
                    d->fill(x, y, w, bar_y - y, 190, 30, 45);
                continue;
            }
            if (focus_row >= 0 && x < bar_x + bar_w && x + w > bar_x &&
                y < bar_y + bar_h && y + h > bar_y) {
                if (y < bar_y) {
                    /* Overlap at the bottom (row below the bar): keep top. */
                    h = bar_y - y;
                } else {
                    /* Overlap at the top or fully inside: keep bottom part. */
                    h = (y + h) - (bar_y + bar_h);
                    y = bar_y + bar_h;
                }
                if (h <= 0)
                    continue;
            }
            d->fill(x, y, w, h, 190, 30, 45);
        }
        if (c->screen == SCREEN_EQUALIZER)
            paint_eq_widgets(c, focus_row, slider_fa, slider_ufa,
                             select_left, select_right);
        else if (c->screen == SCREEN_ADVANCED_SOUND)
            paint_adv_widgets(c, focus_row, slider_fa, slider_ufa,
                              select_left, select_right);
        else if (c->settings_tab == 1)
            paint_geluid_widgets(c, focus_row, slider_fa, slider_ufa,
                                 select_left, select_right);
        else if (c->settings_tab == 2) {
            /* Netwerk: buttons only, selection chevrons on a focused
             * type-2 row (NETWORK_TYPE / WAKE_ON). */
            if (focus_row >= 0) {
                int slot = oa_network_visible_slot(&c->net_flags,
                                                   (unsigned)focus_row);
                oa_network_row row;
                if (slot >= 0 &&
                    oa_network_resolve(slot, &c->net_flags, &row) == 0 &&
                    row.type == OA_NETWORK_TYPE_SELECTION) {
                    int y = settings_row_y(focus_row) + 22;
                    d->blit(399, y, select_left->w, select_left->h,
                            select_left->rgba);
                    d->blit(743, y, select_right->w, select_right->h,
                            select_right->rgba);
                }
            }
        }
        else if (c->settings_tab == 0)
            paint_settings_sliders(c, focus_row, slider_fa, slider_ufa);
        /* System tab (4): button rows only, no slider/chevron widgets. */
        for (size_t i = 0; i < SETTINGS_TEXT_COUNT; i++) {
            const struct settings_text_entry *entry = &SETTINGS_TEXT[i];
            const unsigned char *blob;
            if (entry->tab != want_tab)
                continue;
            blob = entry->row == focus_row && c->text[i].rgba_focus
                                            ? c->text[i].rgba_focus
                                            : c->text[i].rgba;
            d->blit(c->text[i].x, c->text[i].y, c->text[i].w, c->text[i].h, blob);
        }
        if (c->settings_tab == 1 && c->geluid_prompt_slot >= 0) {
            /* AI-sound confirmation prompt over the panel (modal
             * scaffolding; vendor AutoMessagePrompt pixels unrecovered). */
            d->fill(0, 554, 960, 84, 190, 30, 45);
            for (size_t i = 0; i < SETTINGS_TEXT_COUNT; i++) {
                if (SETTINGS_TEXT[i].tab == 6 && c->text[i].rgba)
                    d->blit(c->text[i].x, c->text[i].y, c->text[i].w,
                            c->text[i].h, c->text[i].rgba);
            }
        }
        if (c->screen == SCREEN_BLUETOOTH_SELECT) {
            if (c->bt_name_count == 0)
                bt_render_names(c);
            if (bt_enabled_now(c)) {
                for (unsigned i = 0; i < c->bt_name_count; i++) {
                    int vi = (int)i + 1;
                    int y = settings_row_y(vi) - 2 - SETTINGS_TEXT_MARGIN;
                    const unsigned char *blob =
                        vi == focus_row && c->bt_name[i].rgba_focus
                            ? c->bt_name[i].rgba_focus
                            : c->bt_name[i].rgba;
                    if (vi != focus_row)
                        d->fill(40, y, 446, 64, 190, 30, 45);
                    if (blob)
                        d->blit(c->bt_name[i].x, c->bt_name[i].y,
                                c->bt_name[i].w, c->bt_name[i].h, blob);
                }
            }
            if (focus_row == 0) {
                int y = settings_row_y(0) + 22;
                d->blit(399, y, select_left->w, select_left->h,
                        select_left->rgba);
                d->blit(743, y, select_right->w, select_right->h,
                        select_right->rgba);
            }
        }
        if (c->screen == SCREEN_SIGNAL_INFO) {
            if (c->sig_count == 0)
                sig_build_rows(c);
            for (unsigned i = 0; i < c->sig_count; i++) {
                int y = settings_row_y((int)i) - 2 - SETTINGS_TEXT_MARGIN;
                const unsigned char *blob =
                    (int)i == focus_row && c->sig_name[i].rgba_focus
                        ? c->sig_name[i].rgba_focus
                        : c->sig_name[i].rgba;
                if ((int)i != focus_row)
                    d->fill(40, y, 446, 64, 190, 30, 45);
                if (blob)
                    d->blit(c->sig_name[i].x, c->sig_name[i].y,
                            c->sig_name[i].w, c->sig_name[i].h, blob);
            }
        }
        if (c->screen == SCREEN_MANUAL_SEARCH) {
            if (!c->ms_built)
                ms_build_rows(c, 0);
            for (unsigned i = 0; i < c->ms_count; i++) {
                int y = settings_row_y((int)i) - 2 - SETTINGS_TEXT_MARGIN;
                const unsigned char *blob =
                    (int)i == focus_row && c->ms_name[i].rgba_focus
                        ? c->ms_name[i].rgba_focus
                        : c->ms_name[i].rgba;
                if ((int)i != focus_row)
                    d->fill(40, y, 446, 64, 190, 30, 45);
                if (blob)
                    d->blit(c->ms_name[i].x, c->ms_name[i].y,
                            c->ms_name[i].w, c->ms_name[i].h, blob);
            }
        }
        if (c->screen == SCREEN_AUTO_SEARCH) {
            if (!c->as_built)
                as_build_rows(c);
            for (unsigned i = 0; i < c->as_count; i++) {
                int y = settings_row_y((int)i) - 2 - SETTINGS_TEXT_MARGIN;
                const unsigned char *blob =
                    (int)i == focus_row && c->as_name[i].rgba_focus
                        ? c->as_name[i].rgba_focus
                        : c->as_name[i].rgba;
                if ((int)i != focus_row)
                    d->fill(40, y, 446, 64, 190, 30, 45);
                if (blob)
                    d->blit(c->as_name[i].x, c->as_name[i].y,
                            c->as_name[i].w, c->as_name[i].h, blob);
            }
        }
        if (c->screen == SCREEN_NETWORK_SEARCH) {
            if (!c->ns_built)
                ns_build_rows(c);
            for (unsigned i = 0; i < c->ns_count; i++) {
                int y = settings_row_y((int)i) - 2 - SETTINGS_TEXT_MARGIN;
                const unsigned char *blob =
                    (int)i == focus_row && c->ns_name[i].rgba_focus
                        ? c->ns_name[i].rgba_focus
                        : c->ns_name[i].rgba;
                if ((int)i != focus_row)
                    d->fill(40, y, 446, 64, 190, 30, 45);
                if (blob)
                    d->blit(c->ns_name[i].x, c->ns_name[i].y,
                            c->ns_name[i].w, c->ns_name[i].h, blob);
            }
        }
        if (c->screen == SCREEN_SATELLITE_LIST) {
            if (!c->sl_built)
                sl_build_rows(c);
            for (unsigned i = 0; i < c->sl_count; i++) {
                int y = settings_row_y((int)i) - 2 - SETTINGS_TEXT_MARGIN;
                const unsigned char *blob =
                    (int)i == focus_row && c->sl_name[i].rgba_focus
                        ? c->sl_name[i].rgba_focus
                        : c->sl_name[i].rgba;
                if ((int)i != focus_row)
                    d->fill(40, y, 446, 64, 190, 30, 45);
                if (blob)
                    d->blit(c->sl_name[i].x, c->sl_name[i].y,
                            c->sl_name[i].w, c->sl_name[i].h, blob);
            }
        }
        if (c->screen == SCREEN_TRANSPONDER_LIST) {
            if (!c->tp_built)
                tp_build_rows(c);
            for (unsigned i = 0; i < c->tp_count; i++) {
                int y = settings_row_y((int)i) - 2 - SETTINGS_TEXT_MARGIN;
                const unsigned char *blob =
                    (int)i == focus_row && c->tp_name[i].rgba_focus
                        ? c->tp_name[i].rgba_focus
                        : c->tp_name[i].rgba;
                if ((int)i != focus_row)
                    d->fill(40, y, 446, 64, 190, 30, 45);
                if (blob)
                    d->blit(c->tp_name[i].x, c->tp_name[i].y,
                            c->tp_name[i].w, c->tp_name[i].h, blob);
            }
        }
        if (c->screen == SCREEN_ANT_DIALOG) {
            if (!c->ad_built)
                ad_build_rows(c);
            for (unsigned i = 0; i < c->ad_count; i++) {
                int y = settings_row_y((int)i) - 2 - SETTINGS_TEXT_MARGIN;
                const unsigned char *blob =
                    (int)i == focus_row && c->ad_name[i].rgba_focus
                        ? c->ad_name[i].rgba_focus
                        : c->ad_name[i].rgba;
                if ((int)i != focus_row)
                    d->fill(40, y, 446, 64, 190, 30, 45);
                if (blob)
                    d->blit(c->ad_name[i].x, c->ad_name[i].y,
                            c->ad_name[i].w, c->ad_name[i].h, blob);
            }
        }
        /* SVGSelectionBox::renderBackground10b3798 creates images12/13
         * (img index: select_left/right.png) from transformed iconL/iconR.
         * rowItems460 selectionbox with the same explicit749px row gives
         * (399,rowY+8,362,60). FA504's18px caps and icon Y121-mask107
         * yield x399/743 and rowY+22. updateArrows10b4020 shows both for
         * focused, enabled, wrapping choices. These captured choice rows are
         * still reconstruction data; provider-specific arrow gating is open. */
        if (c->settings_tab == 0 &&
            (focus_row == 0 || focus_row == 5 || focus_row == 7)) {
            int y = settings_row_y(focus_row) + 22;
            d->blit(399, y, select_left->w, select_left->h, select_left->rgba);
            d->blit(743, y, select_right->w, select_right->h, select_right->rgba);
        }
        if (c->title.rgba) {
            /* Live tab title over the captured title glyphs. The erase covers
             * the composed box only: it starts at x=108, so the captured tab
             * glyph icon (ink x41..99) is untouched, and it ends at y=95, so
             * the tab buttons (y104+) and row 0 (y180+) are untouched. */
            d->fill(SETTINGS_TITLE_X, SETTINGS_TITLE_Y, SETTINGS_TITLE_W,
                    SETTINGS_TITLE_H, 190, 30, 45);
            d->blit(c->title.x, c->title.y, c->title.w, c->title.h, c->title.rgba);
        }
    }
    c->scene_painted = 1;
    if (d->present() != 0) {
        c->api->log(c->api->priv, OA_LOG_ERROR, "settings panel present failed");
        return;
    }
    c->api->log(c->api->priv, OA_LOG_INFO, "painted captured picture-settings panel");
}

/* Apps-grid scrollbar rasterizer. The recovered render ops drive this:
 * surface 0 is the #811924 track, surface 1 the #FFFFFF bar; the top/bottom
 * caps are 20/16 px and the row fills the remainder. */
struct apps_sbar_ctx {
    struct ctx *c;
    int surface[2][4];
    int row[4];
};
static struct apps_sbar_ctx *g_apps_sbar;

static int32_t apps_supplier(struct oa_svg_scrollbar_render *r,int32_t id)
{ (void)r;(void)id;return 1; }
static void apps_window(struct oa_svg_scrollbar_render *r,int32_t rect[4])
{
    (void)r;
    rect[0]=APPS_TRACK_X;rect[1]=APPS_TRACK_Y;
    rect[2]=APPS_TRACK_X+APPS_TRACK_W;
    rect[3]=APPS_TRACK_Y+APPS_TRACK_H;
}
static void apps_resize(struct oa_svg_scrollbar_render *r,int surface,
    const int32_t rect[4])
{ (void)r;memcpy(g_apps_sbar->surface[surface],rect,16); }
static void apps_clear(struct oa_svg_scrollbar_render *r,int surface)
{ (void)r;(void)surface; }
static void apps_rect(struct oa_svg_scrollbar_render *r,int32_t rect[4],
    int32_t left,int32_t top,int32_t right,int32_t bottom)
{
    (void)r;
    rect[0]=left;rect[1]=top;rect[2]=right;rect[3]=bottom;
}
static void apps_reset(struct oa_svg_scrollbar_render *r) { (void)r; }
static void apps_align(struct oa_svg_scrollbar_render *r,int align)
{ (void)r;(void)align; }
static void apps_mask_surface(struct oa_svg_scrollbar_render *r,
    const int32_t rect[4])
{ (void)r;(void)rect; }
static void apps_mask_name(struct oa_svg_scrollbar_render *r,int32_t id)
{ (void)r;(void)id; }
static void apps_mask_container(struct oa_svg_scrollbar_render *r) { (void)r; }
static void apps_draw(struct oa_svg_scrollbar_render *r,int surface,
    int32_t image,int32_t id,int transform)
{
    (void)r;(void)image;
    int *s=g_apps_sbar->surface[surface];
    int x=s[0],y=s[1],w=s[2]-s[0],h=s[3]-s[1];
    int cr=surface==0?129:255,cg=surface==0?25:255,cb=surface==0?36:255;
    if (transform==0) {
        if (id==3 || id==32)
            g_apps_sbar->c->d->fill(x,y,w,APPS_CAP_TOP,cr,cg,cb);
        else if (id==12 || id==33)
            g_apps_sbar->c->d->fill(x,y+h-APPS_CAP_BOTTOM,w,APPS_CAP_BOTTOM,cr,cg,cb);
    } else {
        int *rr=g_apps_sbar->row;
        g_apps_sbar->c->d->fill(x+rr[0],y+rr[1],rr[2]-rr[0],rr[3]-rr[1],cr,cg,cb);
    }
}
static int32_t apps_rect_height(struct oa_svg_scrollbar_render *r,int32_t id)
{
    (void)r;
    if(id==15||id==34)return APPS_CAP_TOP;
    if(id==24||id==35)return APPS_CAP_BOTTOM;
    return 0;
}
static void apps_vertical_rect(struct oa_svg_scrollbar_render *r,
    const int32_t rect[4])
{ (void)r;memcpy(g_apps_sbar->row,rect,16); }
static void apps_vertical_name(struct oa_svg_scrollbar_render *r,int32_t id)
{ (void)r;(void)id; }
static void apps_vertical_container(struct oa_svg_scrollbar_render *r) { (void)r; }
static const struct oa_svg_scrollbar_render_ops apps_sbar_ops={
    apps_supplier,apps_window,apps_resize,apps_clear,apps_rect,apps_reset,
    apps_align,apps_mask_surface,apps_mask_name,apps_mask_container,apps_draw,
    apps_rect_height,apps_vertical_rect,apps_vertical_name,
    apps_vertical_container};

static void paint_app_label(struct ctx *c, int x, int y, int idx)
{
    if (!c || !c->d || !c->app_font_on || idx < 0 || idx >= MAX_GRID)
        return;
    const char *text = c->grid_labels[idx];
    if (!text[0])
        return;
    unsigned char *crop = NULL;
    int ink_x = 0, w = 0, h = 0;
    /* Firmware centres the physical text width, not the ink bbox. */
    if (oa_apps_label_render(&c->app_font, text, APPS_CELL_W, 8,
                             &crop, &ink_x, &w, &h) != 0)
        return;
    c->d->blit(x + ink_x, y + 189, w, h, crop);
    free(crop);
}

/* SVGGrid::onDownKey moves the window by one row (columns) when the focused
 * row reaches the last visible row; FullScreenGrid::onNextKey does the same
 * when wrapping past the last column. The window is therefore row-aligned and
 * first is at most (total_rows - APPS_ROWS) * APPS_COLS. */
static int apps_first_row(const struct ctx *c)
{
    int total_rows=(c->grid_count+APPS_COLS-1)/APPS_COLS;
    int row=c->grid_sel/APPS_COLS;
    int first=row>=APPS_ROWS?row-APPS_ROWS+1:0;
    int max_first=total_rows>APPS_ROWS?total_rows-APPS_ROWS:0;
    return first>max_first?max_first:first;
}

static int apps_first_visible(const struct ctx *c)
{
    return apps_first_row(c)*APPS_COLS;
}

static void paint_apps(struct ctx *c)
{
    const oa_ui_engine_iface *d=c->d;
    int W=0,H=0;
    if (!d) return;
    if (d->info(&W,&H,NULL,NULL) != 0 || W<=0 || H<=0) return;
    const oa_ui_icon *background=find_icon(c,"background_fullscreen");
    int stock=background && background->w>0 && background->h>0;
    if (stock) {
        d->blit(0,0,background->w,background->h,background->rgba);
        /* DialogFullScreenPortal.svg top strip 0,0,1921,162 #481730 is
         * opaque over the theme background. */
        d->fill(0,0,1921,162,0x48,0x17,0x30);
    } else {
        if (d->clear_rgba(36,38,40,153)) return;
        /* DialogFullScreenPortal.svg top strip 0,0,1921,162 #481730. */
        d->fill(0,0,1921,162,0x48,0x17,0x30);
    }
    const oa_ui_icon *title=find_icon(c,"apps_title");
    if (stock && title && title->w>0 && title->h>0)
        d->blit(81,68,title->w,title->h,title->rgba);
    int first=apps_first_visible(c);
    for (int row=0;row<APPS_ROWS;row++) for (int col=0;col<APPS_COLS;col++) {
        int idx=first+row*APPS_COLS+col;
        if (idx>=c->grid_count) continue;
        int x=APPS_X+col*APPS_CELL_W,y=APPS_Y+row*APPS_CELL_H;
        if (idx==c->grid_sel) {
            if (stock) d->fill(x,y,APPS_CELL_W,APPS_CELL_H,247,148,30);
            else d->fill(x-4,y-4,APPS_CELL_W+8,APPS_CELL_H+8,247,148,30);
        }
        if (!stock) d->fill(x,y,APPS_CELL_W,APPS_CELL_H,20,20,20);
        const oa_ui_icon *icon=find_icon(c,c->grid_cards[idx]);
        if (icon && icon->w>0 && icon->h>0) {
            if (stock) {
                /* Every stock tile, focused or not, is 294x165 at cell+7,+7;
                 * the focus state only paints the orange cell backdrop. The
                 * earlier full-width focused tile was a measurement error. */
                int w=294,h=w*icon->h/icon->w;
                if (h>166) { h=166;w=h*icon->w/icon->h; }
                d->blit_scaled(x+7,y+7,w,h,
                    icon->w,icon->h,icon->rgba);
            } else {
                int w=APPS_CELL_W-40,h=w*icon->h/icon->w;
                if (h>APPS_CELL_H-20) { h=APPS_CELL_H-20;w=h*icon->w/icon->h; }
                d->blit_scaled(x+(APPS_CELL_W-w)/2,y+(APPS_CELL_H-h)/2,w,h,
                    icon->w,icon->h,icon->rgba);
            }
        }
        if (stock && idx==c->grid_sel) {
            if (idx==0) {
                const oa_ui_icon *label=find_icon(c,"markt_label");
                if (label && label->w>0 && label->h>0)
                    d->blit(x+125,y+189,label->w,label->h,label->rgba);
            } else {
                paint_app_label(c,x,y,idx);
            }
        }
    }
    if (stock) {
        /* The stock apps page draws a thin white scrollbar over the
         * gradient rather than the dark themed track. */
        d->fill(1750,180,4,688,129,25,36);
        if (c->grid_count > APPS_VISIBLE) {
            int bar=688*APPS_VISIBLE/(int)c->grid_count-APPS_CAP_BOTTOM;
            if (bar<36)bar=36;
            if (bar>688)bar=688;
            int total_rows=(c->grid_count+APPS_COLS-1)/APPS_COLS;
            int max_first=total_rows>APPS_ROWS
                ? (total_rows-APPS_ROWS)*APPS_COLS : 0;
            int pos=max_first>0 ? (688-bar)*first/max_first : 688-bar;
            if (pos<0) pos=0;
            if (pos>688-bar) pos=688-bar;
            if (bar<688) d->fill(1750,180+pos,4,bar,255,255,255);
        }
    } else {
        struct oa_svg_scrollbar_render sr;
        memset(&sr,0,sizeof sr);
        sr.skin.cached_image[0]=1;
        sr.state.min_bar=APPS_CAP_TOP+APPS_CAP_BOTTOM;
        sr.state.total=c->grid_count;
        sr.state.visible=APPS_VISIBLE;
        sr.state.first=first;
        struct apps_sbar_ctx sb;
        memset(&sb,0,sizeof sb);
        sb.c=c;
        g_apps_sbar=&sb;
        /* This immediate raster adapter has no retained surface to clear.
         * Suppress the whole scrollbar when the firmware geometry hides its
         * bar, rather than leaving the track painted after a no-op clear. */
        if (c->grid_count > APPS_VISIBLE) {
            oa_svg_scrollbar_render_background(&sr,&apps_sbar_ops);
            oa_svg_scrollbar_render_bar(&sr,&apps_sbar_ops);
        }
        g_apps_sbar=NULL;
    }
    if (d->present()!=0) {
        c->api->log(c->api->priv,OA_LOG_ERROR,"apps grid present failed");
        return;
    }
    c->api->log(c->api->priv,OA_LOG_INFO,
        "painted %s apps grid: %d items, first %d",
        stock?"stock":"synthetic",c->grid_count,first);
}

static void channel_text_blit(struct ctx *c, const char *text, int x, int y,
    int width, int height, int focused)
{
    if (!c || !c->d || !c->text_on || !text || !*text || width <= 0 || height <= 0)
        return;
    int advance = 0;
    if (oa_font_text_measure(&c->font, text, 0, &advance) || advance <= 0)
        return;
    int w = advance < width ? advance : width;
    unsigned char *rgba = calloc((size_t)w * (size_t)height * 4u, 1);
    if (!rgba) return;
    oa_canvas canvas = { rgba, w, height };
    const uint8_t ink[4] = {
        (uint8_t)(focused ? 126 : 255),
        (uint8_t)(focused ? 0 : 255),
        (uint8_t)(focused ? 10 : 255), 255
    };
    struct oa_font_clip clip = { 0, 0, w, height };
    if (!oa_font_text_draw(&canvas, &c->font, text, 0, 0, ink, 0, &clip))
        c->d->blit(x, y, w, height, rgba);
    free(rgba);
}

static void paint_channels_stock(struct ctx *c);
static void paint_channel_filter_popup(struct ctx *c);
static void paint_channel_goto(struct ctx *c);
static void paint_channel_edit_panel(struct ctx *c);
static int stock_channel_fonts(struct ctx *c);

static void paint_channels(struct ctx *c)
{
    const oa_ui_engine_iface *d = c->d;
    int W = 0, H = 0;
    if (!c || !d || d->info(&W, &H, NULL, NULL) || W <= 0 || H <= 0)
        return;
    if (atoi(c->api->config_get(c->api->priv, "ui.channels_stock", "0")) == 1) {
        int stock_rc = stock_channel_fonts(c);
        if (stock_rc == 0) {
            paint_channels_stock(c);
            return;
        }
        c->api->log(c->api->priv, OA_LOG_WARN,
                    "stock channel fonts unavailable (%d); provisional", stock_rc);
    }
    if (d->clear_rgba(36, 38, 40, 153)) return;

    const oa_channel_iface *channels =
        c->api->lookup(c->api->priv, OA_SVC_CHANNELS, 1);
    const struct oa_channel_snapshot *runtime =
        channels ? channels->snapshot() : NULL;
    int have_runtime = runtime && runtime->count > 0;

    d->fill(0, 0, 1921, 162, 72, 23, 48);
    d->fill(0, 162, 1921, CH_MARKER_H,
        have_runtime ? 190 : 190, have_runtime ? 120 : 30,
        have_runtime ? 30 : 45);
    channel_text_blit(c,
        have_runtime ? "RUNTIME ACTIVE LIST - LCN/VISIBILITY UNAVAILABLE"
                     : "PROVISIONAL STORED ORDER - NOT RUNTIME EASI",
        20, 166, 1800, CH_MARKER_H, 0);

    const oa_service_list_iface *svc = NULL;
    const struct oa_service_list *list = NULL;
    size_t *order = NULL;
    size_t total = 0;
    if (have_runtime) {
        total = runtime->count;
    } else {
        svc = c->api->lookup(c->api->priv, OA_SVC_SERVICE_LIST, 1);
        list = svc ? svc->snapshot() : NULL;
        if (list) {
            struct oa_service_query q;
            memset(&q, 0, sizeof q);
            q.source_mask = 0x7;
            q.sort = OA_SERVICE_SORT_CHANNEL_NO;
            order = malloc(list->count * sizeof *order);
            if (!order || oa_service_list_query(list, &q, order, list->count,
                    &total))
                total = 0;
        }
    }

    if (total == 0)
        c->chan_sel = 0;
    else if (c->chan_sel >= (int)total)
        c->chan_sel = (int)total - 1;
    int first = c->chan_sel >= CH_ROWS ? c->chan_sel - CH_ROWS + 1 : 0;
    for (int row = 0; row < CH_ROWS && first + row < (int)total; row++) {
        int index = first + row;
        int focused = index == c->chan_sel;
        int y = CH_ROW_Y + row * CH_ROW_H;
        d->fill(CH_X, y, CH_W, CH_ROW_H - 4,
                focused ? 247 : 20, focused ? 148 : 20,
                focused ? 30 : 20);
        char name[OA_SERVICE_NAME_MAX + 1];
        const char *source = "";
        int64_t number = 0;
        if (have_runtime) {
            const struct oa_channel_entry *entry = &runtime->entries[index];
            source = entry->name;
            number = entry->rsn;
        } else {
            const struct oa_service_row *service =
                &list->rows[order[index]];
            source = service->name;
            number = service->channel_no;
        }
        size_t n = 0;
        for (; source[n] && n < OA_SERVICE_NAME_MAX; n++)
            name[n] = (unsigned char)source[n] < 32 ? '?' : source[n];
        name[n] = '\0';
        char line[OA_SERVICE_NAME_MAX + 64];
        snprintf(line, sizeof line, "%" PRId64 "  %s", number, name);
        channel_text_blit(c, line, CH_X + 20, y + 2, CH_W - 40,
                          CH_ROW_H - 6, focused);
    }
    if (svc) c->api->release(c->api->priv, OA_SVC_SERVICE_LIST);
    if (channels) c->api->release(c->api->priv, OA_SVC_CHANNELS);
    free(order);
    c->scene_painted = 1;
    if (d->present() != 0) {
        c->api->log(c->api->priv, OA_LOG_ERROR, "channel list present failed");
        return;
    }
    c->api->log(c->api->priv, OA_LOG_INFO,
        "painted %s channel list: %zu rows",
        have_runtime ? "runtime" : "stored", total);
}

/* Render one ink-cropped text blob. `x,y` are the captured ink top-left, not
 * the pen origin, so the vendor font bearings do not shift the layout. */
static int channel_text_crop(const struct oa_bitmap_font *font, const char *text,
                             const uint8_t ink[4], unsigned char **rgba,
                             int *w, int *h, int *left, int *top)
{
    if (!font || !font->pixels || !text || !*text || !rgba || !w || !h)
        return -EINVAL;
    int advance = 0;
    if (oa_font_text_measure(font, text, 0, &advance) != 0 ||
        advance < 1 || advance > 2048)
        return -EINVAL;
    int cw = advance + 64, ch = 192;
    unsigned char *scratch = calloc((size_t)cw * (size_t)ch * 4u, 1);
    if (!scratch)
        return -ENOMEM;
    oa_canvas cv = { scratch, cw, ch };
    int rc = oa_font_text_draw(&cv, font, text, 32, 32, ink, 0, NULL);
    if (rc) {
        free(scratch);
        return rc;
    }
    int minx = cw, miny = ch, maxx = -1, maxy = -1;
    for (int y = 0; y < ch; y++)
        for (int x = 0; x < cw; x++)
            if (scratch[((size_t)y * (size_t)cw + (size_t)x) * 4u + 3u]) {
                if (x < minx) minx = x;
                if (x > maxx) maxx = x;
                if (y < miny) miny = y;
                if (y > maxy) maxy = y;
            }
    if (maxx < minx || maxy < miny) {
        free(scratch);
        return -ENOENT;
    }
    int cwi = maxx - minx + 1, chi = maxy - miny + 1;
    unsigned char *crop = calloc((size_t)cwi * (size_t)chi * 4u, 1);
    if (!crop) {
        free(scratch);
        return -ENOMEM;
    }
    for (int y = 0; y < chi; y++)
        memcpy(crop + (size_t)y * (size_t)cwi * 4u,
               scratch + ((size_t)(miny + y) * (size_t)cw + (size_t)minx) * 4u,
               (size_t)cwi * 4u);
    free(scratch);
    *rgba = crop;
    *w = cwi;
    *h = chi;
    /* The scratch string is drawn at (32,32), so the crop's screen offset
     * relative to the string origin is (minx-32, miny-32). */
    if (left)
        *left = minx - 32;
    if (top)
        *top = miny - 32;
    return 0;
}

static void channel_text_at(struct ctx *c, const struct oa_bitmap_font *font,
                            const char *text, int x, int y,
                            uint8_t r, uint8_t g, uint8_t b)
{
    if (!c || !c->d)
        return;
    const uint8_t ink[4] = { r, g, b, 255 };
    unsigned char *rgba = NULL;
    int w = 0, h = 0;
    if (channel_text_crop(font, text, ink, &rgba, &w, &h, NULL, NULL) != 0)
        return;
    c->d->blit(x, y, w, h, rgba);
    free(rgba);
}

/* Stock channel screen, gated by ui.channels_stock=1. Rectangles and colours
 * come from common/channel_layout.c; the text ink anchors are measured from
 * the p0/04 capture (fonts: see stock_channel_fonts). The header icon and
 * scrollbar are not painted yet. */
static void paint_channels_stock(struct ctx *c)
{
    const oa_ui_engine_iface *d = c->d;
    oa_channel_layout l;
    if (!d || oa_channel_layout_default(&l) != 0)
        return;
    if (d->clear(0, 0, 0))
        return;
    d->fill(l.panel.x, l.panel.y, l.panel.x1 - l.panel.x,
            l.panel.y1 - l.panel.y,
            l.panel_rgb[0], l.panel_rgb[1], l.panel_rgb[2]);
    d->fill(l.banner.x, l.banner.y, l.banner.x1 - l.banner.x,
            l.banner.y1 - l.banner.y,
            l.banner_rgb[0], l.banner_rgb[1], l.banner_rgb[2]);
    /* Theme asset channel_small.png (record 60x60, ink bbox 2,9..58,57) is
     * drawn at 30,14; its white-threshold ink lands at the captured 32,23..85,68. */
    const oa_ui_icon *icon = find_icon(c, "channel_small");
    if (icon)
        d->blit(30, 14, icon->w, icon->h, icon->rgba);

    const struct oa_bitmap_font *small =
        c->app_font_on ? &c->app_font : &c->stock_tab_font;
    /* One selected tab: white fill with the captured 1 px off-white right
     * edge; the others get the 1 px #CC6B74 border over the #C14753 interior.
     * AdvancedChannelListDialog::onLeftRightPress forwards Left/Right to the
     * tab bar, so chan_tab selects the pane. */
    if (c->chan_tab < 0) c->chan_tab = 0;
    if (c->chan_tab > 2) c->chan_tab = 2;
    for (int i = 0; i < 3; i++) {
        const oa_channel_rect *t = &l.tabs[i];
        if (i == c->chan_tab) {
            d->fill(t->x, t->y, t->x1 - t->x, t->y1 - t->y,
                    l.tab_selected_rgb[0], l.tab_selected_rgb[1],
                    l.tab_selected_rgb[2]);
            d->fill(t->x1 - 1, t->y, 1, t->y1 - t->y, 253, 250, 250);
        } else {
            d->fill(t->x, t->y, t->x1 - t->x, t->y1 - t->y, 204, 107, 116);
            d->fill(t->x + 1, t->y + 1, t->x1 - t->x - 2,
                    t->y1 - t->y - 2, l.tab_rgb[0], l.tab_rgb[1],
                    l.tab_rgb[2]);
        }
    }

    channel_text_at(c, &c->font, "Zenders", 122, 21, 255, 255, 255);
    channel_text_at(c, &c->stock_subtitle_font, "Alleen TV", 123, 63,
                    l.muted_rgb[0], l.muted_rgb[1], l.muted_rgb[2]);
    if (c->chan_tab == 0)
        channel_text_at(c, &c->stock_tab_font, "Bekijken", 80, 116,
                        129, 25, 36);
    else
        channel_text_at(c, &c->stock_tab_font, "Bekijken", 80, 116,
                        255, 255, 255);
    channel_text_at(c, small, "Bewerken", 333, 118,
                    c->chan_tab == 1 ? 129 : 255,
                    c->chan_tab == 1 ? 25 : 255,
                    c->chan_tab == 1 ? 36 : 255);
    channel_text_at(c, small, "Filter", 615, 118,
                    c->chan_tab == 2 ? 129 : 255,
                    c->chan_tab == 2 ? 25 : 255,
                    c->chan_tab == 2 ? 36 : 255);

    const oa_channel_iface *channels =
        c->api->lookup(c->api->priv, OA_SVC_CHANNELS, 1);
    const struct oa_channel_snapshot *runtime =
        channels ? channels->snapshot() : NULL;
    int have_runtime = runtime && runtime->count > 0;
    const oa_service_list_iface *svc = NULL;
    const struct oa_service_list *list = NULL;
    size_t *order = NULL;
    size_t total = 0;
    if (have_runtime) {
        total = runtime->count;
    } else {
        svc = c->api->lookup(c->api->priv, OA_SVC_SERVICE_LIST, 1);
        list = svc ? svc->snapshot() : NULL;
        if (list) {
            struct oa_service_query q;
            memset(&q, 0, sizeof q);
            q.source_mask = 0x7;
            q.sort = OA_SERVICE_SORT_CHANNEL_NO;
            order = malloc(list->count * sizeof *order);
            if (!order || oa_service_list_query(list, &q, order, list->count,
                    &total))
                total = 0;
        }
    }
    if (total == 0)
        c->chan_sel = 0;
    else if (c->chan_sel >= (int)total)
        c->chan_sel = (int)total - 1;
    int visible = oa_channel_visible_rows(&l);
    if (visible < 1) visible = 1;
    int first = c->chan_sel >= visible ? c->chan_sel - (visible - 1) : 0;
    for (int row = 0; row < visible && first + row < (int)total; row++) {
        oa_channel_rect rr;
        if (oa_channel_row_rect(&l, row, &rr) != 0)
            break;
        int index = first + row;
        int focused = index == c->chan_sel;
        if (focused)
            d->fill(rr.x, rr.y, rr.x1 - rr.x, rr.y1 - rr.y,
                    l.focus_rgb[0], l.focus_rgb[1], l.focus_rgb[2]);
        const char *source = "";
        int source_kind = OA_SERVICE_SOURCE_DVB;
        if (have_runtime) {
            source = runtime->entries[index].name;
            source_kind = oa_channel_type_is_analog(runtime->entries[index].type)
                ? OA_SERVICE_SOURCE_ANALOG : OA_SERVICE_SOURCE_DVB;
        } else {
            const struct oa_service_row *service = &list->rows[order[index]];
            source = service->name;
            source_kind = service->source;
        }
        char name[OA_SERVICE_NAME_MAX + 1];
        size_t n = 0;
        for (; source[n] && n < OA_SERVICE_NAME_MAX; n++)
            name[n] = (unsigned char)source[n] < 32 ? '?' : source[n];
        name[n] = '\0';
        const struct oa_bitmap_font *rowf =
            focused && c->font_title_data ? &c->font_title : &c->font_num;
        int ytop = rr.y + (focused ? 15 : 22);
        const uint8_t *ink = focused ? l.focus_text_rgb : l.text_rgb;
        const uint8_t type_ink[3] = { 255, 255, 255 };
        char number[16];
        snprintf(number, sizeof number, "%d.", index + 1);
        unsigned char *crop = NULL;
        int w = 0, h = 0;
        const uint8_t number_ink[4] = { ink[0], ink[1], ink[2], 255 };
        if (channel_text_crop(rowf, number, number_ink, &crop, &w, &h,
                               NULL, NULL) == 0) {
            d->blit(263 - w, ytop, w, h, crop);
            free(crop);
        }
        crop = NULL;
        if (channel_text_crop(rowf, name, number_ink, &crop, &w, &h,
                               NULL, NULL) == 0) {
            d->blit(focused ? 313 : 310, ytop, w, h, crop);
            free(crop);
        }
        const char *type = source_kind == OA_SERVICE_SOURCE_ANALOG ?
                           "ATV" : "DTV";
        crop = NULL;
        const uint8_t marker_ink[4] = { type_ink[0], type_ink[1],
                                        type_ink[2], 255 };
        if (channel_text_crop(&c->stock_marker_font, type, marker_ink,
                              &crop, &w, &h, NULL, NULL) == 0) {
            d->blit(754 - w, rr.y + (rr.y1 - rr.y - h) / 2, w, h, crop);
            free(crop);
        }
    }
    /* SVGListBoxBase::createScrollBars 0x010bbd38 + SVGScrollBar
     * calculateBarSizeAndPosition 0x010c3af0: the window is 768..771 x
     * 195..1011 (11 visible rows, min bar 36 from the 20+16 px caps).
     * renderBackground paints the #811924 track over the whole window and
     * renderBar draws the white moving bar on top; with bar_size 0 both
     * surfaces are cleared, so neither paints without a bar. */
    if (total > (size_t)visible) {
        struct oa_svg_scrollbar_state st;
        memset(&st, 0, sizeof st);
        st.total = (int32_t)total;
        st.visible = visible;
        st.first = first;
        st.min_bar = l.scroll_min_bar;
        oa_svg_scrollbar_calculate(&st, l.scroll.y1 - l.scroll.y);
        if (st.bar_size > 0) {
            d->fill(l.scroll.x, l.scroll.y, l.scroll.x1 - l.scroll.x,
                    l.scroll.y1 - l.scroll.y,
                    l.track_rgb[0], l.track_rgb[1], l.track_rgb[2]);
            d->fill(l.scroll.x, l.scroll.y + st.bar_pos,
                    l.scroll.x1 - l.scroll.x, st.bar_size, 255, 255, 255);
        }
    }
    if (svc) c->api->release(c->api->priv, OA_SVC_SERVICE_LIST);
    if (channels) c->api->release(c->api->priv, OA_SVC_CHANNELS);
    free(order);
    paint_channel_filter_popup(c);
    paint_channel_edit_panel(c);
    paint_channel_goto(c);
    c->scene_painted = 1;
    if (d->present() != 0) {
        c->api->log(c->api->priv, OA_LOG_ERROR,
                    "stock channel list present failed");
        return;
    }
    c->api->log(c->api->priv, OA_LOG_INFO,
                "painted stock channel list: %zu rows", total);
}

static void paint_pvr(struct ctx *c);
static void paint_pvr_synopsis(struct ctx *c);
static void paint_epg(struct ctx *c);
static void paint_epg_options(struct ctx *c);
static void paint_epg_synopsis(struct ctx *c);

static void pvr_text(struct ctx *c, const char *text, int x, int y,
                     uint8_t r, uint8_t g, uint8_t b)
{
    channel_text_at(c, &c->font, text, x, y, r, g, b);
}

/* TabButtonFA/UFA/FI/UFI (BinSVG 522..525): the selected tab is a white pill
 * with #811924 text; unselected tabs are transparent with white text. The
 * vendor SVGButton::create 0x010aea28 looks the label up through
 * UIResourceManager::lookupString, so these are text buttons, not glyph art. */
static const char *tab_label(const oa_i18n_iface *i18n, const char *key,
                             const char *fallback)
{
    const char *text = i18n ? i18n->translate(key, NULL) : fallback;
    return text && *text ? text : fallback;
}

/* Tab labels use the smaller button font (record 12 by default); font7 is
 * 61 px and overflows a 300x59 tab for "Nu/Volgende schema". */
static int tab_font_open(struct ctx *c)
{
    if (!c)
        return -EINVAL;
    if (c->tab_font_on)
        return 0;
    if (!c->font_pack.count)
        return -ENOTSUP;
    int id = atoi(c->api->config_get(c->api->priv, "ui.tab_font_id", "4"));
    if (id < 0)
        return -EINVAL;
    int rc = settings_font_open(&c->font_pack, id, &c->tab_font,
                                &c->tab_font_data);
    if (rc)
        return rc;
    c->tab_font_on = 1;
    return 0;
}

/* The row-indicator assets right_arrow/lock/play_disallowed/tv/radio are
 * white masks; record 692 gives every indicator rect stroke #111111, which the
 * vendor uses as the tint. Paint a tinted copy, leaving the recording dot
 * (a coloured asset) untouched. */
static void blit_tinted(struct ctx *c, const oa_ui_icon *icon, int x, int y,
                        uint8_t r, uint8_t g, uint8_t b)
{
    if (!c || !c->d || !icon || icon->w <= 0 || icon->h <= 0)
        return;
    size_t n = (size_t)icon->w * (size_t)icon->h;
    unsigned char *buf = malloc(n * 4u);
    if (!buf)
        return;
    for (size_t i = 0; i < n; i++) {
        buf[i * 4u] = r;
        buf[i * 4u + 1] = g;
        buf[i * 4u + 2] = b;
        buf[i * 4u + 3] = icon->rgba[i * 4u + 3u];
    }
    c->d->blit(x, y, icon->w, icon->h, buf);
    free(buf);
}

/* Small text for the space-info line: the same button font as the tabs,
 * because the three 460/508/402 px boxes do not fit font7. */
static void pvr_small_text(struct ctx *c, const char *text, int x, int y)
{
    if (!c || !c->d || !text || !*text)
        return;
    (void)tab_font_open(c);
    const struct oa_bitmap_font *font = c->tab_font_on ? &c->tab_font
                                                       : &c->font;
    channel_text_at(c, font, text, x, y, 255, 255, 255);
}

static void paint_tab(struct ctx *c, int x, int y, int w, int h,
                      const char *label, int selected)
{
    if (!c || !c->d || !label || !*label)
        return;
    if (selected)
        c->d->fill(x, y, w, h, 255, 255, 255);
    (void)tab_font_open(c);
    const struct oa_bitmap_font *font = c->tab_font_on ? &c->tab_font
                                                       : &c->font;
    int advance = 0, font_height = 0;
    /* Tolerate a font slightly taller than the button; the vendor textPos is
     * a 50 px inner box. */
    if (oa_font_text_measure(font, label, 0, &advance) != 0 ||
        advance <= 0 || advance > w - 8 ||
        oa_bitmap_font_height(font, &font_height) != 0 ||
        font_height <= 0 || font_height > h + 8)
        return;
    int tx = x + (w - advance) / 2;
    int ty = y + (h - font_height) / 2;
    if (selected)
        channel_text_at(c, font, label, tx, ty, 129, 25, 36);
    else
        channel_text_at(c, font, label, tx, ty, 255, 255, 255);
}

/* Stock PVR/recording list, gated by ui.pvr_stock=1. Layout is BinSVG 692
 * (DialogPlayList.svg); rows come from OA_SVC_PVR. Action glyph buttons,
 * disk stats and the scrollbar art are not painted yet. */
static int goto_font_open(struct ctx *c)
{
    if (!c)
        return -EINVAL;
    if (c->goto_font_on)
        return 0;
    if (!c->font_pack.count)
        return -ENOTSUP;
    /* The vendor default path draws the id from the context FontFinder
     * (type 0, height from the entry text rect): all four
     * gotoServiceTextEntryBox skins compose to regular/type 0 with height
     * >= 95 for any plausible window, so the finder invariantly selects
     * record 18 (80 px) — matching the stock 12x41 '1'. setFont(15) is
     * conditional on a bigFont description the stock dialog lacks, so 15
     * (25x85 '1') never applies. GOTO-FONT-2026-12-04. */
    int id = atoi(c->api->config_get(c->api->priv, "ui.goto_font_id", "18"));
    if (id < 0)
        return -EINVAL;
    int rc = settings_font_open(&c->font_pack, id, &c->goto_font,
                                &c->goto_font_data);
    if (rc)
        return rc;
    c->goto_font_on = 1;
    return 0;
}

/* Channel numbers in the same order the stock list renders: runtime RSN when
 * the EASI active list is ingested, else the stored DB sorted by channel
 * number with lcn when known and channel_no otherwise. */
static int channel_goto_numbers(struct ctx *c, uint32_t *numbers, int cap)
{
    int n = 0;
    const oa_channel_iface *channels =
        c->api->lookup(c->api->priv, OA_SVC_CHANNELS, 1);
    const struct oa_channel_snapshot *runtime =
        channels ? channels->snapshot() : NULL;
    if (runtime && runtime->count > 0) {
        for (size_t i = 0; i < runtime->count && n < cap; i++)
            numbers[n++] = runtime->entries[i].rsn;
        if (channels) c->api->release(c->api->priv, OA_SVC_CHANNELS);
        return n;
    }
    if (channels) c->api->release(c->api->priv, OA_SVC_CHANNELS);
    const oa_service_list_iface *svc =
        c->api->lookup(c->api->priv, OA_SVC_SERVICE_LIST, 1);
    const struct oa_service_list *list = svc ? svc->snapshot() : NULL;
    if (!list) {
        if (svc) c->api->release(c->api->priv, OA_SVC_SERVICE_LIST);
        return 0;
    }
    size_t *order = malloc(list->count * sizeof *order);
    size_t total = 0;
    if (order) {
        struct oa_service_query q;
        memset(&q, 0, sizeof q);
        q.source_mask = 0x7;
        q.sort = OA_SERVICE_SORT_CHANNEL_NO;
        if (oa_service_list_query(list, &q, order, list->count, &total) != 0)
            total = 0;
        for (size_t i = 0; i < total && n < cap; i++) {
            const struct oa_service_row *r = &list->rows[order[i]];
            numbers[n++] = r->lcn != 0 ? (uint32_t)r->lcn
                                       : (uint32_t)r->channel_no;
        }
        free(order);
    }
    if (svc) c->api->release(c->api->priv, OA_SVC_SERVICE_LIST);
    return n;
}

static int channel_goto_resolve(struct ctx *c, uint32_t value)
{
    uint32_t numbers[256];
    int n = channel_goto_numbers(c, numbers, (int)(sizeof numbers / sizeof numbers[0]));
    return oa_goto_find(numbers, (size_t)n, value);
}

/* GotoServiceDialog timer contract (onDigit 0x00d2262c): every digit kills
 * and restarts one single-shot timer — 1500 ms, or 3000 ms while the
 * keys-shortcut dialog is open. Select 0x20e or the timer runs
 * findServiceAndEndDialog 0x00d223f8 (getNumericContents -> service lookup ->
 * endDialog(result)); Exit codes 0x21f/0x28b dismiss without a lookup. */
static int goto_timeout_ms(struct ctx *c)
{
    int ms = atoi(c->api->config_get(c->api->priv, "ui.goto_timeout_ms",
                                     "1500"));
    return ms > 0 ? ms : 0;
}

static void goto_disarm(struct ctx *c)
{
    if (c->goto_tick) {
        c->api->timer_del(c->api->priv, c->goto_tick);
        c->goto_tick = 0;
    }
}

/* SVGDialog::create starts the record's animation_slide_down_fade_in
 * (probe id 0x3d -> full-screen type 5) for 1000 ms. The vendor applies it in
 * the graphics context above fb1; the scene warp is our equivalent. */
static void goto_start_anim(struct ctx *c)
{
    oa_goto_layout l;
    if (oa_goto_layout_default(&l) != 0)
        return;
    if (!c->anim || !c->anim->enabled())
        return;
    (void)c->anim->start(ANIM_GOTO, OA_ANIM_DIALOG, NULL, NULL,
                         (uint32_t)l.anim.duration_ms, NULL);
}

static void goto_stop_anim(struct ctx *c)
{
    if (c->anim) (void)c->anim->cancel(ANIM_GOTO);
    if (c->d) c->d->set_scene_transform(0, 0.0f);
}

static void goto_resolve_and_close(struct ctx *c)
{
    int index = channel_goto_resolve(c, oa_goto_value(&c->chan_goto));
    if (index >= 0)
        c->chan_sel = index;
    c->chan_goto_open = 0;
    goto_disarm(c);
    goto_stop_anim(c);
}

static void goto_tick_cb(void *ud)
{
    struct ctx *c = ud;
    c->goto_tick = 0;
    if (!c->chan_goto_open)
        return;
    goto_resolve_and_close(c);
    if (c->d) paint(c);
}

static void goto_arm(struct ctx *c)
{
    goto_disarm(c);
    int ms = goto_timeout_ms(c);
    if (ms <= 0)
        return;
    c->goto_tick = c->api->timer_add(c->api->priv, (uint32_t)ms, 0,
                                     goto_tick_cb, c);
}

/* Record-116 GotoServiceDialog overlay, opened by a digit on the stock channel
 * screen when ui.channels_goto=1. The live render is the firmware
 * volume_bg.png box (see oa_goto_layout); the digits are centred in it. */
static void paint_channel_goto(struct ctx *c)
{
    if (!c || !c->d || !c->chan_goto_open)
        return;
    if (atoi(c->api->config_get(c->api->priv, "ui.channels_goto", "0")) != 1) {
        c->chan_goto_open = 0;
        return;
    }
    oa_goto_layout l;
    if (oa_goto_layout_default(&l) != 0)
        return;
    const oa_ui_engine_iface *d = c->d;
    /* The named main_rectangle is layout metadata, not an opaque paint; the
     * live stock dialog leaves the channel screen visible and paints only the
     * entry box (read-only sampler capture 2026-11-19). */
    d->fill(l.entry_box.x, l.entry_box.y,
            l.entry_box.x1 - l.entry_box.x, l.entry_box.y1 - l.entry_box.y,
            l.entry_rgb[0], l.entry_rgb[1], l.entry_rgb[2]);
    if (c->chan_goto.len == 0)
        return;
    (void)goto_font_open(c);
    const struct oa_bitmap_font *font = c->goto_font_on ? &c->goto_font
                                                        : &c->font;
    int advance = 0, font_height = 0;
    if (oa_font_text_measure(font, c->chan_goto.digits, 0, &advance) != 0 ||
        oa_bitmap_font_height(font, &font_height) != 0)
        return;
    int cx = (l.entry_box.x + l.entry_box.x1) / 2;
    int cy = (l.entry_box.y + l.entry_box.y1) / 2;
    /* SVGTextEntryBox::renderBackground copies the skin textPos rect into
     * entry+0x320, and renderForeground draws into that surface. For the
     * goto skins its centre coincides with the entry box centre (both 125
     * on x), and the align-5 case of drawText resolves to centre/centre.
     * Centring follows the validated line renderer: physical width (not
     * the cropped ink box, not advance) — for single "1" all three models
     * agree at ink 119 (stock); for "9"/multi-digit strings physical
     * centring differs from ink-centring by 1 px (e.g. "9" ink 114,
     * "51" ink 107), the same discriminator as filter "Geen". */
    uint8_t digit_ink[4] = { l.digit_rgb[0], l.digit_rgb[1], l.digit_rgb[2], 255 };
    unsigned char *rgba = NULL;
    int w = 0, h = 0, left_off = 0;
    if (channel_text_crop(font, c->chan_goto.digits, digit_ink, &rgba,
                          &w, &h, &left_off, NULL) == 0) {
        struct oa_font_line_style vst = { 0, 0, 0, 2 * cx, 0, 3 };
        struct oa_font_line_layout vlo;
        int ink_x = cx - w / 2;
        if (oa_font_text_layout_line(font, c->chan_goto.digits, &vst, &vlo) == 0)
            ink_x = vlo.origin + left_off;
        d->blit(ink_x, cy - h / 2, w, h, rgba);
        free(rgba);
    }
}

/* Record-636 filter/sort popup (ChannelListFilterSortDialog). Drawn over the
 * channel screen before its present. Rows use the captured 70 px settings
 * step; the selected row is the theme orange with #7E000A text. */
static void paint_channel_filter_popup(struct ctx *c)
{
    if (!c || !c->d || !c->chan_filter_open)
        return;
    if (atoi(c->api->config_get(c->api->priv, "ui.channels_filter", "0")) != 1)
        return;
    oa_channel_filter_layout l;
    if (oa_channel_filter_layout_default(&l) != 0)
        return;
    const oa_ui_engine_iface *d = c->d;
    /* The authored record-636 rectangle is layout metadata: the live popup is
     * painted by the shared list box at 142,160..780,1080 in #3F0B13. */
    int w = l.render_panel.x1 - l.render_panel.x;
    int h = l.render_panel.y1 - l.render_panel.y;
    d->fill(l.render_panel.x, l.render_panel.y, w, h,
            l.render_panel_rgb[0], l.render_panel_rgb[1],
            l.render_panel_rgb[2]);

    const oa_channel_filter_item *items = oa_channel_filter_catalogue();
    const oa_i18n_iface *i18n = c->api->lookup(c->api->priv, OA_SVC_I18N, 1);
    const oa_ui_icon *select_left = find_icon(c, "select_left");
    const oa_ui_icon *select_right = find_icon(c, "select_right");
    if (!select_left || !select_right || select_left->w != 18 || select_left->h != 24 ||
        select_right->w != 18 || select_right->h != 24) {
        c->api->log(c->api->priv, OA_LOG_ERROR,
                    "channel filter requires exported 18x24 selection arrow assets");
        select_left = select_right = NULL;
    }
    (void)tab_font_open(c);
    int first = c->chan_filter.selected >= l.render_rows
                    ? c->chan_filter.selected - l.render_rows + 1 : 0;
    for (int row = 0; row < l.render_rows; row++) {
        int index = first + row;
        if (index >= OA_CHANNEL_FILTER_ITEMS)
            break;
        int y = l.render_focus.y + row * l.render_row_pitch;
        int focused = index == c->chan_filter.selected;
        /* Live-capture fit: normal labels/values use font7 (their ink widths
         * match the stock rows exactly); the focused row uses font16. The
         * per-row y offsets are capture-derived, not the still-unrecovered
         * vendor type-2 text-box geometry: same-string dense-ink tops show
         * rows 4-6 labels and rows 3-8 values a few px high, and the type-4
         * Reset row paints far above the uniform grid (measured, mechanism
         * open). The type-4 button path paints its label (renderItems case
         * 0xd54c76 type-4 body calls setText(button)), and the stock capture
         * shows a white Reset label, so the action row is painted. */
        /* Stock ink/coverage: enabled unfocused labels/values font7, the
         * focused row font20 bold (Zendertype ink 223x45, alpha-sum
         * 2423.7 vs stock 2423.8 — font16 gives 220x47/1815), and
         * disabled-row LABELS font16 while their values stay font7. */
        const struct oa_bitmap_font *label_font =
            !focused && !items[index].enabled && c->font_num_on ? &c->font_num :
            focused && c->font_bold_on ? &c->font_bold :
            focused && c->font_num_on ? &c->font_num : &c->font;
        const struct oa_bitmap_font *value_font =
            focused && c->font_bold_on ? &c->font_bold :
            focused && c->font_num_on ? &c->font_num : &c->font;
        if (focused)
            d->fill(l.render_focus.x, y,
                    l.render_focus.x1 - l.render_focus.x,
                    l.render_focus.y1 - l.render_focus.y,
                    l.focus_rgb[0], l.focus_rgb[1], l.focus_rgb[2]);
        /* Values use oa_filter_value_dy() (13/15). Labels use bottom-aligned
         * derived placement for unfocused rows (rowBottom - offset - H + 1);
         * focused font16 labels keep fitted 14 (centering predicts 237-238,
         * stock is 242, so centering is rejected); fitted per-row dy below
         * is fallback only when ink measurement fails. */
        int label_dy = 13, value_dy = 13;
        if (oa_filter_value_dy(focused, items[index].enabled, &value_dy) != 0)
            value_dy = 13;
        const char *label_for_ty =
            tab_label(i18n, items[index].key, items[index].key);
        int derived_ty = 0, derived_ok = 0;
        /* Bottom-alignment applies to unfocused rows; focused font16 labels
         * keep the fitted bar offset (stock bottom -8: centered-in-bar
         * predicts 237-238, stock is 242, so centering is rejected). */
        if (!focused) {
            unsigned char *mrgba = NULL;
            int mw = 0, mh = 0;
            const uint8_t white4[4] = { 255, 255, 255, 255 };
            int off = 21, top = 0;
            int off_rc = items[index].enabled
                             ? oa_filter_label_bottom_offset(label_for_ty, &off)
                             : oa_filter_disabled_label_bottom_offset(label_for_ty, &off);
            if (channel_text_crop(label_font, label_for_ty, white4, &mrgba,
                                  &mw, &mh, NULL, NULL) == 0 &&
                off_rc == 0 &&
                oa_filter_label_top(y + 66, off, mh, &top) == 0) {
                derived_ty = top;
                derived_ok = 1;
            }
            free(mrgba);
        }
        if (derived_ok) {
            label_dy = derived_ty - y;
        } else if (focused) {
            if (oa_filter_focused_label_dy(&label_dy) != 0)
                label_dy = 14;
        } else {
            label_dy = 13;
        }
        int ty = y + label_dy;
        if (ty < l.render_panel.y) ty = l.render_panel.y;
        const char *label = label_for_ty;
        const char *value = NULL;
        if (items[index].value_count > 0)
            value =
                tab_label(i18n, items[index].values[c->chan_filter.value[index]],
                          items[index].values[c->chan_filter.value[index]]);
        const unsigned char *ink = focused ? l.focus_text_rgb : l.text_rgb;
        /* Disabled rows use the UFI grey (settingListSelectionBoxUFI 507
         * textPos #AAAAAA) when unfocused; focus keeps the #7E000A ink. */
        static const unsigned char disabled_rgb[3] = { 170, 170, 170 };
        if (!focused && !items[index].enabled)
            ink = disabled_rgb;
        if (focused) {
            channel_text_at(c, label_font, label,
                            l.render_panel.x + 41, ty,
                            ink[0], ink[1], ink[2]);
        } else {
            /* Unfocused labels draw at string origin panel.x+37 (panel.x+39
             * for disabled UFI rows, whose stock ink sits 2 px right at the
             * same bearing); the crop drops the first-glyph bearing, so
             * blit at origin + left. Stock ink lefts fit this on every
             * enabled row (e.g. Favorieten bearing 4: ink 183). */
            const uint8_t link[4] = { ink[0], ink[1], ink[2], 255 };
            unsigned char *lrgba = NULL;
            int lw = 0, lh = 0, lleft = 0;
            if (channel_text_crop(label_font, label, link, &lrgba, &lw, &lh,
                                  &lleft, NULL) == 0) {
                d->blit(l.render_panel.x + (items[index].enabled ? 37 : 39) + lleft,
                        ty, lw, lh, lrgba);
                free(lrgba);
            } else {
                channel_text_at(c, label_font, label,
                                l.render_panel.x + 38, ty,
                                ink[0], ink[1], ink[2]);
            }
        }
        /* Only SettingType 2 rows own an SVGSelectionBox (renderItems case 2
         * @0x00d54c76 creates row+0x1014 from the selectionbox rect; the
         * type-4 Reset row takes the button body instead). Values are centred
         * in the box between the image caps; arrows follow updateArrows. */
        int is_selector = items[index].setting_type == 2;
        int advance = 0;
        if (is_selector && value && oa_font_text_measure(value_font, value, 0, &advance) == 0 &&
            advance > 0 && advance < w - 40) {
            /* SVGSelectionBox centres by PHYSICAL width (the line
             * renderer's width: advance sum adjusted by the last glyph's
             * right bearing), not by advance: "Geen" (adv 90, physical 88)
             * discriminates — stock ink at 566, advance-centring gave 565.
             * The validated line layout with a 1218-wide viewport centred
             * on 609 gives the vendor origin directly; the crop then blits
             * at origin + left. Fall back to advance-centring on failure.
             * Vertically the vendor draws at a fixed string origin
             * (rowY-4 enabled, rowY-2 UFI): ink top = origin + the string's
             * top offset, so "Geen" (top_off 18) sits 1 px below "Alles"
             * (17) at the same dy. Blit at dy - refTop + top with refTop
             * 17 (font7) / 18 (font16 focused), the "Alles" offsets. */
            const uint8_t vink[4] = { ink[0], ink[1], ink[2], 255 };
            unsigned char *vrgba = NULL;
            int vw = 0, vh = 0, vleft = 0, vtop = 0;
            if (channel_text_crop(value_font, value, vink, &vrgba, &vw, &vh,
                                  &vleft, &vtop) == 0) {
                int ref_top = focused ? (c->font_bold_on ? 19 : 18) : 17;
                struct oa_font_line_style vst = { 0, 0, 0, 1218, 0, 3 };
                struct oa_font_line_layout vlo;
                int origin_x = l.selector_value_center_x + 1 - (advance + 1) / 2;
                if (oa_font_text_layout_line(value_font, value, &vst, &vlo) == 0)
                    origin_x = vlo.origin;
                d->blit(origin_x + vleft,
                        y + value_dy - ref_top + vtop, vw, vh, vrgba);
                free(vrgba);
            }
        }
        /* SVGSelectionBox::updateArrows10b4020: both images are visible only
         * for a focused, enabled, wrapping selection with more than one item. */
        if (is_selector && focused && items[index].enabled && items[index].value_count > 1 && select_left && select_right) {
            int ay = l.selector_left.y + row * l.render_row_pitch;
            d->blit(l.selector_left.x, ay, select_left->w, select_left->h,
                    select_left->rgba);
            d->blit(l.selector_right.x, ay, select_right->w, select_right->h,
                    select_right->rgba);
        }
    }
    if (i18n) c->api->release(c->api->priv, OA_SVC_I18N);
}

/* Record-100 edit-options pane (ChannelEditOptionsDialog). Drawn over the
 * channel screen before its present. Visible options follow the recovered
 * switch conditions; the runtime flags are the project defaults (single
 * selection, editable name, deletable, not at home, no Rovi). */
static void paint_channel_edit_panel(struct ctx *c)
{
    if (!c || !c->d || !c->chan_edit_open)
        return;
    if (atoi(c->api->config_get(c->api->priv, "ui.channels_edit", "0")) != 1)
        return;
    oa_channel_edit_layout l;
    if (oa_channel_edit_layout_default(&l) != 0)
        return;
    const oa_ui_engine_iface *d = c->d;
    d->fill(l.panel.x, l.panel.y, l.panel.x1 - l.panel.x,
            l.panel.y1 - l.panel.y, l.panel_rgb[0], l.panel_rgb[1],
            l.panel_rgb[2]);
    d->fill(l.strip.x, l.strip.y, l.strip.x1 - l.strip.x,
            l.strip.y1 - l.strip.y, l.strip_rgb[0], l.strip_rgb[1],
            l.strip_rgb[2]);
    d->fill(l.content.x, l.content.y, l.content.x1 - l.content.x,
            l.content.y1 - l.content.y, l.content_rgb[0], l.content_rgb[1],
            l.content_rgb[2]);

    unsigned visible[OA_CHANNEL_EDIT_OPTIONS];
    unsigned count = 0;
    if (oa_channel_edit_visible(&c->chan_edit_in, visible,
                                OA_CHANNEL_EDIT_OPTIONS, &count) != 0 ||
        count == 0)
        return;
    if (c->chan_edit_sel < 0) c->chan_edit_sel = 0;
    if (c->chan_edit_sel >= (int)count) c->chan_edit_sel = (int)count - 1;

    const oa_i18n_iface *i18n = c->api->lookup(c->api->priv, OA_SVC_I18N, 1);
    (void)tab_font_open(c);
    const struct oa_bitmap_font *font = c->tab_font_on ? &c->tab_font
                                                       : &c->font;
    int font_height = 0;
    (void)oa_bitmap_font_height(font, &font_height);
    int first = c->chan_edit_sel >= l.visible_rows
                    ? c->chan_edit_sel - l.visible_rows + 1 : 0;
    for (int row = 0; row < l.visible_rows; row++) {
        int index = first + row;
        if (index >= (int)count)
            break;
        int y = l.list.y + row * l.row_pitch;
        int focused = index == c->chan_edit_sel;
        if (focused)
            d->fill(l.list.x, y, l.list.x1 - l.list.x, l.row_height,
                    l.focus_rgb[0], l.focus_rgb[1], l.focus_rgb[2]);
        const char *key = oa_channel_edit_label(visible[index],
                                                c->chan_edit_in.multiple_selection);
        char label[128];
        if (visible[index] == 5) {
            const char *fav = tab_label(i18n, "HLP_FAVOURITE_ADD_REMOVE",
                                        "HLP_FAVOURITE_ADD_REMOVE");
            const char *favs = tab_label(i18n, "FAVOURITES", "FAVOURITES");
            snprintf(label, sizeof label, "%s %s", fav, favs);
            key = label;
        } else if (key) {
            snprintf(label, sizeof label, "%s", tab_label(i18n, key, key));
            key = label;
        }
        if (!key)
            continue;
        int ty = y + (l.row_height - font_height) / 2;
        if (ty < l.list.y) ty = l.list.y;
        if (focused)
            channel_text_at(c, font, key, l.list.x + 12, ty,
                            l.focus_text_rgb[0], l.focus_text_rgb[1],
                            l.focus_text_rgb[2]);
        else
            channel_text_at(c, font, key, l.list.x + 12, ty,
                            l.text_rgb[0], l.text_rgb[1], l.text_rgb[2]);
    }
    if (i18n) c->api->release(c->api->priv, OA_SVC_I18N);
}

static void paint_pvr(struct ctx *c)
{
    const oa_ui_engine_iface *d = c->d;
    oa_pvr_layout l;
    if (!c || !d || oa_pvr_layout_default(&l) != 0)
        return;
    if (d->clear(0, 0, 0))
        return;
    d->fill(l.panel.x, l.panel.y, l.panel.x1 - l.panel.x,
            l.panel.y1 - l.panel.y,
            l.panel_rgb[0], l.panel_rgb[1], l.panel_rgb[2]);
    d->fill(l.header.x, l.header.y, l.header.x1 - l.header.x,
            l.header.y1 - l.header.y,
            l.header_rgb[0], l.header_rgb[1], l.header_rgb[2]);
    d->fill(l.subheader.x, l.subheader.y, l.subheader.x1 - l.subheader.x,
            l.subheader.y1 - l.subheader.y,
            l.subheader_rgb[0], l.subheader_rgb[1], l.subheader_rgb[2]);

    /* Recovered language keys: PlayListDialog sets LIBRARY (dut
     * "Opnamebibliotheek"); SVGFullScreenListDialog sets NAME_TITLE,
     * START_TITLE and DURATION_TITLE (dut "Naam"/"Start"/"Lengte"). */
    const oa_i18n_iface *i18n = c->api->lookup(c->api->priv, OA_SVC_I18N, 1);
    const char *title = i18n ? i18n->translate("LIBRARY", NULL)
                             : "Opnamebibliotheek";
    if (!title || !*title)
        title = "Opnamebibliotheek";
    if (c->font_title_data)
        channel_text_at(c, &c->font_title, title, 176, 12, 255, 255, 255);
    else
        channel_text_at(c, &c->font, title, 176, 21, 255, 255, 255);
    const char *name_title = i18n ? i18n->translate("NAME_TITLE", NULL) : "Naam";
    const char *start_title = i18n ? i18n->translate("START_TITLE", NULL) : "Start";
    const char *duration_title =
        i18n ? i18n->translate("DURATION_TITLE", NULL) : "Lengte";
    if (!name_title || !*name_title) name_title = "Naam";
    if (!start_title || !*start_title) start_title = "Start";
    if (!duration_title || !*duration_title) duration_title = "Lengte";

    pvr_text(c, name_title, l.title_name.x, l.title_name.y + 5, 255, 255, 255);
    pvr_text(c, start_title, l.title_start.x, l.title_start.y + 5,
             255, 255, 255);
    pvr_text(c, duration_title, l.title_length.x, l.title_length.y + 5,
             255, 255, 255);
    static const char *const PVR_TABS[5] = {
        "HLP_PLAY_OPTIONS", "HLP_EDIT", "HLP_DELETE", "HLP_SORT", "SETTINGS"
    };
    /* Vendor Dutch values, used only when i18n is not published. */
    static const char *const PVR_TABS_EN[5] = {
        "PLAY_OPTIONS", "Wijzigen/wissen", "Wissen", "SORT", "Instellingen"
    };
    for (int i = 0; i < 5; i++) {
        const oa_pvr_rect *t = &l.tabs[i];
        paint_tab(c, t->x, t->y, t->x1 - t->x, t->y1 - t->y,
                  tab_label(i18n, PVR_TABS[i], PVR_TABS_EN[i]), i == 0);
    }
    /* Space labels: refreshSpaceUsage 0x00df14e8, gated on a nonzero total.
     * The band is a family inference (record 692 has no fill behind them). */
    d->fill(l.space_band.x, l.space_band.y,
            l.space_band.x1 - l.space_band.x,
            l.space_band.y1 - l.space_band.y,
            l.space_band_rgb[0], l.space_band_rgb[1], l.space_band_rgb[2]);
    const oa_pvr_stats_iface *stats_svc =
        c->api->lookup(c->api->priv, OA_SVC_PVR_STATS, 1);
    struct oa_pvr_stats stats;
    oa_pvr_space_values space;
    if (stats_svc && stats_svc->read(&stats) == 0 &&
        oa_pvr_space_calc(&stats, &space) == 0) {
        const char *used_title = tab_label(i18n, "USED_SPACE_INFO_TITLE",
                                           "Gebruikte ruimte: ");
        const char *res_title = tab_label(i18n, "RESERVED_SPACE_INFO_TITLE",
                                          "Gereserveerd: ");
        const char *free_title = tab_label(i18n, "FREE_SPACE_INFO_TITLE",
                                           "Vrije ruimte: ");
        char buf[64];
        if (oa_pvr_space_label(used_title, space.used, buf, sizeof buf) == 0)
            pvr_small_text(c, buf, l.used_space.x, l.used_space.y + 5);
        if (oa_pvr_space_label(res_title, space.reserved, buf, sizeof buf) == 0)
            pvr_small_text(c, buf, l.reserved_space.x,
                           l.reserved_space.y + 5);
        if (oa_pvr_space_label(free_title, space.free, buf, sizeof buf) == 0)
            pvr_small_text(c, buf, l.free_space.x, l.free_space.y + 5);
    }
    if (i18n) c->api->release(c->api->priv, OA_SVC_I18N);

    struct oa_pvr_job jobs[64];
    size_t total = 0;
    const oa_pvr_iface *pvr = c->api->lookup(c->api->priv, OA_SVC_PVR, 1);
    const oa_pvr_meta_iface *meta_svc =
        c->api->lookup(c->api->priv, OA_SVC_PVR_META, 1);
    if (pvr) {
        if (pvr->list(jobs, sizeof jobs / sizeof jobs[0], &total) != 0)
            total = 0;
    }
    if (total == 0)
        c->pvr_sel = 0;
    else if (c->pvr_sel >= (int)total)
        c->pvr_sel = (int)total - 1;
    int visible = oa_pvr_visible_rows(&l);
    if (visible < 1) visible = 1;
    int first = c->pvr_sel >= visible ? c->pvr_sel - (visible - 1) : 0;
    for (int row = 0; row < visible && first + row < (int)total; row++) {
        oa_pvr_rect rr;
        if (oa_pvr_row_rect(&l, row, &rr) != 0)
            break;
        int index = first + row;
        int focused = index == c->pvr_sel;
        if (focused)
            d->fill(rr.x, rr.y, rr.x1 - rr.x, rr.y1 - rr.y,
                    l.focus_rgb[0], l.focus_rgb[1], l.focus_rgb[2]);
        /* Row indicators. PlayListDialog::createComponents maps recordingIcon
         * 55,237..91,273 to 0x36 icon_record_small, newIcon 93,237..138,273 to
         * 0x116 icon_right_arrow, lockedIcon 1793,237 to 0x1e icon_lock,
         * playbackIcon 1833,237 to 0x115 icon_play_disallowed and
         * serviceTypeIcon 1735,236..1791,283 to 6/8 tv/radio.
         * SVGFullScreenListDialog::updateRecordingIndicators 0x00df7788
         * applies: recording when being_recorded; new when not recording and
         * new_flag == 0; lock when protection == 0; playback when
         * playback_protection == 0; radio when service_type == 2, else TV.
         * Without pvr.meta, the project state fallback paints only the
         * recording icon for OA_PVR_RECORDING. */
        struct oa_pvr_meta meta;
        int have_meta = 0;
        if (meta_svc) {
            memset(&meta, 0, sizeof meta);
            have_meta = meta_svc->read(jobs[index].id, &meta) == 0;
        }
        int recording = have_meta ? meta.being_recorded != 0
                                  : jobs[index].state == OA_PVR_RECORDING;
        if (recording) {
            const oa_ui_icon *icon = find_icon(c, "icon_record_small");
            if (icon)
                d->blit(rr.x + 29, rr.y + 15, icon->w, icon->h, icon->rgba);
        }
        if (have_meta) {
            if (!meta.being_recorded && meta.new_flag == 0) {
                const oa_ui_icon *icon = find_icon(c, "icon_right_arrow");
                if (icon)
                    blit_tinted(c, icon, rr.x + 67 + (45 - icon->w) / 2,
                                rr.y + 15 + (36 - icon->h) / 2,
                                35, 31, 32);
            }
            if (meta.protection == 0) {
                const oa_ui_icon *icon = find_icon(c, "icon_lock");
                if (icon)
                    blit_tinted(c, icon, rr.x + 1767, rr.y + 15,
                                35, 31, 32);
            }
            if (meta.playback_protection == 0) {
                const oa_ui_icon *icon = find_icon(c, "icon_play_disallowed");
                if (icon)
                    blit_tinted(c, icon, rr.x + 1807, rr.y + 15,
                                35, 31, 32);
            }
            const char *type_asset = meta.service_type == 2 ? "icon_radio_small"
                                                            : "icon_tv_small";
            const oa_ui_icon *icon = find_icon(c, type_asset);
            if (icon)
                blit_tinted(c, icon, rr.x + 1709 + (56 - icon->w) / 2,
                            rr.y + 14 + (47 - icon->h) / 2, 35, 31, 32);
        }
        char start[16] = "", duration[32] = "";
        time_t secs = (time_t)(jobs[index].start_ms / 1000);
        struct tm tm;
        memset(&tm, 0, sizeof tm);
        if (localtime_r(&secs, &tm))
            strftime(start, sizeof start, "%H:%M", &tm);
        long mins = (long)((jobs[index].end_ms - jobs[index].start_ms) / 60000);
        if (mins < 0) mins = 0;
        snprintf(duration, sizeof duration, "%ld min", mins);
        int y = rr.y + 8;
        const uint8_t *ink = focused ? l.focus_rgb : l.text_rgb;
        uint8_t tr = focused ? 126 : l.text_rgb[0];
        uint8_t tg = focused ? 0 : l.text_rgb[1];
        uint8_t tb = focused ? 10 : l.text_rgb[2];
        (void)ink;
        pvr_text(c, jobs[index].name, l.name.x, y, tr, tg, tb);
        pvr_text(c, start, l.time.x, y, tr, tg, tb);
        pvr_text(c, duration, l.duration.x, y, tr, tg, tb);
    }
    /* SVGScrollBar over the record-692 track 1910,217..1920,974 (10x757):
     * the same integer formula and 20+16 px skin caps as the channel list. */
    if (total > (size_t)visible) {
        struct oa_svg_scrollbar_state sb;
        memset(&sb, 0, sizeof sb);
        sb.total = (int32_t)total;
        sb.visible = visible;
        sb.first = c->pvr_sel >= visible ? c->pvr_sel - visible + 1 : 0;
        sb.min_bar = 36;
        oa_svg_scrollbar_calculate(&sb, l.scrollbar.y1 - l.scrollbar.y);
        if (sb.bar_size > 0)
            d->fill(l.scrollbar.x, l.scrollbar.y + sb.bar_pos,
                    l.scrollbar.x1 - l.scrollbar.x, sb.bar_size,
                    255, 255, 255);
    }
    if (pvr) c->api->release(c->api->priv, OA_SVC_PVR);
    if (meta_svc) c->api->release(c->api->priv, OA_SVC_PVR_META);
    if (stats_svc) c->api->release(c->api->priv, OA_SVC_PVR_STATS);
    c->scene_painted = 1;
    if (d->present() != 0) {
        c->api->log(c->api->priv, OA_LOG_ERROR, "pvr list present failed");
        return;
    }
    c->api->log(c->api->priv, OA_LOG_INFO, "painted PVR list: %zu rows", total);
}

/* PVR synopsis view (BinSVG 693), selected by the shipped
 * SVGFullScreenListDialog::setSynopsisSVGName(693) call. Paints the chrome,
 * the selected recording title/synopsis and the headers/tabs/space labels.
 * The list rows are the same recording rows as the normal view; they are not
 * painted in this slice. */
static void paint_pvr_synopsis(struct ctx *c)
{
    const oa_ui_engine_iface *d = c->d;
    oa_pvr_synopsis y;
    if (!c || !d || oa_pvr_synopsis_default(&y) != 0)
        return;
    if (d->clear(0, 0, 0))
        return;
    d->fill(y.panel.x, y.panel.y, y.panel.x1 - y.panel.x,
            y.panel.y1 - y.panel.y,
            y.panel_rgb[0], y.panel_rgb[1], y.panel_rgb[2]);
    d->fill(y.header.x, y.header.y, y.header.x1 - y.header.x,
            y.header.y1 - y.header.y,
            y.header_rgb[0], y.header_rgb[1], y.header_rgb[2]);
    d->fill(y.top_band.x, y.top_band.y, y.top_band.x1 - y.top_band.x,
            y.top_band.y1 - y.top_band.y,
            y.band_rgb[0], y.band_rgb[1], y.band_rgb[2]);
    d->fill(y.subheader.x, y.subheader.y, y.subheader.x1 - y.subheader.x,
            y.subheader.y1 - y.subheader.y,
            y.subheader_rgb[0], y.subheader_rgb[1], y.subheader_rgb[2]);
    d->fill(y.list.x, y.list.y, y.list.x1 - y.list.x, y.list.y1 - y.list.y,
            y.panel_rgb[0], y.panel_rgb[1], y.panel_rgb[2]);
    d->fill(y.space_band.x, y.space_band.y,
            y.space_band.x1 - y.space_band.x,
            y.space_band.y1 - y.space_band.y,
            y.band_rgb[0], y.band_rgb[1], y.band_rgb[2]);

    const oa_i18n_iface *i18n = c->api->lookup(c->api->priv, OA_SVC_I18N, 1);
    const char *title = tab_label(i18n, "LIBRARY", "Opnamebibliotheek");
    if (c->font_title_data)
        channel_text_at(c, &c->font_title, title, 176, 12,
                        y.title_rgb[0], y.title_rgb[1], y.title_rgb[2]);
    else
        pvr_text(c, title, 176, 21, y.title_rgb[0], y.title_rgb[1],
                 y.title_rgb[2]);
    const char *name_title = tab_label(i18n, "NAME_TITLE", "Naam");
    const char *start_title = tab_label(i18n, "START_TITLE", "Start");
    const char *duration_title = tab_label(i18n, "DURATION_TITLE", "Lengte");
    pvr_text(c, name_title, y.title_name.x, y.title_name.y + 5,
             y.title_rgb[0], y.title_rgb[1], y.title_rgb[2]);
    pvr_text(c, start_title, y.title_start.x, y.title_start.y + 5,
             y.title_rgb[0], y.title_rgb[1], y.title_rgb[2]);
    pvr_text(c, duration_title, y.title_length.x, y.title_length.y + 5,
             y.title_rgb[0], y.title_rgb[1], y.title_rgb[2]);

    const oa_pvr_iface *pvr = c->api->lookup(c->api->priv, OA_SVC_PVR, 1);
    const oa_pvr_meta_iface *meta_svc =
        c->api->lookup(c->api->priv, OA_SVC_PVR_META, 1);
    struct oa_pvr_job jobs[64];
    size_t total = 0;
    if (pvr && pvr->list(jobs, sizeof jobs / sizeof jobs[0], &total) != 0)
        total = 0;
    if (total && c->pvr_sel >= (int)total)
        c->pvr_sel = (int)total - 1;
    if (total && c->pvr_sel >= 0 && (size_t)c->pvr_sel < total) {
        const struct oa_pvr_job *job = &jobs[c->pvr_sel];
        if (c->font_title_data)
            channel_text_at(c, &c->font_title, job->name, y.synopsis_title.x,
                            y.synopsis_title.y, y.title_rgb[0],
                            y.title_rgb[1], y.title_rgb[2]);
        else
            pvr_text(c, job->name, y.synopsis_title.x, y.synopsis_title.y,
                     y.title_rgb[0], y.title_rgb[1], y.title_rgb[2]);
        struct oa_pvr_meta meta;
        memset(&meta, 0, sizeof meta);
        if (meta_svc && meta_svc->read(job->id, &meta) == 0 &&
            meta.synopsis[0])
            pvr_text(c, meta.synopsis, y.synopsis_text.x,
                     y.synopsis_text.y, y.title_rgb[0], y.title_rgb[1],
                     y.title_rgb[2]);
    }
    static const char *const PVR_TABS[5] = {
        "HLP_PLAY_OPTIONS", "HLP_EDIT", "HLP_DELETE", "HLP_SORT", "SETTINGS"
    };
    static const char *const PVR_TABS_NL[5] = {
        "PLAY_OPTIONS", "Wijzigen/wissen", "Wissen", "SORT", "Instellingen"
    };
    for (int i = 0; i < 5; i++) {
        const oa_pvr_rect *t = &y.tabs[i];
        paint_tab(c, t->x, t->y, t->x1 - t->x, t->y1 - t->y,
                  tab_label(i18n, PVR_TABS[i], PVR_TABS_NL[i]), i == 0);
    }
    const oa_pvr_stats_iface *stats_svc =
        c->api->lookup(c->api->priv, OA_SVC_PVR_STATS, 1);
    struct oa_pvr_stats stats;
    oa_pvr_space_values space;
    if (stats_svc && stats_svc->read(&stats) == 0 &&
        oa_pvr_space_calc(&stats, &space) == 0) {
        char buf[64];
        if (oa_pvr_space_label(tab_label(i18n, "USED_SPACE_INFO_TITLE",
                                         "Gebruikte ruimte: "),
                               space.used, buf, sizeof buf) == 0)
            pvr_small_text(c, buf, y.used_space.x, y.used_space.y + 5);
        if (oa_pvr_space_label(tab_label(i18n, "RESERVED_SPACE_INFO_TITLE",
                                         "Gereserveerd: "),
                               space.reserved, buf, sizeof buf) == 0)
            pvr_small_text(c, buf, y.reserved_space.x,
                           y.reserved_space.y + 5);
        if (oa_pvr_space_label(tab_label(i18n, "FREE_SPACE_INFO_TITLE",
                                         "Vrije ruimte: "),
                               space.free, buf, sizeof buf) == 0)
            pvr_small_text(c, buf, y.free_space.x, y.free_space.y + 5);
    }
    int syn_visible = (y.list.y1 - y.list.y) / y.row_pitch;
    if (total > (size_t)syn_visible) {
        struct oa_svg_scrollbar_state sb;
        memset(&sb, 0, sizeof sb);
        sb.total = (int32_t)total;
        sb.visible = syn_visible;
        sb.first = c->pvr_sel >= syn_visible ? c->pvr_sel - syn_visible + 1 : 0;
        sb.min_bar = 36;
        oa_svg_scrollbar_calculate(&sb, y.scrollbar.y1 - y.scrollbar.y);
        if (sb.bar_size > 0)
            d->fill(y.scrollbar.x, y.scrollbar.y + sb.bar_pos,
                    y.scrollbar.x1 - y.scrollbar.x, sb.bar_size,
                    255, 255, 255);
    }
    if (stats_svc) c->api->release(c->api->priv, OA_SVC_PVR_STATS);
    if (meta_svc) c->api->release(c->api->priv, OA_SVC_PVR_META);
    if (pvr) c->api->release(c->api->priv, OA_SVC_PVR);
    if (i18n) c->api->release(c->api->priv, OA_SVC_I18N);
    c->scene_painted = 1;
    if (d->present() != 0) {
        c->api->log(c->api->priv, OA_LOG_ERROR,
                    "PVR synopsis present failed");
        return;
    }
    c->api->log(c->api->priv, OA_LOG_INFO, "painted PVR synopsis");
}

/* Stock EPG timeline chrome, gated by ui.epg_stock=1. Rectangles, colours,
 * the list split and the event x/w ratio come from DialogEPG.svg (record 101)
 * and MultiServiceTimelineScheduleDialog/ServiceTimelineBox; see
 * common/epg_layout.c. Rows are painted only when ui.epg_row_pitch is set to an
 * explicit pixel pitch: the runtime row step is art-derived and is not pinned
 * offline, so nothing is fitted by default. */
static const char *const EPG_WEEKDAY_KEYS[7] = {
    "SUNDAY_SHORT", "MONDAY_SHORT", "TUESDAY_SHORT", "WEDNESDAY_SHORT",
    "THURSDAY_SHORT", "FRIDAY_SHORT", "SATURDAY_SHORT"
};
static const char *const EPG_WEEKDAY_EN[7] = {
    "Sun", "Mon", "Tue", "Wed", "Thu", "Fri", "Sat"
};

static void epg_text(struct ctx *c, const char *text, int x, int y,
                     uint8_t r, uint8_t g, uint8_t b)
{
    channel_text_at(c, &c->font, text, x, y, r, g, b);
}

/* Service enumeration shared by both EPG views: the runtime active list when
 * ingested (EASI order), else the stored DB sorted by channel number. */
struct epg_service_view {
    const oa_channel_iface *channels;
    const struct oa_channel_snapshot *runtime;
    const oa_service_list_iface *svc;
    const struct oa_service_list *list;
    size_t *order;
    size_t total;
    int have_runtime;
};

static void epg_view_open(struct ctx *c, struct epg_service_view *v)
{
    memset(v, 0, sizeof *v);
    v->channels = c->api->lookup(c->api->priv, OA_SVC_CHANNELS, 1);
    v->runtime = v->channels ? v->channels->snapshot() : NULL;
    v->have_runtime = v->runtime && v->runtime->count > 0;
    if (v->have_runtime) {
        v->total = v->runtime->count;
        return;
    }
    v->svc = c->api->lookup(c->api->priv, OA_SVC_SERVICE_LIST, 1);
    v->list = v->svc ? v->svc->snapshot() : NULL;
    if (!v->list)
        return;
    struct oa_service_query q;
    memset(&q, 0, sizeof q);
    q.source_mask = 0x7;
    q.sort = OA_SERVICE_SORT_CHANNEL_NO;
    v->order = malloc(v->list->count * sizeof *v->order);
    if (!v->order || oa_service_list_query(v->list, &q, v->order,
                                           v->list->count, &v->total)) {
        free(v->order);
        v->order = NULL;
        v->total = 0;
    }
}

static void epg_view_close(struct ctx *c, struct epg_service_view *v)
{
    if (v->svc) c->api->release(c->api->priv, OA_SVC_SERVICE_LIST);
    if (v->channels) c->api->release(c->api->priv, OA_SVC_CHANNELS);
    free(v->order);
    memset(v, 0, sizeof *v);
}

static int epg_view_at(const struct epg_service_view *v, int index,
                       uint32_t *handle, const char **name)
{
    if (!v || index < 0 || (size_t)index >= v->total)
        return EINVAL;
    if (v->have_runtime) {
        *handle = v->runtime->entries[index].handle;
        *name = v->runtime->entries[index].name;
        return 0;
    }
    if (!v->list || !v->order || (size_t)index >= v->list->count)
        return EINVAL;
    const struct oa_service_row *r = &v->list->rows[v->order[index]];
    *handle = (uint32_t)r->handle;
    *name = r->name;
    return 0;
}

/* Window start: the explicit runtime value, then ui.epg_window_start, then
 * now. The vendor's window comes from the current time/day selection; both
 * project inputs are explicit so a fixture is reproducible. */
static int64_t epg_window_start(struct ctx *c)
{
    int64_t window = c->epg_window;
    if (window <= 0) {
        const char *override =
            c->api->config_get(c->api->priv, "ui.epg_window_start", "0");
        if (override && *override)
            window = (int64_t)strtoll(override, NULL, 10);
    }
    return window > 0 ? window : (int64_t)now_ms();
}

/* Selection focus time: the current time when it is inside the window, else
 * the window middle (ListTimelineBox::setFocusTime 0x00dc7098). */
static int64_t epg_focus_time(const oa_epg_layout *l, int64_t window)
{
    int64_t end = window + (int64_t)l->interval_s * 1000;
    int64_t now = (int64_t)now_ms();
    if (now >= window && now < end)
        return now;
    return window + (int64_t)l->interval_s * 1000 / 2;
}

static int epg_service_count(struct ctx *c)
{
    struct epg_service_view v;
    epg_view_open(c, &v);
    int total = (int)v.total;
    epg_view_close(c, &v);
    return total;
}

/* Number of events in the selected service inside the current window. */
static int epg_selected_event_count(struct ctx *c, int64_t window,
                                    int interval_s)
{
    struct epg_service_view v;
    epg_view_open(c, &v);
    int count = 0;
    uint32_t handle = 0;
    const char *name = NULL;
    if (v.total > 0 && c->epg_sel >= 0 &&
        (size_t)c->epg_sel < v.total &&
        epg_view_at(&v, c->epg_sel, &handle, &name) == 0) {
        const oa_epg_iface *epg = c->api->lookup(c->api->priv, OA_SVC_EPG, 1);
        if (epg) {
            struct oa_epg_event events[32];
            size_t n = 0;
            if (epg->query(handle, window, window + (int64_t)interval_s * 1000,
                           events, sizeof events / sizeof events[0], &n) == 0)
                count = (int)n;
            c->api->release(c->api->priv, OA_SVC_EPG);
        }
    }
    epg_view_close(c, &v);
    return count;
}

/* Build the visible guide-event options for the current EPG selection. The
 * available runtime inputs are explicit: an event is "enhanced" when present,
 * "no information" when its description is empty, and restart/on-demand/
 * player checks have no backend here, so they stay 0. The title is the event
 * name. */
static int epg_options_build(struct ctx *c, const char **keys, unsigned *count,
                             char *title, size_t title_cap)
{
    memset(title, 0, title_cap);
    struct epg_service_view v;
    epg_view_open(c, &v);
    int ret = -1;
    uint32_t handle = 0;
    const char *name = NULL;
    if (v.total > 0 && c->epg_sel >= 0 && (size_t)c->epg_sel < v.total &&
        epg_view_at(&v, c->epg_sel, &handle, &name) == 0) {
        const oa_epg_iface *epg = c->api->lookup(c->api->priv, OA_SVC_EPG, 1);
        if (epg) {
            oa_epg_layout l;
            int64_t window = epg_window_start(c);
            struct oa_epg_event events[32];
            size_t n = 0;
            if (oa_epg_layout_default(&l) == 0 &&
                epg->query(handle, window,
                           window + (int64_t)l.interval_s * 1000, events,
                           sizeof events / sizeof events[0], &n) == 0 &&
                n > 0) {
                if (c->epg_event < 0 || (size_t)c->epg_event >= n) {
                    int64_t focus = window + (int64_t)l.interval_s * 1000 / 2;
                    int64_t now = (int64_t)now_ms();
                    if (now >= window &&
                        now < window + (int64_t)l.interval_s * 1000)
                        focus = now;
                    c->epg_event = oa_epg_focus_event(events, n, focus);
                }
                const struct oa_epg_event *e = &events[c->epg_event];
                snprintf(title, title_cap, "%s", e->name);
                struct oa_guide_options_inputs in;
                memset(&in, 0, sizeof in);
                in.has_enhanced = 1;
                in.no_information = e->description[0] == 0;
                ret = oa_guide_options_build(&in, keys, OA_GUIDE_OPTIONS_MAX,
                                             count);
            }
            c->api->release(c->api->priv, OA_SVC_EPG);
        }
    }
    epg_view_close(c, &v);
    return ret;
}

/* record-151 event options overlay, opened by EPG Select when
 * ui.epg_options=1. The OptionsListDialog::reposition base rect is a
 * runtime-initialized screen rect that is not pinned offline, so the offset is
 * explicit (ui.epg_options_offset_y, 0 = resource coordinates). The full-screen
 * white background is not repainted over the EPG; only the recovered bgTextbox
 * and item rows are drawn, and the anchor/background treatment remains open. */
static void paint_epg_options(struct ctx *c)
{
    if (!c || !c->d || !c->epg_opt_open)
        return;
    if (atoi(c->api->config_get(c->api->priv, "ui.epg_options", "0")) != 1) {
        c->epg_opt_open = 0;
        return;
    }
    oa_guide_options_layout l;
    if (oa_guide_options_layout_default(&l) != 0)
        return;
    const char *keys[OA_GUIDE_OPTIONS_MAX];
    unsigned count = 0;
    char title[96];
    if (epg_options_build(c, keys, &count, title, sizeof title) != 0 ||
        count == 0)
        return;
    if (c->epg_opt_sel < 0) c->epg_opt_sel = 0;
    if (c->epg_opt_sel >= (int)count) c->epg_opt_sel = (int)count - 1;
    int offset = atoi(c->api->config_get(c->api->priv,
                                         "ui.epg_options_offset_y", "0"));
    const oa_ui_engine_iface *d = c->d;

    /* bgTextbox white at 7/10 over the EPG list #C5C9CD. */
    int bx = l.bg_textbox.x, by = l.bg_textbox.y + offset;
    int bw = l.bg_textbox.x1 - l.bg_textbox.x;
    int bh = l.bg_textbox.y1 - l.bg_textbox.y;
    d->fill(bx, by, bw, bh, 237, 238, 239);

    const oa_i18n_iface *i18n = c->api->lookup(c->api->priv, OA_SVC_I18N, 1);
    (void)tab_font_open(c);
    const struct oa_bitmap_font *font = c->tab_font_on ? &c->tab_font
                                                       : &c->font;
    int font_height = 0;
    (void)oa_bitmap_font_height(font, &font_height);
    if (title[0])
        channel_text_at(c, font, title, l.title.x, l.title.y + offset,
                        255, 255, 255);
    for (unsigned i = 0; i < count; i++) {
        oa_guide_rect r;
        if (oa_guide_options_item_rect(&l, (int)i, offset, &r) != 0)
            continue;
        int focused = (int)i == c->epg_opt_sel;
        const unsigned char *fill = focused ? l.focus_rgb : l.item_rgb;
        d->fill(r.x, r.y, r.x1 - r.x, r.y1 - r.y, fill[0], fill[1], fill[2]);
        const char *label = tab_label(i18n, keys[i], keys[i]);
        int ty = r.y + (l.item_height - font_height) / 2;
        const unsigned char *ink = focused ? l.focus_text_rgb : l.text_rgb;
        channel_text_at(c, font, label, r.x + 16, ty, ink[0], ink[1], ink[2]);
    }
    if (i18n) c->api->release(c->api->priv, OA_SVC_I18N);
}

static void paint_epg(struct ctx *c)
{
    const oa_ui_engine_iface *d = c->d;
    oa_epg_layout l;
    if (!c || !d || oa_epg_layout_default(&l) != 0)
        return;
    if (d->clear(0, 0, 0))
        return;
    d->fill(l.panel.x, l.panel.y, l.panel.x1 - l.panel.x,
            l.panel.y1 - l.panel.y,
            l.panel_rgb[0], l.panel_rgb[1], l.panel_rgb[2]);
    d->fill(l.header.x, l.header.y, l.header.x1 - l.header.x,
            l.header.y1 - l.header.y,
            l.header_rgb[0], l.header_rgb[1], l.header_rgb[2]);
    d->fill(l.under_list.x, l.under_list.y,
            l.under_list.x1 - l.under_list.x, l.under_list.y1 - l.under_list.y,
            l.under_rgb[0], l.under_rgb[1], l.under_rgb[2]);
    d->fill(l.date_bar.x, l.date_bar.y, l.date_bar.x1 - l.date_bar.x,
            l.date_bar.y1 - l.date_bar.y,
            l.date_bar_rgb[0], l.date_bar_rgb[1], l.date_bar_rgb[2]);
    d->fill(l.list.x, l.list.y, l.list.x1 - l.list.x, l.list.y1 - l.list.y,
            l.list_rgb[0], l.list_rgb[1], l.list_rgb[2]);
    d->fill(l.service_list.x, l.service_list.y,
            l.service_list.x1 - l.service_list.x,
            l.service_list.y1 - l.service_list.y,
            l.service_rgb[0], l.service_rgb[1], l.service_rgb[2]);

    oa_epg_rect services, timeline;
    if (oa_epg_list_split(&l.list, l.service_list.x1 - l.service_list.x,
                          &services, &timeline) != 0)
        return;
    d->fill(services.x1 - 1, services.y, 2, services.y1 - services.y,
            l.service_border_rgb[0], l.service_border_rgb[1],
            l.service_border_rgb[2]);

    const oa_i18n_iface *i18n = c->api->lookup(c->api->priv, OA_SVC_I18N, 1);
    const char *title = i18n ? i18n->translate("PROGRAM_GUIDE", NULL)
                             : "Programmagids";
    if (!title || !*title)
        title = "Programmagids";
    if (c->font_title_data)
        channel_text_at(c, &c->font_title, title, l.dialog_title.x,
                        l.dialog_title.y, l.text_rgb[0], l.text_rgb[1],
                        l.text_rgb[2]);
    else
        epg_text(c, title, l.dialog_title.x, l.dialog_title.y,
                 l.text_rgb[0], l.text_rgb[1], l.text_rgb[2]);

    int64_t window = epg_window_start(c);
    time_t secs = (time_t)(window / 1000);
    struct tm tm;
    memset(&tm, 0, sizeof tm);
    if (localtime_r(&secs, &tm)) {
        char date[64], t_l[8], t_m[8], t_r[8];
        const char *wd = i18n ? i18n->translate(EPG_WEEKDAY_KEYS[tm.tm_wday], NULL)
                              : EPG_WEEKDAY_EN[tm.tm_wday];
        if (!wd || !*wd)
            wd = EPG_WEEKDAY_EN[tm.tm_wday];
        snprintf(date, sizeof date, "%s %02d/%02d/%d", wd, tm.tm_mday,
                 tm.tm_mon + 1, tm.tm_year + 1900);
        struct tm mid = tm, end = tm;
        time_t mid_s = secs + l.interval_s / 2, end_s = secs + l.interval_s;
        (void)localtime_r(&mid_s, &mid);
        (void)localtime_r(&end_s, &end);
        snprintf(t_l, sizeof t_l, "%02d:%02d", tm.tm_hour, tm.tm_min);
        snprintf(t_m, sizeof t_m, "%02d:%02d", mid.tm_hour, mid.tm_min);
        snprintf(t_r, sizeof t_r, "%02d:%02d", end.tm_hour, end.tm_min);
        epg_text(c, date, l.date.x, l.date.y + 5, l.text_rgb[0],
                 l.text_rgb[1], l.text_rgb[2]);
        epg_text(c, t_l, l.time_l.x, l.time_l.y + 5, l.text_rgb[0],
                 l.text_rgb[1], l.text_rgb[2]);
        epg_text(c, t_m, l.time_m.x, l.time_m.y + 5, l.text_rgb[0],
                 l.text_rgb[1], l.text_rgb[2]);
        epg_text(c, t_r, l.time_r.x, l.time_r.y + 5, l.text_rgb[0],
                 l.text_rgb[1], l.text_rgb[2]);
    }
    static const char *const EPG_TABS[5] = {
        "NOW_NEXT_SCHEDULE", "HLP_FILTER", "PREVIOUS_DAY", "NEXT_DAY", "EXTRAS"
    };
    /* Vendor Dutch values, used only when i18n is not published. */
    static const char *const EPG_TABS_EN[5] = {
        "Nu/Volgende schema", "Filter", "Vorige dag", "Volgende dag",
        "Extra's"
    };
    for (int i = 0; i < 5; i++) {
        const oa_epg_rect *t = &l.tabs[i];
        paint_tab(c, t->x, t->y, t->x1 - t->x, t->y1 - t->y,
                  tab_label(i18n, EPG_TABS[i], EPG_TABS_EN[i]), i == 0);
    }
    if (i18n) c->api->release(c->api->priv, OA_SVC_I18N);

    int pitch = atoi(c->api->config_get(c->api->priv, "ui.epg_row_pitch", "0"));
    if (pitch <= 0) {
        c->scene_painted = 1;
        (void)d->present();
        return;
    }
    int rows = oa_epg_visible_rows(&l, pitch);
    if (rows < 1) {
        c->scene_painted = 1;
        (void)d->present();
        return;
    }

    struct epg_service_view v;
    epg_view_open(c, &v);
    if (v.total == 0)
        c->epg_sel = 0;
    else if (c->epg_sel >= (int)v.total)
        c->epg_sel = (int)v.total - 1;
    if (c->epg_sel < 0)
        c->epg_sel = 0;
    /* Keep the selected service visible (the vendor scrolls the service list
     * and the timeline together). */
    int first = c->epg_sel >= rows ? c->epg_sel - rows + 1 : 0;
    int64_t focus = epg_focus_time(&l, window);
    const oa_epg_iface *epg = c->api->lookup(c->api->priv, OA_SVC_EPG, 1);
    for (int row = 0; row < rows && first + row < (int)v.total; row++) {
        int index = first + row;
        int y = l.list.y + row * pitch;
        uint32_t handle = 0;
        const char *name = "";
        if (epg_view_at(&v, index, &handle, &name) != 0)
            continue;
        int name_y = y + (pitch - 24) / 2;
        if (name_y < y)
            name_y = y;
        epg_text(c, name, services.x + 8, name_y, 35, 31, 32);
        if (!epg)
            continue;
        struct oa_epg_event events[32];
        size_t count = 0;
        if (epg->query(handle, window, window + (int64_t)l.interval_s * 1000,
                       events, sizeof events / sizeof events[0], &count) != 0)
            continue;
        /* First paint or a changed service: focus the event at the focus
         * time (ServiceTimelineBox::setFocusedEvent 0x00dd4c5c). */
        if (index == c->epg_sel && count > 0 &&
            (c->epg_event < 0 || (size_t)c->epg_event >= count))
            c->epg_event = oa_epg_focus_event(events, count, focus);
        for (size_t i = 0; i < count; i++) {
            int bx = 0, bw = 0;
            if (oa_epg_event_span(&timeline, window, l.interval_s,
                                  events[i].start_ms, events[i].end_ms,
                                  &bx, &bw) != 0)
                continue;
            int64_t now = (int64_t)now_ms();
            int active = events[i].start_ms <= now && now < events[i].end_ms;
            int focused = index == c->epg_sel && (int)i == c->epg_event;
            struct oa_epg_event_style style;
            oa_epg_event_style(focused, active, &style);
            int bar_h = pitch - 8;
            if (bar_h < 8) bar_h = 8;
            if (y + bar_h > l.list.y1) bar_h = l.list.y1 - y;
            if (bar_h <= 0) break;
            d->fill(bx, y + 4, bw, bar_h, style.fill[0], style.fill[1],
                    style.fill[2]);
            if (bw >= 60) {
                char clipped[24];
                size_t n = strlen(events[i].name);
                if (n > sizeof clipped - 1) n = sizeof clipped - 1;
                memcpy(clipped, events[i].name, n);
                clipped[n] = '\0';
                epg_text(c, clipped, bx + 4, y + 8, style.text[0],
                         style.text[1], style.text[2]);
            }
        }
    }
    int now_x = 0;
    if (oa_epg_instant_x(&timeline, window, l.interval_s,
                         (int64_t)now_ms(), &now_x) == 0)
        d->fill(now_x, timeline.y, 2, timeline.y1 - timeline.y,
                255, 255, 255);

    size_t total = v.total;
    if (epg) c->api->release(c->api->priv, OA_SVC_EPG);
    epg_view_close(c, &v);
    paint_epg_options(c);
    c->scene_painted = 1;
    if (d->present() != 0) {
        c->api->log(c->api->priv, OA_LOG_ERROR, "EPG present failed");
        return;
    }
    c->api->log(c->api->priv, OA_LOG_INFO, "painted EPG: %zu services", total);
}

/* Synopsis view (BinSVG 102), the vendor INFO toggle
 * (MultiServiceTimelineScheduleDialog::onInfoKey 0x00dcd234 ->
 * showSynopsis 0x00dca1b0). Paints the recovered chrome plus the focused
 * service/event title, time, duration, description and the shorter bottom
 * timeline. The event image is drawn only when the optional epg.image provider
 * supplies one (ImageHelper::displayEventImage 0x00de660c falls back to the
 * service image when the enhanced event has none). */
static void paint_epg_synopsis(struct ctx *c)
{
    const oa_ui_engine_iface *d = c->d;
    oa_epg_synopsis y;
    if (!c || !d || oa_epg_synopsis_default(&y) != 0)
        return;
    if (d->clear(0, 0, 0))
        return;
    d->fill(y.panel.x, y.panel.y, y.panel.x1 - y.panel.x,
            y.panel.y1 - y.panel.y,
            y.panel_rgb[0], y.panel_rgb[1], y.panel_rgb[2]);
    d->fill(y.header.x, y.header.y, y.header.x1 - y.header.x,
            y.header.y1 - y.header.y,
            y.header_rgb[0], y.header_rgb[1], y.header_rgb[2]);
    d->fill(y.event_bar.x, y.event_bar.y, y.event_bar.x1 - y.event_bar.x,
            y.event_bar.y1 - y.event_bar.y,
            y.event_bar_rgb[0], y.event_bar_rgb[1], y.event_bar_rgb[2]);
    d->fill(y.list.x, y.list.y, y.list.x1 - y.list.x, y.list.y1 - y.list.y,
            y.list_rgb[0], y.list_rgb[1], y.list_rgb[2]);
    d->fill(y.service_list.x, y.service_list.y,
            y.service_list.x1 - y.service_list.x,
            y.service_list.y1 - y.service_list.y,
            y.service_rgb[0], y.service_rgb[1], y.service_rgb[2]);
    d->fill(y.service_list.x1 - 1, y.service_list.y, 2,
            y.service_list.y1 - y.service_list.y,
            y.service_border_rgb[0], y.service_border_rgb[1],
            y.service_border_rgb[2]);

    const oa_i18n_iface *i18n = c->api->lookup(c->api->priv, OA_SVC_I18N, 1);
    const char *title = i18n ? i18n->translate("PROGRAM_GUIDE", NULL)
                             : "Programmagids";
    if (!title || !*title)
        title = "Programmagids";
    if (c->font_title_data)
        channel_text_at(c, &c->font_title, title, y.dialog_title.x,
                        y.dialog_title.y, y.text_rgb[0], y.text_rgb[1],
                        y.text_rgb[2]);
    else
        epg_text(c, title, y.dialog_title.x, y.dialog_title.y,
                 y.text_rgb[0], y.text_rgb[1], y.text_rgb[2]);

    int64_t window = epg_window_start(c);
    time_t secs = (time_t)(window / 1000);
    struct tm tm;
    memset(&tm, 0, sizeof tm);
    if (localtime_r(&secs, &tm)) {
        char date[64], t_m[8];
        const char *wd = i18n ? i18n->translate(EPG_WEEKDAY_KEYS[tm.tm_wday], NULL)
                              : EPG_WEEKDAY_EN[tm.tm_wday];
        if (!wd || !*wd)
            wd = EPG_WEEKDAY_EN[tm.tm_wday];
        snprintf(date, sizeof date, "%s %02d/%02d/%d", wd, tm.tm_mday,
                 tm.tm_mon + 1, tm.tm_year + 1900);
        snprintf(t_m, sizeof t_m, "%02d:%02d", tm.tm_hour, tm.tm_min);
        epg_text(c, date, y.date.x, y.date.y + 5, y.text_rgb[0],
                 y.text_rgb[1], y.text_rgb[2]);
        epg_text(c, t_m, y.time_m.x, y.time_m.y + 5, y.text_rgb[0],
                 y.text_rgb[1], y.text_rgb[2]);
    }
    static const char *const SYN_TABS[5] = {
        "NOW_NEXT_SCHEDULE", "HLP_FILTER", "PREVIOUS_DAY", "NEXT_DAY", "EXTRAS"
    };
    static const char *const SYN_TABS_EN[5] = {
        "Nu/Volgende schema", "Filter", "Vorige dag", "Volgende dag",
        "Extra's"
    };
    for (int i = 0; i < 5; i++) {
        const oa_epg_rect *t = &y.tabs[i];
        paint_tab(c, t->x, t->y, t->x1 - t->x, t->y1 - t->y,
                  tab_label(i18n, SYN_TABS[i], SYN_TABS_EN[i]), i == 0);
    }
    int pitch = atoi(c->api->config_get(c->api->priv, "ui.epg_row_pitch", "0"));

    struct epg_service_view v;
    epg_view_open(c, &v);
    if (v.total == 0)
        c->epg_sel = 0;
    else if (c->epg_sel >= (int)v.total)
        c->epg_sel = (int)v.total - 1;
    if (c->epg_sel < 0)
        c->epg_sel = 0;

    const oa_epg_iface *epg = c->api->lookup(c->api->priv, OA_SVC_EPG, 1);
    const oa_epg_image_iface *image =
        c->api->lookup(c->api->priv, OA_SVC_EPG_IMAGE, 1);
    uint32_t handle = 0;
    const char *service_name = NULL;
    int have_service =
        v.total > 0 && epg_view_at(&v, c->epg_sel, &handle, &service_name) == 0;
    struct oa_epg_event events[32];
    size_t count = 0;
    int have_events = 0;
    if (have_service && epg &&
        epg->query(handle, window, window + (int64_t)y.interval_s * 1000,
                   events, sizeof events / sizeof events[0], &count) == 0 &&
        count > 0) {
        have_events = 1;
        if (c->epg_event < 0 || (size_t)c->epg_event >= count) {
            int64_t focus = window + (int64_t)y.interval_s * 1000 / 2;
            int64_t now = (int64_t)now_ms();
            if (now >= window && now < window + (int64_t)y.interval_s * 1000)
                focus = now;
            c->epg_event = oa_epg_focus_event(events, count, focus);
        }
    }
    if (have_events) {
        const struct oa_epg_event *e = &events[c->epg_event];
        epg_text(c, e->name, y.event_title.x, y.event_title.y,
                 y.event_title_rgb[0], y.event_title_rgb[1],
                 y.event_title_rgb[2]);
        time_t es = (time_t)(e->start_ms / 1000), ee =
            (time_t)(e->end_ms / 1000);
        struct tm etm, xm;
        memset(&etm, 0, sizeof etm);
        memset(&xm, 0, sizeof xm);
        char span[16];
        if (localtime_r(&es, &etm) && localtime_r(&ee, &xm))
            snprintf(span, sizeof span, "%02d:%02d-%02d:%02d",
                     etm.tm_hour, etm.tm_min, xm.tm_hour, xm.tm_min);
        else
            span[0] = '\0';
        epg_text(c, span, y.event_time.x, y.event_time.y + 5,
                 y.text_rgb[0], y.text_rgb[1], y.text_rgb[2]);
        long long seconds = (e->end_ms - e->start_ms) / 1000;
        char duration[24];
        if (seconds < 3600)
            snprintf(duration, sizeof duration, "%lldm %llds",
                     seconds / 60, seconds % 60);
        else
            snprintf(duration, sizeof duration, "%lldh %lldm",
                     seconds / 3600, (seconds / 60) % 60);
        epg_text(c, duration, y.event_duration.x, y.event_duration.y + 5,
                 y.text_rgb[0], y.text_rgb[1], y.text_rgb[2]);
        /* One clipped line: no vendor wrapping/ellipsis is recovered. */
        char text[160];
        snprintf(text, sizeof text, "%s", e->description);
        epg_text(c, text, y.event_text.x, y.event_text.y + 5,
                 y.text_rgb[0], y.text_rgb[1], y.text_rgb[2]);

        /* Record-102 eventImage 62,299..382,479. The provider carries RGBA;
         * both dimensions are explicit so a mismatched source is scaled to the
         * recovered rectangle. */
        struct oa_epg_image img;
        memset(&img, 0, sizeof img);
        if (image && image->get(handle, e->event_id, &img) == 0 && img.rgba &&
            img.w > 0 && img.h > 0)
            (void)d->blit_scaled(y.event_image.x, y.event_image.y,
                                 y.event_image.x1 - y.event_image.x,
                                 y.event_image.y1 - y.event_image.y,
                                 img.w, img.h, img.rgba);
    }
    if (image) c->api->release(c->api->priv, OA_SVC_EPG_IMAGE);

    /* The finished synopsis keeps the timeline as a shorter bottom box:
     * createServiceList splits EPGListBox (0,570..1920,1077) at
     * list.x + EPGServiceListBox.width + 1 = 641. Rows still need the explicit
     * pitch because the runtime step is art-derived. */
    oa_epg_rect services, timeline;
    if (oa_epg_list_split(&y.list, y.service_list.x1 - y.service_list.x,
                          &services, &timeline) == 0 && pitch > 0) {
        d->fill(services.x1 - 1, services.y, 2, services.y1 - services.y,
                y.service_border_rgb[0], y.service_border_rgb[1],
                y.service_border_rgb[2]);
        int rows = (y.list.y1 - y.list.y) / pitch;
        int first = c->epg_sel >= rows ? c->epg_sel - rows + 1 : 0;
        int64_t now = (int64_t)now_ms();
        for (int row = 0; row < rows && first + row < (int)v.total; row++) {
            int index = first + row;
            int ry = y.list.y + row * pitch;
            uint32_t row_handle = 0;
            const char *name = "";
            if (epg_view_at(&v, index, &row_handle, &name) != 0)
                continue;
            if (name && *name)
                epg_text(c, name, y.service_list.x + 8,
                         ry + (pitch - 24) / 2, 35, 31, 32);
            if (!epg)
                continue;
            struct oa_epg_event row_events[32];
            size_t row_count = 0;
            if (epg->query(row_handle, window,
                           window + (int64_t)y.interval_s * 1000, row_events,
                           sizeof row_events / sizeof row_events[0],
                           &row_count) != 0)
                continue;
            for (size_t i = 0; i < row_count; i++) {
                int bx = 0, bw = 0;
                if (oa_epg_event_span(&timeline, window, y.interval_s,
                                      row_events[i].start_ms,
                                      row_events[i].end_ms, &bx, &bw) != 0)
                    continue;
                int active =
                    row_events[i].start_ms <= now && now < row_events[i].end_ms;
                int focused = index == c->epg_sel && (int)i == c->epg_event;
                struct oa_epg_event_style style;
                oa_epg_event_style(focused, active, &style);
                int bar_h = pitch - 8;
                if (bar_h < 8) bar_h = 8;
                if (ry + bar_h > y.list.y1) bar_h = y.list.y1 - ry;
                if (bar_h <= 0) break;
                d->fill(bx, ry + 4, bw, bar_h, style.fill[0], style.fill[1],
                        style.fill[2]);
                if (bw >= 60) {
                    char clipped[24];
                    size_t n = strlen(row_events[i].name);
                    if (n > sizeof clipped - 1) n = sizeof clipped - 1;
                    memcpy(clipped, row_events[i].name, n);
                    clipped[n] = '\0';
                    epg_text(c, clipped, bx + 4, ry + 8, style.text[0],
                             style.text[1], style.text[2]);
                }
            }
        }
        int now_x = 0;
        if (oa_epg_instant_x(&timeline, window, y.interval_s, now, &now_x) == 0)
            d->fill(now_x, timeline.y, 2, timeline.y1 - timeline.y,
                    255, 255, 255);
    }
    if (i18n) c->api->release(c->api->priv, OA_SVC_I18N);
    if (epg) c->api->release(c->api->priv, OA_SVC_EPG);
    epg_view_close(c, &v);
    paint_epg_options(c);
    c->scene_painted = 1;
    if (d->present() != 0) {
        c->api->log(c->api->priv, OA_LOG_ERROR, "EPG synopsis present failed");
        return;
    }
    c->api->log(c->api->priv, OA_LOG_INFO, "painted EPG synopsis");
}

/* The five rail slots are a separate surface: the portal background behind
 * them is uniform, so the 30 ms highlight only needs this strip repainted. */
#define PORTAL_BG_R 36
#define PORTAL_BG_G 38
#define PORTAL_BG_B 40
#define PORTAL_BG_A 153
#define RAIL_STRIP_X 0
#define RAIL_STRIP_W 209
#define RAIL_STRIP_Y 211
#define RAIL_STRIP_H 670

static void paint_rail(struct ctx *c, int focus, int H)
{
    const oa_ui_engine_iface *d = c->d;
    int y = 211;
    for (int i = 0; i < 5; i++) {
        if (c->screen == SCREEN_OPEN && (c->band != BAND_RAIL || i != c->rail))
            continue;
        int x = 0, w = 0, h = 0;
        rail_slot(focus, i, &x, &y, &w, &h);
        if (y + h > H)
            break;
        int focused = focus == i;
        if (focused) {
            const oa_ui_icon *hl = NULL;
            if (c->rail_hl_n > 0) {
                char name[32];
                snprintf(name, sizeof name, "rail_hl%02d", c->rail_hl_frame + 1);
                hl = find_icon(c, name);
            }
            if (hl)
                /* vendor renderForeground: the highlight image is created at the button window */
                d->blit_scaled(x - 5, y + 10, OA_RAIL_HL_W, OA_RAIL_HL_H, hl->w, hl->h, hl->rgba);
            else
                d->fill(x - 5, y - 5, w + 10, h + 10, 247, 148, 30);
        }
        d->fill(x, y, w, h, RAIL[i].r, RAIL[i].g, RAIL[i].b);

        const oa_ui_icon *g = find_icon(c, RAIL[i].glyph);
        if (g)
            d->blit(x + (w - g->w) / 2, y + (h - g->h) / 2, g->w, g->h, g->rgba);
        y += h;
    }
}

static void paint(struct ctx *c)
{
    const oa_ui_engine_iface *d;
    int W = 0, H = 0;
    if (!c || !c->d) return;   /* a suspended/stopped skin has no engine hold */
    /* A script may record state. It does not choose vendor pixels. */
    if (c->lua)
        (void)c->lua->call("paint", "vendor", 0, NULL);
    d = c->d;
    if (c->screen == SCREEN_SETTINGS_LIST ||
        c->screen == SCREEN_ADVANCED_SOUND ||
        c->screen == SCREEN_EQUALIZER ||
        c->screen == SCREEN_BLUETOOTH_SELECT ||
        c->screen == SCREEN_SIGNAL_INFO ||
        c->screen == SCREEN_MANUAL_SEARCH ||
        c->screen == SCREEN_INSTALLATION_SETTINGS ||
        c->screen == SCREEN_AUTO_SEARCH ||
        c->screen == SCREEN_NETWORK_SEARCH ||
        c->screen == SCREEN_FIRST_INSTALL ||
        c->screen == SCREEN_TKGS ||
        c->screen == SCREEN_FRANSAT ||
        c->screen == SCREEN_PIN_CHANGE ||
        c->screen == SCREEN_SATELLITE ||
        c->screen == SCREEN_SATELLITE_LIST ||
        c->screen == SCREEN_ANTENNA ||
        c->screen == SCREEN_SATCABLE ||
        c->screen == SCREEN_SATCODX ||
        c->screen == SCREEN_TRANSPONDER_LIST ||
        c->screen == SCREEN_CLEAR_SERVICES ||
        c->screen == SCREEN_USB_OP ||
        c->screen == SCREEN_ANT_DIALOG ||
        c->screen == SCREEN_PASSWORD ||
        c->screen == SCREEN_TP_EDIT) {
        paint_settings_list(c);
        return;
    }
    if (c->screen == SCREEN_SUBLAUNCHER) {
        paint_sub_launcher(c);
        return;
    }
    if (c->screen == SCREEN_PVR) {
        if (atoi(c->api->config_get(c->api->priv, "ui.pvr_stock", "0")) == 1) {
            if (atoi(c->api->config_get(c->api->priv, "ui.pvr_synopsis", "0"))
                == 1)
                paint_pvr_synopsis(c);
            else
                paint_pvr(c);
            return;
        }
        c->screen = SCREEN_PORTAL;
    }
    if (c->screen == SCREEN_EPG) {
        if (atoi(c->api->config_get(c->api->priv, "ui.epg_stock", "0")) == 1) {
            if (c->epg_synopsis)
                paint_epg_synopsis(c);
            else
                paint_epg(c);
            return;
        }
        c->screen = SCREEN_PORTAL;
    }
    if (c->screen == SCREEN_SETTINGS) {
        paint_settings(c);
        return;
    }
    if (c->screen == SCREEN_SOURCES) {
        paint_sources(c);
        return;
    }
    if (c->screen == SCREEN_APPS) {
        paint_apps(c);
        return;
    }
    if (c->screen == SCREEN_CHANNELS) {
        paint_channels(c);
        return;
    }
    rail_hl_sync(c);              /* keeps the 30 ms highlight timer in step with the screen */
    if (d->info(&W, &H, NULL, NULL) != 0 || W <= 0 || H <= 0)
        return;

    /* clear() covers the whole OSD surface the display service reports. */
    /* DialogMainMenu.svg's unnamed full-screen #242628 rectangle: raw opacity6,
     * scaled conversion + rgbColourParser complement yield alpha153. Named
     * background/main_rectangle records describe layout, not opaque paint. */
    int cleared = d->clear_rgba(36, 38, 40, 153);
    if (cleared) { c->api->log(c->api->priv, OA_LOG_ERROR, "portal clear failed"); return; }

    const oa_ui_icon *title = find_icon(c, "title");
    if (title) {
        /* SVGTextBox draws the label clipped to its text box; the AnimationHelper margin moves the
         * text inside that box. Draw the visible source slice at the fixed box origin instead of
         * blitting the whole label (which would show text outside the box). */
        uint32_t now = c->clock ? c->clock->now_ms() : 0;
        int shift = slide_margin_now(c, now);
        int box = c->slide_box > 0 ? c->slide_box : title->w;
        int sx = shift > 0 ? shift : 0;
        int cw = title->w - sx;

        if (cw > box) cw = box;
        if (cw > 0 && (cw == title->w || !c->slide_buf)) {
            d->blit(29, 80, title->w, title->h, title->rgba);
        } else if (cw > 0) {
            for (int row = 0; row < title->h; row++)
                memcpy(c->slide_buf + (size_t)row * (size_t)cw * 4,
                       title->rgba + ((size_t)row * (size_t)title->w + (size_t)sx) * 4,
                       (size_t)cw * 4);
            d->blit(29, 80, cw, title->h, c->slide_buf);
        }
    }

    /*
     * Rail: five 121x120 slots from y 211; the focused one grows to 150x150 (the slots after it
     * move down by the difference) and gets a 5 px accent frame in the portal's orange.
     */
    int focus = c->screen == SCREEN_OPEN && c->band == BAND_RAIL ? c->rail : focus_rail(c);
    paint_rail(c, focus, H);

    for (int i = 0; i < c->nc; i++) {
        if (c->screen == SCREEN_OPEN && (c->band != BAND_CARDS || i != c->card))
            continue;
        int x = 0, cy = 0, w = 0, h = 0;
        card_slot(i, &x, &cy, &w, &h);
        if (x + w > W)
            break;
        /* The card row has no separately sampled focus chrome. A focused card
         * uses the same 5 px accent measured around the focused rail tile. */
        if (c->band == BAND_CARDS && i == c->card)
            d->fill(x - 5, cy - 5, w + 10, h + 10, 247, 148, 30);
        /* aspects match (both 16:9), so this is an exact scale, no cropping */
        const oa_ui_icon *card = find_icon(c, c->cards[i]);
        if (card)
            d->blit_scaled(x, cy, w, h, card->w, card->h, card->rgba);
        else
            d->fill(x, cy, w, h, 32, 32, 32);
    }

    c->scene_painted = 1;
    if (d->present() != 0) {
        c->api->log(c->api->priv, OA_LOG_ERROR, "portal present failed");
        return;
    }
    c->api->log(c->api->priv, OA_LOG_INFO,
                "painted portal: 5 rail items, %d cards, band %d rail %d card %d",
                c->nc, c->band, c->rail, c->card);

    /* CPU commit acknowledges above; async completion acknowledges in the owned
     * sampler. Neither is liveness or independent physical scanout proof. */
}

/* A cold boot starts the UI while /vendor2 and /buffer are still cold; the
 * first portal paint can miss theme icons or text that are loaded just after.
 * Repaint twice (default 2.5 s and 5 s) so those assets appear without
 * enabling continuous idle repaints. */
static void settle_repaint_cb(void *ud)
{
    struct ctx *c = ud;
    if (!c) return;
    c->settle_tick = 0;
    if (!c->d) return;
    if (c->settle_left > 0) c->settle_left--;
    if (c->screen == SCREEN_PORTAL) paint(c);
    if (c->settle_left > 0)
        c->settle_tick = c->api->timer_add(c->api->priv, c->settle_ms, 0,
                                           settle_repaint_cb, c);
}

/* A firmware-shaped partial update for the one-shot rail highlight. The
 * vendor APNG only changes the 160x160 button window; repainting the whole
 * 1920x1080 portal for each 30 ms frame is a software-only cost. The patch
 * restores the uniform dialog background in the rail strip and the display
 * provider presents only that rectangle. */
static void paint_rail_hl(struct ctx *c)
{
    if (!c || !c->d || c->screen != SCREEN_PORTAL) {
        if (c) paint(c);
        return;
    }
    rail_hl_sync(c);
    const oa_display_patch_iface *p =
        c->api->lookup(c->api->priv, OA_SVC_DISPLAY_PATCH, 1);
    if (!p) {
        paint(c);
        return;
    }
    int W = 0, H = 0;
    if (c->d->info(&W, &H, NULL, NULL) || W <= 0 || H <= 0 ||
        p->fill_rgba(RAIL_STRIP_X, RAIL_STRIP_Y, RAIL_STRIP_W, RAIL_STRIP_H,
                     PORTAL_BG_R, PORTAL_BG_G, PORTAL_BG_B, PORTAL_BG_A)) {
        c->api->release(c->api->priv, OA_SVC_DISPLAY_PATCH);
        paint(c);
        return;
    }
    c->api->release(c->api->priv, OA_SVC_DISPLAY_PATCH);
    int focus = c->band == BAND_RAIL ? c->rail : -1;
    paint_rail(c, focus, H);
    c->scene_painted = 1;
    if (c->d->present() != 0)
        c->api->log(c->api->priv, OA_LOG_ERROR, "rail highlight present failed");
}

/* ----------------------------------------------------------------- module */

static int portal_hit(int x, int y, int *band, int *index)
{
    return g_ctx && hit_at(g_ctx, x, y, band, index);
}
static int portal_activate(int x, int y)
{
    int band = 0, index = 0;
    if (!g_ctx || !hit_at(g_ctx, x, y, &band, &index)) return 0;
    if (band == BAND_RAIL) {
        g_ctx->band = BAND_RAIL;
        g_ctx->rail = index;
    } else {
        g_ctx->band = BAND_CARDS;
        g_ctx->card = index;
    }
    if (g_ctx->screen == SCREEN_PORTAL && g_ctx->d) paint(g_ctx);
    return 1;
}
static int portal_screen(void)
{
    return g_ctx ? g_ctx->screen : 0;
}
static int portal_menu_action(const char *action)
{
    if (!g_ctx || !action) return EINVAL;
    if (!strncmp(action, "open:", 5)) {
        const char *name = action + 5;
        int screen;
        if (!strcmp(name, "portal")) screen = SCREEN_PORTAL;
        else if (!strcmp(name, "sources")) screen = SCREEN_SOURCES;
        else if (!strcmp(name, "settings")) screen = SCREEN_SETTINGS;
        else if (!strcmp(name, "settings_list")) screen = SCREEN_SETTINGS_LIST;
        else if (!strcmp(name, "settings_geluid")) screen = SCREEN_SETTINGS_LIST;
        else if (!strcmp(name, "sub_launcher")) screen = SCREEN_SUBLAUNCHER;
        else if (!strcmp(name, "apps")) screen = SCREEN_APPS;
        else if (!strcmp(name, "channels")) screen = SCREEN_CHANNELS;
        else if (!strcmp(name, "pvr")) screen = SCREEN_PVR;
        else if (!strcmp(name, "epg")) screen = SCREEN_EPG;
        else return ENOENT;
        if (screen == SCREEN_EPG) {
            g_ctx->epg_synopsis =
                atoi(g_ctx->api->config_get(g_ctx->api->priv,
                                            "ui.epg_synopsis", "0")) == 1;
            g_ctx->epg_sel = 0;
            g_ctx->epg_event = -1;
            g_ctx->epg_opt_open = 0;
        }
        g_ctx->screen = screen;
        if (!strcmp(name, "settings_geluid"))
            g_ctx->settings_tab = 1;
        else if (!strcmp(name, "settings_list"))
            g_ctx->settings_tab = 0;
        if (g_ctx->d) paint(g_ctx);
        return 0;
    }
    if (strncmp(action, "setting:", 8) && strncmp(action, "set:", 4))
        return ENOTSUP;
    const oa_ui_menu_iface *menu =
        g_ctx->api->lookup(g_ctx->api->priv, OA_SVC_UI_MENU, 1);
    if (!menu) return ENODEV;
    const struct oa_menu_dialog *md = menu->dialog("sub_launcher");
    const struct oa_menu_branch *b = md ? menu->branch(md, 2) : NULL;
    int rc = ENOENT;
    if (b && !strncmp(action, "setting:", 8)) {
        const char *key = action + 8;
        for (unsigned i = 0; i < b->item_count; i++) {
            if (strcmp(b->items[i].key, key)) continue;
            /* Focus the card and play the vendor 300 ms selection animation. */
            g_ctx->screen = SCREEN_SUBLAUNCHER;
            g_ctx->sub_sel = (int)i;
            g_ctx->sub_progress = 0;
            g_ctx->sub_anim_live = 1;
            g_ctx->sub_anim_start = sub_now(g_ctx);
            sub_tick_start(g_ctx);
            if (g_ctx->d) paint(g_ctx);
            rc = 0;
            break;
        }
    } else if (b) {
        const char *spec = action + 4;
        const char *eq = strchr(spec, '=');
        if (!eq || eq == spec || !eq[1]) {
            rc = EINVAL;
        } else {
            for (unsigned i = 0; i < b->item_count && rc == ENOENT; i++) {
                const struct oa_menu_item *item = &b->items[i];
                size_t klen = (size_t)(eq - spec);
                if (strlen(item->key) != klen ||
                    strncmp(item->key, spec, klen))
                    continue;
                int card = sub_card_for_item(item->key);
                if (card < 0 || !item->value_count ||
                    sub_values_dynamic(item)) {
                    rc = ENOTSUP; /* dynamic list (MODE) not decoded yet */
                    break;
                }
                for (unsigned v = 0; v < item->value_count; v++) {
                    if (strcmp(item->values[v].key, eq + 1)) continue;
                    g_ctx->sub_value[card] = (int)v;
                    sub_text_free(g_ctx);
                    picture_commit(g_ctx, card, sub_stored_id(item, (int)v), b);
                    if (g_ctx->screen == SCREEN_SUBLAUNCHER && g_ctx->d)
                        paint(g_ctx);
                    rc = 0;
                    break;
                }
            }
        }
    }
    g_ctx->api->release(g_ctx->api->priv, OA_SVC_UI_MENU);
    return rc;
}
static const oa_portal_iface g_portal = {
    portal_hit, portal_activate, portal_screen, portal_menu_action
};

static int m_init(const oa_host_api *api, void **out)
{
    if (!api || api->size < sizeof(oa_host_api) || api->abi != OA_ABI_VERSION)
        return -1;
    struct ctx *c = calloc(1, sizeof *c);
    if (!c)
        return -1;
    c->api = api;
    *out = c;
    g_ctx = c;
    sub_values_default(c);
    return 0;
}

static void emit_action(struct ctx *c, int kind)
{
    oa_action_event act;
    memset(&act, 0, sizeof act);
    act.kind = (uint8_t)kind;
    if (kind == OA_ACTION_SOURCE && c->settings) {
        int source = 0;
        if (c->settings->get_int("m_current_source", &source) == 0)
            act.index = (uint8_t)source;
    } else if (c->band == BAND_CARDS && c->nc > 0) {
        act.index = (uint8_t)c->card;
        act.name = c->cards[c->card];
    } else {
        act.index = (uint8_t)c->rail;
        act.name = RAIL[c->rail].glyph;
    }
    c->api->emit(c->api->priv, OA_TOPIC_ACTION, &act);
}

/* ------------------------------------------------------- text slide (vendor rules) */

/*
 * SVGTextBox::performTextSlideAnimation @0x10c7768 starts the animation only when the label
 * overflows its box (isTextSlidingNeeded @0x10c76b0 sets distance = text_width - box_width) and
 * animation is enabled. The framework samples at 10 ms; onAnimationProgress @0x10c8e48 arms a single
 * 2000 ms timer once progress exceeds 0.99 (0x10c8ee8) in sliding state 3 — after that the label
 * starts sliding again. Nothing here changes geometry unless ui.slide_box makes a label overflow.
 */
static void on_slide_tick(void *ud);
static void on_slide_repeat(void *ud);

/* The vendor starts the effect only when animation is enabled and the label overflows its box. */
static int slide_allowed(const struct ctx *c)
{
    return c->anim && c->anim->enabled() && c->anim2 && c->clock &&
           c->slide_box > 0 && c->title_w > c->slide_box;
}

static void slide_stop_sampler(struct ctx *c)
{
    if (c->slide_tick) {
        c->api->timer_del(c->api->priv, c->slide_tick);
        c->slide_tick = 0;
    }
}

/* Use the provider's v2 math so a reloaded ui.anim changes the rule here too; only the runner
 * state (start time, distance, duration) is local. */
static uint32_t slide_elapsed(const struct ctx *c, uint32_t now)
{
    return oa_ui_time_elapsed(now, c->slide.started);
}

static int slide_margin_now(const struct ctx *c, uint32_t now)
{
    if (!c->slide.active || !c->anim2) return 0;
    return c->anim2->slide_margin(slide_elapsed(c, now), c->slide.duration,
                                  c->slide.distance, c->slide.reverse);
}

static int slide_is_running(const struct ctx *c, uint32_t now)
{
    return c->slide.active && (float)slide_elapsed(c, now) < c->slide.duration;
}

static float slide_progress_now(const struct ctx *c, uint32_t now)
{
    float p;
    if (!c->slide.active || c->slide.duration <= 0.0f) return 1.0f;
    p = (float)slide_elapsed(c, now) / c->slide.duration;
    return p > 1.0f ? 1.0f : p;
}

static void slide_arm_repeat(struct ctx *c)
{
    if (c->slide_repeat) return;
    c->slide_repeat = c->api->timer_add(c->api->priv, OA_ANIM_SLIDE_REPEAT_MS, 0,
                                        on_slide_repeat, c);
    if (!c->slide_repeat)
        c->api->log(c->api->priv, OA_LOG_WARN,
                    "text slide: repeat timer allocation failed; the label holds its end margin");
}

/* (Re)start one pass. Called on module start/resume and when the vendor repeat fires. */
static void slide_begin(struct ctx *c, const char *why)
{
    if (!slide_allowed(c)) return;   /* keep the current label position; nothing to start */
    int distance = c->title_w - c->slide_box;
    oa_slide_start(&c->slide, distance, 0, c->clock->now_ms());
    c->slide.duration = c->anim2->slide_duration(distance); /* the v2 provider owns the rule */
    slide_stop_sampler(c);
    c->slide_tick = c->api->timer_add(c->api->priv, 10, 10, on_slide_tick, c);
    if (!c->slide_tick) {
        c->slide.active = 0;
        c->api->log(c->api->priv, OA_LOG_WARN,
                    "text slide: 10 ms sampler allocation failed (%s)", why);
        return;
    }
    c->api->log(c->api->priv, OA_LOG_INFO,
                "text slide: title %d px in %d px box (%u ms per pass, %d ms repeat, %s)",
                c->title_w, c->slide_box, (unsigned)c->slide.duration,
                OA_ANIM_SLIDE_REPEAT_MS, why);
}

static void on_slide_repeat(void *ud)
{
    struct ctx *c = ud;
    c->slide_repeat = 0;
    if (!c->d) return;
    if (!slide_allowed(c)) {     /* animation was disabled or the title changed: hold the end state */
        paint(c);
        return;
    }
    slide_begin(c, "repeat");
    paint(c);
}

static void on_slide_tick(void *ud)
{
    struct ctx *c = ud;
    uint32_t now;

    if (!c->d || !c->clock) {
        slide_stop_sampler(c);
        return;
    }
    now = c->clock->now_ms();
    if (!slide_is_running(c, now)) {
        slide_stop_sampler(c);
        paint(c);
        /* onAnimationProgress arms the single 2000 ms shot once progress passes 0.99; if a slow
         * tick jumps straight past that window, the completion path arms it instead. */
        if (slide_allowed(c)) slide_arm_repeat(c);
        return;
    }
    if (!c->slide_repeat && slide_progress_now(c, now) > 0.99f)
        slide_arm_repeat(c);
    paint(c);
}

/* Project rail prototype plays11 frames once and holds the last. The lower
 * vendor decoder does not rearm; complete higher widget/image lifetime is
 * still unverified. Reset the project playhead when focused item changes. */
static void rail_hl_sync(struct ctx *c)
{
    int want = c->rail_hl_n > 0 && c->d && c->screen == SCREEN_PORTAL &&
               c->rail_hl_play && c->rail_hl_frame + 1 < c->rail_hl_n;
    if (want && !c->rail_hl_tick) {
        c->rail_hl_late = 0;
        c->rail_hl_tick = c->api->timer_add(c->api->priv, OA_RAIL_HL_POLL_MS,
                                            OA_RAIL_HL_POLL_MS, rail_hl_tick_cb, c);
        if (!c->rail_hl_tick)
            c->api->log(c->api->priv, OA_LOG_WARN,
                        "rail highlight: %d ms poll timer allocation failed", OA_RAIL_HL_POLL_MS);
    } else if (!want && c->rail_hl_tick) {
        c->api->timer_del(c->api->priv, c->rail_hl_tick);
        c->rail_hl_tick = 0;
    }
}

static void rail_hl_tick_cb(void *ud)
{
    struct ctx *c = ud;
    uint64_t now;

    if (!c->d || c->rail_hl_n <= 0) return;
    /* Async display: advance only after the previous frame completed, so every
     * decoded frame is presented in order instead of being coalesced away. */
    if (c->d && c->d->present_pending()) return;
    now = now_ms();
    if (now < c->rail_hl_next) return;   /* 10 ms poll; the 30 ms frame is not due yet */
    /* A software-rendered portal can take much longer than the vendor's 30 ms
     * frame. After a slow paint, skip the frames that are already overdue so
     * the 11-frame highlight still finishes on schedule and holds its last
     * frame. Normal 30 ms ticks (including a slightly late host test tick)
     * still advance exactly one frame. */
    if (c->rail_hl_late) {
        c->rail_hl_late = 0;
        unsigned step = 1 + (unsigned)((now - c->rail_hl_next) / OA_RAIL_HL_MS);
        unsigned left = (unsigned)(c->rail_hl_n - 1 - c->rail_hl_frame);
        if (step > left) step = left;
        c->rail_hl_frame += (int)step;
        c->rail_hl_next += (uint64_t)step * OA_RAIL_HL_MS;
    } else {
        if (c->rail_hl_frame + 1 < c->rail_hl_n)
            c->rail_hl_frame++;
        c->rail_hl_next = now + OA_RAIL_HL_MS;
    }
    if (c->rail_hl_frame + 1 >= c->rail_hl_n)
        c->rail_hl_play = 0;                 /* finite sequence: hold the last frame */
    uint64_t started = now_ms();
    paint_rail_hl(c);
    if (now_ms() - started > OA_RAIL_HL_MS * 2u)
        c->rail_hl_late = 1;                 /* next tick catches up */
}

/* A provider can be started after this module, or force-unloaded while we still hold a pointer to
 * it. Lifecycle events schedule a rebind in a timer callback: timer dispatch runs with this module
 * as owner, so lookups and releases attribute their holds to ui_vendor. While suspended the display
 * hold must stay dropped, so events only mark a pending rebind and resume performs it. */
static void rebind_now(struct ctx *c);

static void schedule_rebind(struct ctx *c)
{
    if (c->suspended) {
        c->rebind_pending = 1;
        return;
    }
    if (c->rebind_tick) return;
    c->rebind_tick = c->api->timer_add(c->api->priv, 0, 0, rebind_tick_cb, c);
    if (!c->rebind_tick)
        c->api->log(c->api->priv, OA_LOG_WARN, "ui_vendor: rebind timer allocation failed");
}

/* A CEC or other module switched the input. Follow it in the Bronlijst focus,
 * the persisted picture index and the picture cards, then repaint the current
 * screen. This is the same transition the user-driven source selection makes. */
static void on_source_event(const void *evp, void *ud)
{
    struct ctx *c = ud;
    const oa_source_event *ev = evp;
    if (!c || !ev) return;
    int row = oa_source_row_for_type(ev->type);
    if (row < 0) return;
    c->src = row;
    int index = oa_source_picture_index(row);
    if (index >= 0) {
        if (c->settings) {
            int rc = c->settings->set_int("m_current_source", index);
            if (rc != 0)
                c->api->log(c->api->priv, OA_LOG_WARN,
                            "source event: m_current_source write failed (%d)",
                            rc);
        }
        if (c->picture) picture_sync_index(c, index, NULL);
    }
    if (c->d) paint(c);
}

static void on_module_changed(const void *evp, void *ud)
{
    struct ctx *c = ud;
    const oa_module_event *ev = evp;
    if (!c || !ev || !ev->name) return;
    if (!strcmp(ev->name, "ui_vendor")) return;   /* our own start/stop cannot change our providers */
    if (ev->what == OA_MOD_STARTED_EV || ev->what == OA_MOD_STOPPED_EV ||
        ev->what == OA_MOD_UNLOADED_EV)
        schedule_rebind(c);
}

static void on_service_removed(const void *evp, void *ud)
{
    struct ctx *c = ud;
    const oa_service_removed_event *ev = evp;
    if (!c || !ev || !ev->name) return;
    /* The host already cleared the holds with the service. Drop the cached pointer before it can
     * dangle; the deferred rebind reacquires whatever is published again. The engine owns the
     * display/async/alpha holds; this skin only watches its own providers. */
    if (!strcmp(ev->name, OA_SVC_UI_ENGINE)) {
        c->d = NULL;
        c->scene_painted = 0;
    } else if (!strcmp(ev->name, OA_SVC_UI_ANIM)) {
        c->anim = NULL;
        c->anim2 = NULL;
        if (c->d)
            c->d->set_scene_transform(0, 0.0f);
    } else if (!strcmp(ev->name, OA_SVC_SETTINGS)) {
        c->settings = NULL;
    } else if (!strcmp(ev->name, OA_SVC_UI_CLOCK)) {
        c->clock = NULL;
    } else if (!strcmp(ev->name, OA_SVC_UI_THEME)) {
        c->theme = NULL; /* active dialog uses only its copied numeric mode */
        apply_anim_policy(c);
    } else if (!strcmp(ev->name, OA_SVC_I18N)) {
        c->i18n = NULL;
        sub_text_free(c);
    } else if (!strcmp(ev->name, OA_SVC_PICTURE_SETTINGS)) {
        c->picture = NULL;
    } else if (!strcmp(ev->name, OA_SVC_UI_LUA)) {
        c->lua = NULL; /* host already dropped the hold; do not repaint for this */
        return;
    } else {
        return;
    }
    schedule_rebind(c);
}

static void rebind_now(struct ctx *c)
{
    c->rebind_tick = 0;
    c->rebind_pending = 0;
    if (!c->d) {
        c->d = c->api->lookup(c->api->priv, OA_SVC_UI_ENGINE, 2);
        if (!c->d)
            return;
        if (c->d->register_skin_dispatch(&g_skin, c, skin_dispatch)) {
            c->api->release(c->api->priv, OA_SVC_UI_ENGINE);
            c->d = NULL;
            return;
        }
    }
    int w = 0, h = 0;
    if (c->d->info(&w, &h, NULL, NULL) != 0)
        return;                        /* engine up, display not bound yet */
    if (!c->settings) c->settings = c->api->lookup(c->api->priv, OA_SVC_SETTINGS, 1);
    if (!c->anim) {
        c->anim = c->api->lookup(c->api->priv, OA_SVC_UI_ANIM, 1);
        if (c->anim) c->anim->bind(on_anim, c);
    }
    c->anim2 = c->api->lookup(c->api->priv, OA_SVC_UI_ANIM, 2);
    if (!c->clock) c->clock = c->api->lookup(c->api->priv, OA_SVC_UI_CLOCK, 1);
    if (!c->theme) c->theme = c->api->lookup(c->api->priv, OA_SVC_UI_THEME, 1);
    if (!c->i18n) c->i18n = c->api->lookup(c->api->priv, OA_SVC_I18N, 1);
    if (!c->picture)
        c->picture = c->api->lookup(c->api->priv, OA_SVC_PICTURE_SETTINGS, 1);
    if (c->picture && c->settings) picture_sync(c);
    apply_anim_policy(c);
    if (!c->lua) c->lua = c->api->lookup(c->api->priv, OA_SVC_UI_LUA, OA_LUA_API_VERSION);
    if (!slide_allowed(c)) {
        /* a provider went away or animation is off: stop timing and hold the drawn state */
        slide_stop_sampler(c);
        if (c->slide_repeat) {
            c->api->timer_del(c->api->priv, c->slide_repeat);
            c->slide_repeat = 0;
        }
        memset(&c->slide, 0, sizeof c->slide);
        paint(c);
        return;
    }
    if (!c->slide.active)
        slide_begin(c, "service rebind");
    paint(c);
}

static void rebind_tick_cb(void *ud)
{
    struct ctx *c = ud;
    if (c->suspended) {
        c->rebind_tick = 0;
        c->rebind_pending = 1;
        return;
    }
    rebind_now(c);
}

static void on_anim(int id, int kind, const oa_anim_rect *rect, float eased, int done, void *ud)
{
    struct ctx *c = ud;
    (void)kind;
    (void)rect;
    if (!c) return;
    if (id == ANIM_GOTO) {
        /* SVGDialog::create starts the record's show animation
         * (animation_slide_down_fade_in -> full-screen type 5, 1000 ms). The
         * vendor transform is applied by the graphics context above fb1, so
         * the scene warp is the replacement equivalent; the channel screen
         * stays the current screen and only the composite moves. */
        if (c->d) {
            c->d->set_scene_transform(done ? 0 : OA_GOTO_ANIM_SLIDE_DOWN,
                                      done ? 0.0f : eased);
            if (!c->suspended)
                paint(c);
        }
        return;
    }
    if (kind == OA_ANIM_DIALOG) {
        /* Vendor SVGDialog::onAnimationProgress pushes min(1,1+(p-1)^3) to the full-screen
         * transform; the callback already receives that eased value. The display v2 scene warp
         * applies it; on completion the surface is back at identity. */
        if (c->d && c->fs_type > 0)
            c->d->set_scene_transform(done ? 0 : c->fs_type, done ? 0.0f : eased);
        /* The vendor animates the dialog's named rect over the launcher; our single-surface UI
         * therefore shows the dialog content from the first progress callback, so the transform
         * slides the dialog up into place instead of moving the portal underneath it. */
        c->screen = SCREEN_OPEN;
        if (!c->suspended && c->d) {
            if (!done && c->scene_painted) (void)c->d->present();
            else paint(c);
        }
        return;
    }
    if (kind == OA_ANIM_LIST && rect && c->d) {
        c->d->clear(14, 14, 13);
        c->d->fill(rect->x, rect->y, rect->w, rect->h, 247, 148, 30);
        c->scene_painted = 1;
        (void)c->d->present();
    }
}

static void cancel_dialog(struct ctx *c)
{
    if (c->anim) {
        (void)c->anim->cancel(ANIM_DIALOG);
        (void)c->anim->cancel(ANIM_GOTO);
    }
    if (c->d)
        c->d->set_scene_transform(0, 0.0f);
}

/* Vendor SVGSelectionBox::onKeyLeft/onKeyRight default to cyclic navigation
 * (constructor writes 0x1 at +0x2f4), so the value list wraps. The setting
 * backend is NovoPictureSettings through UserPreferences; this UI state store
 * is the replacement's persisted shadow until the PQ/video backend is wired. */
static int sub_value_step(struct ctx *c, int dir)
{
    if (c->sub_sel < 0 || !c->d) return 0;
    const oa_ui_menu_iface *menu =
        c->api->lookup(c->api->priv, OA_SVC_UI_MENU, 1);
    if (!menu) return 0;
    const struct oa_menu_dialog *md = menu->dialog("sub_launcher");
    const struct oa_menu_branch *b = md ? menu->branch(md, 2) : NULL;
    int changed = 0;
    if (b && (unsigned)c->sub_sel < b->item_count) {
        const struct oa_menu_item *item = &b->items[c->sub_sel];
        int card = sub_card_for_item(item->key);
        if (card >= 0 && item->value_count && !sub_values_dynamic(item)) {
            int index = sub_value_index(c, item, card);
            int next = (index + dir + (int)item->value_count) %
                       (int)item->value_count;
            if (next != index) {
                c->sub_value[card] = next;
                sub_text_free(c);
                picture_commit(c, card, sub_stored_id(item, next), b);
                paint(c);
                changed = 1;
            }
        }
    }
    c->api->release(c->api->priv, OA_SVC_UI_MENU);
    return changed;
}

static void move_key(struct ctx *c, uint8_t id)
{
    if (c->screen == SCREEN_SUBLAUNCHER) {        /* SVGListBoxBase::onKeyPress maps Up/Down (ICE 0x20a/0x20b) to
         * onUpKey/onDownKey; both move the selected row and call
         * startSelectAnimation (the 300 ms scale). Left/Right (0x20c/0x20d)
         * are forwarded to the row's selection box, i.e. value changes. */
        if (id == 19 || id == 20) {
            int next = c->sub_sel;
            if (next < 0) next = 0;
            else if (id == 19 && next > 0) next--;
            else if (id == 20 && next < 2) next++;
            if (next != c->sub_sel) {
                c->sub_sel = next;
                c->sub_progress = 0;
                c->sub_anim_live = 1;
                c->sub_anim_start = sub_now(c);
                sub_tick_start(c);
                if (c->d) paint(c);
            }
        } else if (id == 21 || id == 22) {
            (void)sub_value_step(c, id == 22 ? 1 : -1);
        } else if (id == 10 || id == 48) {
            c->sub_anim_live = 0;
            if (c->sub_tick) {
                c->api->timer_del(c->api->priv, c->sub_tick);
                c->sub_tick = 0;
            }
            c->screen = SCREEN_SETTINGS;
            if (c->d) paint(c);
        }
        return;
    }
    if (c->screen == SCREEN_EPG) {
        if (c->epg_opt_open) {
            const char *keys[OA_GUIDE_OPTIONS_MAX];
            unsigned count = 0;
            char title[96];
            (void)epg_options_build(c, keys, &count, title, sizeof title);
            if (id == 19 || id == 20) {
                c->epg_opt_sel += id == 19 ? 1 : -1;
                if (c->epg_opt_sel < 0) c->epg_opt_sel = 0;
                if (count && c->epg_opt_sel >= (int)count)
                    c->epg_opt_sel = (int)count - 1;
            } else if (id == 53 || id == 0x8a) {
                if (count && (unsigned)c->epg_opt_sel < count)
                    c->api->log(c->api->priv, OA_LOG_INFO,
                                "EPG option %s is not implemented",
                                keys[c->epg_opt_sel]);
                c->epg_opt_open = 0;
            } else if (id == 10 || id == 48) {
                c->epg_opt_open = 0;
            }
            if (c->d) paint(c);
            return;
        }
        if (id == 10 || id == 48) {
            c->screen = SCREEN_PORTAL;
            c->epg_opt_open = 0;
            if (c->d) paint(c);
            return;
        }
        /* Up/Down select the service row (ChannelNameListBox + ListTimelineBox
         * scrollUp/scrollDown); Left/Right move the focused event in that row
         * (ServiceTimelineBox::scrollLeft/scrollRight 0x00dd500c/0x00dd5165).
         * A changed service re-focuses the event at the focus time
         * (setFocusedEvent 0x00dd4c5c). */
        if (id == 19 || id == 20) {
            int total = epg_service_count(c);
            if (total > 0) {
                int old = c->epg_sel;
                c->epg_sel += id == 19 ? 1 : -1;
                if (c->epg_sel < 0) c->epg_sel = 0;
                if (c->epg_sel >= total) c->epg_sel = total - 1;
                if (c->epg_sel != old) c->epg_event = -1;
            }
            if (c->d) paint(c);
            return;
        }
        if (id == 21 || id == 22) {
            oa_epg_layout l;
            if (oa_epg_layout_default(&l) == 0) {
                int count = epg_selected_event_count(c, epg_window_start(c),
                                                     l.interval_s);
                if (count > 0) {
                    c->epg_event += id == 22 ? 1 : -1;
                    if (c->epg_event < 0) c->epg_event = 0;
                    if (c->epg_event >= count) c->epg_event = count - 1;
                }
            }
            if (c->d) paint(c);
            return;
        }
        if (id == 53 || id == 0x8a) {
            /* showGuideEvent 0x00dce401 opens GuideEventOptionsDialog for the
             * focused event. The option actions are not recovered; the list
             * itself is record 151, gated by ui.epg_options. */
            if (atoi(c->api->config_get(c->api->priv, "ui.epg_options", "0"))
                == 1) {
                c->epg_opt_open = 1;
                c->epg_opt_sel = 0;
                if (c->d) paint(c);
            } else {
                c->api->log(c->api->priv, OA_LOG_INFO,
                            "EPG event options are not implemented");
            }
            return;
        }
        /* The vendor toggles the synopsis on the INFO key (onInfoKey
         * 0x00dcd234). Our shell's RC map has no INFO id, so it must be named
         * explicitly (0 = disabled). */
        int info_key =
            atoi(c->api->config_get(c->api->priv, "ui.epg_info_key", "0"));
        if (info_key != 0 && id == info_key) {
            c->epg_synopsis = !c->epg_synopsis;
            if (c->d) paint(c);
            return;
        }
        return;
    }
    if (c->screen == SCREEN_PVR) {
        if (id == 10 || id == 48) {
            c->screen = SCREEN_PORTAL;
            if (c->d) paint(c);
            return;
        }
        struct oa_pvr_job jobs[64];
        size_t total = 0;
        const oa_pvr_iface *pvr = c->api->lookup(c->api->priv, OA_SVC_PVR, 1);
        if (pvr && pvr->list(jobs, sizeof jobs / sizeof jobs[0], &total) != 0)
            total = 0;
        if (id == 20 || id == 19) {
            if (total) {
                c->pvr_sel += id == 19 ? 1 : -1;
                if (c->pvr_sel < 0) c->pvr_sel = 0;
                if (c->pvr_sel >= (int)total) c->pvr_sel = (int)total - 1;
            }
            if (c->d) paint(c);
        } else if ((id == 53 || id == 0x8a) && total &&
                   (unsigned)c->pvr_sel < total) {
            oa_action_event act;
            memset(&act, 0, sizeof act);
            act.kind = OA_ACTION_SELECT;
            act.index = (uint8_t)c->pvr_sel;
            act.name = jobs[c->pvr_sel].name;
            c->api->emit(c->api->priv, OA_TOPIC_ACTION, &act);
        }
        if (pvr) c->api->release(c->api->priv, OA_SVC_PVR);
        return;
    }
    if (c->screen == SCREEN_CHANNELS) {
        if (c->chan_filter_open) {
            if (id == 19 || id == 20)
                (void)oa_channel_filter_move(&c->chan_filter,
                                             id == 19 ? 1 : -1);
            else if (id == 21 || id == 22)
                (void)oa_channel_filter_change(&c->chan_filter,
                                               id == 22 ? 1 : -1);
            else if (id == 53 || id == 0x8a) {
                /* Applying the CA/filter view is not recovered; close only. */
                c->chan_filter_open = 0;
                c->api->log(c->api->priv, OA_LOG_INFO,
                            "channel filter apply is not implemented");
            } else if (id == 10 || id == 48) {
                c->chan_filter_open = 0;
            }
            if (c->d) paint(c);
            return;
        }
        /* Our shell has no digit key map and Select is id 53 (which collides
         * with ASCII '5'), so the recovered digit path is enabled only through
         * an explicit project base (ui.goto_digit_base, 0 = disabled): ids
         * base+0..base+9 are digits. */
        int goto_base =
            atoi(c->api->config_get(c->api->priv, "ui.goto_digit_base", "0"));
        int is_goto_digit = goto_base > 0 && id >= goto_base &&
                            id <= goto_base + 9;
        if (c->chan_goto_open) {
            if (is_goto_digit) {
                (void)oa_goto_digit(&c->chan_goto, id - goto_base);
                goto_arm(c);      /* every digit restarts the 1500 ms timer */
            } else if (id == 8 || id == 127) {
                (void)oa_goto_backspace(&c->chan_goto);
                goto_arm(c);
            } else if (id == 53 || id == 0x8a) {
                goto_resolve_and_close(c);
            } else if (id == 10 || id == 48) {
                c->chan_goto_open = 0;
                goto_disarm(c);
                goto_stop_anim(c);
            }
            if (c->d) paint(c);
            return;
        }
        if (c->chan_edit_open) {
            unsigned visible[OA_CHANNEL_EDIT_OPTIONS];
            unsigned count = 0;
            (void)oa_channel_edit_visible(&c->chan_edit_in, visible,
                                          OA_CHANNEL_EDIT_OPTIONS, &count);
            if (id == 19 || id == 20) {
                c->chan_edit_sel += id == 19 ? 1 : -1;
                if (c->chan_edit_sel < 0) c->chan_edit_sel = 0;
                if (count && c->chan_edit_sel >= (int)count)
                    c->chan_edit_sel = (int)count - 1;
            } else if (id == 53 || id == 0x8a) {
                c->chan_edit_open = 0;
                c->api->log(c->api->priv, OA_LOG_INFO,
                            "channel edit action is not implemented");
            } else if (id == 10 || id == 48) {
                c->chan_edit_open = 0;
            }
            if (c->d) paint(c);
            return;
        }
        if (id == 10 || id == 48) {
            c->screen = SCREEN_PORTAL;
            if (c->d) paint(c);
            return;
        }
        /* Prefer the ingested runtime active list (EASI order) over the stored
         * service DB. The live EASI feed is still owner-gated; the ingest path
         * and the stock renderer are testable offline. */
        const oa_channel_iface *channels =
            c->api->lookup(c->api->priv, OA_SVC_CHANNELS, 1);
        const struct oa_channel_snapshot *runtime =
            channels ? channels->snapshot() : NULL;
        int have_runtime = runtime && runtime->count > 0;
        const oa_service_list_iface *svc = NULL;
        const struct oa_service_list *list = NULL;
        size_t *order = NULL, matched = 0;
        if (have_runtime) {
            matched = runtime->count;
        } else {
            svc = c->api->lookup(c->api->priv, OA_SVC_SERVICE_LIST, 1);
            list = svc ? svc->snapshot() : NULL;
            if (list) {
                struct oa_service_query q;
                memset(&q, 0, sizeof q);
                q.source_mask = 0x7;
                q.sort = OA_SERVICE_SORT_CHANNEL_NO;
                order = malloc(list->count * sizeof *order);
                if (!order || oa_service_list_query(list, &q, order,
                        list->count, &matched))
                    matched = 0;
            }
        }
        /* onDigitPress 0x00e7cb18 first calls totalNumberOfItems() and skips
         * the modal entirely when the list is empty (e7cb40 cbz, verified in
         * the shipped instructions and on TV). */
        if (matched > 0 &&
            atoi(c->api->config_get(c->api->priv, "ui.channels_goto", "0"))
                == 1 &&
            is_goto_digit) {
            unsigned max_digits = (unsigned)atoi(
                c->api->config_get(c->api->priv, "ui.goto_max_digits", "4"));
            if (max_digits == 0)
                max_digits = OA_GOTO_DEFAULT_MAX_DIGITS;
            oa_goto_reset(&c->chan_goto, max_digits);
            (void)oa_goto_digit(&c->chan_goto, id - goto_base);
            c->chan_goto_open = 1;
            goto_arm(c);
            goto_start_anim(c);
            if (c->d) paint(c);
            return;
        }
        /* AdvancedChannelListDialog key path: onLeftRightPress forwards
         * Left/Right to the tab bar, onUpDownPress to the list, and
         * onSelectPress dispatches displayService/displayEdit/displayFilter
         * for the focused watch/edit/filter pane. Only the watch pane has a
         * replacement action; the edit and filter dialogs are not recovered. */
        if (id == 21 || id == 22) {
            c->chan_tab += id == 22 ? 1 : -1;
            if (c->chan_tab < 0) c->chan_tab = 0;
            if (c->chan_tab > 2) c->chan_tab = 2;
            if (c->d) paint(c);
        } else if (id == 20 || id == 19) {
            if (matched) {
                c->chan_sel += id == 19 ? 1 : -1;
                if (c->chan_sel < 0) c->chan_sel = 0;
                if (c->chan_sel >= (int)matched) c->chan_sel = (int)matched - 1;
            }
            if (c->d) paint(c);
        } else if (id == 53 || id == 0x8a) {
            if (c->chan_tab == 0 && matched) {
                oa_action_event act;
                memset(&act, 0, sizeof act);
                act.kind = OA_ACTION_SELECT;
                act.index = (uint8_t)c->chan_sel;
                act.name = have_runtime ? runtime->entries[c->chan_sel].name
                                        : list->rows[order[c->chan_sel]].name;
                c->api->emit(c->api->priv, OA_TOPIC_ACTION, &act);
            } else if (c->chan_tab != 0) {
                if (c->chan_tab == 1 &&
                    atoi(c->api->config_get(c->api->priv,
                                            "ui.channels_edit", "0")) == 1) {
                    memset(&c->chan_edit_in, 0, sizeof c->chan_edit_in);
                    c->chan_edit_in.single_selection = 1;
                    c->chan_edit_in.name_editable = 1;
                    c->chan_edit_in.deletable = 1;
                    c->chan_edit_sel = 0;
                    c->chan_edit_open = 1;
                    if (c->d) paint(c);
                } else if (c->chan_tab == 2 &&
                    atoi(c->api->config_get(c->api->priv,
                                            "ui.channels_filter", "0")) == 1) {
                    oa_channel_filter_default(&c->chan_filter);
                    c->chan_filter_open = 1;
                    if (c->d) paint(c);
                } else {
                    c->api->log(c->api->priv, OA_LOG_INFO,
                                "channel tab %d action is not implemented",
                                c->chan_tab);
                }
            }
        }
        free(order);
        if (svc) c->api->release(c->api->priv, OA_SVC_SERVICE_LIST);
        if (channels) c->api->release(c->api->priv, OA_SVC_CHANNELS);
        return;
    }
    if (c->screen == SCREEN_APPS) {
        int sel = c->grid_sel;
        if (id == 21 || id == 22)
            sel += id == 22 ? 1 : -1;
        else if (id == 19 || id == 20)
            sel += id == 19 ? APPS_COLS : -APPS_COLS;
        else if (id == 53 || id == 0x8a) {
            if (c->grid_count > 0) {
                oa_action_event act;
                memset(&act, 0, sizeof act);
                act.kind = OA_ACTION_SELECT;
                act.index = (uint8_t)sel;
                act.name = c->grid_cards[sel];
                c->api->emit(c->api->priv, OA_TOPIC_ACTION, &act);
            }
            return;
        } else if (id == 10 || id == 48) {
            c->screen = SCREEN_PORTAL;
            if (c->d) paint(c);
            return;
        } else {
            return;
        }
        if (c->grid_count <= 0)
            return;
        if (sel < 0) sel = 0;
        if (sel >= c->grid_count) sel = c->grid_count - 1;
        c->grid_sel = sel;
        if (c->d) paint(c);
        return;
    }
    if (c->screen == SCREEN_EQUALIZER) {
        if (id == 19 || id == 20) {        /* Down / Up: row selection */
            int dir = id == 19 ? 1 : -1;
            if (c->sel < 0)
                c->sel = dir > 0 ? 0 : OA_EQ_SLOTS - 1;
            else {
                c->sel += dir;
                if (c->sel < 0)
                    c->sel = 0;
                if (c->sel >= OA_EQ_SLOTS)
                    c->sel = OA_EQ_SLOTS - 1;
            }
            if (c->d) paint(c);
        } else if (id == 21 || id == 22) { /* Left / Right: edit */
            int dir = id == 22 ? 1 : -1;
            if (c->sel == 0) {
                c->eq_mode = (c->eq_mode + dir + 6) % 6;
                if (c->api->lookup) {
                    const oa_settings_iface *s =
                        c->api->lookup(c->api->priv, OA_SVC_SETTINGS, 1);
                    if (s && s->set_int)
                        (void)s->set_int("m_equalizer_mode", c->eq_mode);
                    if (s)
                        c->api->release(c->api->priv, OA_SVC_SETTINGS);
                }
                if (c->text_on) {
                    (void)eq_render_mode(c);
                    for (int b = 0; b < 5; b++)
                        eq_render_digits(c, b);
                }
                c->api->log(c->api->priv, OA_LOG_INFO,
                            "equalizer mode %d", c->eq_mode);
                if (c->d) paint(c);
            } else if (c->sel >= 1 && c->sel < OA_EQ_SLOTS) {
                /* Band edits apply only in USER mode (updateBand gate);
                 * the band blob persist is deferred (blob column). */
                if (c->eq_mode == OA_EQ_MODE_USER) {
                    int b = c->sel - 1;
                    c->eq_band[b] += dir;
                    if (c->eq_band[b] < OA_EQ_BAND_MIN)
                        c->eq_band[b] = OA_EQ_BAND_MIN;
                    if (c->eq_band[b] > OA_EQ_BAND_MAX)
                        c->eq_band[b] = OA_EQ_BAND_MAX;
                    if (c->text_on)
                        eq_render_digits(c, b);
                    c->api->log(c->api->priv, OA_LOG_INFO,
                                "equalizer band %d value %d (blob persist deferred)",
                                b, c->eq_band[b]);
                    if (c->d) paint(c);
                }
            }
        } else if (id == 10 || id == 48) {
            c->screen = SCREEN_ADVANCED_SOUND;  /* back to advanced sound */
            c->sel = -1;
            if (c->d) paint(c);
        }
        return;
    }
    if (c->screen == SCREEN_PASSWORD) {
        int goto_base = atoi(c->api->config_get(
            c->api->priv, "ui.goto_digit_base", "0"));
        if (goto_base > 0 && id >= goto_base && id <= goto_base + 9) {
            size_t len = strlen(c->pw_digits);
            int submit = oa_password_should_submit((int)len);
            if (len < 4) {
                c->pw_digits[len] = (char)('0' + (id - goto_base));
                c->pw_digits[len + 1] = '\0';
                len++;
            }
            pw_render(c, 0);
            if (submit && len >= 4)
                pw_submit(c);
            else if (c->d)
                paint(c);
        } else if (id == 21) {             /* Left: backspace */
            size_t len = strlen(c->pw_digits);
            if (len > 0)
                c->pw_digits[len - 1] = '\0';
            pw_render(c, 0);
            if (c->d) paint(c);
        } else if (id == 53 || id == 0x8a) {
            if (strlen(c->pw_digits) >= 4)
                pw_submit(c);
            else
                c->api->log(c->api->priv, OA_LOG_INFO,
                            "password incomplete (%u digits)",
                            (unsigned)strlen(c->pw_digits));
        } else if (id == 10 || id == 48) {
            c->screen = SCREEN_SETTINGS_LIST;   /* back to Installation tab */
            c->settings_tab = 3;
            c->sel = -1;
            if (c->d) paint(c);
        }
        return;
    }
    if (c->screen == SCREEN_TP_EDIT) {
        int goto_base = atoi(c->api->config_get(
            c->api->priv, "ui.goto_digit_base", "0"));
        if (goto_base > 0 && id >= goto_base && id <= goto_base + 9 &&
            c->sel != 1) {
            char *buf = c->sel == 0 ? c->tpe_freq : c->tpe_sym;
            size_t len = strlen(buf);
            if (len < 5) {
                buf[len] = (char)('0' + (id - goto_base));
                buf[len + 1] = '\0';
            }
            tpe_render_values(c);
            if (c->d) paint(c);
        } else if (id == 19 || id == 20) {        /* Down / Up */
            c->sel += id == 19 ? 1 : -1;
            if (c->sel < 0)
                c->sel = 0;
            if (c->sel > 2)
                c->sel = 2;
            if (c->d) paint(c);
        } else if ((id == 21 || id == 22) && c->sel == 1) {
            c->tpe_pol = !c->tpe_pol;
            tpe_render_values(c);
            if (c->d) paint(c);
        } else if (id == 53 || id == 0x8a) {
            int freq = atoi(c->tpe_freq), sym = atoi(c->tpe_sym);
            if (!oa_tp_edit_valid(freq, sym)) {
                c->api->log(c->api->priv, OA_LOG_WARN,
                            "transponder save refused (validation)");
            } else {
                oa_transponder_entry entry;
                unsigned count = c->tp_count;
                entry.freq_mhz = freq;
                entry.pol = c->tpe_pol;
                entry.symrate = sym;
                if (c->tpe_add) {
                    if (count < OA_TP_LIST_MAX)
                        c->tp_entries[count++] = entry;
                } else if (c->tpe_index >= 0 &&
                           (unsigned)c->tpe_index < count) {
                    c->tp_entries[c->tpe_index] = entry;
                }
                tp_save_entries(c, c->tp_entries, count);
                c->tp_count = count;
                c->api->log(c->api->priv, OA_LOG_INFO,
                            "transponder saved (%d/%d/%d)",
                            freq, c->tpe_pol, sym);
                tp_free_names(c);
                c->screen = SCREEN_TRANSPONDER_LIST;
                c->sel = 0;
                if (c->d) paint(c);
            }
        } else if (id == 10 || id == 48) {
            c->screen = SCREEN_TRANSPONDER_LIST;
            c->sel = 0;
            if (c->d) paint(c);
        }
        return;
    }
    if (c->screen == SCREEN_ANT_DIALOG) {
        if (id == 19 || id == 20) {        /* Down / Up */
            int dir = id == 19 ? 1 : -1;
            if (c->ad_count > 0) {
                if (c->sel < 0)
                    c->sel = dir > 0 ? 0 : (int)c->ad_count - 1;
                else {
                    c->sel += dir;
                    if (c->sel < 0)
                        c->sel = 0;
                    if ((unsigned)c->sel >= c->ad_count)
                        c->sel = (int)c->ad_count - 1;
                }
            }
            if (c->d) paint(c);
        } else if (oa_antenna_type_dialog_for(c->ant_flags.current_type) ==
                       OA_ANTENNA_DIALOG_UNICABLE &&
                   (c->sel == 4 || c->sel == 6)) {
            int goto_base = atoi(c->api->config_get(
                c->api->priv, "ui.goto_digit_base", "0"));
            if (goto_base > 0 && id >= goto_base && id <= goto_base + 9) {
                int cur = c->sel == 4 ? c->uni_state.freq1
                                      : c->uni_state.freq2;
                int value = cur * 10 + (id - goto_base);
                if (value > 99999)
                    value = 99999;
                (void)oa_ant_unicable_apply(&c->uni_state, c->sel, value,
                                            1, c->uni_sat_count);
                uni_save_state(c);
                ad_build_rows(c);
                c->api->log(c->api->priv, OA_LOG_INFO,
                            "unicable freq slot %d = %d (persisted)",
                            c->sel, value);
                if (c->d) paint(c);
            } else if (id == 53 || id == 0x8a) {
                c->api->log(c->api->priv, OA_LOG_INFO,
                            "unicable freq slot %d confirmed", c->sel);
            }
        } else if ((id == 21 || id == 22) &&
                   oa_antenna_type_dialog_for(c->ant_flags.current_type) ==
                       OA_ANTENNA_DIALOG_UNICABLE) {
            /* Left/Right edits the focused Unicable slot (vendor
             * updateSettings persistence semantics). */
            oa_unicable_slot row;
            unsigned tuner_idx = 1; /* documented approximation */
            int dir = id == 22 ? 1 : -1;
            int value = 0;
            if (c->sel >= 0 &&
                oa_ant_unicable_resolve(c->sel, 1, 1, tuner_idx, &row) == 0) {
                switch (c->sel) {
                case 0:
                    value = !c->uni_state.standard;
                    break;
                case 1:
                case 2: {
                    int cur = c->sel == 1 ? c->uni_state.pos1
                                          : c->uni_state.pos2;
                    int maxv = c->uni_sat_count;
                    value = cur + dir;
                    if (value < 0)
                        value = maxv;
                    if (value > maxv)
                        value = 0;
                    break;
                }
                case 3:
                case 5: {
                    int cur = c->sel == 3 ? c->uni_state.band1
                                          : c->uni_state.band2;
                    value = cur + dir;
                    if (value < 1)
                        value = 32;
                    if (value > 32)
                        value = 1;
                    break;
                }
                default: { /* numeric freq rows: step 10 (approx) */
                    int cur = c->sel == 4 ? c->uni_state.freq1
                                          : c->uni_state.freq2;
                    value = cur + dir * 10;
                    if (value < 0)
                        value = 0;
                    break;
                }
                }
                (void)oa_ant_unicable_apply(&c->uni_state, c->sel, value,
                                            tuner_idx, c->uni_sat_count);
                uni_save_state(c);
                ad_build_rows(c);
                c->api->log(c->api->priv, OA_LOG_INFO,
                            "unicable slot %d = %d (persisted)", c->sel,
                            value);
            }
            if (c->d) paint(c);
        } else if (id == 53 || id == 0x8a) {
            oa_ant_tune_plan plan;
            const char *valid_cfg =
                c->api->config_get(c->api->priv, "signal.valid", "1");
            const char *fransat_cfg = c->api->config_get(
                c->api->priv, "fransat.profile_active", "0");
            const char *tune_ret_cfg =
                c->api->config_get(c->api->priv, "signal.tune_ret", "1");
            oa_ant_tune_plan_build(
                c->ant_flags.current_type,
                valid_cfg && strcmp(valid_cfg, "0") ? 1 : 0,
                fransat_cfg && !strcmp(fransat_cfg, "1") ? 1 : 0, &plan);
            c->api->log(
                c->api->priv, OA_LOG_INFO,
                "antenna tune plan: clear=%d switch=%d unicable=%d configure=%d tune=%d timer=%d (apply deferred)",
                plan.clear_settings, plan.switch_type, plan.unicable_call,
                plan.configure_type, plan.do_tune,
                oa_ant_tune_next_timer(
                    plan.do_tune,
                    tune_ret_cfg && !strcmp(tune_ret_cfg, "0") ? 0 : 1));
        } else if (id == 10 || id == 48) {
            ad_free_names(c);
            c->screen = SCREEN_ANTENNA;   /* back to antenna type */
            c->sel = 0;
            if (c->d) paint(c);
        }
        return;
    }
    if (c->screen == SCREEN_USB_OP) {
        if (id == 19 || id == 20) {        /* Down / Up */
            c->sel = id == 19 ? 1 : 0;
            if (c->d) paint(c);
        } else if (id == 53 || id == 0x8a) {
            if (c->usb_import) {
                c->api->log(c->api->priv, OA_LOG_WARN,
                            "channel list import (systemReset NOT executed)");
                usb_render_result(c, "De TV wordt gereset");
            } else {
                c->api->log(c->api->priv, OA_LOG_INFO,
                            "channel list exported (file write deferred)");
                usb_render_result(c,
                                  "Zenderlijst is ge\xc3\xabxporteerd naar USB!");
            }
            if (c->d) paint(c);
        } else if (id == 10 || id == 48) {
            c->screen = SCREEN_SETTINGS_LIST;   /* back to Installation tab */
            c->settings_tab = 3;
            c->sel = -1;
            if (c->d) paint(c);
        }
        return;
    }
    if (c->screen == SCREEN_CLEAR_SERVICES) {
        if (id == 19 || id == 20) {        /* Down / Up */
            c->sel = id == 19 ? 1 : 0;
            if (c->d) paint(c);
        } else if (id == 53 || id == 0x8a) {
            if (oa_clear_services_action(0x28) == OA_CS_ACT_CLEAR) {
                c->api->log(c->api->priv, OA_LOG_WARN,
                            "clear service list confirmed (clear sequence NOT executed)");
                cs_render_result(c);
                if (c->d) paint(c);
            }
        } else if (id == 10 || id == 48) {
            c->screen = SCREEN_SETTINGS_LIST;   /* back to Installation tab */
            c->settings_tab = 3;
            c->sel = -1;
            if (c->d) paint(c);
        }
        return;
    }
    if (c->screen == SCREEN_TRANSPONDER_LIST) {
        if (id == 19 || id == 20) {        /* Down / Up */
            int dir = id == 19 ? 1 : -1;
            if (c->tp_count > 0) {
                if (c->sel < 0)
                    c->sel = dir > 0 ? 0 : (int)c->tp_count - 1;
                else {
                    c->sel += dir;
                    if (c->sel < 0)
                        c->sel = 0;
                    if ((unsigned)c->sel >= c->tp_count)
                        c->sel = (int)c->tp_count - 1;
                }
            }
            if (c->d) paint(c);
        } else if (id == 53 || id == 0x8a) {
            tpe_enter(c, 0, c->sel); /* TransponderEditDialog */
        } else if (id == 21) {             /* Left: add transponder */
            tpe_enter(c, 1, -1);
        } else if (id == 22) {             /* Right: delete (approx key) */
            int act = oa_tp_delete_action(1, (int)c->tp_count,
                                          c->tp_confirm, 0);
            if (act == OA_TP_DELETE_REFUSED_LAST) {
                c->api->log(c->api->priv, OA_LOG_WARN,
                            "cannot delete the last remaining transponder");
            } else if (act == OA_TP_DELETE_CONFIRM) {
                c->tp_confirm = 1;
                c->api->log(c->api->priv, OA_LOG_WARN,
                            "delete selected transponder? (press Right again)");
            } else if (act == OA_TP_DELETE_REMOVE && c->sel >= 0 &&
                       (unsigned)c->sel < c->tp_count) {
                unsigned idx = (unsigned)c->sel;
                for (unsigned i = idx + 1; i < c->tp_count; i++)
                    c->tp_entries[i - 1] = c->tp_entries[i];
                c->tp_count--;
                tp_save_entries(c, c->tp_entries, c->tp_count);
                c->tp_confirm = 0;
                tp_free_names(c);
                c->sel = c->tp_count > 0
                             ? (idx >= c->tp_count
                                    ? (int)c->tp_count - 1
                                    : (int)idx)
                             : -1;
                c->api->log(c->api->priv, OA_LOG_INFO,
                            "transponder deleted (persisted)");
                if (c->d) paint(c);
            }
        } else if (id == 10 || id == 48) {
            tp_free_names(c);
            c->screen = SCREEN_SETTINGS_LIST;   /* back to Installation tab */
            c->settings_tab = 3;
            c->sel = -1;
            if (c->d) paint(c);
        }
        return;
    }
    if (c->screen == SCREEN_SATCODX) {
        if (id == 19 || id == 20) {        /* Down / Up */
            c->sel = id == 19 ? 1 : 0;
            if (c->d) paint(c);
        } else if (id == 53 || id == 0x8a) {
            static const char *const names[] = {
                "none", "upload-satcodx", "display-satcodx-list",
                "prompt", "back-to-satellite-settings",
            };
            c->api->log(c->api->priv, OA_LOG_INFO,
                        "satcodx row %d -> %s (helper not implemented)",
                        c->sel,
                        names[oa_satcodx_action(c->sel, 1)]);
            c->screen = SCREEN_SATELLITE;
            c->sel = 2;
            if (c->d) paint(c);
        } else if (id == 10 || id == 48) {
            c->screen = SCREEN_SATELLITE;
            c->sel = 2;
            if (c->d) paint(c);
        }
        return;
    }
    if (c->screen == SCREEN_SATCABLE) {
        if (id == 19 || id == 20) {        /* Down / Up: info row */
            c->sel = id == 19 ? 1 : 0;
            if (c->d) paint(c);
        } else if (id == 21 || id == 22) { /* Left/Right: toggle */
            const oa_settings_iface *s = NULL;
            c->sc_dual = !c->sc_dual;
            if (c->api->lookup)
                s = c->api->lookup(c->api->priv, OA_SVC_SETTINGS, 1);
            if (s && s->set_int)
                (void)s->set_int("m_dual_satellite_cable", c->sc_dual);
            if (s)
                c->api->release(c->api->priv, OA_SVC_SETTINGS);
            sc_render_values(c);
            c->api->log(c->api->priv, OA_LOG_INFO,
                        "dual satellite cable %s (tuner network-type %s deferred)",
                        c->sc_dual ? "DUAL" : "SINGLE",
                        oa_sat_cable_enable_network_type(c->sc_dual)
                            ? "enable"
                            : "disable");
            if (c->d) paint(c);
        } else if (id == 53 || id == 0x8a) {
            c->screen = SCREEN_SATELLITE;   /* back to satellite settings */
            c->sel = 3;
            if (c->d) paint(c);
        } else if (id == 10 || id == 48) {
            c->screen = SCREEN_SATELLITE;
            c->sel = 3;
            if (c->d) paint(c);
        }
        return;
    }
    if (c->screen == SCREEN_ANTENNA) {
        if (id == 19 || id == 20) {        /* Down / Up */
            int dir = id == 19 ? 1 : -1;
            int count = oa_antenna_type_visible_count(&c->ant_flags);
            if (count > 0) {
                if (c->sel < 0)
                    c->sel = dir > 0 ? 0 : count - 1;
                else {
                    c->sel += dir;
                    if (c->sel < 0)
                        c->sel = 0;
                    if (c->sel >= count)
                        c->sel = count - 1;
                }
            }
            if (c->d) paint(c);
        } else if (id == 21 || id == 22) { /* Left/Right: cycle value */
            oa_antenna_type_row row;
            const oa_settings_iface *s = NULL;
            if (c->sel >= 0 &&
                oa_antenna_type_resolve(c->sel, &c->ant_flags, &row) == 0) {
                int nv = (row.current + (id == 22 ? 1 : row.value_count - 1)) %
                         row.value_count;
                int vid = row.value_ids[nv];
                if (c->sel == 0)
                    c->ant_flags.current_type = vid;
                else
                    c->ant_flags.current_version = vid;
                if (c->api->lookup)
                    s = c->api->lookup(c->api->priv, OA_SVC_SETTINGS, 1);
                if (s && s->set_int)
                    (void)s->set_int(c->sel == 0 ? "m_antenna_type"
                                                 : "m_diseqc_version",
                                     vid);
                if (s)
                    c->api->release(c->api->priv, OA_SVC_SETTINGS);
                ant_render_values(c);
                c->api->log(c->api->priv, OA_LOG_INFO,
                            "antenna setting %d = value %d", c->sel, vid);
            }
            if (c->d) paint(c);
        } else if (id == 53 || id == 0x8a) {
            ad_enter(c); /* Direct/Unicable/DiseqcSwitch dialog */
        } else if (id == 10 || id == 48) {
            c->screen = SCREEN_SATELLITE;   /* back to satellite settings */
            c->sel = 1;
            if (c->d) paint(c);
        }
        return;
    }
    if (c->screen == SCREEN_SATELLITE_LIST) {
        if (id == 19 || id == 20) {        /* Down / Up */
            int dir = id == 19 ? 1 : -1;
            if (c->sl_count > 0) {
                if (c->sel < 0)
                    c->sel = dir > 0 ? 0 : (int)c->sl_count - 1;
                else {
                    c->sel += dir;
                    if (c->sel < 0)
                        c->sel = 0;
                    if ((unsigned)c->sel >= c->sl_count)
                        c->sel = (int)c->sl_count - 1;
                }
            }
            if (c->d) paint(c);
        } else if (id == 53 || id == 0x8a) {
            c->api->log(c->api->priv, OA_LOG_INFO,
                        "satellite row %d selected (edit not implemented)",
                        c->sel);
        } else if (id == 10 || id == 48) {
            sl_free_names(c);
            c->screen = SCREEN_SATELLITE;   /* back to satellite settings */
            c->sel = 0;
            if (c->d) paint(c);
        }
        return;
    }
    if (c->screen == SCREEN_SATELLITE) {
        int count = oa_satellite_settings_visible_count(&c->sat_flags);
        if (id == 19 || id == 20) {        /* Down / Up */
            int dir = id == 19 ? 1 : -1;
            if (count > 0) {
                if (c->sel < 0)
                    c->sel = dir > 0 ? 0 : count - 1;
                else {
                    c->sel += dir;
                    if (c->sel < 0)
                        c->sel = 0;
                    if (c->sel >= count)
                        c->sel = count - 1;
                }
            }
            if (c->d) paint(c);
        } else if (id == 53 || id == 0x8a) {
            static const char *const names[] = {
                "none", "navmsg-0x3b", "navmsg-0x3c", "antenna-inline",
                "navmsg-0x3e", "navmsg-0x3f",
            };
            oa_satellite_settings_row row;
            int slot = oa_satellite_settings_visible_slot(
                &c->sat_flags, (unsigned)(c->sel < 0 ? 0 : c->sel));
            int act = OA_SAT_ACT_NONE;
            if (slot >= 0 &&
                oa_satellite_settings_resolve(slot, &c->sat_flags,
                                              &row) == 0) {
                const char *ready = c->api->config_get(
                    c->api->priv, "satellite.ready", "1");
                act = oa_satellite_settings_action(
                    row.id, ready && strcmp(ready, "0") ? 1 : 0);
            }
            if (act == OA_SAT_ACT_NAVMSG_3F)
                sx_enter(c); /* SatcoDxDialog */
            else if (act == OA_SAT_ACT_NAVMSG_3E)
                sc_enter(c); /* DualSatelliteCableSelectionDialog */
            else if (act == OA_SAT_ACT_ANTENNA_INLINE)
                ant_enter(c); /* InstallationAntennaTypeDialog */
            else if (act == OA_SAT_ACT_NAVMSG_3B)
                sl_enter(c); /* SatelliteListDialog */
            else
            c->api->log(c->api->priv, OA_LOG_INFO,
                        "satellite row %d -> %s (target not implemented)",
                        c->sel, names[act]);
        } else if (id == 10 || id == 48) {
            c->screen = SCREEN_SETTINGS_LIST;   /* back to Installation tab */
            c->settings_tab = 3;
            c->sel = -1;
            if (c->d) paint(c);
        }
        return;
    }
    if (c->screen == SCREEN_PIN_CHANGE) {
        int goto_base = atoi(c->api->config_get(
            c->api->priv, "ui.goto_digit_base", "0"));
        char *buf = c->sel == 0 ? c->pin_new : c->pin_conf;
        if (goto_base > 0 && id >= goto_base && id <= goto_base + 9) {
            size_t len = strlen(buf);
            if (len < 4) {
                buf[len] = (char)('0' + (id - goto_base));
                buf[len + 1] = '\0';
            }
            pin_render_values(c);
            if (c->d) paint(c);
        } else if (id == 19 || id == 20) {        /* Down / Up */
            c->sel = id == 19 ? 1 : 0;
            if (c->d) paint(c);
        } else if (id == 53 || id == 0x8a) {
            if (c->sel == 0) {
                c->sel = 1;
                if (c->d) paint(c);
            } else if (oa_pin_match(c->pin_new, c->pin_conf) &&
                       strlen(c->pin_new) == 4) {
                const oa_settings_iface *s = NULL;
                if (c->api->lookup)
                    s = c->api->lookup(c->api->priv, OA_SVC_SETTINGS, 1);
                if (s && s->set_int)
                    (void)s->set_int("m_parental_pin",
                                     atoi(c->pin_new));
                if (s)
                    c->api->release(c->api->priv, OA_SVC_SETTINGS);
                c->api->log(c->api->priv, OA_LOG_INFO,
                            "PIN changed (persisted m_parental_pin)");
                c->screen = SCREEN_SETTINGS_LIST;
                c->settings_tab = 3;
                c->sel = -1;
                if (c->d) paint(c);
            } else {
                c->pin_conf[0] = '\0';
                pin_render_values(c);
                c->api->log(c->api->priv, OA_LOG_WARN,
                            "PIN confirmation mismatch (cleared)");
                if (c->d) paint(c);
            }
        } else if (id == 21) {                    /* Left: backspace */
            size_t len = strlen(buf);
            if (len > 0)
                buf[len - 1] = '\0';
            pin_render_values(c);
            if (c->d) paint(c);
        } else if (id == 10 || id == 48) {
            c->screen = SCREEN_SETTINGS_LIST;   /* back to Installation tab */
            c->settings_tab = 3;
            c->sel = -1;
            if (c->d) paint(c);
        }
        return;
    }
    if (c->screen == SCREEN_FRANSAT) {
        if (id == 19 || id == 20) {        /* Down / Up */
            int dir = id == 19 ? 1 : -1;
            c->sel += dir;
            if (c->sel < 0)
                c->sel = 0;
            if (c->sel >= OA_FRANSAT_SLOTS)
                c->sel = OA_FRANSAT_SLOTS - 1;
            if (c->d) paint(c);
        } else if (id == 53 || id == 0x8a) {
            static const char *const names[] = {
                "none", "parental-control", "system-information",
                "channel-list", "conditional-access", "upgrade-options",
            };
            oa_fransat_row row;
            int act = OA_FRANSAT_ACT_NONE;
            if (c->sel >= 0 &&
                oa_fransat_resolve(c->sel, &row) == 0)
                act = oa_fransat_action(row.id);
            c->api->log(c->api->priv, OA_LOG_INFO,
                        "fransat row %d -> %s (target not implemented)",
                        c->sel, names[act]);
        } else if (id == 10 || id == 48) {
            c->screen = SCREEN_SETTINGS_LIST;   /* back to Installation tab */
            c->settings_tab = 3;
            c->sel = -1;
            if (c->d) paint(c);
        }
        return;
    }
    if (c->screen == SCREEN_TKGS) {
        if (id == 19 || id == 20) {        /* Down / Up */
            int dir = id == 19 ? 1 : -1;
            c->sel += dir;
            if (c->sel < 0)
                c->sel = 0;
            if (c->sel >= OA_TKGS_SLOTS)
                c->sel = OA_TKGS_SLOTS - 1;
            if (c->d) paint(c);
        } else if ((id == 21 || id == 22) && c->sel == 1) {
            const oa_settings_iface *s = NULL;
            c->tkgs_mode = (c->tkgs_mode + (id == 22 ? 1 : 2)) % 3;
            if (c->api->lookup)
                s = c->api->lookup(c->api->priv, OA_SVC_SETTINGS, 1);
            if (s && s->set_int)
                (void)s->set_int("m_tkgs_operating_mode", c->tkgs_mode);
            if (s)
                c->api->release(c->api->priv, OA_SVC_SETTINGS);
            tkgs_render_values(c);
            c->api->log(c->api->priv, OA_LOG_INFO,
                        "tkgs operating mode = %d", c->tkgs_mode);
            if (c->d) paint(c);
        } else if (id == 53 || id == 0x8a) {
            int act = oa_tkgs_select_action(c->sel, 0);
            if (act == OA_TKGS_ACT_RESET_VERSION) {
                snprintf(c->tkgs_version, sizeof c->tkgs_version, "0");
                tkgs_render_values(c);
                c->api->log(c->api->priv, OA_LOG_INFO,
                            "tkgs list version reset (controller deferred)");
                if (c->d) paint(c);
            } else
                c->api->log(c->api->priv, OA_LOG_INFO,
                            "tkgs row %d select act %d (navmsg deferred)",
                            c->sel, act);
        } else if (id == 10 || id == 48) {
            c->screen = SCREEN_SETTINGS_LIST;   /* back to Installation tab */
            c->settings_tab = 3;
            c->sel = -1;
            if (c->d) paint(c);
        }
        return;
    }
    if (c->screen == SCREEN_FIRST_INSTALL) {
        if (id == 19 || id == 20) {        /* Down / Up: prompt lines */
            int dir = id == 19 ? 1 : -1;
            c->sel += dir;
            if (c->sel < 0)
                c->sel = 0;
            if (c->sel > 1)
                c->sel = 1;
            if (c->d) paint(c);
        } else if (id == 53 || id == 0x8a) {
            /* Vendor OK (0x28) reinitialises the system — destructive,
             * deliberately not executed here. */
            c->api->log(c->api->priv, OA_LOG_WARN,
                        "first time installation confirmed (reinitialiseSystem NOT executed)");
        } else if (id == 10 || id == 48) {
            c->screen = SCREEN_SETTINGS_LIST;   /* back to Installation tab */
            c->settings_tab = 3;
            c->sel = -1;
            if (c->d) paint(c);
        }
        return;
    }
    if (c->screen == SCREEN_NETWORK_SEARCH) {
        if (id == 19 || id == 20) {        /* Down / Up */
            int dir = id == 19 ? 1 : -1;
            if (c->ns_count > 0) {
                if (c->sel < 0)
                    c->sel = dir > 0 ? 0 : (int)c->ns_count - 1;
                else {
                    c->sel += dir;
                    if (c->sel < 0)
                        c->sel = 0;
                    if ((unsigned)c->sel >= c->ns_count)
                        c->sel = (int)c->ns_count - 1;
                }
            }
            if (c->d) paint(c);
        } else if (id == 53 || id == 0x8a) {
            int item_id = c->sel >= 0 ? c->ns_ids[c->sel] : -1;
            int search_type = -1;
            int act = oa_network_search_action(item_id, 1, &search_type);
            if (act == OA_NS_ACT_AUTO_SEARCH)
                c->api->log(c->api->priv, OA_LOG_INFO,
                            "network search id 0x%x -> SearchType %d (tuning not implemented)",
                            item_id, search_type);
            else if (act == OA_NS_ACT_SAT_MANUAL) {
                c->api->log(c->api->priv, OA_LOG_INFO,
                            "network search satellite -> manual search (false,true)");
                ms_enter(c, 0);
            } else
                c->api->log(c->api->priv, OA_LOG_INFO,
                            "network search id 0x%x (no action)", item_id);
        } else if (id == 10 || id == 48) {
            ns_free_names(c);
            c->screen = SCREEN_SETTINGS_LIST;   /* back to Installation tab */
            c->settings_tab = 3;
            c->sel = -1;
            if (c->d) paint(c);
        }
        return;
    }
    if (c->screen == SCREEN_AUTO_SEARCH) {
        if (id == 19 || id == 20) {        /* Down / Up */
            int dir = id == 19 ? 1 : -1;
            if (c->as_count > 0) {
                if (c->sel < 0)
                    c->sel = dir > 0 ? 0 : (int)c->as_count - 1;
                else {
                    c->sel += dir;
                    if (c->sel < 0)
                        c->sel = 0;
                    if ((unsigned)c->sel >= c->as_count)
                        c->sel = (int)c->as_count - 1;
                }
            }
            if (c->d) paint(c);
        } else if (id == 53 || id == 0x8a) {
            int item_id = c->sel >= 0 ? c->as_ids[c->sel] : -1;
            c->api->log(c->api->priv, OA_LOG_INFO,
                        "auto search id 0x%x -> SearchType %d (tuning not implemented)",
                        item_id,
                        oa_auto_search_type_for_id(item_id, 0, 0, 0));
        } else if (id == 10 || id == 48) {
            as_free_names(c);
            c->screen = SCREEN_SETTINGS_LIST;   /* back to Installation tab */
            c->settings_tab = 3;
            c->sel = -1;
            if (c->d) paint(c);
        }
        return;
    }
    if (c->screen == SCREEN_INSTALLATION_SETTINGS) {
        int count = oa_installation_settings_visible_count(&c->is_flags);
        if (id == 19 || id == 20) {        /* Down / Up */
            int dir = id == 19 ? 1 : -1;
            if (count > 0) {
                if (c->sel < 0)
                    c->sel = dir > 0 ? 0 : count - 1;
                else {
                    c->sel += dir;
                    if (c->sel < 0)
                        c->sel = 0;
                    if (c->sel >= count)
                        c->sel = count - 1;
                }
            }
            if (c->d) paint(c);
        } else if (id == 21 || id == 22) { /* Left/Right: toggle */
            is_toggle(c);
        } else if (id == 53 || id == 0x8a) {
            c->api->log(c->api->priv, OA_LOG_INFO,
                        "installation setting row %d selected", c->sel);
        } else if (id == 10 || id == 48) {
            c->screen = SCREEN_SETTINGS_LIST;   /* back to Installation tab */
            c->settings_tab = 3;
            c->sel = -1;
            if (c->d) paint(c);
        }
        return;
    }
    if (c->screen == SCREEN_MANUAL_SEARCH) {
        if (id == 19 || id == 20) {        /* Down / Up */
            int dir = id == 19 ? 1 : -1;
            if (c->ms_count > 0) {
                if (c->sel < 0)
                    c->sel = dir > 0 ? 0 : (int)c->ms_count - 1;
                else {
                    c->sel += dir;
                    if (c->sel < 0)
                        c->sel = 0;
                    if ((unsigned)c->sel >= c->ms_count)
                        c->sel = (int)c->ms_count - 1;
                }
            }
            if (c->d) paint(c);
        } else if (c->sel >= (int)c->ms_boxa_count) {
            /* Tuning widget rows: freq (boxa), fine (boxa+1), sym (boxa+2). */
            unsigned wrow = (unsigned)c->sel - c->ms_boxa_count;
            int goto_base = atoi(c->api->config_get(
                c->api->priv, "ui.goto_digit_base", "0"));
            if (goto_base > 0 && id >= goto_base && id <= goto_base + 9 &&
                wrow != 1) {
                char *buf = wrow == 0 ? c->ms_freq : c->ms_sym;
                size_t len = strlen(buf);
                if (len < 11) {
                    buf[len] = (char)('0' + (id - goto_base));
                    buf[len + 1] = '\0';
                }
                ms_build_rows(c, c->ms_mode);
                if (c->d) paint(c);
            } else if ((id == 21 || id == 22) && wrow == 1) {
                c->ms_fine = oa_manual_finetune_clamp(
                    c->ms_fine + (id == 22 ? 1 : -1));
                ms_build_rows(c, c->ms_mode);
                if (c->d) paint(c);
            } else if (id == 53 || id == 0x8a) {
                if (wrow == 0) {
                    int f = oa_manual_string_to_frequency(c->ms_freq);
                    /* Range fields are tuner-config values in the
                     * vendor; defaults approximate UHF/VHF bands. */
                    int outcome = oa_manual_freq_outcome(
                        (uint32_t)atoi(c->api->config_get(
                            c->api->priv, "manual.type", "17")),
                        f,
                        atoi(c->api->config_get(c->api->priv,
                                                "manual.fullband", "1")),
                        atoi(c->api->config_get(c->api->priv,
                                                "manual.flag35", "1")),
                        atoi(c->api->config_get(c->api->priv, "manual.lo1",
                                                "174000")),
                        atoi(c->api->config_get(c->api->priv, "manual.hi1",
                                                "230000")),
                        atoi(c->api->config_get(c->api->priv, "manual.lo2",
                                                "470000")),
                        atoi(c->api->config_get(c->api->priv, "manual.hi2",
                                                "862000")),
                        atoi(c->api->config_get(c->api->priv, "manual.lo3",
                                                "40000")),
                        atoi(c->api->config_get(c->api->priv, "manual.hi3",
                                                "900000")),
                        atoi(c->api->config_get(c->api->priv,
                                                "manual.analog_min",
                                                "45000")),
                        atoi(c->api->config_get(c->api->priv,
                                                "manual.analog_max",
                                                "900000")));
                    if (outcome == OA_MANUAL_TUNE_OK)
                        c->api->log(c->api->priv, OA_LOG_INFO,
                                    "manual tune freq %d kHz (sendTuneCommand deferred)",
                                    f);
                    else if (outcome == OA_MANUAL_TUNE_RANGE_WARNING)
                        c->api->log(c->api->priv, OA_LOG_WARN,
                                    "manual tune range warning (freq %d out of range)",
                                    f);
                    else
                        c->api->log(c->api->priv, OA_LOG_INFO,
                                    "manual tune fallthrough (freq unchanged %d)",
                                    f);
                } else
                    c->api->log(c->api->priv, OA_LOG_INFO,
                                "manual search widget %u selected", wrow);
            }
        } else if (id == 53 || id == 0x8a || id == 21 || id == 22) {
            c->api->log(c->api->priv, OA_LOG_INFO,
                        "manual search type id %d (tuning not implemented)",
                        c->sel >= 0 ? c->ms_ids[c->sel] : -1);
        } else if (id == 10 || id == 48) {
            ms_free_names(c);
            c->screen = SCREEN_SETTINGS_LIST;   /* back to Installation tab */
            c->settings_tab = 3;
            c->sel = -1;
            if (c->d) paint(c);
        }
        return;
    }
    if (c->screen == SCREEN_SIGNAL_INFO) {
        if (id == 19 || id == 20) {        /* Down / Up */
            int dir = id == 19 ? 1 : -1;
            if (c->sig_count > 0) {
                if (c->sel < 0)
                    c->sel = dir > 0 ? 0 : (int)c->sig_count - 1;
                else {
                    c->sel += dir;
                    if (c->sel < 0)
                        c->sel = 0;
                    if ((unsigned)c->sel >= c->sig_count)
                        c->sel = (int)c->sig_count - 1;
                }
            }
            if (c->d) paint(c);
        } else if (id == 53 || id == 0x8a) {
            /* Vendor: setSelectedItemId + SignalInfoWindow timer;
             * live tuner stats deferred (no TS provider). */
            c->api->log(c->api->priv, OA_LOG_INFO,
                        "signal info row %d selected (live stats not implemented)",
                        c->sel);
        } else if (id == 10 || id == 48) {
            sig_free_names(c);
            c->screen = SCREEN_SETTINGS_LIST;   /* back to Installation tab */
            c->settings_tab = 3;
            c->sel = -1;
            if (c->d) paint(c);
        }
        return;
    }
    if (c->screen == SCREEN_BLUETOOTH_SELECT) {
        int count = bt_paired_count(c);
        int maxsel = bt_enabled_now(c) ? count : 0;
        if (id == 19 || id == 20) {        /* Down / Up */
            int dir = id == 19 ? 1 : -1;
            if (c->sel < 0)
                c->sel = dir > 0 ? 0 : maxsel;
            else {
                c->sel += dir;
                if (c->sel < 0)
                    c->sel = 0;
                if (c->sel > maxsel)
                    c->sel = maxsel;
            }
            if (c->d) paint(c);
        } else if ((id == 21 || id == 22) && c->sel == 0) {
            bt_toggle(c);
        } else if (id == 53 || id == 0x8a) {
            if (c->sel == 0)
                bt_toggle(c);
            else
                c->api->log(c->api->priv, OA_LOG_INFO,
                            "bluetooth device %d selected (options not implemented)",
                            c->sel - 1);
        } else if (id == 10 || id == 48) {
            bt_free_names(c);
            c->screen = SCREEN_SETTINGS_LIST;   /* back to the parent tab */
            c->sel = -1;
            if (c->d) paint(c);
        }
        return;
    }
    if (c->screen == SCREEN_ADVANCED_SOUND) {
        int count = oa_adv_visible_count(&c->adv_flags);
        if (id == 19 || id == 20) {        /* Down / Up: row selection */
            int dir = id == 19 ? 1 : -1;
            if (count > 0) {
                if (c->sel < 0)
                    c->sel = dir > 0 ? 0 : count - 1;
                else {
                    c->sel += dir;
                    if (c->sel < 0)
                        c->sel = 0;
                    if (c->sel >= count)
                        c->sel = count - 1;
                }
            }
            if (c->d) paint(c);
        } else if (id == 21 || id == 22) { /* Left / Right: value edit */
            int dir = id == 22 ? 1 : -1;
            if (c->sel >= 0 && c->sel < count) {
                int slot = oa_adv_visible_slot(&c->adv_flags,
                                               (unsigned)c->sel);
                oa_adv_row row;
                if (slot >= 0 &&
                    oa_adv_resolve(slot, &c->adv_flags, &row) == 0) {
                    if (row.type == OA_ADV_TYPE_SELECTION &&
                        row.value_count) {
                        unsigned idx = 0;
                        for (unsigned i = 0; i < row.value_count; i++)
                            if (row.values[i].value == c->adv_value[slot])
                                idx = i;
                        idx = (unsigned)((int)idx + dir +
                                         (int)row.value_count) %
                              row.value_count;
                        c->adv_value[slot] = row.values[idx].value;
                        if (slot == 6 && c->api->lookup) {
                            /* The lineout row applies through the
                             * audio_source setter (HAL path), not just
                             * the persisted column. */
                            const oa_audio_source_iface *as =
                                c->api->lookup(c->api->priv,
                                               OA_SVC_AUDIO_SOURCE, 2);
                            if (as && as->set_lineout_headphone)
                                (void)as->set_lineout_headphone(
                                    c->adv_value[slot] == 1);
                            if (as)
                                c->api->release(c->api->priv,
                                                OA_SVC_AUDIO_SOURCE);
                        } else {
                            adv_persist(c, slot);
                        }
                        if (c->text_on)
                            (void)adv_render_value(c, slot);
                        c->api->log(c->api->priv, OA_LOG_INFO,
                                    "advanced row %d (id %d) value %d",
                                    c->sel, row.id, c->adv_value[slot]);
                        if (c->d) paint(c);
                    } else if (row.type == OA_ADV_TYPE_SLIDER ||
                               row.type == OA_ADV_TYPE_INDICATOR) {
                        c->adv_value[slot] += dir;
                        if (c->adv_value[slot] < row.slider_min)
                            c->adv_value[slot] = row.slider_min;
                        if (c->adv_value[slot] > row.slider_max)
                            c->adv_value[slot] = row.slider_max;
                        adv_persist(c, slot);
                        if (c->text_on)
                            adv_render_digits(c, slot);
                        c->api->log(c->api->priv, OA_LOG_INFO,
                                    "advanced row %d value %d",
                                    c->sel, c->adv_value[slot]);
                        if (c->d) paint(c);
                    }
                }
            }
        } else if (id == 53 || id == 0x8a) {
            int slot = c->sel >= 0
                ? oa_adv_visible_slot(&c->adv_flags, (unsigned)c->sel)
                : -1;
            if (slot == 0) {
                /* EQUALIZER opens the equalizer dialog. */
                c->screen = SCREEN_EQUALIZER;
                c->sel = -1;
                c->api->log(c->api->priv, OA_LOG_INFO,
                            "equalizer settings (EqualizerSettingsDialog)");
                if (c->d) paint(c);
            } else if (slot == 9) {
                /* RESET (resetSoundSettings): modeled currents reset. */
                sound_reset_defaults(c);
                if (c->d) paint(c);
            } else {
                c->api->log(c->api->priv, OA_LOG_INFO,
                            "advanced row %d selected (sub-dialog not implemented)",
                            c->sel);
            }
        } else if (id == 10 || id == 48) {
            c->screen = SCREEN_SETTINGS_LIST;   /* back to Geluid tab */
            c->sel = -1;
            if (c->d) paint(c);
        }
        return;
    }
    if (c->screen == SCREEN_SETTINGS_LIST) {
        if (c->geluid_prompt_slot >= 0) {
            /* AI-sound confirmation modal (AutoMessagePrompt): Select
             * confirms (vendor result 0x28, latch cleared via
             * vt+0x218(0)); any other key cancels the edit. */
            int slot = c->geluid_prompt_slot;
            int dir = c->geluid_prompt_dir;
            c->geluid_prompt_slot = -1;
            if (id == 53 || id == 0x8a) {
                c->geluid_ai_latch = 0;
                geluid_cycle_value(c, slot, dir);
                c->api->log(c->api->priv, OA_LOG_INFO,
                            "geluid AI-sound confirmation accepted (slot %d)",
                            slot);
            } else {
                c->api->log(c->api->priv, OA_LOG_INFO,
                            "geluid AI-sound confirmation cancelled (slot %d)",
                            slot);
            }
            if (c->d) paint(c);
            return;
        }
        if (id == 19 || id == 20) {        /* Down / Up: row selection */
            if (c->settings_tab == 1 || c->settings_tab == 2 ||
                c->settings_tab == 3 || c->settings_tab == 4) {
                int count;
                if (c->settings_tab == 2) {
                    network_build_flags(c, &c->net_flags);
                    count = oa_network_visible_count(&c->net_flags);
                } else if (c->settings_tab == 4)
                    count = oa_system_menu_visible_count(&c->sys_flags);
                else if (c->settings_tab == 3)
                    count = oa_installation_menu_visible_count(&c->inst_flags);
                else
                    count = oa_geluid_visible_count(&c->geluid_flags);
                if (id == 20 && c->sel == 0)
                    c->sel = -2; /* up to the tab bar */
                else if (!(c->sel == -2 && id == 20))
                    c->sel = geluid_row_next(c->sel, id == 19 ? 1 : -1,
                                             count);
            }
            else
                c->sel = settings_row_next(c->sel, id == 19 ? 1 : -1);
            if (c->d) paint(c);
        } else if (id == 21 || id == 22) { /* Left / Right */
            /* Focused Geluid row: cycle its value (vendor base-dialog
             * cycling; the ids 1/7 confirmation-modal flow is not
             * ported). Tab-bar focus (sel < 0): switch Beeld/Geluid
             * (remaining vendor tabs clamp). Beeld rows: lab-only
             * (ui.edit=1) placeholder slider adjust as before. */
            if (c->settings_tab == 1 && c->sel >= 0) {
                int dir = id == 22 ? 1 : -1;
                int slot = oa_geluid_visible_slot(&c->geluid_flags,
                                                  (unsigned)c->sel);
                oa_geluid_row row;
                if (slot >= 0 &&
                    oa_geluid_resolve(slot, &c->geluid_flags, &row) == 0) {
                    if (row.type == OA_GELUID_TYPE_SELECTION &&
                        row.value_count) {
                        /* AI-sound latch prompt gate (onRightLeftPress
                         * @0xe1b5e0): id1 prompts only on Left from
                         * mode 1 / Right from mode 4; id7 (AVL) always
                         * prompts while the latch is set. */
                        int prompt = 0;
                        if (c->geluid_ai_latch) {
                            if (slot == 1)
                                prompt =
                                    (dir < 0 && c->geluid_value[1] == 1) ||
                                    (dir > 0 && c->geluid_value[1] == 4);
                            else if (slot == 7)
                                prompt = 1;
                        }
                        if (prompt) {
                            c->geluid_prompt_slot = slot;
                            c->geluid_prompt_dir = dir;
                            c->api->log(c->api->priv, OA_LOG_INFO,
                                        "geluid AI-sound confirmation requested (slot %d)",
                                        slot);
                            if (c->d) paint(c);
                        } else {
                            geluid_cycle_value(c, slot, dir);
                            if (c->d) paint(c);
                        }
                    } else if (row.type == OA_GELUID_TYPE_SLIDER) {
                        char digits[8];
                        c->geluid_delay += dir;
                        if (c->geluid_delay < 0)
                            c->geluid_delay = 0;
                        if (c->geluid_delay > 250)
                            c->geluid_delay = 250;
                        if (c->text_on) {
                            snprintf(digits, sizeof digits, "%d",
                                     c->geluid_delay);
                            for (size_t i = 0;
                                 i < SETTINGS_TEXT_COUNT; i++) {
                                const struct settings_text_entry *e =
                                    &SETTINGS_TEXT[i];
                                if (e->tab == 1 &&
                                    e->kind == TEXT_VALUE &&
                                    e->font == FONT_LARGE)
                                    (void)render_text_blob(c, i, digits);
                            }
                        }
                        c->api->log(c->api->priv, OA_LOG_INFO,
                                    "geluid audio delay %d (range assumed 0..250)",
                                    c->geluid_delay);
                        if (c->d) paint(c);
                    }
                }
            } else if (c->settings_tab == 0 &&
                atoi(c->api->config_get(c->api->priv, "ui.edit", "0")) == 1 &&
                c->sel >= 1 && c->sel <= 4) {
                int v = c->edit_val[c->sel - 1] + (id == 22 ? 1 : -1);
                if (v < 0) v = 0;
                if (v > 100) v = 100;
                c->edit_val[c->sel - 1] = v;
                if (c->text_on) {
                    char text[16];
                    snprintf(text, sizeof text, "%d", v);
                    size_t idx = 9u + (unsigned)c->sel;
                    if (idx < SETTINGS_TEXT_COUNT &&
                        SETTINGS_TEXT[idx].kind == TEXT_VALUE &&
                        render_text_blob(c, idx, text) != 0)
                        settings_text_free(c);
                }
                c->api->log(c->api->priv, OA_LOG_INFO,
                            "settings row %d value %d (lab placeholder range)", c->sel, v);
                if (c->d) paint(c);
            } else if (id == 22 && c->settings_tab == 0 && c->sel < 0) {
                c->settings_tab = 1;
                c->sel = -2; /* tab-bar focus */
                c->api->log(c->api->priv, OA_LOG_INFO,
                            "settings tab Geluid (SoundSettingsDialog)");
                if (c->d) paint(c);
            } else if (c->settings_tab == 2 && c->sel >= 0 &&
                       (id == 21 || id == 22)) {
                /* Netwerk value rows edit through the network provider;
                 * buttons (scan/WPS/speed/other flows) are deferred. */
                int dir = id == 22 ? 1 : -1;
                int slot;
                oa_network_row row;
                network_build_flags(c, &c->net_flags);
                slot = oa_network_visible_slot(&c->net_flags,
                                               (unsigned)c->sel);
                if (slot >= 0 &&
                    oa_network_resolve(slot, &c->net_flags, &row) == 0 &&
                    row.type == OA_NETWORK_TYPE_SELECTION &&
                    row.value_count) {
                    const oa_network_iface *net = NULL;
                    unsigned idx = 0, n = row.value_count;
                    int cur = slot == 0 ? c->net_flags.state
                                        : c->net_flags.wake_on;
                    for (unsigned i = 0; i < n; i++)
                        if (row.values[i].value == cur)
                            idx = i;
                    idx = (unsigned)((int)idx + dir + (int)n) % n;
                    if (c->api->lookup)
                        net = c->api->lookup(c->api->priv, OA_SVC_NETWORK, 1);
                    if (net && slot == 0 && net->set_state)
                        (void)net->set_state(row.values[idx].value);
                    else if (net && slot == 7 && net->set_wake_on)
                        (void)net->set_wake_on(row.values[idx].value);
                    if (net)
                        c->api->release(c->api->priv, OA_SVC_NETWORK);
                    if (slot == 0 && c->text_on) {
                        const char *dut =
                            geluid_dut_value(row.values[idx].label);
                        int advance = 0;
                        for (size_t i = 0; i < SETTINGS_TEXT_COUNT; i++) {
                            const struct settings_text_entry *e =
                                &SETTINGS_TEXT[i];
                            if (e->tab == 7 && e->kind == TEXT_VALUE &&
                                e->row == 0) {
                                if (oa_font_text_measure(&c->font, dut, 0,
                                                         &advance) != 0)
                                    (void)render_text_blob_at(c, i, dut, e->x);
                                else
                                    (void)render_text_blob_at(
                                        c, i, dut, 577 - advance / 2);
                            }
                        }
                    }
                    c->api->log(c->api->priv, OA_LOG_INFO,
                                "network row %d (id %d) value %d",
                                c->sel, row.id, row.values[idx].value);
                    if (c->d) paint(c);
                }
            } else if (id == 22 && c->settings_tab == 1 && c->sel < 0) {
                c->settings_tab = 2;
                c->sel = -2;
                c->api->log(c->api->priv, OA_LOG_INFO,
                            "settings tab Netwerk (IPMultipleDeviceSettingsDialog)");
                if (c->d) paint(c);
            } else if (id == 22 && c->settings_tab == 2 && c->sel < 0) {
                c->settings_tab = 3;
                c->sel = -2;
                c->api->log(c->api->priv, OA_LOG_INFO,
                            "settings tab Installation (InstallationSettingsListDialog)");
                if (c->d) paint(c);
            } else if (id == 22 && c->settings_tab == 3 && c->sel < 0) {
                c->settings_tab = 4;
                c->sel = -2;
                c->api->log(c->api->priv, OA_LOG_INFO,
                            "settings tab System (SettingsListMenuDialog)");
                if (c->d) paint(c);
            } else if (id == 21 && c->settings_tab == 4 && c->sel < 0) {
                c->settings_tab = 3;
                c->sel = -2;
                c->api->log(c->api->priv, OA_LOG_INFO,
                            "settings tab Installation (InstallationSettingsListDialog)");
                if (c->d) paint(c);
            } else if (id == 21 && c->settings_tab == 3 && c->sel < 0) {
                c->settings_tab = 2;
                c->sel = -2;
                c->api->log(c->api->priv, OA_LOG_INFO,
                            "settings tab Netwerk (IPMultipleDeviceSettingsDialog)");
                if (c->d) paint(c);
            } else if (id == 21 && c->settings_tab == 2 && c->sel < 0) {
                c->settings_tab = 1;
                c->sel = -2;
                c->api->log(c->api->priv, OA_LOG_INFO,
                            "settings tab Geluid (SoundSettingsDialog)");
                if (c->d) paint(c);
            } else if (id == 21 && c->settings_tab == 1 && c->sel < 0) {
                c->settings_tab = 0;
                c->sel = -1;
                c->api->log(c->api->priv, OA_LOG_INFO,
                            "settings tab Beeld (PictureSettingsDialog)");
                if (c->d) paint(c);
            }
        } else if (id == 53 || id == 0x8a) {
            if (c->settings_tab == 1 && c->sel >= 0 &&
                oa_geluid_visible_slot(&c->geluid_flags,
                                       (unsigned)c->sel) == 5) {
                bt_enter(c, 0); /* BT_AUDIO_LINK row: audio select */
            } else if (c->settings_tab == 4 && c->sel >= 0 &&
                       oa_system_menu_visible_slot(&c->sys_flags,
                                                   (unsigned)c->sel) == 9) {
                bt_enter(c, 1); /* DEVICE_SETTINGS: remote select */
            } else if (c->settings_tab == 1 && c->sel >= 0 &&
                oa_geluid_visible_slot(&c->geluid_flags,
                                       (unsigned)c->sel) == 13) {
                /* ADVANCE_SETTINGS opens AdvancedSoundSettingsDialog. */
                c->screen = SCREEN_ADVANCED_SOUND;
                c->sel = -1;
                c->api->log(c->api->priv, OA_LOG_INFO,
                            "advanced sound settings (AdvancedSoundSettingsDialog)");
                if (c->d) paint(c);
            } else if (c->settings_tab == 3 && c->sel >= 0) {
                /* Installation Select routing (DialogNavigator::
                 * handleInstallationMenuResult @0xd124f4). Targets are
                 * tuner/dialog flows not yet implemented on this tree;
                 * the resolved vendor action is logged. NETWORK_LIST
                 * (navmsg 0x24) target dialog not yet recovered. */
                int slot = oa_installation_menu_visible_slot(
                    &c->inst_flags, (unsigned)c->sel);
                oa_installation_menu_row row;
                oa_installation_action act;
                const char *usb = c->api->config_get(
                    c->api->priv, "installation.usb_present", "0");
                if (slot >= 0 &&
                    oa_installation_menu_resolve(slot, &c->inst_flags,
                                                 &row) == 0 &&
                    oa_installation_menu_action(
                        row.id, c->inst_flags.f_slot6 ? 1 : 0, 0, 0,
                        usb && usb[0] == '1' ? 1 : 0, &act) == 0) {
                    static const char *const names[] = {
                        "none", "auto-search", "first-time-installation",
                        "network-search", "manual-search", "signal-info",
                        "installation-settings", "analogue-fine-tune",
                        "tkgs-settings", "fransat", "pin-change",
                        "clear-service-list", "polsat-transponder",
                        "network-list", "satellite-carrier", "satellite-links",
                        "satellite-settings", "satellite-extra",
                        "channel-list-usb", "recording-busy-prompt",
                    };
                    if (act.kind == OA_INST_ACT_USB_OP) {
                        usb_enter(c, row.id == 0x8f);
                    } else if (act.kind == OA_INST_ACT_CLEAR_SERVICES) {
                        cs_enter(c); /* ClearServiceList prompts */
                    } else if (act.kind == OA_INST_ACT_POLSAT) {
                        tp_enter(c); /* TransponderListEditDialog */
                    } else if (act.kind == OA_INST_ACT_SAT_SETTINGS) {
                        sat_enter(c); /* SatelliteSettingsDialog */
                    } else if (act.kind == OA_INST_ACT_PIN_CHANGE) {
                        const char *set = c->api->config_get(
                            c->api->priv, "pin.set", "1");
                        if (set && !strcmp(set, "0"))
                            c->api->log(c->api->priv, OA_LOG_INFO,
                                        "pin change refused (no PIN set; vendor no-op)");
                        else
                            pw_enter(c, 1); /* PasswordDialog -> pin change */
                    } else if (act.kind == OA_INST_ACT_FRANSAT) {
                        fr_enter(c); /* FransatMenuDialog */
                    } else if (act.kind == OA_INST_ACT_TKGS) {
                        tkgs_enter(c); /* TkgsSettingsMenuDialog */
                    } else if (act.kind == OA_INST_ACT_FIRST_TIME) {
                        if (pw_stored_pin(c) >= 0)
                            pw_enter(c, 0); /* PasswordDialog gate */
                        else
                            fti_enter(c); /* no PIN set: vendor skips dialog */
                    } else if (act.kind == OA_INST_ACT_NETWORK_SEARCH) {
                        ns_enter(c); /* NetworkInstallationMenuDialog */
                    } else if (act.kind == OA_INST_ACT_AUTO_SEARCH) {
                        as_enter(c); /* AutoInstallationMenuDialog */
                    } else if (act.kind == OA_INST_ACT_NETWORK_SEARCH) {
                        ns_enter(c); /* NetworkInstallationMenuDialog */
                    } else if (act.kind == OA_INST_ACT_INSTALL_SETTINGS) {
                        is_enter(c); /* InstallationSettingsMenuDialog */
                    } else if (act.kind == OA_INST_ACT_SIGNAL_INFO) {
                        sig_enter(c); /* SignalInformationSelectionDialog */
                    } else if (act.kind == OA_INST_ACT_MANUAL_SEARCH) {
                        ms_enter(c, 0); /* ManualInstallationDialog */
                    } else if (act.kind == OA_INST_ACT_FINE_TUNE) {
                        if (ms_has_analogue(c))
                            ms_enter(c, 1);
                        else
                            c->api->log(c->api->priv, OA_LOG_INFO,
                                        "fine tune refused (no analogue service; vendor prompt)");
                    } else
                    c->api->log(c->api->priv, OA_LOG_INFO,
                                "installation select id 0x%x -> %s (navmsg 0x%x log 0x%x; target not implemented)",
                                row.id,
                                (act.kind >= 0 &&
                                 act.kind < OA_INST_ACT_PROMPT_BUSY + 1)
                                    ? names[act.kind]
                                    : "?",
                                act.navmsg, act.log_code);
                } else {
                    c->api->log(c->api->priv, OA_LOG_INFO,
                                "installation row %d selected (unresolved)",
                                c->sel);
                }
            } else {
                /* Value editing is not decoded yet; keep the selection only. */
                c->api->log(c->api->priv, OA_LOG_INFO,
                            "settings row %d selected (editing not implemented)", c->sel);
            }
        } else if (id == 10 || id == 48) {
            c->screen = SCREEN_SETTINGS;   /* back to the quick picture tiles */
            if (c->d) paint(c);
        }
        return;
    }
    if (c->screen == SCREEN_SETTINGS) {
        if (id == 53 || id == 0x8a) {      /* Select: open the full picture list */
            c->screen = SCREEN_SETTINGS_LIST;
            if (c->d) paint(c);
        } else if (id == 10 || id == 48) {
            c->screen = SCREEN_PORTAL;
            if (c->d) paint(c);
        }
        return;
    }
    if (c->screen == SCREEN_SOURCES) {
        if (id == 20 && c->src > 0) {
            c->src--;
        } else if (id == 19 && c->src + 1 < MAX_SOURCES) {
            c->src++;
        } else if (id == 10 || id == 48) {
            c->screen = SCREEN_PORTAL;
        } else if (id == 53 || id == 0x8a) {
            int type = SRC_SOURCE_TYPE[c->src];
            if (type >= 0) {
                const oa_source_iface *src =
                    c->api->lookup(c->api->priv, OA_SVC_SOURCE, 1);
                if (!src) {
                    c->api->log(c->api->priv, OA_LOG_WARN,
                                "source: no VIN service; selection refused");
                    return;
                }
                int rc = src->select_type(type);
                c->api->release(c->api->priv, OA_SVC_SOURCE);
                if (rc == -2) {
                    c->api->log(c->api->priv, OA_LOG_INFO,
                                "source: VIN switching disabled (source.enable)");
                    return;
                }
                if (rc) {
                    c->api->log(c->api->priv, OA_LOG_WARN,
                                "source: VIN select type %d failed (%d)",
                                type, rc);
                    return;
                }
                c->api->log(c->api->priv, OA_LOG_INFO,
                            "source: VIN select type %d", type);
            }
            /* The video path accepted the selection; commit the persisted
             * picture index and its card values as one UI transition. */
            int index = SRC_PICTURE_INDEX[c->src];
            int rc = c->settings ?
                c->settings->set_int("m_current_source", index) : -1;
            if (rc)
                c->api->log(c->api->priv, OA_LOG_WARN,
                            "source: m_current_source write failed (%d)", rc);
            picture_sync_index(c, index, NULL);
            emit_action(c, OA_ACTION_SELECT);
            if (c->d) paint(c);
            return;
        } else {
            return;
        }
        if (c->d) paint(c);
        return;
    }
    if (id == 20) { /* Up */
        if (c->band == BAND_CARDS) {
            c->band = BAND_RAIL;
            c->rail_hl_frame = 0;
            c->rail_hl_play = 1;
            c->rail_hl_next = now_ms() + OA_RAIL_HL_MS;
        } else if (c->rail > 0) {
            c->rail--;
            c->rail_hl_frame = 0;
            c->rail_hl_play = 1;
            c->rail_hl_next = now_ms() + OA_RAIL_HL_MS;
        }
    } else if (id == 19) { /* Down */
        if (c->band == BAND_RAIL && c->rail < 4) {
            c->rail++;
            c->rail_hl_frame = 0;
            c->rail_hl_play = 1;
            c->rail_hl_next = now_ms() + OA_RAIL_HL_MS;
        }
    } else if (id == 21) { /* Left */
        if (c->band == BAND_CARDS && c->card > 0)
            c->card--;
        else {
            c->band = BAND_RAIL;
            c->rail_hl_frame = 0;
            c->rail_hl_play = 1;
            c->rail_hl_next = now_ms() + OA_RAIL_HL_MS;
        }
    } else if (id == 22) { /* Right */
        if (c->band == BAND_RAIL && c->nc > 0) {
            c->band = BAND_CARDS;
        } else if (c->band == BAND_CARDS && c->card + 1 < c->nc) {
            c->card++;
        }
    } else if (id == 53 || id == 0x8a) { /* Select: profile RC, or NEC OK */
        emit_action(c, OA_ACTION_SELECT);
        /* Rail 1 is the vendor source-list icon; Select on it opens the
         * DialogSourceSelection panel. */
        if (c->band == BAND_RAIL && c->rail == 1) {
            c->screen = SCREEN_SOURCES;
            c->src = 0;
            if (c->d) paint(c);
            return;
        }
        /* Rail 3 is the monitor/Zenders sidebar icon in the stock portal
         * capture (shot-launcher.png); the p0/04 channel list is opened from
         * it. Rails: 0 three-circle, 1 source arrow, 2 home, 3 Zenders,
         * 4 wrench. */
        if (c->band == BAND_RAIL && c->rail == 3 &&
            atoi(c->api->config_get(c->api->priv, "ui.channels_stock", "0")) == 1) {
            c->screen = SCREEN_CHANNELS;
            if (c->d) paint(c);
            return;
        }
        /* Rail 4 is the vendor wrench; Select shows the captured picture-
         * settings state. Static state until the shortcut list is decoded. */
        if (c->band == BAND_RAIL && c->rail == 4) {
            c->screen = SCREEN_SETTINGS;
            if (c->d) paint(c);
            return;
        }
        /* Firmware MainLauncherMenuDialog::onSelectPress only calls focusLauncher(false), and
         * focusLauncher does index bookkeeping: the launcher has no full-screen transition.
         * The type-4 path is a lab-only option (ui.launch_anim=1) pending vendor dialogue parity. */
        c->fs_type = dialog_fs_type(c);
        if (c->fs_type > 0 && atoi(c->api->config_get(c->api->priv, "ui.launch_anim", "0")) == 1 &&
            c->anim && c->anim->enabled() &&
            c->anim->start(ANIM_DIALOG, OA_ANIM_DIALOG, NULL, NULL, 1000, NULL) == 0)
            return;
        c->screen = SCREEN_OPEN;
        if (c->d) paint(c);
        return;
    } else if (id == 10) { /* Exit */
        cancel_dialog(c);
        if (c->screen == SCREEN_OPEN) c->screen = SCREEN_PORTAL;
        emit_action(c, OA_ACTION_BACK);
        if (c->d) paint(c);
        return;
    } else if (id == 48) { /* Menu */
        cancel_dialog(c);
        if (c->screen == SCREEN_OPEN) c->screen = SCREEN_PORTAL;
        emit_action(c, OA_ACTION_HOME);
        if (c->d) paint(c);
        return;
    } else if (id == 56) { /* Aux: source, value from settings when that column reads */
        emit_action(c, OA_ACTION_SOURCE);
        return;
    } else {
        return;
    }
    if (c->d)
        paint(c);
}

/* Live LauncherItem home row: parent 0, non-deleted, type 2 with a thumbnail
 * name, ordered by m_order_index (the stock portal's card order). Falls back to
 * DEFAULT_CARDS when the launcher.db service or its rows are unavailable. */
struct live_card { int32_t order,id; char name[48]; char label[64]; };
static int live_card_cmp(const void *a,const void *b)
{
    const struct live_card *x=a,*y=b;
    if(x->order!=y->order)return x->order<y->order?-1:1;
    return x->id<y->id?-1:x->id>y->id?1:0;
}
static int load_live_cards(struct ctx *c)
{
    const oa_launcher_db_iface *db=c->api->lookup(c->api->priv,
        OA_SVC_LAUNCHER_DB,1);
    if(!db)return 0;
    struct oa_launcher_list *list=NULL;
    int parent=0;
    const char *override=c->api->config_get(c->api->priv,"ui.cards_parent","");
    if(override && *override) parent=atoi(override);
    else if(!strcmp(c->api->config_get(c->api->priv,"ui.screen",""),"apps")) parent=1;
    int rc=db->read_parent(parent,0,0,&list);
    if(rc){db->release(list);c->api->release(c->api->priv,OA_SVC_LAUNCHER_DB);return 0;}
    size_t count=db->count(list);
    struct live_card cards[64];
    unsigned n=0;
    for(size_t i=0;i<count;++i) {
        struct oa_launcher_row_view row;
        if(db->get(list,i,&row) || row.item_type!=2 || !row.thumb_file_name[0] ||
           strchr(row.thumb_file_name,'/') || strlen(row.thumb_file_name)>=sizeof cards[0].name)
            continue;
        struct live_card candidate={.order=row.order_index,.id=row.id};
        snprintf(candidate.name,sizeof candidate.name,"%s",row.thumb_file_name);
        snprintf(candidate.label,sizeof candidate.label,"%s",
            row.application_name ? row.application_name : "");
        unsigned at=0;
        while(at<n && live_card_cmp(&cards[at],&candidate)<=0)++at;
        if(at>=MAX_GRID)continue;
        if(n<MAX_GRID)++n;
        memmove(&cards[at+1],&cards[at],(n-at-1)*sizeof cards[0]);
        cards[at]=candidate;
    }
    db->release(list);
    c->api->release(c->api->priv,OA_SVC_LAUNCHER_DB);
    if(!n)return 0;
    c->grid_count=(int)n;
    for(unsigned i=0;i<n;++i) {
        snprintf(c->grid_cards[i],sizeof c->grid_cards[0],"%s",cards[i].name);
        snprintf(c->grid_labels[i],sizeof c->grid_labels[0],"%s",
            cards[i].label);
    }
    /* The stock full-screen Apps catalog starts with the special Markt tile,
     * then the 23 parent-1 LauncherItem rows. The Markt row is not a
     * LauncherItem, so insert it explicitly for the apps grid unless the
     * supplied database already carries one. */
    int has_markt = 0;
    for (unsigned i = 0; i < n; i++)
        if (!strcmp(cards[i].name, "markt")) has_markt = 1;
    if(parent==1 && !has_markt && n<MAX_GRID) {
        memmove(&c->grid_cards[1],&c->grid_cards[0],
            n*sizeof c->grid_cards[0]);
        memmove(&c->grid_labels[1],&c->grid_labels[0],
            n*sizeof c->grid_labels[0]);
        snprintf(c->grid_cards[0],sizeof c->grid_cards[0],"%s","markt");
        snprintf(c->grid_labels[0],sizeof c->grid_labels[0],"%s","Markt");
        c->grid_count=(int)n+1;
    } else if (has_markt) {
        for (unsigned i = 0; i < n; i++)
            if (!strcmp(cards[i].name, "markt"))
                snprintf(c->grid_labels[i],sizeof c->grid_labels[0],"%s",
                    "Markt");
    }
    if(n>MAX_CARDS)n=MAX_CARDS;
    c->nc=(int)n;
    for(unsigned i=0;i<n;++i)
        snprintf(c->cards[i],sizeof c->cards[0],"%s",cards[i].name);
    return 1;
}

static void parse_cards(struct ctx *c, const char *spec)
{
    c->nc = 0;
    while (*spec && c->nc < MAX_CARDS) {
        while (*spec == ' ' || *spec == ',')
            spec++;
        if (!*spec)
            break;
        int n = 0;
        while (*spec && *spec != ',' && n < (int)sizeof c->cards[0] - 1)
            c->cards[c->nc][n++] = *spec++;
        c->cards[c->nc][n] = '\0';
        c->nc++;
    }
}

static int skin_enter(void *ud)
{
    (void)ud;
    return 0;   /* m_start already painted the initial screen */
}
static void skin_paint(void *ud)
{
    struct ctx *c = ud;
    if (c && !c->suspended && c->d)
        paint(c);
}
static int skin_key(void *ud, int id)
{
    struct ctx *c = ud;
    int handled = 0;
    if (!c)
        return 1;
    if (c->lua && c->lua->call("key", "vendor", id, &handled) == 0 && handled)
        return 0;
    move_key(c, (uint8_t)id);
    return 0;
}
static const oa_ui_skin g_skin = { "vendor", skin_enter, NULL, skin_paint, skin_key,
                                   NULL };

static int m_start(void *v)
{
    struct ctx *c = v;
    long delay = atol(c->api->config_get(c->api->priv,
                                         "ui_vendor.cleanup_delay_ms", "0"));
    c->cleanup_delay_ms = delay > 0 ? (unsigned)delay : 0;
    sub_values_default(c);
    c->d = c->api->lookup(c->api->priv, OA_SVC_UI_ENGINE, 2);
    if (!c->d) {
        c->api->log(c->api->priv, OA_LOG_ERROR, "no ui.engine service — load mod_ui_engine first");
        return -1;
    }
    c->scene_painted = 0;

    const char *spec = c->api->config_get(c->api->priv, "ui.cards", "");
    c->grid_count = 0; /* stop/start may reuse this context with new DB/config */
    const char *live = c->api->config_get(c->api->priv, "ui.live_cards", "1");
    if (spec && spec[0]) {
        parse_cards(c, spec);
    } else if (atoi(live) && load_live_cards(c)) {
        /* live parent-0 rows, sorted by m_order_index */
    } else {
        for (c->nc = 0; DEFAULT_CARDS[c->nc]; c->nc++)
            snprintf(c->cards[c->nc], sizeof c->cards[0], "%s", DEFAULT_CARDS[c->nc]);
    }
    if (c->grid_count == 0 && c->nc > 0) {
        c->grid_count = c->nc;
        for (int i = 0; i < c->nc; i++)
            memcpy(c->grid_cards[i],c->cards[i],sizeof c->cards[i]);
    }

    if (!c->restored) {
        c->band = BAND_RAIL;
        c->rail = atoi(c->api->config_get(c->api->priv, "ui.focus", "2"));
        c->card = 0;
        c->screen = SCREEN_PORTAL;
        c->src = 0;
    }
    /* Lab/screen-test entry point: ui.screen=sources starts on the vendor
     * source-selection panel without needing an input device. */
    if (!strcmp(c->api->config_get(c->api->priv, "ui.screen", ""), "sources")) {
        c->screen = SCREEN_SOURCES;
        c->src = atoi(c->api->config_get(c->api->priv, "ui.src", "0"));
        if (c->src < 0 || c->src >= MAX_SOURCES)
            c->src = 0;
    }
    if (!strcmp(c->api->config_get(c->api->priv, "ui.screen", ""), "settings"))
        c->screen = SCREEN_SETTINGS;
    if (!strcmp(c->api->config_get(c->api->priv, "ui.screen", ""), "settings_list"))
        c->screen = SCREEN_SETTINGS_LIST;
    /* Settings-list tab (0 Beeld, 1 Geluid, 2 Netwerk, 3 Installation,
     * 4 System) and catalogue state. */
    {
        int t = atoi(c->api->config_get(c->api->priv, "ui.settings_tab", "0"));
        c->settings_tab = (t >= 0 && t <= 4) ? t : 0;
    }
    geluid_flags_from_config(c);
    geluid_init_currents(c);
    (void)oa_installation_settings_flags_default(&c->is_flags);
    (void)oa_network_search_flags_default(&c->ns_flags);
    (void)oa_satellite_settings_flags_default(&c->sat_flags);
    (void)oa_antenna_type_flags_default(&c->ant_flags);
    if (c->api->lookup) {
        const oa_settings_iface *s =
            c->api->lookup(c->api->priv, OA_SVC_SETTINGS, 1);
        int v;
        if (s && s->get_int) {
            if (s->get_int("m_antenna_type", &v) == 0 && v >= 0 && v <= 2)
                c->ant_flags.current_type = v;
            if (s->get_int("m_diseqc_version", &v) == 0 && (v == 0 || v == 1))
                c->ant_flags.current_version = v;
        }
        if (s)
            c->api->release(c->api->priv, OA_SVC_SETTINGS);
    }
    is_init_currents(c);
    c->geluid_ai_latch = 1; /* assumed: AI-manager involvement latch set */
    c->geluid_prompt_slot = -1;
    c->geluid_prompt_dir = 0;
    (void)oa_adv_flags_default(&c->adv_flags);
    adv_init_currents(c);
    (void)oa_system_menu_flags_default(&c->sys_flags);
    (void)oa_installation_menu_flags_default(&c->inst_flags);
    eq_init_currents(c);
    c->geluid_delay =
        atoi(c->api->config_get(c->api->priv, "ui.geluid_delay", "0"));
    if (c->geluid_delay < 0)
        c->geluid_delay = 0;
    if (c->geluid_delay > 250)
        c->geluid_delay = 250;
    if (!strcmp(c->api->config_get(c->api->priv, "ui.screen", ""), "settings_geluid")) {
        c->screen = SCREEN_SETTINGS_LIST;
        c->settings_tab = 1;
    }
    if (!strcmp(c->api->config_get(c->api->priv, "ui.screen", ""), "advanced_sound")) {
        c->screen = SCREEN_ADVANCED_SOUND;
        c->settings_tab = 1;
    }
    if (!strcmp(c->api->config_get(c->api->priv, "ui.screen", ""), "settings_system")) {
        c->screen = SCREEN_SETTINGS_LIST;
        c->settings_tab = 4;
    }
    if (!strcmp(c->api->config_get(c->api->priv, "ui.screen", ""), "settings_installation")) {
        c->screen = SCREEN_SETTINGS_LIST;
        c->settings_tab = 3;
    }
    if (!strcmp(c->api->config_get(c->api->priv, "ui.screen", ""), "settings_network")) {
        c->screen = SCREEN_SETTINGS_LIST;
        c->settings_tab = 2;
    }
    if (!strcmp(c->api->config_get(c->api->priv, "ui.screen", ""), "network_search")) {
        c->screen = SCREEN_NETWORK_SEARCH;
        c->settings_tab = 3;
    }
    if (!strcmp(c->api->config_get(c->api->priv, "ui.screen", ""), "auto_search")) {
        c->screen = SCREEN_AUTO_SEARCH;
        c->settings_tab = 3;
    }
    if (!strcmp(c->api->config_get(c->api->priv, "ui.screen", ""), "installation_settings")) {
        c->screen = SCREEN_INSTALLATION_SETTINGS;
        c->settings_tab = 3;
    }
    if (!strcmp(c->api->config_get(c->api->priv, "ui.screen", ""), "manual_search")) {
        c->screen = SCREEN_MANUAL_SEARCH;
        c->settings_tab = 3;
    }
    if (!strcmp(c->api->config_get(c->api->priv, "ui.screen", ""), "signal_info")) {
        c->screen = SCREEN_SIGNAL_INFO;
        c->settings_tab = 3;
    }
    if (!strcmp(c->api->config_get(c->api->priv, "ui.screen", ""), "bluetooth_select")) {
        c->screen = SCREEN_BLUETOOTH_SELECT;
        c->bt_mode = 0;
        c->settings_tab = 1;
    }
    if (!strcmp(c->api->config_get(c->api->priv, "ui.screen", ""), "pvr") &&
        atoi(c->api->config_get(c->api->priv, "ui.pvr_stock", "0")) == 1) {
        c->screen = SCREEN_PVR;
    } else if (!strcmp(c->api->config_get(c->api->priv, "ui.screen", ""), "epg") &&
               atoi(c->api->config_get(c->api->priv, "ui.epg_stock", "0")) == 1) {
        c->screen = SCREEN_EPG;
        c->epg_synopsis =
            atoi(c->api->config_get(c->api->priv, "ui.epg_synopsis", "0")) == 1;
        c->epg_sel = 0;
        c->epg_event = -1;
        c->epg_opt_open = 0;
    } else if (!strcmp(c->api->config_get(c->api->priv, "ui.screen", ""), "sub_launcher")) {
        c->screen = SCREEN_SUBLAUNCHER;
        c->sub_sel = atoi(c->api->config_get(c->api->priv, "ui.sub_sel", "-1"));
        if (c->sub_sel < -1 || c->sub_sel > 2) c->sub_sel = -1;
        c->sub_progress = (float)atof(
            c->api->config_get(c->api->priv, "ui.sub_progress", "0"));
        if (c->sub_progress < 0) c->sub_progress = 0;
        if (c->sub_progress > 1) c->sub_progress = 1;
    }
    if (!strcmp(c->api->config_get(c->api->priv, "ui.screen", ""), "apps")) {
        c->screen = SCREEN_APPS;
        if (!c->restored)
            c->grid_sel = atoi(c->api->config_get(c->api->priv, "ui.grid_sel", "0"));
        if (c->grid_sel < 0) c->grid_sel = 0;
        if (c->grid_count == 0) c->grid_sel = 0;
        if (c->grid_count > 0 && c->grid_sel >= c->grid_count)
            c->grid_sel = c->grid_count - 1;
    }
    if (!strcmp(c->api->config_get(c->api->priv, "ui.screen", ""), "channels")) {
        c->screen = SCREEN_CHANNELS;
        if (!c->restored)
            c->chan_sel = atoi(c->api->config_get(c->api->priv,
                "ui.channel_sel", "0"));
        if (c->chan_sel < 0) c->chan_sel = 0;
    }
    /* Lab/test preselection for a focused-row capture; -1 starts unfocused
     * like the vendor capture. The disabled row is never preselected. */
    c->sel = atoi(c->api->config_get(c->api->priv, "ui.sel", "-1"));
    if (c->sel < 0 || c->sel >= SETTINGS_ROW_COUNT || c->sel == SETTINGS_ROW_DISABLED)
        c->sel = -1;
    if (c->rail < 0 || c->rail > 4)
        c->rail = 2;
    if (c->nc > 0 && c->card >= c->nc)
        c->card = c->nc - 1;
    if (c->nc == 0)
        c->band = BAND_RAIL;

    c->settings = c->api->lookup(c->api->priv, OA_SVC_SETTINGS, 1);
    c->picture = c->api->lookup(c->api->priv, OA_SVC_PICTURE_SETTINGS, 1);
    if (c->picture) picture_sync(c);
    c->anim = c->api->lookup(c->api->priv, OA_SVC_UI_ANIM, 1);
    if (c->anim) c->anim->bind(on_anim, c);
    /* v2 adds the recovered text-slide helpers; v1-only hosts simply get no slide. */
    c->anim2 = c->api->lookup(c->api->priv, OA_SVC_UI_ANIM, 2);
    c->clock = c->api->lookup(c->api->priv, OA_SVC_UI_CLOCK, 1);
    c->theme = c->api->lookup(c->api->priv, OA_SVC_UI_THEME, 1);
    c->i18n = c->api->lookup(c->api->priv, OA_SVC_I18N, 1);
    c->fs_type = dialog_fs_type(c);
    c->slide_box = atoi(c->api->config_get(c->api->priv, "ui.slide_box", "0"));
    apply_anim_policy(c);
    /* React to providers that appear later, and drop cached pointers when one is removed. */
    c->mod_key = c->api->subscribe(c->api->priv, OA_TOPIC_MODULE_CHANGED, on_module_changed, c);
    c->svc_key = c->api->subscribe(c->api->priv, OA_TOPIC_SERVICE_REMOVED, on_service_removed, c);
    c->src_key = c->api->subscribe(c->api->priv, OA_TOPIC_SOURCE, on_source_event, c);
    if (!c->mod_key || !c->svc_key || !c->src_key) {
        c->api->log(c->api->priv, OA_LOG_ERROR,
                    "ui_vendor: lifecycle subscription failed; refusing start");
        return -1;
    }
    if (c->api->publish(c->api->priv, OA_SVC_PORTAL, 2, &g_portal) != 0) {
        if (c->anim) {
            c->anim->bind(NULL, NULL);
            c->api->release(c->api->priv, OA_SVC_UI_ANIM);
            c->anim = NULL;
        }
        if (c->settings) {
            c->api->release(c->api->priv, OA_SVC_SETTINGS);
            c->settings = NULL;
        }
        if (c->d) {
            c->api->release(c->api->priv, OA_SVC_UI_ENGINE);
            c->d = NULL;
        }
        return -1;
    }
    c->portal_on = 1;

    /* Vendor main-launcher highlight: 11 frames at 30 ms, played once per image/focus. The
     * decoder advances only while index < frame count (decodeNextFrame 0xb30654) and does not
     * rearm at the end, so the last frame is held; the APNG num_plays field is not consulted.
     * The engine loads rail_hlNN lazily; a missing frame falls back to the flat accent. */
    c->rail_hl_n = 0;
    c->rail_hl_frame = 0;
    c->rail_hl_play = 1;
    c->rail_hl_next = now_ms() + OA_RAIL_HL_MS;
    if (atoi(c->api->config_get(c->api->priv, "ui.rail_hl", "1")) == 1) {
        for (int i = 1; i <= OA_RAIL_HL_FRAMES; i++) {
            char name[32];
            snprintf(name, sizeof name, "rail_hl%02d", i);
            if (!find_icon(c, name))
                break;
            c->rail_hl_n++;
        }
    }

    /* The slide needs the title width, so it starts after the blobs are loaded. The clipped draw
     * needs a scratch buffer of exactly the box width; without it the label would spill. */
    {
        const oa_ui_icon *t = find_icon(c, "title");
        c->title_w = t ? t->w : 0;
        if (t && c->slide_box > 0 && c->slide_box < t->w) {
            size_t need = (size_t)c->slide_box * (size_t)t->h * 4u;
            c->slide_buf = malloc(need);
            if (!c->slide_buf) {
                c->api->log(c->api->priv, OA_LOG_WARN,
                            "text slide: no %zu-byte scratch buffer; slide disabled", need);
                c->slide_box = 0;
            }
        }
    }
    slide_begin(c, "start");

    if (c->d->register_skin_dispatch(&g_skin, c, skin_dispatch) != 0) {
        c->api->unpublish(c->api->priv, OA_SVC_PORTAL);
        c->portal_on = 0;
        if (c->anim) {
            c->anim->bind(NULL, NULL);
            c->api->release(c->api->priv, OA_SVC_UI_ANIM);
            c->anim = NULL;
        }
        if (c->settings) {
            c->api->release(c->api->priv, OA_SVC_SETTINGS);
            c->settings = NULL;
        }
        c->api->release(c->api->priv, OA_SVC_UI_ENGINE);
        c->d = NULL;
        return -1;
    }
    if (atoi(c->api->config_get(c->api->priv, "ui.text", "0")) == 1 &&
        settings_text_load(c) == 0)
        (void)sub_text_fonts_load(c);
    if (c->screen == SCREEN_APPS)
        (void)app_label_open(c);
    c->lua = c->api->lookup(c->api->priv, OA_SVC_UI_LUA, OA_LUA_API_VERSION);
    if (c->api->config_get(c->api->priv, "ui.paint", "1")[0] == '1')
        paint(c);
    int settle = atoi(c->api->config_get(c->api->priv, "ui.settle_repaint_ms", "2500"));
    if (settle > 0) {
        c->settle_ms = (unsigned)settle;
        if (c->settle_ms < 100) c->settle_ms = 100;
        if (c->settle_ms > 20000) c->settle_ms = 20000;
        c->settle_left = 2;
        c->settle_tick = c->api->timer_add(c->api->priv, c->settle_ms, 0,
                                           settle_repaint_cb, c);
    }
    return 0;
}

static void heavy_detach(struct ctx *c, struct vendor_cleanup *h)
{
    memset(h, 0, sizeof *h);
    h->pack = c->font_pack;
    memset(&c->font_pack, 0, sizeof c->font_pack);
    for (int i = 0; i < SETTINGS_TEXT_MAX; i++) {
        h->text[i] = c->text[i];
        memset(&c->text[i], 0, sizeof c->text[i]);
    }
    h->title = c->title;
    memset(&c->title, 0, sizeof c->title);
    h->font_data = c->font_data;
    h->font_num_data = c->font_num_data;
    h->font_bold_data = c->font_bold_data;
    h->app_font_data = c->app_font_data;
    h->font_title_data = c->font_title_data;
    h->sub_font_data = c->sub_font_data;
    h->sub_value_data = c->sub_value_data;
    c->font_data = c->font_num_data = c->font_bold_data = c->app_font_data = NULL;
    c->font_title_data = c->sub_font_data = c->sub_value_data = NULL;
    for (int i = 0; i < 3; i++) {
        h->sub_text[i] = c->sub_text[i];
        memset(&c->sub_text[i], 0, sizeof c->sub_text[i]);
    }
    h->slide_buf = c->slide_buf;
    c->slide_buf = NULL;
    c->text_on = 0;
    c->font_num_on = 0;
    c->font_bold_on = 0;
    c->app_font_on = 0;
    c->sub_fonts_on = 0;
    c->sub_text_ready = 0;
    c->sub_text_locale[0] = '\0';
    c->title_w = 0;
    c->slide_box = 0;
}

static int heavy_has_data(const struct vendor_cleanup *h)
{
    if (!h) return 0;
    if (h->pack.lengths || h->pack.offsets || h->pack.pack_path) return 1;
    if (h->font_data || h->font_num_data || h->font_bold_data ||
        h->app_font_data ||
        h->font_title_data || h->sub_font_data || h->sub_value_data ||
        h->slide_buf)
        return 1;
    if (h->title.rgba) return 1;
    for (int i = 0; i < SETTINGS_TEXT_MAX; i++)
        if (h->text[i].rgba || h->text[i].rgba_focus) return 1;
    for (int i = 0; i < 3; i++)
        if (h->sub_text[i].rgba) return 1;
    return 0;
}

static void heavy_free(struct vendor_cleanup *h)
{
    if (!h) return;
    for (int i = 0; i < SETTINGS_TEXT_MAX; i++) {
        free(h->text[i].rgba);
        free(h->text[i].rgba_focus);
    }
    free(h->title.rgba);
    free(h->font_data);
    free(h->font_num_data);
    free(h->font_bold_data);
    free(h->app_font_data);
    free(h->font_title_data);
    free(h->sub_font_data);
    free(h->sub_value_data);
    oa_font_pack_free(&h->pack);
    for (int i = 0; i < 3; i++) free(h->sub_text[i].rgba);
    free(h->slide_buf);
    free(h);
}

/* No host API calls and no ctx/paint access after this returns. */
static void *cleanup_worker(void *v)
{
    struct ctx *c = v;
    if (c->cleanup_delay_ms) {
        const struct timespec pause = {
            .tv_sec = c->cleanup_delay_ms / 1000u,
            .tv_nsec = (long)(c->cleanup_delay_ms % 1000u) * 1000000L
        };
        (void)nanosleep(&pause, NULL);
    }
    struct vendor_cleanup *h = c->cleanup_heavy;
    c->cleanup_heavy = NULL;
    heavy_free(h);
    return NULL;
}

/* Idempotent logical teardown: timers, subscriptions, providers, portal and
 * skin registration. Large buffers stay for heavy_detach(). */
static void ui_vendor_teardown(struct ctx *c)
{
    cancel_dialog(c);
    c->sub_anim_live = 0;
    if (c->sub_tick) {
        c->api->timer_del(c->api->priv, c->sub_tick);
        c->sub_tick = 0;
    }
    c->scene_painted = 0;
    if (c->mod_key) {
        c->api->unsubscribe(c->api->priv, c->mod_key);
        c->mod_key = 0;
    }
    if (c->svc_key) {
        c->api->unsubscribe(c->api->priv, c->svc_key);
        c->svc_key = 0;
    }
    if (c->src_key) {
        c->api->unsubscribe(c->api->priv, c->src_key);
        c->src_key = 0;
    }
    if (c->rebind_tick) {
        c->api->timer_del(c->api->priv, c->rebind_tick);
        c->rebind_tick = 0;
    }
    if (c->settle_tick) {
        c->api->timer_del(c->api->priv, c->settle_tick);
        c->settle_tick = 0;
    }
    c->settle_left = 0;
    if (c->rail_hl_tick) {
        c->api->timer_del(c->api->priv, c->rail_hl_tick);
        c->rail_hl_tick = 0;
    }
    if (c->goto_tick) {
        c->api->timer_del(c->api->priv, c->goto_tick);
        c->goto_tick = 0;
    }
    if (c->anim) (void)c->anim->cancel(ANIM_GOTO);
    if (c->d) c->d->set_scene_transform(0, 0.0f);
    c->chan_goto_open = 0;
    c->rail_hl_n = 0;
    c->rail_hl_frame = 0;
    c->rail_hl_play = 0;
    c->suspended = 0;
    c->rebind_pending = 0;
    slide_stop_sampler(c);
    if (c->slide_repeat) {
        c->api->timer_del(c->api->priv, c->slide_repeat);
        c->slide_repeat = 0;
    }
    memset(&c->slide, 0, sizeof c->slide);
    if (c->anim) c->anim->bind(NULL, NULL);
    if (c->anim || c->anim2) {
        c->api->release(c->api->priv, OA_SVC_UI_ANIM);
        c->anim = NULL;
        c->anim2 = NULL;
    }
    if (c->clock) {
        c->api->release(c->api->priv, OA_SVC_UI_CLOCK);
        c->clock = NULL;
    }
    if (c->theme) {
        c->api->release(c->api->priv, OA_SVC_UI_THEME);
        c->theme = NULL;
    }
    if (c->i18n) {
        c->api->release(c->api->priv, OA_SVC_I18N);
        c->i18n = NULL;
    }
    if (c->picture) {
        c->api->release(c->api->priv, OA_SVC_PICTURE_SETTINGS);
        c->picture = NULL;
    }
    if (c->lua) {
        c->api->release(c->api->priv, OA_SVC_UI_LUA);
        c->lua = NULL;
    }
    if (c->settings) {
        c->api->release(c->api->priv, OA_SVC_SETTINGS);
        c->settings = NULL;
    }
    if (c->portal_on) {
        c->api->unpublish(c->api->priv, OA_SVC_PORTAL);
        c->portal_on = 0;
    }
    if (c->d) {
        c->d->unregister_skin(&g_skin);
        c->api->release(c->api->priv, OA_SVC_UI_ENGINE);
        c->d = NULL;
    }
}

/* ABI 3 gate: tear down synchronously, then free the font/text caches on a
 * worker. The host retries stop/reload until cleanup_pending clears. */
static int m_quiesce(void *v)
{
    struct ctx *c = v;
    if (c->cleanup_running) {
        for (int i = 0; i < 10; i++) {
            int rc = pthread_tryjoin_np(c->cleanup_thread, NULL);
            if (rc == 0) {
                c->cleanup_running = 0;
                return 0;
            }
            if (rc != EBUSY) {
                c->cleanup_running = 0;
                return -EIO;
            }
            const struct timespec pause = { .tv_nsec = 5000000 };
            (void)nanosleep(&pause, NULL);
        }
        return -EAGAIN;
    }
    ui_vendor_teardown(c);
    if (!c->cleanup_heavy) {
        c->cleanup_heavy = calloc(1, sizeof *c->cleanup_heavy);
        if (!c->cleanup_heavy) return -ENOMEM;
        heavy_detach(c, c->cleanup_heavy);
    }
    if (!heavy_has_data(c->cleanup_heavy)) {
        heavy_free(c->cleanup_heavy);
        c->cleanup_heavy = NULL;
        return 0;
    }
    if (!c->cleanup_delay_ms) {
        heavy_free(c->cleanup_heavy);
        c->cleanup_heavy = NULL;
        return 0;
    }
    int rc = pthread_create(&c->cleanup_thread, NULL, cleanup_worker, c);
    if (rc) {
        heavy_free(c->cleanup_heavy);
        c->cleanup_heavy = NULL;
        return -EIO;
    }
    c->cleanup_running = 1;
    return -EAGAIN;
}

static void m_stop(void *v)
{
    struct ctx *c = v;
    ui_vendor_teardown(c);
    if (c->cleanup_running) {
        (void)pthread_join(c->cleanup_thread, NULL);
        c->cleanup_running = 0;
    }
    if (c->cleanup_heavy) {
        heavy_free(c->cleanup_heavy);
        c->cleanup_heavy = NULL;
    }
    free(c->slide_buf);
    c->slide_buf = NULL;
    settings_text_free(c);
    sub_text_free(c);
}

static void m_destroy(void *v)
{
    struct ctx *c = v;
    if (c->cleanup_running) {
        (void)pthread_join(c->cleanup_thread, NULL);
        c->cleanup_running = 0;
    }
    heavy_free(c->cleanup_heavy);
    c->cleanup_heavy = NULL;
    if (g_ctx == v)
        g_ctx = NULL;
    free(c->slide_buf);
    settings_text_free(c);
    sub_text_free(c);
    free(v);
}

static int m_suspend(void *v)
{
    struct ctx *c = v;
    c->suspended = 1;
    cancel_dialog(c);
    c->scene_painted = 0;
    slide_stop_sampler(c);
    if (c->slide_repeat) {
        c->api->timer_del(c->api->priv, c->slide_repeat);
        c->slide_repeat = 0;
    }
    memset(&c->slide, 0, sizeof c->slide);
    if (c->rail_hl_tick) {
        c->api->timer_del(c->api->priv, c->rail_hl_tick);
        c->rail_hl_tick = 0;
    }
    if (c->goto_tick) {
        c->api->timer_del(c->api->priv, c->goto_tick);
        c->goto_tick = 0;
    }
    if (c->anim) (void)c->anim->cancel(ANIM_GOTO);
    if (c->d) c->d->set_scene_transform(0, 0.0f);
    c->chan_goto_open = 0;
    /* the engine hold must be dropped here, or every suspend/resume cycle leaks one */
    if (c->d) {
        c->d->unregister_skin(&g_skin);
        c->api->release(c->api->priv, OA_SVC_UI_ENGINE);
        c->d = NULL;
    }
    return 0;
}

static int m_resume(void *v)
{
    struct ctx *c = v;
    c->d = c->api->lookup(c->api->priv, OA_SVC_UI_ENGINE, 2);
    if (!c->d)
        return -1;
    if (c->d->register_skin_dispatch(&g_skin, c, skin_dispatch) != 0) {
        c->api->release(c->api->priv, OA_SVC_UI_ENGINE);
        c->d = NULL;
        return -1;
    }
    c->suspended = 0;
    /* a resumed portal replays the focus highlight from its first frame */
    c->rail_hl_frame = 0;
    c->rail_hl_play = 1;
    c->rail_hl_next = now_ms() + OA_RAIL_HL_MS;
    /* providers may have appeared or disappeared while suspended; rebind_now reacquires them and
     * restarts or holds the slide as appropriate (it also paints). */
    if (c->rebind_pending || !c->anim || !c->anim2 || !c->clock || !c->theme)
        rebind_now(c);
    else {
        slide_begin(c, "resume");
        paint(c);
    }
    return 0;
}

static size_t m_save(void *v, void *buf, size_t cap)
{
    struct ctx *c = v;
    if (!c)
        return 0;
    if (!buf || cap < 5)
        return 5;
    unsigned char *bytes = buf;
    bytes[0] = (unsigned char)c->band;
    bytes[1] = (unsigned char)c->rail;
    bytes[2] = (unsigned char)c->card;
    bytes[3] = (unsigned char)c->screen;
    bytes[4] = (unsigned char)c->grid_sel;
    return 5;
}

static int m_restore(void *v, const void *buf, size_t len)
{
    struct ctx *c = v;
    if (!c || !buf || (len != 4 && len != 5))
        return -1;
    const unsigned char *bytes = buf;
    if (bytes[0] > BAND_CARDS || bytes[1] > 4 || bytes[2] >= MAX_CARDS ||
        bytes[3] > SCREEN_EPG || (len == 5 && bytes[4] >= MAX_GRID))
        return -1;
    c->band = bytes[0];
    c->rail = bytes[1];
    c->card = bytes[2];
    c->screen = bytes[3];
    c->grid_sel = len == 5 ? bytes[4] : 0;
    c->restored = 1;
    return 0;
}

static const oa_module g_module = {
    .magic = OA_MODULE_MAGIC,
    .abi = OA_ABI_VERSION,
    .size = sizeof(oa_module),
    .name = "ui_vendor",
    .version = "0.2",
    .requires = { OA_SVC_UI_ENGINE, "" },
    .init = m_init,
    .start = m_start,
    .stop = m_stop,
    .destroy = m_destroy,
    .suspend = m_suspend,
    .resume = m_resume,
    .quiesce = m_quiesce,
    .save = m_save,
    .restore = m_restore,
};

OA_MODULE_EXPORT(g_module)

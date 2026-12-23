/*
 * Well-known service interfaces. A module publishes one with api->publish(),
 * consumers get it back with api->lookup() at a minimum version.
 *
 * Interfaces are plain structs of function pointers: no vtables, no C++.
 */
#ifndef OPENAURORA_SERVICES_H
#define OPENAURORA_SERVICES_H

#include "openaurora/audio_curve.h"
#include "openaurora/audio_amp.h"
#include "openaurora/audio_broker.h"
#include "openaurora/scene_broker.h"
#include "openaurora/cec_policy.h"
#include "openaurora/ui_anim.h"
#include "openaurora/binsvg.h"
#include "openaurora/tab_policy.h"
#include "openaurora/service_db.h"
#include "openaurora/lnb_db.h"
#include "openaurora/satellite_db.h"
#include "openaurora/transponder_db.h"
#include "openaurora/broadcast.h"
#include "openaurora/tuner_select.h"
#include "openaurora/easi_effects.h"
#include "openaurora/easi_sink.h"
#include "openaurora/video_mute.h"
#include "openaurora/font_bitmap.h"

#include <stdint.h>

/* ui.profile v1 — copied immutable swprofile facts, loaded on module start.
 * Loop thread, hold/release provider normally. copy does no file/device I/O.
 * Paired standby retains the snapshot; reload reads the configured file anew.
 * This is not mutable hotel activation, media/app state or content permission. */
#define OA_SVC_UI_PROFILE "ui.profile"
typedef struct { int (*copy)(struct oa_tab_profile *out); } oa_ui_profile_iface;

/* settings.hotel v1 — loop-thread companion, same settings provider/hold lifetime.
 * A single read-only SELECT returns persisted HMCSettings values, not the stock
 * process cache or all HotelModeConfiguration defaults/setters. errno results:
 * ENODEV unavailable, ENODATA no row, EBUSY locked, EIO schema/other SQL failure.
 * Output changes only on success. This local SQL query may perform file I/O;
 * no table synchronization, network/hardware operation or HMC write exists. */
#define OA_SVC_SETTINGS_HOTEL "settings.hotel"
typedef struct { int (*read)(struct oa_tab_hotel *out); } oa_settings_hotel_iface;

/* ui.navigation v1 — loop-thread-only settings route state/queue. Requests
 * are completed modal results or NovoLauncherOperationIds, NEVER raw keys.
 * Returns errno values. A successful submit queues, never draws/dispatches.
 * take is destructive: use one dispatcher; state is a copied read-only view.
 * Requests contain the CURRENT retained selection at consumption, not a copy
 * at submission (vendor navigation messages carry the route ID only).
 * item is the stored settings-item/result ID, not a visible row array index.
 * ENOSPC preserves state; unsupported plans return ENOTSUP. During paired
 * suspend state remains queryable; submissions/takes return EBUSY. Hold the
 * service through every call. These structs are not wire/reload encodings. */
#define OA_SVC_UI_NAVIGATION "ui.navigation"
#define OA_UI_NAVIGATION_CAPACITY 16u
typedef struct {
    uint32_t tab,open_submenu,pending; /* tab raw32 bits; submenu raw byte0..255 */
    int32_t item;
} oa_ui_navigation_state;
typedef struct {
    uint32_t navigation;
    oa_ui_navigation_state selection;
} oa_ui_navigation_request;
typedef struct {
    int (*result)(int32_t result);
    int (*operation)(uint32_t operation);
    int (*state)(oa_ui_navigation_state *out);
    int (*take)(oa_ui_navigation_request *out);
} oa_ui_navigation_iface;
/* ui.navigation v2 retains the exact v1 prefix. These independent retained
 * setters do NOT enqueue, draw, focus, update a list or infer modal lifecycle.
 * set_tab/item store all32 bits; set_open_submenu stores one raw byte (ordinary
 * callers use0/1). Read state/take through base. Validate actual UI IDs0..4
 * separately before indexing widgets; a stored unknown ID can require fallback.
 * During suspend setters return EBUSY; other availability/hold rules are v1's. */
typedef struct {
    oa_ui_navigation_iface base;
    int (*set_tab)(int32_t tab);
    int (*set_item)(int32_t item);
    int (*set_open_submenu)(uint8_t open);
} oa_ui_navigation_iface_v2;

/* ui.list v1 — owned SVG-list selection state driven through the verified
 * key/body/move/row layers. Owns the list-box +0x1ec count word (total),
 * manager +12 first-visible, +16 size and +20 selected-rel words; slots is
 * a fixed owned16 geometry constant. key() runs oa_svg_list_key with the
 * fixed widget fields (horizontal0, page aliases from firmware) and the
 * verified lower bodies; animation/scrollbar/full-update targets are owned
 * counting stubs (construction/rendering/animation internals stay open).
 * Parent is null, so select consumes without notify; go_group records its
 * synthesized index without moving (the +0x48 virtual stays open).
 * handled is the normalized router/body truth for the last key.
 * During suspend key() returns EBUSY while state stays queryable.
 * Hold the service through every call. Words are raw32; this struct is not
 * a wire/reload encoding (save/restore uses OAL1). */
#define OA_SVC_UI_LIST "ui.list"
typedef struct {
    uint32_t first,size,selected,total; /* first/selected window-relative; total raw32 aux */
    int handled; /* normalized0/1 truth of the last key; -1 before any key */
    uint32_t anim,scroll,partial,focus,group; /* owned target/group call counters */
} oa_ui_list_state;
typedef struct {
    int (*state)(oa_ui_list_state *out);
    int (*key)(uint32_t code,int *handled);
} oa_ui_list_iface;

/* image.decode v2 — decode a vendor-downloaded PNG or JPEG into a new
 * straight-RGBA buffer (top-down, w*h*4 bytes). No scaling, caching or scanout
 * is implied. Aurora uses built-in cabot_png/cabot_jpeg; this service uses the
 * shipped libpng1.6 classic API with the recovered PNG conversion sequence,
 * and the vendor libjpeg-turbo TurboJPEG API for baseline/progressive JPEG. PNG has no
 * gamma conversion; project bounds16MiB input/64MiB output/8192px axes.
 * Synchronous loop-thread-only API; worker scheduling/cancellation is pending.
 * Regular files only. v2 appends decode_jpeg after the v1 decode_png prefix.
 * Callers own the returned buffer and must call release() with the matching
 * provider still held. */
#define OA_SVC_IMAGE_DECODE "image.decode"
typedef struct {
    int (*decode_png)(const char *path, int *w, int *h, unsigned char **rgba);
    void (*release)(void *rgba);
    int (*decode_jpeg)(const char *path, int *w, int *h, unsigned char **rgba);
} oa_image_decode_iface;

/* ui.theme v1 — immutable validated BinSVG snapshot, published by ui_theme.
 * Loop-thread only. Hold lookup(OA_SVC_UI_THEME,1) through every use of ALL
 * returned views/strings; drop those before release/stop. Do not retain them
 * across provider replacement. Ordinary suspend retains the same snapshot.
 * record IDs are index positions; named() uses firmware CRC32 (first hash).
 * Returns errno values; count0 means unavailable. No service call reads files
 * or renders. Font/image packs and complete theme/style selection are separate.
 */
#define OA_SVC_UI_THEME "ui.theme"
typedef struct {
    int (*record)(unsigned id, struct oa_binsvg *out);
    int (*named)(const char *name, struct oa_binsvg *out);
    unsigned (*count)(void);
} oa_ui_theme_iface;

/* i18n v1 — vendor langprofile Dictionary. Published by mod_i18n. The
 * provider owns every returned string; hold the service through use and drop
 * it before reload. translate() follows Dictionary::translate: current
 * locale, then "eng", then the key itself. locale==NULL uses the configured
 * current locale. Unknown locale/key returns the key. */
#define OA_SVC_I18N "i18n"
typedef struct {
    unsigned (*locale_count)(void);
    const char *(*locale)(unsigned index);
    int (*find_locale)(const char *code);
    const char *(*translate)(const char *key, const char *locale);
    const char *(*current_locale)(void);
} oa_i18n_iface;

/* ui.menu v1 — firmware-derived, JSON-loaded menu tree. Published by
 * mod_ui_menu. Loop-thread only. The provider owns the document and every
 * returned view/string; hold lookup(OA_SVC_UI_MENU,1) through use and drop it
 * before reload. A reload replaces the whole document, so consumers must not
 * retain pointers across provider replacement. Missing/unsupported branches
 * return NULL; callers must not invent one. Actions are plain strings for a
 * module-selected dispatcher, not a network protocol. */
struct oa_menu_doc;
struct oa_menu_dialog;
struct oa_menu_branch;
#define OA_SVC_UI_MENU "ui.menu"
typedef struct {
    const struct oa_menu_doc *(*document)(void);
    const struct oa_menu_dialog *(*dialog)(const char *id);
    const struct oa_menu_branch *(*branch)(const struct oa_menu_dialog *dialog,
                                           int launcher_type);
} oa_ui_menu_iface;

/* Host-owned sleep coordinator. Loop-thread only. The owner pins the entry
 * callback's module through prepare/entry/restore; 0 denotes host code. */
#define OA_SVC_SLEEP "host.sleep"
typedef struct {
    int prepare_rc;
    int entry_attempted;
    int entry_rc;
    int restore_rc;
} oa_sleep_result;
typedef struct {
    void *context;
    int (*cycle)(void *context, uint32_t owner, int (*enter)(void *), void *ud,
                  oa_sleep_result *result);
    /* v2: partial suspend/resume for network mode. Suspends only
     * named modules (reverse phase order, no consumer-active
     * refusal, no power-state notify); resume restores them
     * forward. Pair must be balanced by the caller. 0 ok,
     * -1 any failure (partial suspends stay suspended). */
    int (*suspend_subset)(void *context, const char *const *names,
                          unsigned n_names);
    int (*resume_subset)(void *context, const char *const *names,
                         unsigned n_names);
} oa_sleep_iface;

/* Host-owned cooperative scheduler. Loop-thread only. A step runs on the
 * host loop under the module that submitted it, one slice per turn, and
 * must not block, re-enter the loop, or call module lifecycle. Return
 * OA_SCHED_DONE when finished, OA_SCHED_AGAIN to run after *delay_ms
 * (0 is the next turn, values above 60000 are capped), or a negative
 * value to drop the task. cancel does not call the step. Stop and unload
 * drop that owner's tasks and leave userdata with the caller. Standby
 * does not slice tasks; a due task waits until the cycle ends. */
#define OA_SVC_SCHED "sched"
#define OA_SCHED_SLOTS 32
#define OA_SCHED_DELAY_MAX 60000u
enum { OA_SCHED_DONE = 0, OA_SCHED_AGAIN = 1 };
typedef int (*oa_sched_step)(void *ud, uint32_t *delay_ms);
typedef struct {
    void *context;
    int (*submit)(void *context, oa_sched_step step, void *ud, uint32_t delay_ms, uint32_t *id);
    int (*cancel)(void *context, uint32_t id);
    int (*wake)(void *context, uint32_t id);
    int (*live)(void *context, uint32_t id);
} oa_sched_iface;

/* cec.owner — worker lifecycle and optional raw transport.
 * hardware_open_supported reports the configured hardware gate, not an open
 * session. status copies counters/state on the loop; send validates and
 * submits one frame to the worker (0 accepted, -errno, never waits for TX);
 * open/close submit acquire/release. Hold the service during calls; no pointer
 * escapes. A send result is submission, not ACK/audible acceptance. */
#define OA_SVC_CEC_OWNER "cec.owner"
typedef struct {
    int enabled;
    int opening;
    int open;
    int last_error;
    uint64_t rx_frames;
    uint64_t tx_frames;
    int have_last_rx;
    oa_cec_message last_rx;
} oa_cec_transport_status;
typedef struct {
    int (*hardware_open_supported)(void);
    int (*status)(oa_cec_transport_status *out);
    int (*send)(const oa_cec_message *message);
    int (*open)(void);
    int (*close)(void);
} oa_cec_service;

/* cec.audio — TV System Audio / ARC policy. No device or amplifier access.
 * local_volume_permitted is 0 while System Audio Mode is on. */
#define OA_SVC_CEC_AUDIO "cec.audio"
typedef struct {
    int (*handle)(const oa_cec_message *incoming, oa_cec_message *replies, int capacity);
    void (*route)(oa_cec_audio_route *out);
    int (*local_volume_permitted)(void);
    int (*request_system_audio)(int on, uint16_t source_pa, oa_cec_message *out);
    int (*request_arc)(int initiate, oa_cec_message *out);
    int (*query)(int opcode, oa_cec_message *out);
    int (*user_volume)(int action, oa_cec_message *out);
    int (*set_arc_link)(int adjacent, int can_transmit);
} oa_cec_audio_iface;

/* clock — monotonic milliseconds. Published by mod_ticker. */
#define OA_SVC_CLOCK "clock"
typedef struct {
    uint64_t (*now_ms)(void);
} oa_clock_iface;

/* ui.clock — vendor FROST application time, distinct from raw clock. Values
 * roll over at the vendor period; use elapsed(), never plain subtraction. */
#define OA_SVC_UI_CLOCK "ui.clock"
typedef struct {
    uint32_t (*now_ms)(void);
    uint32_t (*elapsed)(uint32_t now, uint32_t before);
} oa_ui_clock_iface;

/* panel — backlight. Published by mod_panel, backed by the vendor PWM HAL. */
#define OA_SVC_PANEL "panel"

/* panel.async — opt-in completion status for the off-loop PWM worker.
 * Published by mod_panel only when panel.async_set=1. state() collects done
 * jobs on the loop and reports pending/accepted and completed/failed counts.
 * A successful HAL write is not visible-brightness proof. */
#define OA_SVC_PANEL_ASYNC "panel.async"
typedef struct {
    int (*state)(int *pending, int *completed, int *failed);
} oa_panel_async_iface;
typedef struct {
    int (*set_backlight_percent)(int pct); /* 0..100, 0 = off      */
    int (*get_backlight_percent)(void);    /* -1 when unavailable  */
    /* v2: override the panel.standby config gate for the next
     * suspend/resume cycle (network display-off mode). Passing
     * the config value restores default behaviour. */
    int (*set_standby_mode)(int on);
} oa_panel_iface;

/* power — standby. Published by mod_power. */
#define OA_SVC_POWER "power"
typedef struct {
    int (*standby)(void);     /* 0 after entry+restoration succeed; -1 if any phase fails */
    int (*is_available)(void);/* 0 when disabled (host build / no vendor node) */
    /* v2: network (display-off) mode: suspends only the display/
     * panel/input subset while core+network+external daemons stay
     * live; on=0 restores them. 0 ok, -1 refused/failed. */
    int (*network_mode)(int on);
} oa_power_iface;

/* plat — the vendor platform bring-up. Published by mod_plat.
 *
 * Mirrors PLAT_DRV_INI_Init (aurora @0089b6e4), which every consumer of the vendor HAL needs to have
 * run first: audio prelude → plat_common_init("DVIF") → Hal_Gpio_Init → Hal_Iic_Init → VIN slots →
 * NDAL_VideoExt_OpenDevice(0,10). Modules that touch the HAL declare it in requires[] so the host
 * refuses to start them before it. */
/* plat — vendor platform bring-up in vendor order. */
#define OA_SVC_PLAT "plat"
typedef struct {
    int (*is_ready)(void);   /* 1 = bring-up sequence completed, 0 = stopped; inspect stage_errors too */
    int (*stage_errors)(void); /* bitmask of the optional stages that failed */
} oa_plat_iface;

/* spi — recovered DEV_SPI transport over /conf/spi.bin or /dev/ntkspi.
 * Read-only project boundary; no writer and no hardware-ownership claim. */
#define OA_SVC_SPI "spi"
typedef struct {
    int (*size)(void); /* file-backend bytes, 0 for the device backend */
    int (*read)(uint32_t offset, uint32_t len, void *buf); /* 1 full read, 0 failure */
} oa_spi_iface;

/* Lit triangles for egl-comp. Pixel x,y (top-down), z in pixels
 * with +z away from the camera. n is a multiple of 3, at most 1536. */
struct oa_mesh_vert {
    float x, y, z;
    float nx, ny, nz;
    unsigned char rgba[4];
};

/* display — the OSD layer via fbdev. Published by mod_display. */
#define OA_SVC_DISPLAY "display"
typedef struct {
    int (*clear)(int r, int g, int b);
    int (*fill)(int x, int y, int w, int h, int r, int g, int b);
    /* rgba is w*h*4 bytes, straight RGBA (OAI1 assets). The display converts
     * this input to raw BGRA OSD storage; framebuffer captures are not RGBA. */
    int (*blit)(int x, int y, int w, int h, const unsigned char *rgba);
    /* nearest-neighbour scale from sw x sh to w x h */
    int (*blit_scaled)(int x, int y, int w, int h, int sw, int sh, const unsigned char *rgba);
    int (*present)(void);  /* commit rendered frame; -1 on sync/commit failure */
    int (*info)(int *w, int *h, int *bpp, int *frames);
    /* v2: full-screen transition applied at present. The scene is rendered offscreen and mapped
     * through the recovered four-vertex clip-space quad (type 1 keystone, 2/3 x-slide, 4/5
     * y-slide, 7/8 scale), with fan-triangle UVs, linear filtering and progress
     * alpha fade (including type6). Active output is premultiplied BGRA, transparent
     * outside the quad. type 0 or progress outside 0..1 clears the transform. */
    int (*set_scene_transform)(int type, float progress);
    /* v3: runtime present-path toggle: 0 = CPU presents (stops the
     * EGL worker if running), 1 = EGL presents (only when
     * display.renderer=egl configured the worker at start).
     * Used by the wallpaper intro: its DRM plane ioctls fault
     * while the Mali EGL worker owns the display. */
    int (*set_renderer)(int mode);
    /* v4: copied lit triangles for egl-comp, ordered with fill/blit calls.
     * See oa_mesh_vert. -1 when unavailable (including CPU compositing).
     * Older callers ignore this field. */
    int (*triangles)(const struct oa_mesh_vert *verts, int n);
    /* v5: generalized render target. PANEL behaves exactly like
     * present() (rgba/size ignored). MEMORY renders the currently
     * recorded canvas into the off-screen comp FBO and reads it back
     * as top-down straight RGBA (w*h*4 bytes) WITHOUT presenting:
     * no swap, the panel keeps the last presented frame, fade state
     * is not advanced. Both consume the recorded canvas (repaint
     * before the next render). MEMORY returns -1 unless the EGL comp
     * worker is running. Loop thread only, call right after painting
     * a frame, instead of present(). */
    int (*render_to)(int target, uint8_t *rgba, size_t size);
    /* v6: panel yield for external presenters (stock Cobalt):
     * yield_plane unbinds our DRM plane (SETPLANE fb=0, GEMs kept)
     * and suppresses present(); reclaim_plane rebinds the current
     * framebuffer. Both idempotent; 0 = ok. Loop thread only. */
    int (*yield_plane)(void);
    int (*reclaim_plane)(void);
} oa_display_iface;

/* Render targets for display v5 render_to / ui.engine v4 present_to.
 * PANEL = the real OSD framebuffer plane; MEMORY/VIRTUAL = an
 * off-screen framebuffer in caller memory (no scanout). */
enum {
    OA_DISP_TARGET_PANEL = 0,
    OA_DISP_TARGET_MEMORY = 1,
};

/* Screensaver animation provider (mod_saver): draws the animated
 * theme shapes for the current theme into the display canvas.
 * ui_omarchy looks this up per paint, so a module reload takes
 * effect immediately; an absent provider leaves the
 * wordmark+clock saver. cols: accent, accent2, bright. */
#define OA_SVC_SAVER "ui.saver"
typedef struct {
    void (*paint)(const void *d, const int bg[3], const int cols[3][3], int theme_idx, int W, int H,
                  float tsec, float fade);
} oa_saver_iface;

/* Optional companion to display v1/v2; leaves their ABI and opaque clear
 * semantics intact. Replace the entire straight-RGBA canvas, including alpha.
 * Present converts to premultiplied BGRA; this does not change global OSD alpha. */
#define OA_SVC_DISPLAY_ALPHA "display.alpha"
typedef struct { int (*clear_rgba)(int r, int g, int b, int a); } oa_display_alpha_iface;

/* Source-over alpha rectangle fill into the scene buffer
 * (unlike display.patch replacement writes). Optional: absent
 * providers leave callers on opaque fills. */
#define OA_SVC_DISPLAY_BLEND "display.blend"
typedef struct {
    int (*fill_rgba)(int x, int y, int w, int h, int r, int g, int b, int a);
} oa_display_blend_iface;

/* Optional widget-surface patch. Writes straight RGBA with replacement (not
 * source-over), so a caller can restore the uniform dialog background behind
 * an animated 160x160 rail highlight. Providers may use the changed rectangle
 * to present only that region. */
#define OA_SVC_DISPLAY_PATCH "display.patch"
typedef struct {
    int (*fill_rgba)(int x, int y, int w, int h, int r, int g, int b, int a);
} oa_display_patch_iface;

/* Glyph-atlas text (compositing phase 2): the provider rasterizes
 * each glyph once into a shared atlas texture and draws runs as
 * textured quads with the given ink. Returns 0 when the whole run
 * was recorded/drawn, -1 when unavailable (caller falls back to a
 * rasterized string blit). Loop thread only. */
#define OA_SVC_DISPLAY_GLYPHS "display.glyphs"
struct oa_glyph_place {
    const struct oa_bitmap_font *font;
    unsigned index;
    int x, y, w, h; /* destination rect, scene pixels, top-down */
};
typedef struct {
    int (*draw_glyphs)(const struct oa_glyph_place *places, size_t count,
                       const uint8_t rgba[4]);
} oa_display_glyphs_iface;

/* display.gpu v1 — explicit separate-process native scene session. Loop thread
 * only; hold provider until abandoned tickets are canceled. One pending request
 * or uncollected copied result. image fd remains caller-owned after submit;
 * -1 means cached revision. OPEN completion initializes, FRAME completion means
 * GPU render/swap/finish, neither enqueue success nor physical scanout proof.
 * Cancellation discards a result, never interrupts hardware work. Session closes
 * on module suspend/stop; resume requires a new OPEN and image upload. Public
 * tickets are scoped to the host module id and survive suspend without aliasing.
 * No callback/user pointer crosses this interface. */
#define OA_SVC_DISPLAY_GPU "display.gpu"
typedef struct {
    int (*open)(uint64_t *ticket);
    int (*frame)(uint64_t revision, unsigned type, float progress, int image, uint64_t *ticket);
    int (*take)(uint64_t ticket, oa_scene_reply *reply); /*1 ready/0 pending/-1 errno*/
    int (*cancel)(uint64_t ticket);
    int (*is_open)(void); /*1 initialized/0 not initialized/-1 fault; no I/O*/
    /* v2: upload only x,y,w,h of the fixed scene. image is w*h*4 bytes; a
     * cached frame uses image=-1 and all four zero. */
    int (*frame_rect)(uint64_t revision, unsigned type, float progress, int image,
                      unsigned x, unsigned y, unsigned w, unsigned h, uint64_t *ticket);
} oa_display_gpu_iface;

/* display.async v1 accompanies the drawing-only display v2 from scene_display.
 * request accepts a bounded latest desired frame; later requests may supersede
 * queued frames. latest returns1 copied last actual completion,0 none,-1 fault.
 * Results are retained, not consumed; compare serials to detect a new receipt.
 * Only serials actually rendered get success receipts. Coalesced serials are
 * not claimed committed. Legacy display.present returns ENOTSUP on this backend.
 * Hold BOTH services. No enqueue may acknowledge first-frame readiness. */
#define OA_SVC_DISPLAY_ASYNC "display.async"
typedef struct {
    uint64_t serial, revision;
    unsigned type;
    float progress;
    int error;
} oa_display_result;
typedef struct {
    int (*request)(uint64_t *serial);
    int (*latest)(oa_display_result *result);
} oa_display_async_iface;

/* audio.curve — immutable AQ-derived DSP table, published by mod_audio_curve.
 * Hold the provider through lookup/release while using this interface. copy()
 * returns data owned by the caller; no pointer into a reloadable DSO escapes.
 * These loop-thread operations do not touch hardware. v1 does not implement
 * routing, full AQ processing, compiled fallback or native gain application. */
#define OA_SVC_AUDIO_CURVE "audio.curve"
typedef struct {
    int (*copy)(oa_audio_curve *out);
    int (*value)(unsigned volume, uint16_t *out);
} oa_audio_curve_iface;

/* Immutable amp inputs; no register writes, device init or gain application.
 * Hold the provider during copy(). Both outputs are caller-owned; the returned
 * struct's speaker_power points into the caller's32-byte power buffer. Errors
 * are negative errno and preserve both outputs. Data survives ordinary suspend;
 * reload rereads the explicitly configured local hwprofile. */
#define OA_SVC_AUDIO_AMP_PROFILE "audio.amp_profile"
typedef struct {
    int (*copy)(oa_ad82587_profile *out,char power[32]);
} oa_audio_amp_profile_iface;

/* audio.amp — gated AD82587 Init lifecycle. Published by mod_audio_amp.
 * init submits one blocking Init to the module's amp_owner worker; it returns
 * 0 accepted or negative errno and never waits for the worker. state copies a
 * snapshot on the loop: busy means submitted/not collected; result is the
 * vendor Init return (1 complete, 0 first write failed, negative argument
 * error), not audible acceptance. Hold the provider during calls; no pointer
 * escapes. Tickets are provider-instance scoped; reload invalidates them.
 * set_mute uses the same vendor mute level path after Init and records the
 * last accepted request; it is not a hardware readback or audible proof. */
#define OA_SVC_AUDIO_AMP "audio.amp"
typedef struct {
    int enabled;
    int busy;
    int have_result;
    uint64_t ticket;
    int native_result;
    uint8_t reset_cached, mute_cached;
    int mute_known; /* set_mute or a completed Init supplied a mute state */
    int mute;       /* last accepted mute request, 0/1 */
    int balance_known; /* set_balance supplied a balance state */
    int balance;       /* last accepted balance request, 0..100 */
    int volume_known;  /* v2: GetVolume/SetVolume reg3 value, 0..255 */
    int volume;
    int soft_mute_known; /* v2: last accepted SoftMute reg2 request */
    int soft_mute;       /* 0/1 */
} oa_audio_amp_status;
typedef struct {
    int (*init)(void);
    int (*state)(oa_audio_amp_status *out);
    int (*set_mute)(int on); /* 0 accepted, negative errno */
    int (*set_balance)(int balance); /* 0..100, regs 4/5; 0 accepted */
    /* v2/v3, published only with audio_amp.extended_controls=1. Every entry
     * submits an owner-worker job; 0 accepted, -EBUSY/-EINVAL/-ENODEV on
     * rejection. v3 appends hp_mute; v2 callers only use the prefix. */
    int (*set_volume)(int volume);   /* 0..255, reg3 with readback */
    int (*get_volume)(void);         /* submit reg3 read; see amp-state */
    int (*soft_mute)(int on);        /* reg2 bits 0x0e */
    int (*hp_mute)(int on);          /* v3: GPIO 0xc3 via STBC; 0/1 */
    /* v3: HP state is separate so oa_audio_amp_status keeps its v2 size and
     * older callers' buffers remain valid. 0 success. */
    int (*hp_state)(int *known, int *value);
} oa_audio_amp_iface;

/* audio — volume/mute. Published by mod_audio.
 * bind_session is reserved and returns ENOTSUP for every argument until an
 * asynchronous service completion contract exists. The lower owner supports
 * injected synchronous RPCs and bounded ticketed async requests; the service
 * adapter and its consumer/provider lifetime handling are still pending. */
#define OA_SVC_AUDIO "audio"

/* audio.effect — raw off-loop mute setter for the effect worker. Published by
 * mod_audio alongside audio v1. set_mute_raw calls only the vendor HAL: no
 * host service lookup, no CEC policy, no log and no cached-state write. The
 * caller must decide CEC System Audio policy on the control loop. */
#define OA_SVC_AUDIO_EFFECT "audio.effect"
typedef struct {
    int (*set_mute_raw)(int on); /* 0 HAL accepted, negative errno */
} oa_audio_effect_iface;

typedef struct {
    int (*set_volume)(int v);   /* 0..100 */
    int (*get_volume)(void);    /* last accepted request; -1 unknown, not a hardware readback */
    int (*set_mute)(int on);
    int (*is_available)(void);  /* 0 when disabled (host build / not on the TV) */
    int (*bind_session)(const void *io); /* currently -1/ENOTSUP; never opens a socket */
} oa_audio_iface;

/* audio.mixer — read-only separate-PID query session, loop-thread only.
 * Exactly one pending request or uncollected result. No borrowed caller data
 * or callback. Hold this service while using it; cancel abandoned tickets before
 * releasing. Tickets are provider-instance scoped and cannot cross reload.
 * gain:0 accepted/-1 errno; take:1 collected/0 pending/-1 errno, output unchanged
 * otherwise; cancel discards/drains without replay. A reply is query status,
 * never a receiver/DSP/audible-operation ACK. No setters are exposed. */
#define OA_SVC_AUDIO_MIXER "audio.mixer"
typedef struct {
    int (*gain)(unsigned device, uint64_t *ticket);
    int (*take)(uint64_t ticket, oa_audio_broker_reply *out);
    int (*cancel)(uint64_t ticket);
} oa_audio_mixer_iface;

/* settings — the settings database. Published by mod_settings. */
#define OA_SVC_SETTINGS "settings"
typedef struct {
    int (*get_int)(const char *col, int *out); /* 0 = ok */
    int (*set_int)(const char *col, int v);    /* 0 = ok, -2 = read-only */
    int (*is_writable)(void);
} oa_settings_iface;

/* picture.settings v1 — the firmware's per-source PictureSettingConfiguration
 * array, serialized in settingsDB.m_picture_setting_configuration. Stride is
 * 0x240 bytes; field offsets recovered from UserPreferences/NovoPictureSettings:
 *   +0x04 picture mode (0 DYNAMIC, 1 NATURAL, 2 CINEMA, 3 GAME, 4 SPORT)
 *   +0x0c zoom mode (16:9/format field; +0x08 is the full-mode field)
 *   +0x44 + picture_mode*0x70 + device3d*0x38 energy saving
 * Getters return 0 and write *out, or an errno value. Setters return 0 or an
 * errno value (EROFS while settings.readonly=1). source is 0..19. */
#define OA_SVC_PICTURE_SETTINGS "picture.settings"
typedef struct {
    int (*get_mode)(int source, int *out);
    int (*set_mode)(int source, int mode);
    int (*get_zoom)(int source, int *out);
    int (*set_zoom)(int source, int zoom);
    int (*get_energy)(int source, int mode, int device3d, int *out);
    int (*set_energy)(int source, int mode, int device3d, int value);
    int (*is_writable)(void);
} oa_picture_settings_iface;

/* picture.levels v1 — per-(source, mode, device3d) PQ level storage in the
 * same blob (see picture_config.h for field offsets). Values are raw
 * stored ints (UI scale; hue signed, 0 = centre in shipped defaults).
 * Published by mod_settings. */
#define OA_SVC_PICTURE_LEVELS "picture.levels"
typedef struct {
    int (*get_level)(int source, int mode, int device3d, int field,
                     int *out);
    int (*set_level)(int source, int mode, int device3d, int field,
                     int value);
    int (*is_writable)(void);
} oa_picture_levels_iface;

/* plat.pq v1 — PQ register application via vendor Hal_PQ_* (mod_plat).
 * Values are UI-scale (0..100; hue 0..100 with 50 = centre). Setters
 * return 0 on HAL success, -1 when the PQ fd is unavailable or the
 * HAL call fails. Scaling to PQ register domains is approximate
 * (stock uses a PQF.bin-parsed table; see WP-INTRO-VIDEO addenda) —
 * values are applied on change only, never at boot. */
#define OA_SVC_PLAT_PQ "plat.pq"
typedef struct {
    int (*set_brightness)(int value);
    int (*set_contrast)(int value);
    int (*set_sharpness)(int value);
    int (*set_colour)(int value);
    int (*set_hue)(int value);
    int (*set_picture_mode)(int mode); /* 0..4; SPORT(4) maps to 0 */
    int (*pq_fd_ok)(void);             /* 1 when gs32Ndp_PQ_fd >= 0 */
    int (*set_hdr_mode)(int mode);     /* SendSetCmd subcmd 0x1f (4=auto/HDR on HDMI) */
    int (*set_ipcsc)(int path);        /* SendSetCmd subcmd 3 */
    int (*set_hdmi_pc)(int on);        /* Hal_PQ_SetHdmiPC */
    int (*get_hdr_status)(int *out);   /* Hal_PQ_GetHDRStatus(0,out): 0 ok */
    int (*apply_quality)(int a, int b); /* PLAT_PQ_SHELL_SetPictureQuality:
                                         * SendSetCmd image {1,a,b,0...} */
    int (*set_video_decoder)(int index, int value); /* Hal_PQ_VideoDecoder */
    int (*set_rgb_only)(int on);        /* Hal_PQ_SetRGBOnlyMode */
    int (*set_saturation_raw)(int value); /* Hal_PQ_SetSaturation(+Sub) */
    int (*set_color_compensation)(int value); /* Hal_PQ_SetColorCompensation */
    int (*set_picture_mode_raw)(int mode); /* Hal_PQ_SetPictureMode direct */
    int (*apply_hdr_tail)(int timing, int picmode); /* PQF/PCF HDR tail */
    int (*apply_sdr_tail)(int timing, int picmode); /* common tail, SDR DC curves */
} oa_plat_pq_iface;

/* launcher.db — settingsDB LauncherItem read adapter. Published by
 * mod_settings. The list must be released with oa_launcher_db_free; the
 * service owns the database path. Parent filtering and the deleted/out-of-sync
 * gates match SqliteLauncherDatabaseAdapter::getLauncherItemsByParentId. */
#define OA_SVC_LAUNCHER_DB "launcher.db"
struct oa_launcher_list;
/* Borrowed view; strings point into the list and last until release(). */
struct oa_launcher_row_view {
    int32_t id,parent_id,order_index,item_type;
    uint8_t is_deleted,is_featured,is_out_of_sync,is_delete_disabled;
    const char *application_name,*thumb_file_name,*menu_string_id;
    const char *application_url,*thumb_url;
};
typedef struct {
    /* The list stays opaque to the control plane; the module allocates it and
     * release() frees it. format() writes one "id=... name=..." line. */
    int (*read_all)(struct oa_launcher_list **out);
    int (*read_parent)(int32_t parent_id,int include_deleted,
        int include_out_of_sync,struct oa_launcher_list **out);
    size_t (*count)(const struct oa_launcher_list *list);
    int (*get)(const struct oa_launcher_list *list,size_t index,
        struct oa_launcher_row_view *out);
    int (*format)(const struct oa_launcher_list *list,size_t index,
        char *buf,size_t cap);
    void (*release)(struct oa_launcher_list *list);
} oa_launcher_db_iface;

/* settings.lnb v1 — read-only settingsDB LNBTable companion, same
 * settings provider/hold lifetime as settings.hotel. Loop-thread
 * only; hold the service through every call and release() every
 * list from read_all(). read_all() opens the configured settingsDB
 * read-only (no vendor syncMixTypeTable schema repair) and returns
 * a negative errno on failure. count()/get()/get_with_id() operate
 * only on a held list: invalid arguments return -EINVAL, while
 * get_with_id() otherwise returns the vendor error word
 * OA_LNB_ERR_OK (0) on a hit or OA_LNB_ERR_NOT_FOUND (6) on a miss. */
#define OA_SVC_SETTINGS_LNB "settings.lnb"
typedef struct {
    int (*read_all)(struct oa_lnb_list **out);
    size_t (*count)(const struct oa_lnb_list *list);
    int (*get)(const struct oa_lnb_list *list, size_t index,
               oa_lnb_info *out);
    int (*get_with_id)(const struct oa_lnb_list *list, int32_t id,
                       oa_lnb_info *out);
    void (*release)(struct oa_lnb_list *list);
} oa_settings_lnb_iface;

/* settings.lnb v2 — gated persistence appended to the v1 prefix.
 * write_all() replaces LNBTable transactionally (see
 * oa_lnb_db_write_all) and flush() writes a held list only when
 * its dirty flag is set (returns 1 without touching the DB when
 * clean, 0 after a successful write with dirty cleared — the
 * vendor wrapper's clear branch is dead against its storage
 * layer's always-0 return, documented deviation). Both return
 * positive errno values (ENODEV unpublished, EROFS while
 * settings.readonly=1, EINVAL on bad arguments) and never write
 * in read-only mode. Lookup with minimum version 1 still works. */
typedef struct {
    oa_settings_lnb_iface base;
    int (*write_all)(const oa_lnb_info *rows, size_t count);
    int (*flush)(struct oa_lnb_list *list);
} oa_settings_lnb_iface_v2;

/* settings.satellite v1 — read-only settingsDB SatTable companion,
 * same settings provider/hold lifetime as settings.hotel.
 * Loop-thread only; hold the service through every call and
 * release() every list from read_all(). read_all() returns a
 * negative errno on failure. get_at_index() mirrors
 * SatelliteConfiguration::getSatelliteAtIndex: OA_SAT_ERR_OK (0)
 * on a hit, OA_SAT_ERR_BAD_INDEX (7) out of range with *out
 * untouched, -EINVAL on null arguments. id_at() returns the
 * row m_id or -1 out of range (vendor template default). */
#define OA_SVC_SETTINGS_SATELLITE "settings.satellite"
typedef struct {
    int (*read_all)(struct oa_satellite_list **out);
    size_t (*count)(const struct oa_satellite_list *list);
    int (*get_at_index)(const struct oa_satellite_list *list,
                        int32_t index, oa_satellite_info *out);
    int32_t (*id_at)(const struct oa_satellite_list *list,
                     size_t index);
    void (*release)(struct oa_satellite_list *list);
} oa_settings_satellite_iface;

/* settings.satellite v2 — gated persistence appended to the v1
 * prefix. write_all() replaces SatTable transactionally (see
 * oa_satellite_db_write_all); flush() writes a held list only
 * when dirty (1 without DB access when clean, 0 after a
 * successful write with dirty cleared — documented deviation
 * from the vendor dead dirty-clear branch). Both return
 * positive errno (ENODEV/EINVAL/EROFS while
 * settings.readonly=1, checked before any DB access). */
typedef struct {
    oa_settings_satellite_iface base;
    int (*write_all)(const oa_satellite_info *rows, size_t count);
    int (*flush)(struct oa_satellite_list *list);
} oa_settings_satellite_iface_v2;

/* settings.transponder v1 — read-only settingsDB SatTxTable and
 * SatOADTxTable companion, same settings provider/hold lifetime
 * as settings.hotel. Loop-thread only; hold the service through
 * every call and release() every list. read_all/read_oad_all
 * return negative errno on failure. get_with_id mirrors
 * TransponderConfiguration::getTransponderWithId (error 4 miss,
 * output untouched); oad_get_with_satellite_id returns the
 * matching index or -1. */
#define OA_SVC_SETTINGS_TRANSPONDER "settings.transponder"
typedef struct {
    int (*read_all)(struct oa_transponder_list **out);
    int (*read_oad_all)(struct oa_transponder_list **out);
    size_t (*count)(const struct oa_transponder_list *list);
    int (*get_with_id)(const struct oa_transponder_list *list,
                       int32_t id, oa_transponder_info *out);
    ssize_t (*oad_get_with_satellite_id)(
        const struct oa_transponder_list *list, int32_t satellite_id,
        oa_transponder_info *out);
    void (*release)(struct oa_transponder_list *list);
} oa_settings_transponder_iface;

/* settings.transponder v2 — gated persistence appended to the
 * v1 prefix. write_all() replaces SatTxTable transactionally;
 * flush() writes a held main list only when dirty (1 clean
 * without DB access, 0 after write with dirty cleared);
 * write_oad_all() replaces SatOADTxTable unconditionally
 * (vendor OAD wrappers have no dirty gate). All return positive
 * errno (ENODEV/EINVAL/EROFS while settings.readonly=1,
 * checked before any DB access). */
typedef struct {
    oa_settings_transponder_iface base;
    int (*write_all)(const oa_transponder_info *rows, size_t count);
    int (*flush)(struct oa_transponder_list *list);
    int (*write_oad_all)(const oa_transponder_info *rows, size_t count);
} oa_settings_transponder_iface_v2;

/* service.list v1 — read-only settingsDB broadcast-service inventory.
 * Published by mod_service_db. The snapshot is immutable while the service is
 * held; it preserves the vendor tables' row order and raw fields, not the
 * later service-list filters, LCN sorting, tuner or EPG state. */
#define OA_SVC_SERVICE_LIST "service.list"
typedef struct {
    const struct oa_service_list *(*snapshot)(void);
    int (*format)(const struct oa_service_list *list,size_t index,
        char *buf,size_t cap);
} oa_service_list_iface;

/* tuner/epg/pvr v1 — project-internal broadcast contracts. No production
 * backend is shipped yet; the host fixture exercises the interfaces. */
#define OA_SVC_TUNER "tuner"
#define OA_SVC_EPG "epg"
#define OA_SVC_EPG_INGEST "epg.ingest"
/* Optional event image for the EPG synopsis (record 102 eventImage
 * 62,299..382,479). The vendor ImageHelper::displayEventImage tries
 * EnhancedServiceEvent::getImage and falls back to the service image; this
 * project boundary carries straight RGBA, borrowed for the call. */
#define OA_SVC_EPG_IMAGE "epg.image"
#define OA_SVC_PVR "pvr"
/* Optional recording metadata for the stock PVR row indicators. Published by a
 * backend that can supply it; absent means the row icons stay hidden. */
#define OA_SVC_PVR_META "pvr.meta"
/* Optional disk statistics for the PVR space labels. Absent means the labels
 * are not painted (the vendor gates them on a nonzero total). */
#define OA_SVC_PVR_STATS "pvr.stats"
#define OA_SVC_CHANNELS "channels"

/* tuner.select — gated replacement for TunerManager's display-select effects.
 * Published by mod_source only when source.tuner_select_effects=1. display()
 * runs the pure injected-effects model and returns 0 (ran or cleanly
 * rejected), -2 when disabled or -EINVAL for null arguments. state() copies
 * the replacement EASI effect state. The model itself performs no device,
 * HAL, decode or UI I/O. v2 adds sink_status(): the optional real consumer's
 * applied/unsupported counters (-2 when source.tuner_select_sink is off). */
#define OA_SVC_TUNER_SELECT "tuner.select"
typedef struct {
    int (*display)(const oa_tuner_select_inputs *in,
                   oa_tuner_select_result *out);
    int (*state)(oa_easi_effects_state *out);
    int (*sink_status)(oa_easi_sink_state *out); /* v2 */
} oa_tuner_select_iface;

/* video.mute — real main-video mute from the recovered plat_drm_set_mute
 * chain (DRM ioctl 0xc00c6455). Published by mod_source when
 * source.video_mute=1. set_hidden(1) hides/mutes the video, 0 restores it;
 * state() reports the last accepted transaction. No scanout proof. */
#define OA_SVC_VIDEO_MUTE "video.mute"
typedef struct {
    int (*set_hidden)(int on);
    int (*state)(oa_video_mute_state *out);
} oa_video_mute_iface;

/* ui.anim — recovered list/dialog animation. Published by mod_ui_anim.
 * set_enabled only writes the flag. start() reads ui.clock and rejects a
 * duration below 1. sample() is the timer update and accepts an explicit now.
 * v3 appends fault(). start() can return 0 before the owned kick arms the
 * 10 ms timer. After the host dispatches that kick, fault() is 0, or EAGAIN
 * when the timer table was full. v1 and v2 callers keep the prefix. */
#define OA_SVC_UI_ANIM "ui.anim"
typedef struct {
    int (*set_enabled)(int on);
    int (*enabled)(void);
    int (*start)(int id, int kind, const oa_anim_rect *from, const oa_anim_rect *to,
                 uint32_t duration, uint32_t *started);
    int (*cancel)(int id);
    int (*finalise)(int id);
    int (*sample)(uint32_t now);
    int (*get)(int id, int *kind, oa_anim_rect *rect, float *eased, uint32_t *started,
               uint32_t *duration);
    int (*bind)(oa_anim_fn fn, void *ud);
    /* Text slide, v2: AnimationHelper calculateSlidingDuration/calculateSlidingMargin
     * (pause 800 ms, speed 50, x1000). duration_ms may be fractional; margin is in pixels. */
    float (*slide_duration)(int distance);
    int (*slide_margin)(uint32_t elapsed_ms, float duration_ms, int distance, int reverse);
    /* v3. 0 when the cadence timer is armed or not yet attempted. EAGAIN when
     * the queued kick could not allocate it. -1 when the service is down. */
    int (*fault)(void);
} oa_ui_anim_iface;

/* ui.portal — measured home layout. Published by mod_ui_vendor.
 * hit() uses the same rectangles paint uses. screen 0 is the portal and
 * screen 1 is the one selected tile. */
/* ui.portal v1 is hit/activate_at/screen. v2 appends menu_action; v1
 * consumers receive the same prefix and continue to work. */
#define OA_SVC_PORTAL "ui.portal"
typedef struct {
    int (*hit)(int x, int y, int *band, int *index);
    int (*activate_at)(int x, int y);
    int (*screen)(void);
    /* Apply a JSON menu action. The vendor skin implements open:<screen>,
     * setting:<key> (focus the sub-launcher card) and set:<key>=<value>.
     * Unknown verbs return ENOTSUP; dynamic value lists return ENOTSUP until
     * their firmware source is decoded. The action string is data, not a
     * remote protocol. */
    int (*menu_action)(const char *action);
} oa_portal_iface;

/* input — remote frames. Published by mod_ir.
 * feed() is the UART parser. An empty ir.device leaves the port closed.
 * device_open() is 1 only while that port's fd is held. */
#define OA_SVC_INPUT "input"
typedef struct {
    int (*feed)(const uint8_t *bytes, size_t n);
    int (*device_open)(void);
} oa_input_iface;

/* source — input switching via the vendor VIN HAL. Published by mod_source. */
#define OA_SVC_SOURCE "source"
typedef struct {
    int (*select_type)(int type); /* 0 = switched, -2 = disabled by config */
    int (*current_type)(void);
    int (*is_available)(void);
    /* Read-only diagnostic: vendor DRM ids plus the current V4L2Info (4
     * words) and FdCommon (9 words). Does not open a device or switch. */
    int (*diag)(int *drm_dev, int *plane, unsigned *info4, unsigned *fd9);
    /* v2: read-only HDMI RX video status from GET 0xa00967.
     * 1 = active signal, 0 = lost/no signal, -1 = unavailable or disabled by
     * source.vin_status. The caller owns the poll cadence; this method never
     * switches a source or selects a tuner. */
    int (*video_status)(void);
    /* v3: gated CEC 0x9D inactive-source fallback. Connects DTV and selects
     * the active channel-list position through OA_SVC_CHANNELS, falling back
     * to the stored OA_SVC_SERVICE_LIST rows, then OA_SVC_TUNER. Returns 0,
     * -2 when disabled, or a negative error. The caller must only invoke it
     * while an external source is displayed. source.inactive_fallback=1 is
     * required. */
    int (*inactive_source)(int saved_position);
    /* v4: detected signal format for the current input (type must
     * equal current_type). w/h out-params = active pixels from
     * live RX syncinfo, fps_x100 = refresh*100, hdr = 1 when HDR
     * (extra-info) is present. 0 ok, -1 unavailable/not current. */
    int (*signal_info)(int type, int *w, int *h, int *fps_x100, int *hdr);
    /* v5: pause/resume watcher-driven acquisition (RX-edge refetch,
     * crop relatch, HDR retry) while the user browses the input
     * list. Synchronous selects still acquire normally; a latched
     * RX edge is processed on release. 0 ok, -1 unavailable. */
    int (*set_acquire_hold)(int hold);
} oa_source_iface;

/* network — connectivity state for the Netwerk settings tab
 * (IPMultipleDeviceSettingsDialog). State values mirror the vendor
 * NETWORK_TYPE selection: 0 wired, 1 wireless, 2 wifi-direct,
 * 3 disabled. device_type returns included devices only (the vendor
 * filters per-device by availability predicates at dialog build).
 * No hardware backend yet: state is configuration-driven. */
#define OA_SVC_NETWORK "network"
typedef void (*oa_network_event_fn)(void *ud, uint32_t cmd, int32_t a,
                                    int32_t b, const char *s);
typedef struct {
    int (*state)(void);
    int (*set_state)(int state);    /* 0 ok, -1 invalid value */
    int (*device_count)(void);
    int (*device_type)(int i);      /* 0/1/2 by type, -1 out of range */
    int (*wifi_available)(void);
    int (*any_profile_saved)(void);
    int (*wps_available)(void);
    int (*wake_on_enabled)(void);
    int (*wake_on)(void);
    int (*set_wake_on)(int on);     /* 0 ok, -1 invalid value */
    /* v2: PLAT_PRIVCTRL_BWL HAL flows over libnpc (no HAL -> -ENODEV).
     * scan_results copies vendor 196-byte daemon records sorted by
     * descending RSSI (int32 at record+0), like the vendor sort. */
    int (*scan_start)(void);
    int (*scan_count)(unsigned *num_out);
    int (*scan_results)(void *buf, size_t len);
    int (*connect_ap)(const void *cred132);
    int (*is_up)(int *up_out);
    /* v3: remaining BWL ops (link status, connected info, credential,
     * supplicant auth, disconnect, presence, WPS start/connect,
     * AP-mode credential set). Same -ENODEV/-EIO conventions. */
    int (*link_status)(int *status_out);
    int (*connected_info)(void *buf, size_t len, uint32_t *out_len);
    int (*credential)(void *buf1, size_t cap1, void *buf2, size_t cap2,
                      uint32_t *len1_out, uint32_t *len2_out);
    int (*sup_auth_status)(int *status_out);
    int (*disconnect)(void);
    int (*is_present)(int *present_out, char *name, size_t name_len);
    int (*wps_start)(int type, const char *pin, uint32_t *pin_out);
    int (*wps_connect_pb)(const char *a, char *out, size_t out_len);
    int (*wps_connect_pin)(const char *a, const char *b, int c, char *out,
                           size_t out_len);
    int (*set_ap)(const void *blob1, uint32_t len1, const void *blob2,
                  uint32_t len2);
    /* v4: daemon event registration (CB server cmds 1..4, see
     * network_bwl.h). fn may be NULL to unregister. 0 ok, -ENODEV
     * when the event server cannot be created. */
    int (*register_event)(oa_network_event_fn fn, void *ud);
    /* v5: WPS session state (local-call driven; daemon event-code
     * mapping for cmd 4 is not modeled, raw events still forward to
     * the registered callback). States: 0 idle, 1 PBC active,
     * 2 PIN active. */
    int (*wps_stop)(void);
    int (*wps_state)(void);
    uint32_t (*wps_last_pin)(void);
} oa_network_iface;

/* bluetooth — EASIBluetoothInterface surface used by
 * BluetoothDeviceSelectDialog: per-mode enabled prefs (0 audio link,
 * 1 remote), paired/discovered device names. v1 connect/disconnect
 * return -ENODEV without a HAL-known paired address; v2 below drives
 * the libbsa HAL directly. */
#define OA_SVC_BLUETOOTH "bluetooth"
typedef struct {
    int (*audio_link_enabled)(void);
    int (*set_audio_link_enabled)(int on);
    int (*remote_enabled)(void);
    int (*set_remote_enabled)(int on);
    int (*paired_count)(int mode);
    int (*paired_name)(int mode, int i, char *buf, size_t len);
    int (*discovered_count)(void);
    int (*discovered_name)(int i, char *buf, size_t len);
    int (*connect)(int mode, int i);
    int (*disconnect)(int mode, int i);
} oa_bluetooth_iface;

/* v2 retains the exact v1 prefix. libbsa-backed discovery/pairing.
     * start_discovery clears the discovered list (vendor
     * clearDiscoveredDevicesDB) and fills it via HAL callbacks;
     * -ENODEV when libbsa is unavailable. pair_discovered bonds the
     * discovered address and appends it to the mode's paired list.
     * connect uses av_open (mode 0) / hh_open (mode 1) only when a
     * paired address is known (HAL-paired), else -ENODEV. */
typedef struct {
    oa_bluetooth_iface base;
    int (*start_discovery)(int mode);
    int (*stop_discovery)(void);
    int (*pair_discovered)(int i);
} oa_bluetooth_iface_v2;

/* audio_source — the recovered ICE_AudioStart external-source branch.
 * Published by mod_audio_source. select_source takes an ICE_DeviceSource
 * (0..55), not a video source type. -2 means disabled by audio.source_enable. */
#define OA_SVC_AUDIO_SOURCE "audio_source"
typedef struct {
    int (*select_source)(int device_source);
    /* Bronlijst/VIN video source type -> ExternalAVSourceManager audio device.
     * TV (0) and unsupported types return -1; no HAL call is made. */
    int (*select_video_type)(int video_type);
    int (*current_source)(void);
    int (*is_available)(void);
    /* v2: lineout-from-headphone toggle (ICE_SoundControlSetLineout-
     * FromHeadphone via the NovoSoundSettings/EASI chain, persisted
     * best-effort through the settings service). Nonzero = on.
     * set returns 0 (applied or already-desired shortcut) or -2 when
     * disabled; get writes 0/1 to *out (0 ok, -1 without a context).
     * v1 callers only use the prefix above. */
    int (*set_lineout_headphone)(int on);
    int (*get_lineout_headphone)(int *out);
    /* v3: sound-output selection (ICE_SoundControlSetSoundOutputMode):
     * 0=TV, 1=SPDIF, 2=HDMI ARC, 3=HEADPHONE, 4=LINEOUT — the Geluid
     * enum persisted as m_sound_output_mode. set returns 0, -1 on a
     * bad value, -2 when disabled; get writes the value to *out. */
    int (*set_sound_output)(int mode);
    int (*get_sound_output)(int *out);
} oa_audio_source_iface;

#endif /* OPENAURORA_SERVICES_H */

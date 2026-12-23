/* mod_ui_omarchy — native OmarchyTV workspace shell over ui.engine.
 *
 * Visual/behavioural reference: the browser OmarchyTV app in
 * launcher/omarchy (top bar with five workspaces and a clock, workspace 1
 * with a status terminal and dock, workspaces 2-5 with input/app/system
 * panels). This module reproduces that structure with native canvas draws
 * only: no browser, webview, HTML/CSS/JS runtime or web app is started.
 *
 * The skin owns its screens and key semantics and draws only through
 * ui.engine. The vendor skin remains the fallback.
 */
#include <math.h>
#include <arpa/inet.h>
#include <dirent.h>
#include <errno.h>
#include <ifaddrs.h>
#include <net/if.h>
#include <pthread.h>
#include <fcntl.h>
#include <sched.h>
#include <signal.h>
#include <sys/wait.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/socket.h>
#include <sys/stat.h>
#include <time.h>
#include <unistd.h>

#include "openaurora/boot_screen.h"
#include "openaurora/canvas.h"
#include "openaurora/channels.h"
#include "openaurora/events.h"
#include "openaurora/font_bitmap.h"
#include "openaurora/font_draw.h"
#include "openaurora/font_pack.h"
#include "openaurora/font_text.h"
#include "openaurora/lua_skin.h"
#include "openaurora/module.h"
#include "openaurora/hdmi_switch.h"
#include "openaurora/services.h"
#include "openaurora/picture_config.h"
#include "openaurora/ttf_font.h"
#include "openaurora/wp_intro.h"
#include "openaurora/ui_anim.h"
#include "openaurora/ui_engine.h"
#include "openaurora/ui_omarchy.h"
#include "logo_glyph.h"

enum {
    SCREEN_HOME = 0,
    SCREEN_SOURCES = 1,
    SCREEN_APPS = 2,
    SCREEN_SETTINGS = 3,
    SCREEN_ABOUT = 4,
    SCREEN_CHANNELS = 5,
    SCREEN_TROUBLE = 6,
    SCREEN_NETWORK = 7,
    SCREEN_PICTURE = 8,
    SCREEN_CINEMARCHY = 9
};
/* Cinemarchy sources (declared here: stream_play's live/resume
 * heuristic references them). */
enum { CINE_SRC_DHH, CINE_SRC_LIVE, CINE_SRC_IPTV, CINE_SRC_STREAM,
       CINE_SRC_QUEUE, CINE_SRC_TOOLS, CINE_SRC_PC, CINE_SRC_DEMO,
       CINE_SRC_COUNT };
static const char *CINE_SRC_NAMES[CINE_SRC_COUNT] = {
    "@dhh37", "Live TV", "IPTV", "Streaming", "Queue", "Player & tools",
    "PC media", "Open movies"
};
#define HOME_TILES 6
#define APP_ROWS 21
#define APP_COLS 7
#define SOURCE_ROWS 9
#define SOURCE_COLS 4
#define SETTINGS_ROWS 20
#define BAR_H 52
#define ZONE_CONTENT 0
#define ZONE_BAR 1

/* Theme colours are the browser OmarchyTV palettes (data.js). */
struct om_theme {
    const char *name;
    int bg[3], panel[3], panel2[3];
    int fg[3], bright[3], dim[3];
    int accent[3], accent2[3];
    int green[3], red[3], yellow[3];
};

static const struct om_theme THEMES[] = {
    { "last-horizon",
      {12,11,12}, {9,8,9}, {24,22,24}, {250,252,251}, {226,221,220}, {88,78,81},
      {181,151,144}, {196,216,226}, {135,169,176}, {195,139,123}, {107,94,115} },
    { "tokyo-night",
      {26,27,38}, {19,20,28}, {36,40,59}, {169,177,214}, {192,202,245}, {86,95,137},
      {122,162,247}, {173,142,230}, {158,206,106}, {247,118,142}, {224,175,104} },
    { "catppuccin",
      {30,30,46}, {22,22,34}, {49,50,68}, {205,214,244}, {205,214,244}, {108,112,134},
      {137,180,250}, {245,194,231}, {166,227,161}, {243,139,168}, {249,226,175} },
    { "gruvbox",
      {40,40,40}, {30,30,30}, {60,56,54}, {212,190,152}, {212,190,152}, {124,111,100},
      {125,174,163}, {211,134,155}, {169,182,101}, {234,105,98}, {216,166,87} },
    { "nord",
      {46,52,64}, {34,39,48}, {59,66,82}, {216,222,233}, {216,222,233}, {102,112,128},
      {129,161,193}, {180,142,173}, {163,190,140}, {191,97,106}, {235,203,139} },
    { "everforest",
      {45,53,59}, {33,39,44}, {52,63,68}, {211,198,170}, {211,198,170}, {79,88,94},
      {127,187,179}, {214,153,182}, {167,192,128}, {230,126,128}, {219,188,127} },
    /* Cumulus palette from pinned upstream omarchy_themes.json
     * (MIT, Erik Johansson); bg/panel/panel2 = background/
     * dark_background/lighter_background (tokyo-night convention). */
    { "cumulus",
      {25,62,88}, {20,55,79}, {37,75,103}, {238,226,204}, {250,243,230}, {201,194,182},
      {119,186,243}, {247,160,211}, {169,201,114}, {255,142,124}, {235,207,112} },
};
#define THEME_COUNT ((int)(sizeof THEMES / sizeof THEMES[0]))

/* Bundled theme wallpapers (tools/re/make_wallpapers.py generates
 * wp<N>.rgba + dim variants from the snapshot WebPs; order must match
 * the converter's EXPECTED list). */
static const struct { const char *theme, *name, *asset; } WALLPAPERS[] = {
    { "last-horizon", "eyes-wide", "wp0" },
    { "tokyo-night", "liftoff-sunset", "wp1" },
    { "catppuccin", "catppuccin-mocha", "wp2" },
    { "gruvbox", "gruvbox-plain", "wp3" },
    { "nord", "nord-frost", "wp4" },
    { "everforest", "everforest-forest", "wp5" },
    { "cumulus", "cloud-town-path", "wp6" },
    { "cumulus", "cottage", "wp7" },
    { "cumulus", "airship", "wp8" },
    { "cumulus", "lighthouse", "wp9" },
};
#define WP_COUNT ((int)(sizeof WALLPAPERS / sizeof WALLPAPERS[0]))
#define WP_DIM_PERCENTS 3 /* 0%, 25%, 50% */

enum { DOCK_TV = 0, DOCK_APP, DOCK_SOURCES, DOCK_APPS, DOCK_SETTINGS, DOCK_ABOUT };
struct dock_entry {
    int kind;
    int app;
    char name[64];
    char sub[32];
};

/* Rasterized-string cache: most launcher text is static across
 * paints, so cache the rasterized RGBA buffer per (font,line,ink)
 * instead of calloc+rasterize+free on every paint. Buffers are
 * natural-size; scaling still happens at blit time. */
#define TEXT_CACHE_MAX 96
#define TEXT_CACHE_MAX_BYTES (8u * 1024u * 1024u)
struct text_cache_entry {
    const struct oa_bitmap_font *font;
    char *line;
    uint8_t ink[4];
    unsigned char *buf;
    int w, h;
    uint64_t age;
};

/* Focus-highlight glide: interpolated rect per focus family. */
enum { GLIDE_BAR = 0, GLIDE_DOCK, GLIDE_APPS, GLIDE_SOURCES,
       GLIDE_SETTINGS, GLIDE_PICTURE, GLIDE_COUNT };
/* Focus glides use oa_glide from ui_anim.h (see glide_rect). */

struct ctx {
    const oa_host_api *api;
    const oa_ui_engine_iface *d;
    const oa_lua_iface *lua;
    oa_omarchy_state *state;
    int active;
    int suspended;
    int shot_active; /* off-screen capture sequence: paint() suppressed */
    /* Multi-frame shot state (heap snap/state persist across ticks). */
    FILE *shot_file;
    uint8_t *shot_buf, *shot_out; /* full-res capture + optional downscale */
    size_t shot_full, shot_bytes; /* full frame / written frame bytes */
    int shot_fw, shot_fh, shot_w, shot_h, shot_left;
    uint32_t shot_timer;
    char shot_path[200], shot_part[208];
    void *shot_snap, *shot_state; /* struct shot_snap / oa_omarchy_state */
    uint32_t removed, changed, src_key, goto_key, pwr_key;
    uint64_t rebind;
    uint32_t clock_timer;
    uint64_t volume_timer;
    int volume, mute;
    int volume_show, volume_value, overlay_mute;
    int screen;
    int zone;       /* ZONE_CONTENT or ZONE_BAR */
    int bar_focus;  /* 0 logo, 1..5 workspace */
    int focus;      /* dock focus 0..HOME_TILES-1 */
    int theme;
    int source_focus;
    int app_focus;
    int app_total;
    int app_n;
    char apps[APP_ROWS][64];
    struct dock_entry dock[HOME_TILES];
    int dock_n;
    int settings_focus;
    int cine_src;       /* Cinemarchy source 0..3 (transient) */
    int cine_pane;      /* Cinemarchy pane: 0 sources, 1 item list */
    int cine_sel;       /* Cinemarchy item selection */
    int cine_off;       /* Cinemarchy first visible item */
    char cine_grp[32];  /* IPTV group filter (""=ALL, "FAV"=favourites) */
    int kb_open, kb_row, kb_col, kb_target; /* generic OSK (transient) */
    int kb_layer, kb_shift, kb_caps;        /* OSK layer + shift state */
    unsigned kb_len;
    char kb_text[256];
    char kb_title[48];
    int trouble_focus;  /* 0 reactivate network, 1 reset Miracast,
                           2 failsafe to stock */
    int trouble_armed;  /* Failsafe confirm state */
    /* Network page: cached BWL scan list + password keyboard state. */
    unsigned net_scan_n;
    char net_ssid[12][40];
    int net_rssi[12];
    int pic_focus;      /* Picture page row 0..8 */
    int net_focus;      /* 0..net_scan_n-1 APs, then rescan/WPS/disconnect */
    int net_kb_open;
    int net_kb_row, net_kb_col;
    char net_kb_ssid[40];
    char net_kb_pass[64];
    unsigned net_kb_len;
    char net_msg[96];
    int font_on, title_on, small_on;
    struct oa_font_pack pack;
    struct oa_bitmap_font font, title_font, small_font;
    unsigned char *font_data, *title_data, *small_data;
    oa_ttf_font *ttf_body, *ttf_title, *ttf_small; /* when ui.omarchy.ttf set */
    /* ABI 3 quiesce: cached skin state is detached and freed by a sched slice. */
    uint32_t cleanup_task;
    oa_omarchy_state *cleanup_state;
    unsigned cleanup_delay_ms;
    oa_omarchy_state saved;
    int have_saved;
    /* Long-press tile menu (reference LONG_OK_MS=600): OK press on an
     * app/TV tile starts the timer; release before it launches, expiry
     * opens Move/Hide/Cancel. */
    uint64_t long_timer;
    unsigned long_ms;
    int press_active, press_opened, press_id, press_kind;
    int press_origin;        /* 0 home dock, 1 apps */
    char press_name[64];
    int menu_open, menu_sel;
    int menu_origin;         /* 0 home dock, 1 apps */
    char menu_title[64];
    /* Generic list modal (Omarchy menu / theme picker / wallpaper
     * picker), opened from the bar logo button. */
    int lm_open, lm_sel, lm_kind; /* 0 omarchy, 1 themes, 2 wallpaper,
                                   * 3 lua widgets, 4 lua widget detail */
    int lm_detail;           /* pane index shown by kind 4 */
    uint64_t last_input_ms;
    uint64_t slow_paint_last_ms;
    struct text_cache_entry text_cache[TEXT_CACHE_MAX];
    int text_cache_n;
    size_t text_cache_bytes;
    uint64_t text_cache_tick;
    int saver_on;
    uint64_t saver_start_ms; /* saver on-time (fade-in + phase) */
    uint32_t saver_timer;    /* 30 fps paint while video saver runs */
    int saver_fading;        /* fade-out in progress (deadline below) */
    uint64_t saver_fade_deadline_ms;
    char lm_title[48];
    /* Every wallpaper plus Follow theme, Plain and dimming must fit. */
    struct lm_item {
        char label[48];
        char right[24];
        int arg;
    } lm_items[WP_COUNT + 3];
    int lm_n;
    /* Arrange (Move): order snapshot for Back-cancel, pinned order
     * lives in state.order while moving. */
    int arrange, arrange_origin;
    char arrange_name[64];
    char snap_order[OA_OMARCHY_ORDER_MAX][64];
    int snap_order_n, snap_focus;
    int show_hidden;         /* apps screen lists hidden apps instead */
    /* Boot screen (common/boot_screen script, painted here): active
     * while playing/fading; timer drives ~30fps frames. */
    int boot_active, boot_fading, boot_entered_once;
    uint32_t boot_timer;
    uint64_t boot_start_ms, boot_fade_ms, boot_hidden_ms;
    oa_boot_script boot;
    unsigned char *boot_bg; /* pre-rendered bg+scanlines, W*H*4 RGBA */
    int boot_slow_logged;
    int boot_tick_ms;    /* current boot timer period (33 or 100) */
    int boot_fast_frames; /* consecutive fast frames while slowed */
    unsigned boot_sig; /* last painted boot-frame signature */
    volatile int *boot_net_state; /* heap [up,done]; leaked by design
                                     * (probe thread may outlive ctx) */
    /* Theme/wallpaper crossfade (upstream 250ms wallpaper transition):
     * prev theme index + prev resolved asset, alpha-ramped incoming
     * wallpaper in a scratch buffer, palette lerped over the fade. */
    int fade_active, fade_prev_theme, fade_p, theme_seen, last_theme;
    uint32_t fade_timer;
    uint64_t fade_start_ms;
    /* Screen-enter fade: UNIFORM_ONLY alpha ramp over 180 ms at
     * screen changes (detected in paint_frame). */
    uint32_t anim_timer;
    uint64_t screen_fade_start_ms;
    oa_glide glides[GLIDE_COUNT];
    uint64_t frame_now_ms; /* paint_frame entry time (fade sampling) */
    float frame_alpha;     /* screen-fade alpha for this frame */
    int screen_fade_active;
    int last_painted_screen;
    char fade_prev_wp[32], wp_last[32];
    int wp_last_valid;
    unsigned char *wp_scratch;
    size_t wp_scratch_len;
    unsigned char *wp_dim_buf; /* cached runtime-dimmed wallpaper */
    size_t wp_dim_len;
    char wp_dim_key[48];       /* "<asset>#<level>" of wp_dim_buf */
    /* Wallpaper intro clip (wp_intro): playing for intro_asset. */
    oa_wp_intro *intro;
    unsigned intro_seq;
    int intro_logged;
    char intro_asset[32];
    pid_t miracast_pid; /* oa-miracast helper while WiDi source */
    pid_t stream_pid; /* oa-stream helper while playing a pane action */
    char stream_err[96]; /* last playback failure toast (transient) */
    uint32_t stream_err_timer;
    char stream_url[320]; /* current stream URL (resume key) */
    int stream_live;      /* live source: no resume capture/seek */
    int stream_prev_type; /* watched source type before stream (restore on stop) */
    int panel_yield; /* Cobalt owns fb1: paint() presents suppressed */
    uint32_t intro_timer;
    uint64_t intro_start_ms;
    uint64_t intro_ready_ms; /* first presented frame (fade clock) */
    uint32_t intro_dur_ms; /* expected clip duration for the fade-in ramp */
    int source_external; /* external VIN source showing; UI transparent */
    int sleep_sec;       /* stock sleep timer seconds remaining, 0 = off */
    int net_mode;        /* network (display-off) mode active: paint/clock suppressed, first key wakes */
    int acquire_held;    /* source watcher hold currently requested by UI */
    int tv_active;       /* TV tuner viewing (fullscreen path) */
    int source_nosignal; /* external source unlocked: show dialog */
    int prev_source_nosignal; /* flip forces one repaint (marker state) */
    uint64_t nosignal_since_ms; /* no-signal dialog shown since (0 = none) */
    int source_overlay_show;
    int source_overlay_type;
    uint32_t source_overlay_timer;
    int quick_show; /* quick-settings side pane over watching source */
    int quick_side; /* 0 = left pane, 1 = right pane */
    int quick_focus;
    int panel_opacity;              /* panel fill opacity percent (default 80) */
    int time24;                     /* 1 = 24-hour clock, 0 = 12-hour */
    int tz_idx;                     /* timezone list index (0 = Auto) */
    int set_step;                   /* settings row pitch (scroll viewport) */
    int set_first;                  /* first visible settings row */
    int set_vis;                    /* visible settings row count */
    char lang[8];                   /* current locale code ("eng") */
    int lang_idx;                   /* index into i18n locale list, -1 = default */
    int lang_resolved;
    char tr_ring[16][192];          /* tr() scratch ring (sync use only) */
    int tr_ring_pos;
    int ext_clock_logged; /* one log when the idle clock skips present */
    /* TV channel selection from the runtime active list or stored service DB. */
    int channel_pick;
    int channel_sel;
    uint32_t channel_handle;
    int64_t channel_number;
    char channel_name[OA_CHANNEL_NAME_MAX];
};
static const oa_ui_skin g_skin;
static void paint(struct ctx *c);
static void cine_open(struct ctx *c);
static void cine_open_src(struct ctx *c, int src);
static int cine_src_from_name(const char *s);
static void boot_start(struct ctx *c);

static int mix(int a, int b, int pct)
{
    return a + (b - a) * pct / 100;
}

/* Panel background fill with configurable opacity (wallpaper
 * shows through at <100%). Falls back to opaque fill when the
 * engine/display has no blend service. */
static void panel_fill(struct ctx *c, int x, int y, int w, int h,
                       int r, int g, int b)
{
    if (c->panel_opacity < 100 && c->d && c->d->fill_rgba &&
        c->d->fill_rgba(x, y, w, h, r, g, b,
                        c->panel_opacity * 255 / 100) == 0)
        return;
    (void)c->d->fill(x, y, w, h, r, g, b);
}

/* --- localisation ----------------------------------------------------
 * Resolution order per string: vendor Dictionary (OA_SVC_I18N,
 * 41 locales, professional stock wording) → built-in table below
 * (Omarchy-specific strings, en/nl/de/fr/es/it) → English literal.
 * tr() copies into a per-ctx ring buffer; use synchronously only
 * (text_at/snprintf within the same expression are fine). */
struct om_str {
    const char *en, *dut, *ger, *fre, *spa, *ita;
};

static const struct om_str om_strings[] = {
    { "Profile", "Profiel", "Profil", "Profil", "Perfil", "Profilo" },
    { "Audio source", "Audiobron", "Audioquelle", "Source audio", "Fuente de audio", "Sorgente audio" },
    { "Colour", "Kleur", "Farbe", "Couleur", "Color", "Colore" },
    { "Backlight", "Achtergrondverlichting", "Hintergrundbeleuchtung", "Rétroéclairage", "Contraluz", "Retroilluminazione" },
    { "Hue", "Kleurtint", "Farbton", "Teinte", "Tono", "Tinta" },
    { "Theme", "Thema", "Thema", "Thème", "Tema", "Tema" },
    { "Source switching", "Bronkeuze", "Quellenumschaltung", "Changement de source", "Cambio de fuente", "Cambio sorgente" },
    { "About", "Over", "Über", "À propos", "Acerca de", "Informazioni" },
    { "native ui.engine shell", "native ui.engine-shell", "native ui.engine-Shell", "shell ui.engine natif", "shell ui.engine nativo", "shell ui.engine nativa" },
    { "Troubleshooting", "Probleemoplossing", "Fehlerbehebung", "Dépannage", "Solución de problemas", "Risoluzione problemi" },
    { "status + recovery", "status + herstel", "Status + Wiederherstellung", "statut + récupération", "estado + recuperación", "stato + ripristino" },
    { "Hidden apps", "Verborgen apps", "Ausgeblendete Apps", "Applications masquées", "Apps ocultas", "App nascoste" },
    { "Reset order", "Volgorde resetten", "Reihenfolge zurücksetzen", "Réinitialiser l'ordre", "Restablecer orden", "Reimposta ordine" },
    { "Text size", "Tekstgrootte", "Textgröße", "Taille du texte", "Tamaño del texto", "Dimensione testo" },
    { "Small", "Klein", "Klein", "Petit", "Pequeño", "Piccolo" },
    { "Large", "Groot", "Groß", "Grand", "Grande", "Grande" },
    { "Extra large", "Extra groot", "Extra groß", "Très grand", "Extra grande", "Extra grande" },
    { "Wallpaper", "Achtergrond", "Hintergrundbild", "Fond d'écran", "Fondo de pantalla", "Sfondo" },
    { "Follow theme", "Thema volgen", "Design folgen", "Suivre le thème", "Seguir el tema", "Segui tema" },
    { "Screensaver after", "Schermbeveiliging na", "Bildschirmschoner nach", "Économiseur après", "Salvapantallas tras", "Salvaschermo dopo" },
    { "Boot screen", "Opstartscherm", "Startbildschirm", "Écran de démarrage", "Pantalla de arranque", "Schermata di avvio" },
    { "at start", "bij opstarten", "beim Start", "au démarrage", "al arrancar", "all'avvio" },
    { "start and wake", "opstarten en wekken", "Start und Wecken", "démarrage et réveil", "arrancar y despertar", "avvio e riattivazione" },
    { "Sound output", "Geluidsuitgang", "Audioausgang", "Sortie audio", "Salida de audio", "Uscita audio" },
    { "TV speakers", "Tv-luidsprekers", "TV-Lautsprecher", "Haut-parleurs TV", "Altavoces del televisor", "Altoparlanti TV" },
    { "SPDIF (optical)", "SPDIF (optisch)", "SPDIF (optisch)", "SPDIF (optique)", "SPDIF (óptico)", "SPDIF (ottico)" },
    { "Headphone", "Koptelefoon", "Kopfhörer", "Casque", "Auriculares", "Cuffie" },
    { "Line out", "Lijnuitgang", "Line-Out", "Sortie ligne", "Salida de línea", "Uscita linea" },
    { "Minimum", "Minimum", "Minimum", "Minimum", "Mínimo", "Minimo" },
    { "Maximum", "Maximum", "Maximum", "Maximum", "Máximo", "Massimo" },
    { "Screen off", "Scherm uit", "Bildschirm aus", "Écran éteint", "Pantalla apagada", "Schermo spento" },
    { "Full", "Volledig", "Vollbild", "Plein", "Completo", "Intero" },
    { "Inputs", "Ingangen", "Eingänge", "Entrées", "Entradas", "Ingressi" },
    { "VIN input", "VIN-ingang", "VIN-Eingang", "Entrée VIN", "Entrada VIN", "Ingresso VIN" },
    { "no VIN slot", "geen VIN-slot", "kein VIN-Slot", "pas d'emplacement VIN", "sin ranura VIN", "nessuno slot VIN" },
    { "No Signal", "Geen signaal", "Kein Signal", "Aucun signal", "Sin señal", "Nessun segnale" },
    { "%s has no signal.", "%s heeft geen signaal.", "%s hat kein Signal.", "%s n'a pas de signal.", "%s no tiene señal.", "%s non ha segnale." },
    { "Check the cable or select another input.", "Controleer de kabel of kies een andere ingang.", "Kabel prüfen oder andere Quelle wählen.", "Vérifiez le câble ou sélectionnez une autre entrée.", "Revise el cable o seleccione otra entrada.", "Controlla il cavo o seleziona un altro ingresso." },
    { "Input: %s", "Ingang: %s", "Eingang: %s", "Entrée : %s", "Entrada: %s", "Ingresso: %s" },
    { "Quick settings · BACK close", "Snelle instellingen · BACK sluiten", "Schnelleinstellungen · BACK schließen", "Paramètres rapides · BACK fermer", "Ajustes rápidos · BACK cerrar", "Impostazioni rapide · BACK chiudi" },
    { "system", "systeem", "System", "système", "sistema", "sistema" },
    { "inputs", "ingangen", "eingänge", "entrées", "entradas", "ingressi" },
    { "native ui.engine", "native ui.engine", "native ui.engine", "ui.engine natif", "ui.engine nativo", "ui.engine nativa" },
    { "no telemetry", "geen telemetrie", "keine Telemetrie", "aucune télémétrie", "sin telemetría", "nessuna telemetria" },
    { "no advertising", "geen advertenties", "keine Werbung", "aucune publicité", "sin publicidad", "nessuna pubblicità" },
    { "mute on", "gedempt", "stumm", "muet", "silenciado", "muto" },
    { "mute off", "niet gedempt", "nicht stumm", "non muet", "sin silencio", "non muto" },
    { "optical / SPDIF", "optisch / SPDIF", "optisch / SPDIF", "optique / SPDIF", "óptico / SPDIF", "ottico / SPDIF" },
    { "no channel", "geen kanaal", "kein Kanal", "aucune chaîne", "sin canal", "nessun canale" },
    { "VIN path", "VIN-pad", "VIN-Pfad", "chemin VIN", "ruta VIN", "percorso VIN" },
    { "source   ", "bron     ", "Quelle   ", "source   ", "fuente   ", "sorgente " },
    { "volume   ", "volume   ", "Lautstärke ", "volume   ", "volumen  ", "volume   " },
    { "Channels", "Kanalen", "Kanäle", "Chaînes", "Canales", "Canali" },
    { "channel list unavailable", "kanalenlijst niet beschikbaar", "Kanalliste nicht verfügbar", "liste des chaînes indisponible", "lista de canales no disponible", "elenco canali non disponibile" },
    { "no channel list (stored DB empty)", "geen kanalenlijst (DB leeg)", "keine Kanalliste (DB leer)", "aucune liste de chaînes (DB vide)", "sin lista de canales (DB vacía)", "nessun elenco canali (DB vuoto)" },
    { "Apps", "Apps", "Apps", "Applis", "Apps", "App" },
    { "Show hidden (%d)", "Verborgen tonen (%d)", "Ausgeblendete anzeigen (%d)", "Afficher les masquées (%d)", "Mostrar ocultas (%d)", "Mostra nascoste (%d)" },
    { "no hidden apps", "geen verborgen apps", "keine ausgeblendeten Apps", "aucune app masquée", "sin apps ocultas", "nessuna app nascosta" },
    { "all hidden apps shown", "alle verborgen apps worden getoond", "alle ausgeblendeten Apps angezeigt", "toutes les apps masquées affichées", "todas las apps ocultas mostradas", "tutte le app nascoste mostrate" },
    { "Wired:", "Bedraad:", "Kabel:", "Filaire :", "Cableado:", "Via cavo:" },
    { "%u networks found", "%u netwerken gevonden", "%u Netzwerke gefunden", "%u réseaux trouvés", "%u redes encontradas", "%u reti trovate" },
    { "(no networks found)", "(geen netwerken gevonden)", "(keine Netzwerke gefunden)", "(aucun réseau trouvé)", "(sin redes encontradas)", "(nessuna rete trovata)" },
    { "Network online.", "Netwerk online.", "Netzwerk online.", "Réseau en ligne.", "Red en línea.", "Rete online." },
    { "Network Manager: no connection yet.", "Netwerkbeheer: nog geen verbinding.", "Netzwerkverwaltung: noch keine Verbindung.", "Gestionnaire réseau : pas encore de connexion.", "Gestor de red: aún sin conexión.", "Gestione rete: nessuna connessione." },
    { "Rescan networks", "Netwerken opnieuw scannen", "Netzwerke erneut suchen", "Rescanner les réseaux", "Buscar redes de nuevo", "Cerca di nuovo le reti" },
    { "Connect via WPS (press router button)", "Verbinden via WPS (druk op routerknop)", "Über WPS verbinden (Router-Knopf drücken)", "Connexion WPS (appuyez sur le bouton du routeur)", "Conectar por WPS (pulse el botón del router)", "Connetti via WPS (premi il pulsante del router)" },
    { "Disconnect WiFi", "WiFi verbreken", "WLAN trennen", "Déconnecter le WiFi", "Desconectar WiFi", "Disconnetti WiFi" },
    { "Press the WPS button on your router now…", "Druk nu op de WPS-knop op uw router…", "Drücken Sie jetzt den WPS-Knopf an Ihrem Router…", "Appuyez maintenant sur le bouton WPS de votre routeur…", "Pulse ahora el botón WPS de su router…", "Premi ora il pulsante WPS sul router…" },
    { "Password for %s", "Wachtwoord voor %s", "Passwort für %s", "Mot de passe pour %s", "Contraseña de %s", "Password per %s" },
    { "connected", "verbonden", "verbunden", "connecté", "conectado", "connesso" },
    { "connect failed — check password", "verbinden mislukt — controleer wachtwoord", "Verbindung fehlgeschlagen — Passwort prüfen", "échec de connexion — vérifiez le mot de passe", "conexión fallida — revise la contraseña", "connessione non riuscita — controlla la password" },
    { "network service not available", "netwerkservice niet beschikbaar", "Netzwerkdienst nicht verfügbar", "service réseau indisponible", "servicio de red no disponible", "servizio di rete non disponibile" },
    { "WiFi scan failed (rc=%d) — is WiFi present?", "WiFi-scan mislukt (rc=%d) — is WiFi aanwezig?", "WLAN-Suche fehlgeschlagen (rc=%d) — ist WLAN vorhanden?", "Échec du scan WiFi (rc=%d) — WiFi présent ?", "Escaneo WiFi fallido (rc=%d) — ¿WiFi presente?", "Scansione WiFi non riuscita (rc=%d) — WiFi presente?" },
    { "DONE", "Klaar", "Fertig", "Terminé", "Listo", "Fatto" },
    { "DEL", "Wis", "Entf", "Suppr", "Supr", "Canc" },
    { "Native replacement shell over ui.engine.", "Native vervangingsshell op ui.engine.", "Native Ersatz-Shell auf ui.engine.", "Shell de remplacement natif sur ui.engine.", "Shell de reemplazo nativo sobre ui.engine.", "Shell sostitutiva nativa su ui.engine." },
    { "Drawn with the native canvas; no browser or webview.", "Getekend met het native canvas; geen browser of webview.", "Mit dem nativen Canvas gezeichnet; kein Browser oder Webview.", "Dessiné avec le canvas natif ; pas de navigateur ni de webview.", "Dibujado con el canvas nativo; sin navegador ni webview.", "Disegnato con il canvas nativo; nessun browser o webview." },
    { "Workspace shell modelled on the browser OmarchyTV app.", "Werkruimte-shell gemodelleerd naar de browser-OmarchyTV-app.", "Arbeitsbereich-Shell nach dem Vorbild der Browser-OmarchyTV-App.", "Shell d'espaces de travail modelé sur l'app navigateur OmarchyTV.", "Shell de espacios de trabajo basado en la app OmarchyTV del navegador.", "Shell degli spazi di lavoro modellata sull'app browser OmarchyTV." },
    { "No vendor skin assets, telemetry or advertising.", "Geen vendor-skinassets, telemetrie of advertenties.", "Keine Vendor-Skin-Assets, Telemetrie oder Werbung.", "Aucun asset de skin vendor, télémétrie ni publicité.", "Sin assets de skin del fabricante, telemetría ni publicidad.", "Nessun asset skin vendor, telemetria o pubblicità." },
    { "native shell", "native shell", "native Shell", "shell natif", "shell nativo", "shell nativa" },
    { "Failsafe to stock", "Terugvallen naar stock", "Auf Stock zurücksetzen", "Revenir au stock", "Volver al stock", "Ripristina stock" },
    { "Failsafe to stock (confirm)", "Terugvallen naar stock (bevestigen)", "Auf Stock zurücksetzen (bestätigen)", "Revenir au stock (confirmer)", "Volver al stock (confirmar)", "Ripristina stock (conferma)" },
    { "Last resort: sets oa_safe, removes oa_boot, syncs and reboots to stock.", "Laatste redmiddel: zet oa_safe, verwijdert oa_boot, synchroniseert en herstart naar stock.", "Letzter Ausweg: setzt oa_safe, entfernt oa_boot, synchronisiert und startet in Stock neu.", "Dernier recours : définit oa_safe, supprime oa_boot, synchronise et redémarre vers le stock.", "Último recurso: establece oa_safe, elimina oa_boot, sincroniza y reinicia al stock.", "Ultima risorsa: imposta oa_safe, rimuove oa_boot, sincronizza e riavvia allo stock." },
    { "Reactivate network", "Netwerk opnieuw activeren", "Netzwerk reaktivieren", "Réactiver le réseau", "Reactivar la red", "Riattiva rete" },
    { "Loads ntkethmac if eth0 is absent, brings eth0 up, requests the lease.", "Laadt ntkethmac als eth0 ontbreekt, brengt eth0 omhoog, vraagt de lease.", "Lädt ntkethmac, falls eth0 fehlt, bringt eth0 hoch, fordert die Lease an.", "Charge ntkethmac si eth0 absent, monte eth0, demande le bail.", "Carga ntkethmac si falta eth0, levanta eth0, solicita la concesión.", "Carica ntkethmac se eth0 è assente, attiva eth0, richiede il lease." },
    { "Network service", "Netwerkservice", "Netzwerkdienst", "Service réseau", "Servicio de red", "Servizio di rete" },
    { "Source service", "Bronservice", "Quellendienst", "Service source", "Servicio de fuente", "Servizio sorgente" },
    { "Settings > Hidden apps shows them again", "Instellingen > Verborgen apps toont ze opnieuw", "Einstellungen > Ausgeblendete Apps zeigt sie wieder", "Paramètres > Apps masquées les réaffiche", "Ajustes > Apps ocultas las vuelve a mostrar", "Impostazioni > App nascoste le mostra di nuovo" },
    { "port open", "poort open", "Port offen", "port ouvert", "puerto abierto", "porta aperta" },
    { "port closed", "poort gesloten", "Port geschlossen", "port fermé", "puerto cerrado", "porta chiusa" },
    { "not connected", "niet verbonden", "nicht verbunden", "non connecté", "no conectado", "non connesso" },
    { "not ready", "niet klaar", "nicht bereit", "pas prêt", "no listo", "non pronto" },
    { "Omarchy Menu", "Omarchy-menu", "Omarchy-Menü", "Menu Omarchy", "Menú Omarchy", "Menu Omarchy" },
    { "Move", "Verplaatsen", "Verschieben", "Déplacer", "Mover", "Sposta" },
    { "Hide", "Verbergen", "Ausblenden", "Masquer", "Ocultar", "Nascondi" },
    { "Show all", "Alles tonen", "Alle anzeigen", "Tout afficher", "Mostrar todo", "Mostra tutto" },
    { "Show", "Tonen", "Anzeigen", "Afficher", "Mostrar", "Mostra" },
    { "Sources", "Bronnen", "Quellen", "Sources", "Fuentes", "Sorgenti" },
    { "OK change  ·  UP bar  ·  1-5 workspaces", "OK wijzigen · UP balk · 1-5 werkbalken", "OK ändern · UP Leiste · 1-5 Arbeitsbereiche", "OK modifier · UP barre · 1-5 espaces de travail", "OK cambiar · UP barra · 1-5 espacios de trabajo", "OK modifica · UP barra · 1-5 spazi di lavoro" },
    { "OK open  ·  UP bar  ·  1-5 workspaces", "OK openen · UP balk · 1-5 werkbalken", "OK öffnen · UP Leiste · 1-5 Arbeitsbereiche", "OK ouvrir · UP barre · 1-5 espaces de travail", "OK abrir · UP barra · 1-5 espacios de trabajo", "OK apri · UP barra · 1-5 spazi di lavoro" },
    { "OK open  ·  hold OK menu  ·  UP bar", "OK openen · OK ingedrukt menu · UP balk", "OK öffnen · OK halten Menü · UP Leiste", "OK ouvrir · OK maintenu menu · UP barre", "OK abrir · OK mantenido menú · UP barra", "OK apri · OK tenuto menu · UP barra" },
    { "OK watch TV  ·  hold OK menu  ·  UP bar", "OK TV kijken · OK ingedrukt menu · UP balk", "OK TV ansehen · OK halten Menü · UP Leiste", "OK regarder la TV · OK maintenu menu · UP barre", "OK ver TV · OK mantenido menú · UP barra", "OK guarda TV · OK tenuto menu · UP barra" },
    { "OK switch input  ·  UP bar  ·  1-5 workspaces", "OK invoer wisselen · UP balk · 1-5 werkbalken", "OK Eingang wechseln · UP Leiste · 1-5 Arbeitsbereiche", "OK changer d'entrée · UP barre · 1-5 espaces de travail", "OK cambiar entrada · UP barra · 1-5 espacios de trabajo", "OK cambia sorgente · UP barra · 1-5 spazi di lavoro" },
    { "OK show app  ·  UP bar  ·  1-5 workspaces", "OK app tonen · UP balk · 1-5 werkbalken", "OK App anzeigen · UP Leiste · 1-5 Arbeitsbereiche", "OK afficher l'app · UP barre · 1-5 espaces de travail", "OK mostrar app · UP barra · 1-5 espacios de trabajo", "OK mostra app · UP barra · 1-5 spazi di lavoro" },
    { "OK select  ·  BACK settings", "OK selecteren · BACK instellingen", "OK auswählen · BACK Einstellungen", "OK sélectionner · BACK paramètres", "OK seleccionar · BACK ajustes", "OK seleziona · BACK impostazioni" },
    { "Arrows adjust  ·  OK cycle  ·  BACK settings", "Pijlen aanpassen · OK wisselen · BACK instellingen", "Pfeile anpassen · OK wechseln · BACK Einstellungen", "Flèches ajuster · OK basculer · BACK paramètres", "Flechas ajustar · OK alternar · BACK ajustes", "Frecce regola · OK alterna · BACK impostazioni" },
    { "Left/Right move  ·  OK save  ·  Back cancel", "Links/rechts bewegen · OK opslaan · Back annuleren", "Links/rechts bewegen · OK speichern · Back abbrechen", "Gauche/droite déplacer · OK enregistrer · Retour annuler", "Izquierda/derecha mover · OK guardar · Atrás cancelar", "Sinistra/destra sposta · OK salva · Indietro annulla" },
    { "Left/Right/Up/Down move  ·  OK save  ·  Back cancel", "Links/rechts/omhoog/omlaag bewegen · OK opslaan · Back annuleren", "Links/rechts/hoch/runter bewegen · OK speichern · Back abbrechen", "Gauche/droite/haut/bas déplacer · OK enregistrer · Retour annuler", "Izquierda/derecha/arriba/abajo mover · OK guardar · Atrás cancelar", "Sinistra/destra/su/giù sposta · OK salva · Indietro annulla" },
    { "Up/Down choose  ·  OK select  ·  Back cancel", "Omhoog/omlaag kiezen · OK selecteren · Back annuleren", "Hoch/runter wählen · OK auswählen · Back abbrechen", "Haut/bas choisir · OK sélectionner · Retour annuler", "Arriba/abajo elegir · OK seleccionar · Atrás cancelar", "Su/giù scegli · OK seleziona · Indietro annulla" },
    { "UP/DOWN select  ·  OK watch  ·  PROG+/- zap  ·  EXIT back", "OMHOOG/OMLAAG selecteren · OK kijken · PROG+/- zappen · EXIT terug", "HOCH/RUNTER wählen · OK ansehen · PROG+/- umschalten · EXIT zurück", "HAUT/BAS sélectionner · OK regarder · PROG+/- zapper · EXIT retour", "ARRIBA/ABAJO seleccionar · OK ver · PROG+/- cambiar · EXIT atrás", "SU/GIÙ seleziona · OK guarda · PROG+/- cambia · EXIT indietro" },
    { "System", "Systeem", "System", "Système", "Sistema", "Sistema" },
    { "VIN open; switching live", "VIN open; schakelen actief", "VIN offen; Umschalten aktiv", "VIN ouvert ; commutation active", "VIN abierto; conmutación activa", "VIN aperto; commutazione attiva" },
    { "VIN unavailable", "VIN niet beschikbaar", "VIN nicht verfügbar", "VIN indisponible", "VIN no disponible", "VIN non disponibile" },
    { "unknown", "onbekend", "unbekannt", "inconnu", "desconocido", "sconosciuto" },
    { "on", "aan", "ein", "activé", "activado", "attivo" },
    { "off", "uit", "aus", "désactivé", "desactivado", "disattivo" },
    { "Normal", "Normaal", "Normal", "Normal", "Normal", "Normale" },
    { "Plain", "Effen", "Schlicht", "Uni", "Liso", "Semplice" },
    { "Wired", "Bedraad", "Kabel", "Filaire", "Cableado", "Via cavo" },
    { "Wireless", "Draadloos", "Drahtlos", "Sans fil", "Inalámbrico", "Senza fili" },
    { "watch TV", "TV kijken", "TV ansehen", "regarder la TV", "ver TV", "guardare TV" },
    { "catalog", "catalogus", "Katalog", "catalogue", "catálogo", "catalogo" },
    { "application", "applicatie", "Anwendung", "application", "aplicación", "applicazione" },
    { "launcher.db unavailable or empty", "launcher.db niet beschikbaar of leeg", "launcher.db nicht verfügbar oder leer", "launcher.db indisponible ou vide", "launcher.db no disponible o vacía", "launcher.db non disponibile o vuoto" },
    { "OK select  ·  BACK settings", "OK selecteren · BACK instellingen", "OK auswählen · BACK Einstellungen", "OK sélectionner · BACK paramètres", "OK seleccionar · BACK ajustes", "OK seleziona · BACK impostazioni" },
    { "(empty = open network)", "(leeg = open netwerk)", "(leer = offenes Netzwerk)", "(vide = réseau ouvert)", "(vacío = red abierta)", "(vuoto = rete aperta)" },
    { "SPACE", "Spatie", "Leer", "Espace", "Espacio", "Spazio" },
    { "cancelled", "geannuleerd", "abgebrochen", "annulé", "cancelado", "annullato" },
    { "WPS connected", "WPS verbonden", "WPS verbunden", "WPS connecté", "WPS conectado", "WPS connesso" },
    { "WPS failed or timed out", "WPS mislukt of time-out", "WPS fehlgeschlagen oder Timeout", "WPS échoué ou expiré", "WPS fallido o tiempo agotado", "WPS non riuscito o timeout" },
    { "WiFi disconnected", "WiFi verbroken", "WLAN getrennt", "WiFi déconnecté", "WiFi desconectado", "WiFi disconnesso" },
    { "disconnect failed", "verbreken mislukt", "Trennen fehlgeschlagen", "déconnexion échouée", "desconexión fallida", "disconnessione non riuscita" },
    { "no address", "geen adres", "keine Adresse", "pas d'adresse", "sin dirección", "nessun indirizzo" },
    { "no mac", "geen MAC", "keine MAC", "pas de MAC", "sin MAC", "nessun MAC" },
    { "Wired: %s", "Bedraad: %s", "Kabel: %s", "Filaire : %s", "Cableado: %s", "Via cavo: %s" },
    { "listening", "luistert", "hört zu", "en écoute", "escuchando", "in ascolto" },
    { "not listening", "luistert niet", "hört nicht zu", "n'écoute pas", "no escucha", "non in ascolto" },
    { "running", "actief", "läuft", "actif", "en ejecución", "attivo" },
    { "stopped", "gestopt", "gestoppt", "arrêté", "detenido", "fermato" },
    { "present", "aanwezig", "vorhanden", "présent", "presente", "presente" },
    { "missing", "ontbreekt", "fehlt", "absent", "ausente", "mancante" },
    { "absent", "afwezig", "nicht vorhanden", "absent", "ausente", "assente" },
    { "ready", "gereed", "bereit", "prêt", "listo", "pronto" },
    { "open", "open", "offen", "ouvert", "abierto", "aperto" },
    { "unavailable", "niet beschikbaar", "nicht verfügbar", "indisponible", "no disponible", "non disponibile" },
    { "Network (eth0)", "Netwerk (eth0)", "Netzwerk (eth0)", "Réseau (eth0)", "Red (eth0)", "Rete (eth0)" },
    { "Walker (app launcher)", "Walker (applauncher)", "Walker (App-Starter)", "Walker (lanceur d'apps)", "Walker (lanzador de apps)", "Walker (launcher app)" },
    { "Themes", "Thema's", "Designs", "Thèmes", "Temas", "Temi" },
    { "Widgets (Lua)", "Widgets (Lua)", "Widgets (Lua)", "Widgets (Lua)", "Widgets (Lua)", "Widget (Lua)" },
    { "Screensaver", "Schermbeveiliging", "Bildschirmschoner", "Économiseur d'écran", "Salvapantallas", "Salvaschermo" },
    { "All settings", "Alle instellingen", "Alle Einstellungen", "Tous les paramètres", "Todos los ajustes", "Tutte le impostazioni" },
    { "no Lua panes published", "geen Lua-panelen gepubliceerd", "keine Lua-Panes veröffentlicht", "aucun panneau Lua publié", "sin paneles Lua publicados", "nessun pannello Lua pubblicato" },
    { "(empty pane)", "(leeg paneel)", "(leeres Paneel)", "(panneau vide)", "(panel vacío)", "(pannello vuoto)" },
    { "Wallpaper dimming", "Achtergrond dimmen", "Hintergrund abdunkeln", "Assombrissement du fond", "Atenuación del fondo", "Oscuramento sfondo" },
    { "Mute", "Dempen", "Stumm", "Muet", "Silencio", "Muto" },
    { "Volume %d%%", "Volume %d%%", "Lautstärke %d%%", "Volume %d%%", "Volumen %d%%", "Volume %d%%" },
    { "Panel opacity", "Paneelopacity", "Panel-Opazität", "Opacité des panneaux", "Opacidad del panel", "Opacità pannelli" },
    { "Time format", "Tijdnotatie", "Zeitformat", "Format de l'heure", "Formato de hora", "Formato ora" },
    { "12-hour", "12-uurs", "12-Stunden", "12 heures", "12 horas", "12 ore" },
    { "24-hour", "24-uurs", "24-Stunden", "24 heures", "24 horas", "24 ore" },
};

/* Language endonyms for the picker (Latin-script majors; the
 * 3-letter code is shown for everything else). */
static const char *om_locale_name(const char *code)
{
    static const struct { const char *code, *name; } names[] = {
        { "eng", "English" }, { "dut", "Nederlands" },
        { "ger", "Deutsch" }, { "fre", "Français" },
        { "spa", "Español" }, { "ita", "Italiano" },
        { "por", "Português" }, { "dan", "Dansk" },
        { "nor", "Norsk" }, { "swe", "Svenska" },
        { "fin", "Suomi" }, { "tur", "Türkçe" },
        { "pol", "Polski" }, { "cze", "Čeština" },
        { "hun", "Magyar" }, { "hrv", "Hrvatski" },
        { "slv", "Slovenščina" }, { "slk", "Slovenčina" },
        { "est", "Eesti" }, { "lav", "Latviešu" },
        { "lit", "Lietuvių" }, { "wel", "Cymraeg" },
    };
    size_t i;
    if (!code)
        return "";
    for (i = 0; i < sizeof names / sizeof names[0]; i++)
        if (!strcmp(code, names[i].code))
            return names[i].name;
    return code;
}

static void lang_resolve(struct ctx *c)
{
    const oa_i18n_iface *i18n =
        c->api->lookup(c->api->priv, OA_SVC_I18N, 1);
    const oa_settings_iface *set =
        c->api->lookup(c->api->priv, OA_SVC_SETTINGS, 1);
    int idx = -1;
    c->lang_resolved = 1;
    if (i18n) {
        if (set && set->get_int &&
            set->get_int("m_omarchy_language", &idx) == 0 &&
            idx >= 0 && idx < (int)i18n->locale_count() &&
            i18n->locale((unsigned)idx)) {
            snprintf(c->lang, sizeof c->lang, "%s",
                     i18n->locale((unsigned)idx));
            c->lang_idx = idx;
        } else if (i18n->current_locale()) {
            snprintf(c->lang, sizeof c->lang, "%s",
                     i18n->current_locale());
            c->lang_idx = i18n->find_locale(c->lang);
        } else {
            snprintf(c->lang, sizeof c->lang, "eng");
            c->lang_idx = i18n->find_locale("eng");
        }
    } else {
        snprintf(c->lang, sizeof c->lang, "eng");
        c->lang_idx = -1;
        c->lang_resolved = 0; /* retry when the provider appears */
    }
    if (set)
        c->api->release(c->api->priv, OA_SVC_SETTINGS);
    if (i18n)
        c->api->release(c->api->priv, OA_SVC_I18N);
}

static const char *tr(struct ctx *c, const char *key, const char *en)
{
    const oa_i18n_iface *i18n;
    const char *s = NULL;
    char *dst;
    if (!c->lang_resolved)
        lang_resolve(c);
    i18n = c->api->lookup(c->api->priv, OA_SVC_I18N, 1);
    if (i18n) {
        const char *v = i18n->translate(key, c->lang);
        if (v && strcmp(v, key))
            s = v;
        c->api->release(c->api->priv, OA_SVC_I18N);
    }
    if (!s) {
        size_t i;
        for (i = 0; i < sizeof om_strings / sizeof om_strings[0]; i++) {
            const struct om_str *e = &om_strings[i];
            if (strcmp(e->en, en))
                continue;
            switch ((c->lang[0] << 8) | (unsigned char)c->lang[1]) {
            case 'd' << 8 | 'u': s = e->dut; break;
            case 'g' << 8 | 'e': s = e->ger; break;
            case 'f' << 8 | 'r': s = e->fre; break;
            case 's' << 8 | 'p': s = e->spa; break;
            case 'i' << 8 | 't': s = e->ita; break;
            default: break;
            }
            break;
        }
    }
    if (!s)
        s = en;
    c->tr_ring_pos = (c->tr_ring_pos + 1) & 15;
    dst = c->tr_ring[c->tr_ring_pos];
    snprintf(dst, sizeof c->tr_ring[0], "%s", s);
    return dst;
}

#define TR(c, s) tr((c), (s), (s))

static const struct om_theme *theme_of(const struct ctx *c)
{
    int i = c ? c->theme : 0;
    if (i < 0 || i >= THEME_COUNT) i = 0;
    return &THEMES[i];
}

/* Single write path for theme changes: updates the live index and
 * the persisted state so the choice survives reload and reboot. */
static void set_theme(struct ctx *c, int idx)
{
    if (idx < 0 || idx >= THEME_COUNT) idx = 0;
    c->theme = idx;
    if (c->state)
        c->state->theme_idx = idx;
    /* Reboot persistence lives in the settings DB (module state
     * blobs only survive reload handoff, not a cold boot). */
    {
        const oa_settings_iface *set =
            c->api->lookup(c->api->priv, OA_SVC_SETTINGS, 1);
        if (set && set->set_int)
            (void)set->set_int("m_omarchy_theme", idx);
        if (set)
            c->api->release(c->api->priv, OA_SVC_SETTINGS);
    }
}

/* Reference TEXT_SCALES (app.js:354): 0.9 / 1 / 1.15 / 1.3 as permille. */
static const int TEXT_SCALES[] = { 900, 1000, 1150, 1300 };
static const char *TEXT_SCALE_LABELS[] = {
    "Small", "Normal", "Large", "Extra large"
};
#define TEXT_SCALE_COUNT 4
#define TEXT_SCALE_DEFAULT 1

static int text_scale_idx(struct ctx *c)
{
    int i = c && c->state ? (int)c->state->text_scale_idx : TEXT_SCALE_DEFAULT;
    return i < 0 || i >= TEXT_SCALE_COUNT ? TEXT_SCALE_DEFAULT : i;
}

static int text_scale_permille(struct ctx *c)
{
    return TEXT_SCALES[text_scale_idx(c)];
}

/* Reference saverIdleMin options (minutes): 1 / 2.5 / 5 / 10 / never. */
static const int SAVER_IDLE_SEC[] = { 60, 150, 300, 600, 0 };
static const char *SAVER_IDLE_LABELS[] = {
    "1 min", "2.5 min", "5 min", "10 min", "never"
};
#define SAVER_IDLE_COUNT 5
#define SAVER_IDLE_DEFAULT 1

static int saver_idle_idx(struct ctx *c)
{
    int i = c && c->state ? (int)c->state->saver_idle_idx
                          : SAVER_IDLE_DEFAULT;
    return i < 0 || i >= SAVER_IDLE_COUNT ? SAVER_IDLE_DEFAULT : i;
}

static int saver_idle_sec(struct ctx *c)
{
    return SAVER_IDLE_SEC[saver_idle_idx(c)];
}

static uint64_t now_ms_of(struct ctx *c);
static void saver_set(struct ctx *c, int on);

/* 30 fps paint while the saver runs: the animation changes every
 * frame, so presents must not wait for the 1 Hz clock tick. Also
 * drives the fade-out deadline. */
static void saver_tick(void *ud)
{
    struct ctx *c = ud;
    if (!c || !c->active || c->suspended)
        return;
    if (c->saver_fading && now_ms_of(c) >= c->saver_fade_deadline_ms) {
        saver_set(c, 0); /* hard stop now (fading already latched) */
        paint(c);
        return;
    }
    if (c->saver_on)
        paint(c);
}

/**
 * @brief Set screensaver state and manage its procedural repaint timer.
 * @param c Module ctx.
 * @param on Desired saver state.
 */
static void saver_set(struct ctx *c, int on)
{
    if (!on && !c->saver_fading && c->saver_on && c->active) {
        /* Fade out over 550 ms: saver_on stays 1 so the timer
         * keeps painting the saver scene until the deadline. */
        c->saver_fading = 1;
        c->saver_fade_deadline_ms = now_ms_of(c) + 550;
        c->api->log(c->api->priv, OA_LOG_INFO, "ui_omarchy: saver fading out");
        return;
    }
    if (on == c->saver_on && !c->saver_fading)
        return;
    c->saver_on = on;
    if (!on) {
        if (c->saver_timer) {
            c->api->timer_del(c->api->priv, c->saver_timer);
            c->saver_timer = 0;
        }
        c->saver_fading = 0;
        return;
    }
    c->saver_start_ms = now_ms_of(c);
    if (!c->saver_timer)
        c->saver_timer = c->api->timer_add(c->api->priv, 0, 33, saver_tick, c);
}

/* Boot screen mode: config ui.omarchy.boot (boot|wake|off) overrides
 * the saved setting when set; default boot, mirroring upstream. */
static int boot_mode_of(struct ctx *c)
{
    if (c && c->api) {
        const char *v = c->api->config_get(c->api->priv, "ui.omarchy.boot", "");
        if (v && v[0]) {
            if (!strcmp(v, "off"))
                return 2;
            if (!strcmp(v, "wake"))
                return 1;
            if (!strcmp(v, "boot"))
                return 0;
        }
    }
    int m = c && c->state ? (int)c->state->boot_mode : 0;
    return m < 0 || m > 2 ? 0 : m;
}

static uint64_t now_ms_of(struct ctx *c)
{
    return c && c->d && c->d->now_ms ? c->d->now_ms() : 0;
}

/* Step the permille down until the raw advance fits max_width instead
 * of dropping the text (monospace advances overflow slots sized for
 * the proportional vendor font). */
static int text_fit_permille(struct ctx *c, int advance, int max_width)
{
    int p = text_scale_permille(c);
    while (p > 600 && advance * p / 1000 > max_width)
        p = p * 3 / 4;
    return p;
}

static int update_source_nosignal(struct ctx *c);
static long autostandby_ms(struct ctx *c);
static int ui_power_standby(struct ctx *c);
static int source_lock_state(struct ctx *c);
static int watching_type(struct ctx *c);
static int paint_frame(struct ctx *c, int target, uint8_t *rgba, size_t size);
static int skin_key_ex(void *ud, int id, int kind, uint64_t ts_ms);
static void lm_fill(struct ctx *c, int kind);
static void shot_poll(struct ctx *c);
static void stream_poll(struct ctx *c);
static void lm_open_list(struct ctx *c, int kind);

/* Stock sleep timer (DemoApp::setSleepTimerValue/getSleepTimerValue
 * @0xcd8e78/@0xccc984): minutes in 30-min steps 0..120, remaining
 * kept as minutes*60-1 seconds and decremented per second
 * (onCheckSleepTimerSecondsTimer); at 60 s a warning dialog
 * shows (any key cancels in skin_key); at 0 the standby keypress
 * executes (0x21f), unless a VCR timer is active — native stack
 * has no VCR, but a playing stream cancels instead of standing
 * by mid-playback. Session-only in stock (RAM state, cleared on
 * standby entry); no boot restore. */
static int sleep_timer_minutes(struct ctx *c)
{
    return c->sleep_sec > 0 ? (c->sleep_sec + 59) / 60 : 0;
}

static void sleep_timer_set_minutes(struct ctx *c, int min)
{
    if (min < 0)
        min = 0;
    if (min > 120)
        min = 0;
    c->sleep_sec = min > 0 ? min * 60 - 1 : 0;
}

static void sleep_timer_tick(struct ctx *c)
{
    int rc;

    if (c->sleep_sec <= 0)
        return;
    c->sleep_sec--;
    if (c->sleep_sec > 0)
        return;
    if (c->stream_pid > 0) {
        c->api->log(c->api->priv, OA_LOG_INFO,
                    "ui_omarchy: sleep timer expired during playback; cancelled");
        return;
    }
    rc = ui_power_standby(c);
    c->api->log(c->api->priv, OA_LOG_INFO, "ui_omarchy: sleep timer expired -> standby rc=%d", rc);
}

static void clock_tick(void *ud)
{
    struct ctx *c = ud;
    if (!c || !c->active || c->suspended) return;
    if (c->net_mode) return; /* display-off: no timers/paint until wake */
    if (c->boot_active) return; /* boot timer owns painting */
    shot_poll(c);               /* one-shot off-screen capture trigger (/tmp/oa-shot) */
    stream_poll(c);             /* drawer stream trigger (/tmp/oa-stream) */
    sleep_timer_tick(c);
    if (!c->active || c->suspended)
        return;
    /* Idle screensaver (reference: only with no modal open). */
    int idle = saver_idle_sec(c);
    if (!c->saver_on && idle > 0 && !c->lm_open && !c->menu_open &&
        !c->arrange && !c->quick_show && c->last_input_ms &&
        now_ms_of(c) - c->last_input_ms >= (uint64_t)idle * 1000u) {
        saver_set(c, 1);
        c->api->log(c->api->priv, OA_LOG_INFO, "saver on (idle)");
    }
    /* Idle auto-standby over UI screens/saver (stock AUTO_TV_OFF
     * analogue): fires when the idle window reaches the same
     * ui.autostandby_ms limit; countdown paints in the final
     * minute. Suppressed while streaming or watching a locked
     * external source (saver not visible there). */
    if (c->last_input_ms && !c->stream_pid && !(c->source_external && source_lock_state(c) == 1)) {
        long limit = autostandby_ms(c);
        uint64_t now = now_ms_of(c);

        if (limit > 0 && now >= c->last_input_ms && now - c->last_input_ms >= (uint64_t)limit) {
            int rc = ui_power_standby(c);

            c->api->log(c->api->priv, OA_LOG_INFO,
                        "ui_omarchy: idle auto-standby rc=%d "
                        "after %ld ms",
                        rc, limit);
            c->last_input_ms = now; /* fire once per idle window */
        }
    }
    /* The 1 Hz UI clock is not the video clock. Skip the idle present
     * while an external plane is showing and no overlay needs a frame.
     * A no-signal state FLIP (e.g. the miracast marker appearing or
     * vanishing) forces one present: otherwise the stale dialog
     * frame keeps compositing over the decoded cast (the flip to
     * "signal" evaluates needs=0 and skips every following tick). */
    int ns_now = update_source_nosignal(c);
    int ns_flip = ns_now != c->prev_source_nosignal;
    c->prev_source_nosignal = ns_now;
    /* No-signal auto-standby: count from the dialog's first
     * appearance; any key input (last_input_ms advance) or signal
     * return restarts the window. Fires the same power-service
     * standby as the POWER key. */
    if (ns_now) {
        uint64_t now = now_ms_of(c);
        long limit = autostandby_ms(c);

        if (!c->nosignal_since_ms)
            c->nosignal_since_ms = now;
        else if (c->last_input_ms > c->nosignal_since_ms)
            c->nosignal_since_ms = c->last_input_ms;
        if (limit > 0 && now >= c->nosignal_since_ms &&
            now - c->nosignal_since_ms >= (uint64_t)limit) {
            int rc = ui_power_standby(c);
            c->api->log(c->api->priv, OA_LOG_INFO,
                        "ui_omarchy: no-signal auto-standby rc=%d "
                        "after %ld ms",
                        rc, limit);
            c->nosignal_since_ms = 0;
        }
    } else {
        c->nosignal_since_ms = 0;
    }
    if (!ns_flip &&
        !oa_ui_clock_presents(c->source_external,
                              c->volume_show || c->menu_open || c->lm_open ||
                                  c->quick_show ||
                                  c->source_overlay_show || ns_now)) {
        if (!c->ext_clock_logged) {
            c->ext_clock_logged = 1;
            c->api->log(c->api->priv, OA_LOG_INFO,
                        "ui clock: external source, idle present skipped");
        }
        return;
    }
    paint(c);
}

static void dispatch(void *ud)
{
    struct ctx *c = ud;
    if (c && c->active && c->d && !c->suspended) c->d->dispatch_skin();
}

static void take_lua_paint(struct ctx *c, int *br, int *bg, int *bb, int *ba,
                           int *ar, int *ag, int *ab, int *x, int *y, int *w, int *h)
{
    int bgc[4], acc[4];
    oa_lua_layout lay;
    oa_omarchy_state *st = c->state;
    if (!st || !c->lua || c->lua->call("paint", "omarchy", 0, NULL) != 0)
        return;
    if (c->lua->theme(bgc, acc) == 0) {
        *br = bgc[0];
        *bg = bgc[1];
        *bb = bgc[2];
        *ba = bgc[3];
        *ar = acc[0];
        *ag = acc[1];
        *ab = acc[2];
        st->bg[0] = *br;
        st->bg[1] = *bg;
        st->bg[2] = *bb;
        st->bg[3] = *ba;
        st->accent[0] = *ar;
        st->accent[1] = *ag;
        st->accent[2] = *ab;
        st->have_colors = 1;
    }
    if (c->lua->layout_at(0, &lay) == 0 && lay.w > 0 && lay.h > 0) {
        *x = lay.x;
        *y = lay.y;
        *w = lay.w;
        *h = lay.h;
        st->layout[0] = lay.x;
        st->layout[1] = lay.y;
        st->layout[2] = lay.w;
        st->layout[3] = lay.h;
        st->have_layout = 1;
    }
}

static void fonts_free(struct ctx *c)
{
    free(c->font_data);
    free(c->title_data);
    free(c->small_data);
    c->font_data = c->title_data = c->small_data = NULL;
    oa_ttf_font_free(c->ttf_body);
    oa_ttf_font_free(c->ttf_title);
    oa_ttf_font_free(c->ttf_small);
    c->ttf_body = c->ttf_title = c->ttf_small = NULL;
    c->font_on = c->title_on = c->small_on = 0;
    oa_font_pack_free(&c->pack);
}

static int font_open(struct oa_font_pack *pack, int id,
                     struct oa_bitmap_font *font, unsigned char **data)
{
    unsigned char *buf = NULL;
    size_t size = 0;
    if (oa_font_pack_read(pack, (unsigned)id, &buf, &size)) return -1;
    if (oa_bitmap_font_open(font, buf, size)) { free(buf); return -1; }
    *data = buf;
    return 0;
}

static void fonts_load(struct ctx *c)
{
    fonts_free(c);
    /* TTF engine (common/ttf_font): exact-size rasterization into the
     * same EF41 view. ui.omarchy.ttf = path to a .ttf/.otf; body size
     * from ui.omarchy.ttf_px (default 34, the vendor body height),
     * small/title scale by the vendor 24/34/50 heights. Falls back
     * to the bitmap packs below on any load failure. */
    {
        const char *ttf = c->api->config_get(c->api->priv, "ui.omarchy.ttf", "");
        if (ttf && ttf[0]) {
            int px = atoi(c->api->config_get(c->api->priv, "ui.omarchy.ttf_px", "34"));
            if (px < 8)
                px = 34;
            if (px > 120)
                px = 120;
            if (oa_ttf_font_load_file(&c->ttf_body, ttf, px) == 0) {
                c->font = *oa_ttf_font_get(c->ttf_body);
                c->font_on = 1;
                if (oa_ttf_font_load_file(&c->ttf_title, ttf, px * 50 / 34) == 0) {
                    c->title_font = *oa_ttf_font_get(c->ttf_title);
                    c->title_on = 1;
                }
                if (oa_ttf_font_load_file(&c->ttf_small, ttf, px * 24 / 34) == 0) {
                    c->small_font = *oa_ttf_font_get(c->ttf_small);
                    c->small_on = 1;
                }
                c->api->log(c->api->priv, OA_LOG_INFO,
                            "fonts: TTF %s at %dpx (body/title/small)", ttf, px);
                return;
            }
            c->api->log(c->api->priv, OA_LOG_WARN,
                        "fonts: TTF load failed for %s, using bitmap packs", ttf);
        }
    }
    /* Omarchy-specific pack override (e.g. generated monospace pack);
     * the shared ui.font_* keys remain for the vendor fallback skin. */
    const char *index = c->api->config_get(c->api->priv,
                                           "ui.omarchy.font_index", NULL);
    if (!index || !index[0])
        index = c->api->config_get(c->api->priv, "ui.font_index",
            "/vendor2/dynamic_ui/telefunken18_font_byte_data.txt");
    const char *pack = c->api->config_get(c->api->priv,
                                          "ui.omarchy.font_pack", NULL);
    if (!pack || !pack[0])
        pack = c->api->config_get(c->api->priv, "ui.font_pack",
            "/vendor2/dynamic_ui/telefunken18_font_byte_data.bin");
    if (oa_font_pack_init(&c->pack, index, pack)) return;
    int id = atoi(c->api->config_get(c->api->priv, "ui.omarchy.font", "10"));
    int title_id = atoi(c->api->config_get(c->api->priv, "ui.omarchy.title_font", "12"));
    int small_id = atoi(c->api->config_get(c->api->priv, "ui.omarchy.small_font", "9"));
    if (font_open(&c->pack, id, &c->font, &c->font_data)) return;
    c->font_on = 1;
    if (!font_open(&c->pack, title_id, &c->title_font, &c->title_data))
        c->title_on = 1;
    if (!font_open(&c->pack, small_id, &c->small_font, &c->small_data))
        c->small_on = 1;
}

static int text_width(const struct oa_bitmap_font *font, const char *line)
{
    int advance = 0;
    if (!font || !line || !*line || oa_font_text_measure(font, line, 0, &advance))
        return 0;
    return advance;
}

/**
 * @brief Try the glyph-atlas fast path for one string.
 * @param gs Glyphs interface (draw_glyphs must be non-NULL).
 * @param font Bitmap font.
 * @param line Text line.
 * @param x Origin x.
 * @param y Origin y.
 * @param permille Scale permille.
 * @param ink RGBA ink.
 * @return 1 when drawn, 0 to fall through to the cache path.
 */
static int text_at_try_glyphs(const oa_display_glyphs_iface *gs, const struct oa_bitmap_font *font,
                              const char *line, int x, int y, int permille, const uint8_t ink[4])
{
    struct oa_font_glyph_ref refs[128];
    size_t nrefs = 0;
    if (oa_font_text_glyphs(font, line, 0, refs, 128, &nrefs) != 0)
        return 0;
    struct oa_glyph_place places[128];
    size_t np = 0;
    int64_t acc = 0;
    for (size_t i = 0; i < nrefs; i++) {
        int gw = refs[i].right - refs[i].left;
        int gh = refs[i].bottom - refs[i].top;
        if (gw > 0 && gh > 0) {
            places[np].font = font;
            places[np].index = refs[i].index;
            places[np].x = x + (int)((acc + (int64_t)(refs[i].left + 1) * permille) / 1000);
            places[np].y = y + (int)(((int64_t)(refs[i].top + 1) * permille) / 1000);
            places[np].w = gw * permille / 1000;
            if (places[np].w < 1)
                places[np].w = 1;
            places[np].h = gh * permille / 1000;
            if (places[np].h < 1)
                places[np].h = 1;
            np++;
        }
        acc += (int64_t)refs[i].advance * permille;
    }
    return np > 0 && gs->draw_glyphs(places, np, ink) == 0;
}

/**
 * @brief Look up a rendered string in the text cache.
 * @param c Module ctx.
 * @param font Bitmap font.
 * @param line Text line.
 * @param ink RGBA ink.
 * @param w Rendered width.
 * @param h Rendered height.
 * @return Cached buffer (age refreshed), or NULL on miss.
 */
static unsigned char *text_cache_lookup(struct ctx *c, const struct oa_bitmap_font *font,
                                        const char *line, const uint8_t ink[4], int w, int h)
{
    for (int i = 0; i < c->text_cache_n; i++) {
        struct text_cache_entry *e = &c->text_cache[i];
        if (e->font == font && e->w == w && e->h == h && !memcmp(e->ink, ink, sizeof e->ink) &&
            !strcmp(e->line, line)) {
            e->age = ++c->text_cache_tick;
            return e->buf;
        }
    }
    return NULL;
}

/**
 * @brief Insert a rendered string into the text cache (LRU evict).
 * @param c Module ctx.
 * @param font Bitmap font.
 * @param line Text line (duplicated on insert).
 * @param ink RGBA ink.
 * @param buf Rendered buffer (owned by cache on success).
 * @param w Rendered width.
 * @param h Rendered height.
 * @param bytes Buffer size in bytes.
 * @return 1 when inserted, 0 when not cached (caller keeps buf).
 */
static int text_cache_insert(struct ctx *c, const struct oa_bitmap_font *font, const char *line,
                             const uint8_t ink[4], unsigned char *buf, int w, int h, size_t bytes)
{
    if (bytes > TEXT_CACHE_MAX_BYTES)
        return 0;
    char *dup = strdup(line);
    if (!dup)
        return 0;
    while (c->text_cache_n >= TEXT_CACHE_MAX ||
           c->text_cache_bytes + bytes > TEXT_CACHE_MAX_BYTES) {
        int victim = 0;
        for (int i = 1; i < c->text_cache_n; i++)
            if (c->text_cache[i].age < c->text_cache[victim].age)
                victim = i;
        struct text_cache_entry *ve = &c->text_cache[victim];
        c->text_cache_bytes -= (size_t)ve->w * (size_t)ve->h * 4u;
        free(ve->buf);
        free(ve->line);
        c->text_cache[victim] = c->text_cache[c->text_cache_n - 1];
        c->text_cache_n--;
    }
    struct text_cache_entry *e = &c->text_cache[c->text_cache_n++];
    e->font = font;
    e->line = dup;
    memcpy(e->ink, ink, sizeof e->ink);
    e->buf = buf;
    e->w = w;
    e->h = h;
    e->age = ++c->text_cache_tick;
    c->text_cache_bytes += bytes;
    return 1;
}

/* permille <= 0: fit to max_width via the user text scale.
 * alpha < 255 renders ink with that alpha (display blit composites). */
static void text_at_p(struct ctx *c, int x, int y, const struct oa_bitmap_font *font,
                      const char *line, int r, int g, int b, int max_width,
                      int permille, int alpha)
{
    if (!c || !c->d || !c->font_on || !font || !font->pixels || !line || !*line)
        return;
    int advance = text_width(font, line), height = 0;
    if (advance < 1 || oa_bitmap_font_height(font, &height) ||
        height < 1 || height > 96)
        return;
    if (permille <= 0)
        permille = text_fit_permille(c, advance, max_width);
    int scaled_advance = advance * permille / 1000;
    if (scaled_advance < 1 || scaled_advance > max_width)
        return;
    int w = advance + 2, h = height + 2;
    const uint8_t ink[4] = { (uint8_t)r, (uint8_t)g, (uint8_t)b,
                             (uint8_t)(alpha < 0 ? 0 : alpha > 255 ? 255 : alpha) };
    /* Glyph-atlas fast path (compositing): the display service
     * rasterizes each glyph once into its atlas and draws tinted
     * quads; any failure falls through to the rasterized-string
     * cache below with identical output at permille=1000. */
    {
        const oa_display_glyphs_iface *gs = c->api->lookup
            ? c->api->lookup(c->api->priv, OA_SVC_DISPLAY_GLYPHS, 1) : NULL;
        int drawn =
            gs && gs->draw_glyphs && text_at_try_glyphs(gs, font, line, x, y, permille, ink);
        if (gs && c->api->release)
            c->api->release(c->api->priv, OA_SVC_DISPLAY_GLYPHS);
        if (drawn)
            return;
    }
    unsigned char *buf = text_cache_lookup(c, font, line, ink, w, h);
    int cached = buf != NULL;
    if (!buf) {
        buf = calloc((size_t)w * (size_t)h * 4u, 1);
        if (!buf) return;
        oa_canvas canvas = { buf, w, h };
        if (oa_font_text_draw(&canvas, font, line, 1, 1, ink, 0, NULL)) {
            free(buf);
            return;
        }
        size_t bytes = (size_t)w * (size_t)h * 4u;
        cached = text_cache_insert(c, font, line, ink, buf, w, h, bytes);
    }
    {
        int sw = w * permille / 1000, sh = h * permille / 1000;
        if (sw < 1) sw = 1;
        if (sh < 1) sh = 1;
        if (permille == 1000 || !c->d->blit_scaled ||
            c->d->blit_scaled(x, y, sw, sh, w, h, buf))
            c->d->blit(x, y, w, h, buf);
    }
    if (!cached) free(buf);
}

static void text_at(struct ctx *c, int x, int y, const struct oa_bitmap_font *font,
                    const char *line, int r, int g, int b, int max_width)
{
    text_at_p(c, x, y, font, line, r, g, b, max_width, 0, 255);
}

static const struct oa_bitmap_font *body_font(struct ctx *c)
{
    return c->font_on ? &c->font : NULL;
}

static const struct oa_bitmap_font *head_font(struct ctx *c)
{
    return c->title_on ? &c->title_font : body_font(c);
}

static const struct oa_bitmap_font *small_font(struct ctx *c)
{
    return c->small_on ? &c->small_font : body_font(c);
}

static void text_center(struct ctx *c, int cx, int y,
                        const struct oa_bitmap_font *font, const char *line,
                        int r, int g, int b, int max_width)
{
    int raw = text_width(font, line);
    int w = raw * text_fit_permille(c, raw, max_width) / 1000;
    if (w < 1 || w > max_width) return;
    text_at(c, cx - w / 2, y, font, line, r, g, b, max_width);
}

static void frame(struct ctx *c, int x, int y, int w, int h, int t,
                  int r, int g, int b)
{
    c->d->fill(x, y, w, t, r, g, b);
    c->d->fill(x, y + h - t, w, t, r, g, b);
    c->d->fill(x, y, t, h, r, g, b);
    c->d->fill(x + w - t, y, t, h, r, g, b);
}

/* Fill horizontal runs of a '0'/'1' bit grid into a w x h box. */
static void draw_bitgrid(struct ctx *c, const char *const *rows, int cols,
                         int nrows, int x, int y, int w, int h,
                         int r, int g, int b)
{
    for (int row = 0; row < nrows; row++) {
        int py0 = y + row * h / nrows;
        int py1 = y + (row + 1) * h / nrows;
        if (py1 <= py0) continue;
        int col = 0;
        while (col < cols) {
            if (rows[row][col] != '1') { col++; continue; }
            int start = col;
            while (col < cols && rows[row][col] == '1') col++;
            int px0 = x + start * w / cols;
            int px1 = x + col * w / cols;
            if (px1 > px0)
                c->d->fill(px0, py0, px1 - px0, py1 - py0, r, g, b);
        }
    }
}

/* Saved order/hidden lists (state v2), validated against the blob sizes
 * before any walk: counts clamped, every slot NUL-terminated. */
static int state_count(int32_t n)
{
    return n < 0 ? 0 : n > OA_OMARCHY_ORDER_MAX ? OA_OMARCHY_ORDER_MAX : (int)n;
}

static void state_sanitize(oa_omarchy_state *st)
{
    if (!st) return;
    st->order_n = state_count(st->order_n);
    st->hidden_n = state_count(st->hidden_n);
    if (st->text_scale_idx < 0 || st->text_scale_idx >= TEXT_SCALE_COUNT)
        st->text_scale_idx = TEXT_SCALE_DEFAULT;
    if (st->wp_pick < -2 || st->wp_pick >= WP_COUNT)
        st->wp_pick = -2;
    if (st->wp_dim < 0 || st->wp_dim >= WP_DIM_PERCENTS)
        st->wp_dim = 0;
    if (st->saver_idle_idx < 0 || st->saver_idle_idx >= SAVER_IDLE_COUNT)
        st->saver_idle_idx = SAVER_IDLE_DEFAULT;
    if (st->boot_mode < 0 || st->boot_mode > 2)
        st->boot_mode = 0;
    if (st->theme_idx < -1 || st->theme_idx >= THEME_COUNT)
        st->theme_idx = -1;
    st->junk_seeded = st->junk_seeded != 0;
    if (st->nav_screen < 0 || st->nav_screen > SCREEN_CINEMARCHY)
        st->nav_screen = SCREEN_HOME;
    if (st->nav_zone < 0 || st->nav_zone > ZONE_BAR)
        st->nav_zone = ZONE_CONTENT;
    if (st->nav_focus < 0 || st->nav_focus >= 64)
        st->nav_focus = 0;
    if (st->nav_bar_focus < 0 || st->nav_bar_focus >= 16)
        st->nav_bar_focus = 0;
    if (st->nav_app_focus < 0 || st->nav_app_focus >= 256)
        st->nav_app_focus = 0;
    if (st->nav_settings_focus < 0 || st->nav_settings_focus >= 64)
        st->nav_settings_focus = 0;
    if (st->nav_lm_kind < 0 || st->nav_lm_kind > 4)
        st->nav_lm_kind = 0;
    if (st->nav_lm_sel < 0)
        st->nav_lm_sel = 0;
    if (st->nav_lm_detail < 0)
        st->nav_lm_detail = 0;
    st->nav_lm_open = st->nav_lm_open != 0;
    st->nav_source_external = st->nav_source_external != 0;
    st->nav_tv_active = st->nav_tv_active != 0;
    if (st->nav_source_overlay_type < 0 || st->nav_source_overlay_type >= 256)
        st->nav_source_overlay_type = 0;
    for (int i = 0; i < OA_OMARCHY_ORDER_MAX; i++) {
        st->order[i][63] = '\0';
        st->hidden[i][63] = '\0';
    }
}

static int name_in_list(char list[][64], int n, const char *name)
{
    if (!name || !name[0]) return 0;
    for (int i = 0; i < n; i++)
        if (!strncmp(list[i], name, 64)) return 1;
    return 0;
}

static int app_is_hidden(struct ctx *c, const char *name)
{
    return c && c->state &&
           name_in_list(c->state->hidden, state_count(c->state->hidden_n),
                        name);
}

static int app_order_pos(struct ctx *c, const char *name)
{
    if (!c || !c->state || !name || !name[0]) return -1;
    int n = state_count(c->state->order_n);
    for (int i = 0; i < n; i++)
        if (!strncmp(c->state->order[i], name, 64)) return i;
    return -1;
}

/* Stable-sort apps[] by the saved order: listed names first (in list
 * order), unlisted keep database order after them. Mirrors the
 * reference orderedApps(). */
static void apps_apply_order(struct ctx *c)
{
    if (!c || c->app_n < 2) return;
    int idx[APP_ROWS], rank[APP_ROWS];
    int base = c->state ? state_count(c->state->order_n) : 0;
    for (int i = 0; i < c->app_n; i++) {
        int p = app_order_pos(c, c->apps[i]);
        idx[i] = i;
        rank[i] = p >= 0 ? p : base + i;
    }
    for (int i = 1; i < c->app_n; i++) {
        int v = idx[i], r = rank[i], j = i - 1;
        while (j >= 0 && (rank[j] > r ||
               (rank[j] == r && idx[j] > v))) {
            idx[j + 1] = idx[j]; rank[j + 1] = rank[j]; j--;
        }
        idx[j + 1] = v; rank[j + 1] = r;
    }
    char tmp[APP_ROWS][64];
    for (int i = 0; i < c->app_n; i++)
        snprintf(tmp[i], sizeof tmp[i], "%s", c->apps[idx[i]]);
    memcpy(c->apps, tmp, sizeof tmp[0] * (size_t)c->app_n);
}

static int visible_app_count(struct ctx *c)
{
    int n = 0;
    if (!c) return 0;
    for (int i = 0; i < c->app_n; i++)
        if (!app_is_hidden(c, c->apps[i])) n++;
    return n;
}

static int visible_app_at(struct ctx *c, int vis)
{
    if (!c || vis < 0) return -1;
    for (int i = 0; i < c->app_n; i++) {
        if (app_is_hidden(c, c->apps[i])) continue;
        if (vis-- == 0) return i;
    }
    return -1;
}

static int hidden_existing_count(struct ctx *c)
{
    int n = 0;
    if (!c) return 0;
    for (int i = 0; i < c->app_n; i++)
        if (app_is_hidden(c, c->apps[i])) n++;
    return n;
}

/* Apps-screen display tiles: visible apps (or, in show_hidden mode, the
 * hidden ones), plus at most one pseudo-tile: "Show hidden" in normal
 * mode, "Show all" in hidden mode when more than one is hidden
 * (reference openHiddenAppsModal). Returns -1 apps index for pseudo. */
static int display_tile_count(struct ctx *c)
{
    if (!c) return 0;
    if (c->show_hidden) {
        int n = hidden_existing_count(c);
        return n + (n > 1 ? 1 : 0);
    }
    return visible_app_count(c) + (hidden_existing_count(c) > 0 ? 1 : 0);
}

static int display_tile_apps_idx(struct ctx *c, int tile)
{
    if (!c || tile < 0) return -1;
    if (c->show_hidden) {
        for (int i = 0; i < c->app_n; i++) {
            if (!app_is_hidden(c, c->apps[i])) continue;
            if (tile-- == 0) return i;
        }
        return -1;
    }
    return visible_app_at(c, tile);
}

static const char *display_tile_name(struct ctx *c, int tile,
                                     char *buf, size_t cap)
{
    int idx = display_tile_apps_idx(c, tile);
    if (idx >= 0) {
        snprintf(buf, cap, "%s", c->apps[idx]);
        return buf;
    }
    if (c->show_hidden)
        snprintf(buf, cap, "%s", TR(c, "Show all"));
    else
        snprintf(buf, cap, TR(c, "Show hidden (%d)"),
                 hidden_existing_count(c));
    return buf;
}

/* Drop a hidden entry (show one app). Returns 1 when it was hidden. */
static int app_unhide(struct ctx *c, const char *name)
{
    if (!c || !c->state || !name) return 0;
    int n = state_count(c->state->hidden_n), at = -1;
    for (int i = 0; i < n; i++)
        if (!strncmp(c->state->hidden[i], name, 64)) { at = i; break; }
    if (at < 0) return 0;
    for (int i = at; i + 1 < n; i++)
        memmove(c->state->hidden[i], c->state->hidden[i + 1],
                sizeof c->state->hidden[i]);
    memset(c->state->hidden[n - 1], 0, sizeof c->state->hidden[n - 1]);
    c->state->hidden_n = n - 1;
    return 1;
}

/* Own apps: display names from our map (ui.omarchy.own_apps_map,
 * display-name<TAB>program<TAB>args, same file app_launch consults).
 * Only path-like programs (native executables we ship) become tiles;
 * vendor NAM names in a map never do. Loaded before the vendor DB so
 * APP_ROWS slots go to our apps first. Returns the first free slot. */
static int apps_load_own(struct ctx *c)
{
    const char *path = c->api->config_get(c->api->priv,
                                          "ui.omarchy.own_apps_map", "");
    if (!path || !path[0]) return 0;
    FILE *f = fopen(path, "r");
    if (!f) return 0;
    char line[512];
    while (fgets(line, sizeof line, f)) {
        if (!line[0] || line[0] == '#') continue;
        char *t1 = strchr(line, '\t');
        if (!t1) continue;
        *t1++ = 0;
        size_t len = strlen(line);
        while (len && (line[len - 1] == '\n' || line[len - 1] == '\r' ||
                       line[len - 1] == ' ' || line[len - 1] == '\t'))
            line[--len] = 0;
        char *t2 = strchr(t1, '\t');
        if (t2) *t2 = 0;
        len = strlen(t1);
        while (len && (t1[len - 1] == '\n' || t1[len - 1] == '\r' ||
                       t1[len - 1] == ' '))
            t1[--len] = 0;
        if (!line[0] || !strchr(t1, '/')) continue;
        int dup = 0;
        for (int k = 0; k < c->app_n; k++)
            if (!strcmp(c->apps[k], line)) { dup = 1; break; }
        if (dup || c->app_n >= APP_ROWS) continue;
        snprintf(c->apps[c->app_n++], sizeof c->apps[0], "%s", line);
        c->app_total++;
    }
    fclose(f);
    return c->app_n;
}

/* One-time default-hide of the vendor portal apps: every loaded DB
 * name (slots from..app_n) joins the hidden list unless already
 * there. Nothing is deleted (stock fallback/parity keep the DB);
 * Hidden apps shows them again, and our own apps (loaded first)
 * stay visible. Guarded by junk_seeded so a user's unhide sticks. */
static void state_seed_vendor_hidden(struct ctx *c, int from)
{
    if (!c->state || c->state->junk_seeded || from >= c->app_n) return;
    int seeded = 0;
    for (int i = from; i < c->app_n; i++) {
        const char *name = c->apps[i];
        if (app_is_hidden(c, name)) continue;
        int n = state_count(c->state->hidden_n);
        if (n >= OA_OMARCHY_ORDER_MAX) break;
        snprintf(c->state->hidden[n], sizeof c->state->hidden[n], "%s", name);
        c->state->hidden_n = n + 1;
        seeded++;
    }
    c->state->junk_seeded = 1;
    if (seeded)
        c->api->log(c->api->priv, OA_LOG_INFO,
                    "vendor apps hidden by default (%d); "
                    "Settings > Hidden apps shows them again", seeded);
}

static void apps_load(struct ctx *c)
{
    c->app_n = 0;
    c->app_total = 0;
    int db_from = apps_load_own(c);
    const oa_launcher_db_iface *db =
        c->api->lookup(c->api->priv, OA_SVC_LAUNCHER_DB, 1);
    if (!db) return;
    struct oa_launcher_list *list = NULL;
    int rc = db->read_parent ? db->read_parent(0, 0, 0, &list) : -1;
    if (rc != 0) list = NULL;
    if (!list) (void)db->read_all(&list);
    if (list) {
        size_t n = db->count(list);
        for (size_t i = 0; i < n; i++) {
            struct oa_launcher_row_view row;
            if (db->get(list, i, &row) != 0) continue;
            if (row.is_deleted || row.is_out_of_sync) continue;
            const char *name = row.application_name ? row.application_name : "";
            if (!name[0]) continue;
            int dup = 0;
            for (int k = 0; k < c->app_n; k++)
                if (!strcmp(c->apps[k], name)) { dup = 1; break; }
            if (dup) continue;
            c->app_total++;
            if (c->app_n < APP_ROWS)
                snprintf(c->apps[c->app_n++], sizeof c->apps[0], "%s", name);
        }
        if (c->app_total > 999) c->app_total = 999;
        db->release(list);
    }
    c->api->release(c->api->priv, OA_SVC_LAUNCHER_DB);
    state_seed_vendor_hidden(c, db_from);
    apps_apply_order(c);
}

static const char *SOURCE_NAMES[SOURCE_ROWS] = {
    "TV", "BACK AV", "HDMI 1", "HDMI 2", "HDMI 3",
    "YPbPr", "VGA / PC", "Wireless Display", "AV Share"
};
/* External video devices (ICE_ExternalGetVideoDevice): TV=0,
 * CVBS=15, HDMI1..3=17..19, YPbPr=20, VGA=16, WiDi=29 (vd 29 ->
 * internal decoder type 2), APM/apps=30 (vd 30 -> viu 25). */
static const int SOURCE_TYPES[SOURCE_ROWS] = { 0, 15, 17, 18, 19, 20, 16, 29, 30 };

/* Channel list view: runtime ingested active list first (EASI order), else
 * the stored service DB sorted by channel_no (the same fallback order the
 * vendor skin uses). Keeps the service held only for the helper's lifetime. */
struct om_chan_view {
    const oa_channel_iface *channels;
    const struct oa_channel_snapshot *snap;
    const oa_service_list_iface *services;
    const struct oa_service_list *list;
    struct om_chan_order {
        size_t idx;
        int64_t channel_no;
    } *order;
    size_t count;
    int runtime;
};

struct om_chan_entry {
    uint32_t handle;
    int64_t number;
    char name[OA_CHANNEL_NAME_MAX];
};

static int chan_order_cmp(const void *a, const void *b)
{
    const struct om_chan_order *x = a, *y = b;
    if (x->channel_no < y->channel_no)
        return -1;
    if (x->channel_no > y->channel_no)
        return 1;
    return (x->idx > y->idx) - (x->idx < y->idx);
}

static int chan_view_open(struct ctx *c, struct om_chan_view *v)
{
    memset(v, 0, sizeof *v);
    v->channels = c->api->lookup(c->api->priv, OA_SVC_CHANNELS, 1);
    v->snap = v->channels && v->channels->snapshot
                  ? v->channels->snapshot() : NULL;
    if (v->snap && v->snap->count > 0) {
        v->runtime = 1;
        v->count = v->snap->count;
        return 0;
    }
    if (v->channels) {
        c->api->release(c->api->priv, OA_SVC_CHANNELS);
        v->channels = NULL;
    }
    v->services = c->api->lookup(c->api->priv, OA_SVC_SERVICE_LIST, 1);
    v->list = v->services && v->services->snapshot
                  ? v->services->snapshot() : NULL;
    if (!v->list || v->list->count == 0)
        return 0;
    v->order = calloc(v->list->count, sizeof *v->order);
    if (!v->order)
        return -1;
    for (size_t i = 0; i < v->list->count; i++) {
        v->order[i].idx = i;
        v->order[i].channel_no = v->list->rows[i].channel_no;
    }
    qsort(v->order, v->list->count, sizeof *v->order, chan_order_cmp);
    v->count = v->list->count;
    return 0;
}

static void chan_view_close(struct ctx *c, struct om_chan_view *v)
{
    if (v->channels)
        c->api->release(c->api->priv, OA_SVC_CHANNELS);
    if (v->services)
        c->api->release(c->api->priv, OA_SVC_SERVICE_LIST);
    free(v->order);
    memset(v, 0, sizeof *v);
}

static int chan_view_entry(const struct om_chan_view *v, size_t index,
                           struct om_chan_entry *out)
{
    if (!v || !out || index >= v->count)
        return -1;
    memset(out, 0, sizeof *out);
    if (v->runtime) {
        const struct oa_channel_entry *e = &v->snap->entries[index];
        out->handle = e->handle;
        out->number = e->rsn ? (int64_t)e->rsn : (int64_t)(index + 1);
        snprintf(out->name, sizeof out->name, "%.*s",
                 (int)sizeof out->name - 1, e->name);
    } else {
        const struct oa_service_row *r = &v->list->rows[v->order[index].idx];
        out->handle = r->handle > 0 && r->handle <= UINT32_MAX
                          ? (uint32_t)r->handle : 0;
        out->number = r->channel_no;
        snprintf(out->name, sizeof out->name, "%.*s",
                 (int)sizeof out->name - 1, r->name);
    }
    if (!out->name[0])
        snprintf(out->name, sizeof out->name, "Channel %lld",
                 (long long)out->number);
    return 0;
}

static int chan_view_find(const struct om_chan_view *v, uint32_t handle,
                          const char *name, int fallback)
{
    if (v->count == 0)
        return -1;
    for (size_t i = 0; i < v->count; i++) {
        struct om_chan_entry e;
        if (chan_view_entry(v, i, &e) != 0)
            continue;
        if ((handle && e.handle == handle) ||
            (name && *name && !strcmp(name, e.name)))
            return (int)i;
    }
    if (fallback < 0)
        return 0;
    if ((size_t)fallback >= v->count)
        return (int)v->count - 1;
    return fallback;
}

static void chan_apply(struct ctx *c, const struct om_chan_entry *e);
static void miracast_stop(struct ctx *c);
static void intro_stop(struct ctx *c);
static void miracast_start(struct ctx *c);

static void chan_step(struct ctx *c, int dir)
{
    struct om_chan_view v;
    if (chan_view_open(c, &v) != 0) {
        chan_view_close(c, &v);
        return;
    }
    if (v.count == 0) {
        c->api->log(c->api->priv, OA_LOG_INFO,
                    "channels: no runtime or stored channel list");
        chan_view_close(c, &v);
        return;
    }
    int idx = chan_view_find(&v, c->channel_handle, c->channel_name,
                             c->channel_sel);
    if (idx < 0)
        idx = 0;
    idx = (idx + dir) % (int)v.count;
    if (idx < 0)
        idx += (int)v.count;
    struct om_chan_entry e;
    if (chan_view_entry(&v, (size_t)idx, &e) == 0) {
        c->channel_sel = idx;
        chan_apply(c, &e);
    }
    chan_view_close(c, &v);
}

static void chan_apply(struct ctx *c, const struct om_chan_entry *e)
{
    miracast_stop(c); /* leaving any WiDi session */
    int src_rc = 0;
    const oa_source_iface *src = c->api->lookup(c->api->priv, OA_SVC_SOURCE, 1);
    if (src) {
        int cur = src->current_type ? src->current_type() : 0;
        if (cur != 0 && src->select_type)
            src_rc = src->select_type(0);
        c->api->release(c->api->priv, OA_SVC_SOURCE);
    }
    int tuner_rc = 0;
    const oa_tuner_iface *tuner = c->api->lookup(c->api->priv, OA_SVC_TUNER, 1);
    if (tuner) {
        if (e->handle && tuner->select)
            tuner_rc = tuner->select(e->handle);
        c->api->release(c->api->priv, OA_SVC_TUNER);
    }
    snprintf(c->channel_name, sizeof c->channel_name, "%s", e->name);
    c->channel_handle = e->handle;
    c->channel_number = e->number;
    c->source_external = 0;
    c->tv_active = 1;
    c->source_overlay_type = 0;
    c->api->log(c->api->priv, OA_LOG_INFO,
                "channel -> %lld %s (handle %u, source rc=%d, tuner rc=%d)",
                (long long)e->number, e->name, e->handle, src_rc, tuner_rc);
    paint(c);
}

static void emit_action(struct ctx *c, uint8_t action, int arg,
                        const char *name);

/* Watch TV: select the TV source and tune the last channel
 * (first entry when none selected yet), mirroring the Channels
 * screen's apply path. With no channels at all, still select
 * the TV source so the tuner path is live. Shared by the dock
 * activation and the tracked-press release path. */
static void activate_tv(struct ctx *c)
{
    struct om_chan_view v;
    if (chan_view_open(c, &v) == 0 && v.count > 0) {
        int idx = chan_view_find(&v, c->channel_handle,
                                 c->channel_name, 0);
        struct om_chan_entry ce;
        if (idx >= 0 && chan_view_entry(&v, (size_t)idx, &ce) == 0) {
            c->channel_sel = idx;
            chan_view_close(c, &v);
            chan_apply(c, &ce);
            return;
        }
        chan_view_close(c, &v);
    }
    const oa_source_iface *src =
        c->api->lookup(c->api->priv, OA_SVC_SOURCE, 1);
    if (src) {
        int cur = src->current_type ? src->current_type() : 0;
        if (cur != 0 && src->select_type)
            (void)src->select_type(0);
        c->api->release(c->api->priv, OA_SVC_SOURCE);
    }
    c->source_external = 0;
    c->tv_active = 1;
    c->source_overlay_type = 0;
    emit_action(c, OA_ACTION_SOURCE, 0, "TV");
    paint(c);
}

static void dock_add(struct ctx *c, int kind, int app, const char *name,
                     const char *sub)
{
    if (c->dock_n >= HOME_TILES) return;
    struct dock_entry *e = &c->dock[c->dock_n++];
    e->kind = kind;
    e->app = app;
    snprintf(e->name, sizeof e->name, "%s", name ? name : "");
    snprintf(e->sub, sizeof e->sub, "%s", sub ? sub : "");
}

static void dock_build(struct ctx *c)
{
    c->dock_n = 0;
    dock_add(c, DOCK_TV, -1, "TV", "watch TV");
    for (int i = 0; i < c->app_n && c->dock_n < HOME_TILES; i++) {
        if (app_is_hidden(c, c->apps[i])) continue;
        dock_add(c, DOCK_APP, i, c->apps[i], "application");
    }
    static const struct { int kind; const char *name, *sub; } rest[] = {
        { DOCK_SOURCES, "Sources", "inputs" },
        { DOCK_APPS, "Apps", "catalog" },
        { DOCK_SETTINGS, "Settings", "system" },
        { DOCK_ABOUT, "About", "native shell" },
    };
    for (unsigned i = 0; i < sizeof rest / sizeof rest[0] &&
                       c->dock_n < HOME_TILES; i++)
        dock_add(c, rest[i].kind, -1, rest[i].name, rest[i].sub);
}

/* Detected format line for the current input, e.g.
 * "3840x2160 · 60Hz · HDR10". Returns 0 and fills buf, or -1. */
static int source_signal_line(struct ctx *c, int type, char *buf, size_t cap)
{
    const oa_source_iface *src =
        c->api->lookup(c->api->priv, OA_SVC_SOURCE, 1);
    int w = 0, h = 0, fps = 0, hdr = 0, rc;
    if (!src || !src->signal_info) {
        if (src) c->api->release(c->api->priv, OA_SVC_SOURCE);
        return -1;
    }
    rc = src->signal_info(type, &w, &h, &fps, &hdr);
    c->api->release(c->api->priv, OA_SVC_SOURCE);
    if (rc != 0 || w <= 0 || h <= 0)
        return -1;
    if (fps > 0 && fps % 100 == 0)
        snprintf(buf, cap, "%dx%d · %dHz · %s", w, h, fps / 100,
                 hdr ? "HDR10" : "SDR");
    else if (fps > 0)
        snprintf(buf, cap, "%dx%d · %.2fHz · %s", w, h, fps / 100.0,
                 hdr ? "HDR10" : "SDR");
    else
        snprintf(buf, cap, "%dx%d · %s", w, h, hdr ? "HDR10" : "SDR");
    return 0;
}

static const char *current_source_name(struct ctx *c, char *buf, size_t cap)
{
    int source = -1;
    const oa_settings_iface *set =
        c->api->lookup(c->api->priv, OA_SVC_SETTINGS, 1);
    if (set) {
        (void)set->get_int("m_current_source", &source);
        c->api->release(c->api->priv, OA_SVC_SETTINGS);
    }
    const char *name = NULL;
    switch (source) {
    case 0: name = "TV"; break;
    case 3: name = "BACK AV"; break;
    case 5: name = "HDMI 1"; break;
    case 6: name = "HDMI 2"; break;
    case 7: name = "HDMI 3"; break;
    case 9: name = "YPbPr"; break;
    case 10: name = "VGA / PC"; break;
    case 12: name = "Wireless Display"; break;
    case 13: name = "AV Share"; break;
    default: break;
    }
    if (!name) {
        const oa_source_iface *src =
            c->api->lookup(c->api->priv, OA_SVC_SOURCE, 1);
        if (src) {
            int type = src->current_type();
            for (int i = 0; i < SOURCE_ROWS; i++)
                if (SOURCE_TYPES[i] == type) { name = SOURCE_NAMES[i]; break; }
            c->api->release(c->api->priv, OA_SVC_SOURCE);
        }
    }
    if (!name) name = "unknown";
    snprintf(buf, cap, "%s", name);
    return buf;
}

static int current_volume(struct ctx *c)
{
    int v = c->volume;
    if (v < 0) {
        const oa_audio_iface *a = c->api->lookup(c->api->priv, OA_SVC_AUDIO, 1);
        if (a) {
            if (a->get_volume) v = a->get_volume();
            c->api->release(c->api->priv, OA_SVC_AUDIO);
        }
    }
    return v;
}

/* ---------------------------------------------------------------- shell */

static int wp_pick_of(struct ctx *c)
{
    int p = c && c->state ? (int)c->state->wp_pick : -2;
    return p < -2 || p >= WP_COUNT ? -2 : p;
}

static int wp_dim_of(struct ctx *c)
{
    int d = c && c->state ? (int)c->state->wp_dim : 0;
    return d < 0 || d >= WP_DIM_PERCENTS ? 0 : d;
}

/* Resolve the wallpaper asset name for the current theme/state, or
 * NULL for the procedural gradient. Dimming is applied at runtime
 * (wp_dimmed): pre-darkened asset variants tripled the raw RGBA
 * bundle size and do not fit the TV /buffer alongside both
 * bundles (232 MB total). */
static const char *wp_asset_for(struct ctx *c, char *buf, size_t cap)
{
    int pick = wp_pick_of(c);
    int idx = -1;
    if (pick >= 0) {
        idx = pick;
    } else if (pick == -2) {
        for (int i = 0; i < WP_COUNT; i++)
            if (!strcmp(WALLPAPERS[i].theme, THEMES[c->theme].name)) {
                idx = i;
                break;
            }
    }
    if (idx < 0) return NULL;
    snprintf(buf, cap, "%s", WALLPAPERS[idx].asset);
    return buf;
}

/* Effective wallpaper asset name (config override wins), "" if none. */
static void resolved_wp_name(struct ctx *c, char *buf, size_t cap)
{
    const char *wp = c->api->config_get(c->api->priv,
                                        "ui.omarchy.wallpaper", "");
    if (wp && wp[0]) {
        snprintf(buf, cap, "%s", wp);
        return;
    }
    if (!wp_asset_for(c, buf, cap))
        buf[0] = '\0';
}

/* Runtime-dimmed copy of a wallpaper icon (level 1 = 25% darker,
 * 2 = 50%), cached by asset+level. Returns NULL on allocation
 * failure (caller falls back to the undimmed blit). */
static const unsigned char *wp_dimmed(struct ctx *c, const char *name,
                                      const oa_ui_icon *ic, int dim)
{
    char key[48];
    snprintf(key, sizeof key, "%s#%d", name, dim);
    if (c->wp_dim_buf && !strcmp(c->wp_dim_key, key))
        return c->wp_dim_buf;
    size_t need = (size_t)ic->w * (size_t)ic->h * 4u;
    if (need > c->wp_dim_len) {
        unsigned char *nb = realloc(c->wp_dim_buf, need);
        if (!nb)
            return NULL;
        c->wp_dim_buf = nb;
        c->wp_dim_len = need;
    }
    unsigned keep = (unsigned)(100 - dim * 25); /* percent kept */
    size_t npx = (size_t)ic->w * (size_t)ic->h;
    for (size_t i = 0; i < npx; i++) {
        const unsigned char *s = ic->rgba + i * 4;
        unsigned char *d = c->wp_dim_buf + i * 4;
        d[0] = (unsigned char)((unsigned)s[0] * keep / 100u);
        d[1] = (unsigned char)((unsigned)s[1] * keep / 100u);
        d[2] = (unsigned char)((unsigned)s[2] * keep / 100u);
        d[3] = s[3];
    }
    snprintf(c->wp_dim_key, sizeof c->wp_dim_key, "%s", key);
    return c->wp_dim_buf;
}

static int blit_wp_image(struct ctx *c, int W, int H, const char *name,
                         const unsigned char *rgba_override)
{
    if (!name || !name[0] || !c->d->icon)
        return 0;
    const oa_ui_icon *ic = c->d->icon(name);
    if (!ic || !ic->rgba)
        return 0;
    const unsigned char *src = rgba_override ? rgba_override : ic->rgba;
    int dim = rgba_override ? 0 : wp_dim_of(c);
    if (dim) {
        const unsigned char *dimmed = wp_dimmed(c, name, ic, dim);
        if (dimmed)
            src = dimmed;
    }
    /* Unscaled blit when the asset already matches the display:
     * per-frame blit_scaled measured 1.6-3.2 s on the TV Mali. */
    if (ic->w == W && ic->h == H && c->d->blit(0, 0, W, H, src) == 0)
        return 1;
    if (c->d->blit_scaled &&
        c->d->blit_scaled(0, 0, W, H, ic->w, ic->h, src) == 0)
        return 1;
    return 0;
}

/* Incoming wallpaper with per-pixel alpha scaled by p255, prepared
 * in the reusable scratch buffer and blitted over the old one. */
static int blit_wp_faded(struct ctx *c, int W, int H, const char *name, int p255)
{
    if (!name || !name[0] || !c->d->icon)
        return 0;
    const oa_ui_icon *ic = c->d->icon(name);
    if (!ic || !ic->rgba)
        return 0;
    size_t need = (size_t)ic->w * (size_t)ic->h * 4u;
    if (need > c->wp_scratch_len) {
        unsigned char *nb = realloc(c->wp_scratch, need);
        if (!nb)
            return 0;
        c->wp_scratch = nb;
        c->wp_scratch_len = need;
    }
    size_t npx = (size_t)ic->w * (size_t)ic->h;
    unsigned keep = (unsigned)(100 - wp_dim_of(c) * 25);
    for (size_t i = 0; i < npx; i++) {
        const unsigned char *s = ic->rgba + i * 4;
        unsigned char *d = c->wp_scratch + i * 4;
        d[0] = (unsigned char)((unsigned)s[0] * keep / 100u);
        d[1] = (unsigned char)((unsigned)s[1] * keep / 100u);
        d[2] = (unsigned char)((unsigned)s[2] * keep / 100u);
        d[3] = (unsigned char)((unsigned)s[3] * (unsigned)p255 / 255u);
    }
    if (ic->w == W && ic->h == H &&
        c->d->blit(0, 0, W, H, c->wp_scratch) == 0)
        return 1;
    if (c->d->blit_scaled &&
        c->d->blit_scaled(0, 0, W, H, ic->w, ic->h, c->wp_scratch) == 0)
        return 1;
    return 0;
}

/* Wallpaper intro clip (<asset>intro.h264 next to the wallpaper
 * assets): plays once when its wallpaper becomes active (theme
 * load / picker), upstream-style; absent file or decoder = still. */
/* NOTE: no renderer toggle around playback. The plane-commit
 * ioctl faults EFAULT after the EGL worker has been stopped
 * (its teardown unregisters the kernel plane handler), while it
 * succeeds with the worker running — probed on-TV. EGL presents
 * continue during the clip; the skin's transparent canvas lets
 * the video plane show through. */
/* Miracast (Wireless Display) helper lifecycle: launched when
 * the WiDi source is selected, stopped on leaving it. The
 * helper does RTSP/WFD handshake + RTP/TS demux + MFC decode
 * to panel. Alongside it, oa-p2p.sh brings up a Wi-Fi P2P
 * autonomous GO (vendor wpa_supplicant + udhcpd) so P2P
 * sources (GNOME Network Displays) can discover and join;
 * LAN/mDNS sources reach the helper directly. */
static void miracast_p2p_spawn(struct ctx *c, const char *action)
{
    const char *off = c->api->config_get(c->api->priv,
                                         "ui.omarchy.miracast_p2p", "");
    if (off && strcmp(off, "0") == 0)
        return;
    const char *bin = c->api->config_get(c->api->priv,
                                         "ui.omarchy.miracast_p2p_bin",
                                         "/buffer/openaurora/oa-p2p.sh");
    pid_t pid = fork();
    if (pid == 0) {
        int devnull = open("/dev/null", O_RDONLY);
        if (devnull >= 0) {
            dup2(devnull, STDIN_FILENO);
            close(devnull);
        }
        for (int fd = 3; fd < 256; fd++)
            close(fd);
        (void)setsid();
        execl("/bin/sh", "sh", bin, action, (char *)NULL);
        _exit(127);
    }
    c->api->log(c->api->priv, OA_LOG_INFO,
                "ui_omarchy: miracast p2p %s spawned pid=%d",
                action, (int)pid);
}

static void miracast_stop(struct ctx *c)
{
    /* GO teardown first (detached): overlaps the helper grace
     * wait below instead of serialising after it. */
    miracast_p2p_spawn(c, "stop");
    if (c->miracast_pid <= 0)
        return;
    kill(c->miracast_pid, SIGTERM);
    int done = 0;
    /* Grace must cover the helper's session cleanup (join RTP
     * thread + FIFO close + introplay EOS exit/restore, which
     * lags seconds): SIGKILLing mid-cleanup leaves the video
     * plane latched to the dead decoder fb (black HDMI after). */
    for (int i = 0; i < 80 && !done; i++) {
        int st;
        pid_t r = waitpid(c->miracast_pid, &st, WNOHANG);
        if (r == c->miracast_pid || (r < 0 && errno != EINTR))
            done = 1;
        else
            usleep(100000);
    }
    if (!done) {
        kill(c->miracast_pid, SIGKILL);
        int st;
        while (waitpid(c->miracast_pid, &st, 0) < 0 && errno == EINTR) {}
    }
    c->api->log(c->api->priv, OA_LOG_INFO,
                "ui_omarchy: miracast helper stopped");
    c->miracast_pid = 0;
}

/* Cobalt plane yield (display v6): unbind our DRM plane before
 * spawning Cobalt (stock order: mute planes, then start process)
 * and reclaim it on stop/reap. Idempotent; absent v6 just warns. */
static void cobalt_plane_yield(struct ctx *c, int yield)
{
    const oa_display_iface *disp =
        c->api->lookup(c->api->priv, OA_SVC_DISPLAY, 6);
    if (!disp || !disp->yield_plane || !disp->reclaim_plane) {
        c->api->log(c->api->priv, OA_LOG_WARN,
                    "ui_omarchy: display v6 unavailable, plane %s skipped",
                    yield ? "yield" : "reclaim");
        return;
    }
    int rc = yield ? disp->yield_plane() : disp->reclaim_plane();
    if (rc != 0)
        c->api->log(c->api->priv, OA_LOG_WARN,
                    "ui_omarchy: plane %s failed rc=%d",
                    yield ? "yield" : "reclaim", rc);
    c->api->release(c->api->priv, OA_SVC_DISPLAY);
}

static void cine_stream_finish(struct ctx *c, int natural_eos);
static long cine_resume_get(const char *url);

/* Restore the pre-stream source (scaler back to HDMI/TV).
 * Shared by stream_stop (BACK) and the EOS/failure reap path:
 * without it a helper exit left the set on type 29. */
static void stream_restore_source(struct ctx *c)
{
    if (c->stream_prev_type >= 0 && c->stream_prev_type != 29) {
        const oa_source_iface *src =
            c->api->lookup(c->api->priv, OA_SVC_SOURCE, 1);
        if (src) {
            if (src->select_type)
                (void)src->select_type(c->stream_prev_type);
            c->api->release(c->api->priv, OA_SVC_SOURCE);
        }
        c->source_overlay_type = c->stream_prev_type;
        c->source_external =
            (c->stream_prev_type != 0 && c->stream_prev_type != 30);
        c->tv_active = (c->stream_prev_type == 0);
    } else {
        c->source_external = 0;
    }
    c->stream_prev_type = -1;
}

/* Generic stream playback (pane-line "play:<url>" actions):
 * oa-player demuxes TS/HLS in-process (MFC decode via gstomx,
 * fb0 present, esplayer audio; no helper processes). Playing
 * owns the panel like an external source (transparent canvas);
 * Back stops it. ui.omarchy.stream_bin overrides the helper
 * (e.g. back to oa-stream). */
static void stream_stop(struct ctx *c)
{
    if (c->stream_pid <= 0)
        return;
    pid_t pid = c->stream_pid;
    c->stream_pid = 0;
    kill(pid, SIGTERM);
    int done = 0;
    for (int i = 0; i < 80 && !done; i++) {
        int st;
        pid_t r = waitpid(pid, &st, WNOHANG);
        if (r == pid || (r < 0 && errno != EINTR))
            done = 1;
        else
            usleep(100000);
    }
    if (!done) {
        kill(pid, SIGKILL);
        int st;
        while (waitpid(pid, &st, 0) < 0 && errno != EINTR) {}
    }
    cine_stream_finish(c, 0); /* BACK stop: save resume position */
    if (c->panel_yield) {
        c->panel_yield = 0;
        cobalt_plane_yield(c, 0);
    }
    c->api->log(c->api->priv, OA_LOG_INFO,
                "ui_omarchy: stream stopped pid=%d", (int)pid);
    stream_restore_source(c);
}

/* On-TV resolver URLs (oa-yt serve on loopback) play through the
 * stock Cobalt browser instead of oa-stream: Cobalt's progressive
 * demuxer + Novatek video decoder (the vendor YouTube app's own
 * playback path) present hardware frames without introplay's
 * pacing hitches. Rewrite /play? to the /v.html player page. */
static int cobalt_page_url(const char *url, char *out, size_t cap)
{
    static const char pre[] = "http://127.0.0.1:8780/play?";
    static const char mid[] = "http://127.0.0.1:8780/v.html?";
    size_t plen = sizeof pre - 1;

    if (strncmp(url, pre, plen) != 0)
        return 0;
    if (snprintf(out, cap, "%s%s", mid, url + plen) >= (int)cap)
        return 0;
    return 1;
}

static void stream_play(struct ctx *c, const char *url)
{
    if (!url || !*url)
        return;
    if (c->miracast_pid > 0)
        miracast_stop(c);
    intro_stop(c);
    saver_set(c, 0);
    if (c->stream_pid > 0)
        stream_stop(c);
    /* Switch the watched source to Wireless Display (29) first:
     * that stops the VIU scaler on plane 55 so the stream's fb0
     * present owns it (as Miracast casts do). The type-29 tile
     * path is the only miracast_start caller; source_changed
     * itself never spawns the helper. */
    c->stream_prev_type = -1;
    {
        const oa_source_iface *src =
            c->api->lookup(c->api->priv, OA_SVC_SOURCE, 1);
        if (src) {
            if (src->current_type)
                c->stream_prev_type = src->current_type();
            if (src->select_type)
                (void)src->select_type(29);
            c->api->release(c->api->priv, OA_SVC_SOURCE);
            c->source_overlay_type = 29;
        }
    }
    snprintf(c->stream_url, sizeof c->stream_url, "%s", url);
    c->stream_live =
        (strstr(url, ".m3u8") != NULL) ||
        (c->screen == SCREEN_CINEMARCHY &&
         (c->cine_src == CINE_SRC_IPTV || c->cine_src == CINE_SRC_LIVE));
    unlink("/tmp/oa-player-pos.txt"); /* stale pos must not leak in */
    long resume_ms = c->stream_live ? 0 : cine_resume_get(url);
    char page_url[512];
    /* Cobalt presenting needs the stock app-layer plane enable
     * (appmgr/HAL at app foreground), not yet recovered: it
     * launches and loads but never reaches scanout. Gate the
     * branch off until that lands; oa-player remains the path. */
    int cobalt_on = 0;
    {
        const char *on = c->api->config_get(c->api->priv,
                                            "ui.omarchy.cobalt_player",
                                            "0");
        cobalt_on = on && on[0] == '1';
    }
    int use_cobalt = cobalt_on &&
                     cobalt_page_url(url, page_url, sizeof page_url);
    const char *bin = use_cobalt
        ? c->api->config_get(c->api->priv, "ui.omarchy.cobalt_bin",
                             "/buffer/openaurora/oa-cobalt.sh")
        : c->api->config_get(c->api->priv,
                             "ui.omarchy.stream_bin",
                             "/buffer/openaurora/oa-player");
    if (use_cobalt) {
        c->panel_yield = 1; /* Cobalt's EGL owns fb1 until stop/reap */
        cobalt_plane_yield(c, 1);
    }
    pid_t pid = fork();
    if (pid == 0) {
        int devnull = open("/dev/null", O_RDONLY);
        if (devnull >= 0) {
            dup2(devnull, STDIN_FILENO);
            close(devnull);
        }
        for (int fd = 3; fd < 256; fd++)
            close(fd);
        (void)setsid();
        /* esplayer audio init needs librt+libnpc preloaded from
         * process start (live-verified: without it Audio_Initial
         * asserts gst_audio_decoder); core env carries neither. */
        if (access("/lib/librt.so.1", F_OK) == 0 &&
            access("/vendor/lib/nlib/libnpc.so", F_OK) == 0)
            setenv("LD_PRELOAD", "/lib/librt.so.1:/vendor/lib/nlib/libnpc.so", 1);
        if (!getenv("ALSA_CONFIG_PATH"))
            setenv("ALSA_CONFIG_PATH", "/vendor/etc/alsa.conf", 1);
        /* oa-player's gstomx pipeline must bind the vendor
         * libgstreamer instance the plugins use (loader env at
         * exec time; live-verified standalone configuration). */
        if (!use_cobalt && access("/vendor/lib/gstreamer", F_OK) == 0)
            setenv("LD_LIBRARY_PATH", "/vendor/lib:/vendor/lib/gstreamer", 1);
        if (!use_cobalt && resume_ms >= 20000) {
            char sb[24];
            snprintf(sb, sizeof sb, "%lld", (long long)resume_ms);
            setenv("OA_PLAYER_START_MS", sb, 1);
        }
        execl(bin, use_cobalt ? "oa-cobalt" : "oa-player",
              use_cobalt ? page_url : url, (char *)NULL);
        _exit(127);
    }
    if (pid < 0) {
        c->api->log(c->api->priv, OA_LOG_WARN,
                    "ui_omarchy: stream helper fork failed");
        return;
    }
    c->stream_pid = pid;
    c->source_external = 1;
    c->lm_open = 0;
    c->api->log(c->api->priv, OA_LOG_INFO,
                "ui_omarchy: stream started pid=%d url=%s",
                (int)pid, url);
}

/* Drawer-tile stream trigger (/tmp/oa-stream): first line is a stream
 * URL (play via stream_play so the source-switch/restore lifecycle
 * applies) or "widget:iptv" (open the IPTV widget detail to browse).
 * Written atomically (tmp+mv) by oa-iptv.sh; consumed here. */
#define STREAM_TRIGGER "/tmp/oa-stream"
static int title_is_iptv(const char *t)
{
    const char *want = "iptv";
    if (!t)
        return 0;
    while (*want) {
        char ch = *t++;
        if (ch >= 'A' && ch <= 'Z')
            ch = (char)(ch - 'A' + 'a');
        if (ch != *want++)
            return 0;
    }
    return *t == '\0';
}
static void stream_poll(struct ctx *c)
{
    FILE *f = fopen(STREAM_TRIGGER, "r");
    if (!f)
        return;
    char buf[1024];
    size_t n = fread(buf, 1, sizeof buf - 1, f);
    fclose(f);
    unlink(STREAM_TRIGGER);
    buf[n] = '\0';
    char *nl = strchr(buf, '\n');
    if (nl)
        *nl = '\0';
    while (n && (buf[n - 1] == '\r' || buf[n - 1] == ' ' || buf[n - 1] == '\t'))
        buf[--n] = '\0';
    char *url = buf;
    while (*url == ' ' || *url == '\t')
        url++;
    if (!c->active || c->suspended || c->boot_active) {
        c->api->log(c->api->priv, OA_LOG_WARN,
                    "ui_omarchy: stream trigger dropped (not active)");
        return;
    }
    if (!strcmp(url, "cine") || !strncmp(url, "cine:", 5)) {
        int s = url[4] == ':' ? cine_src_from_name(url + 5) : -1;
        if (s >= 0)
            cine_open_src(c, s);
        else
            cine_open(c);
        return;
    }
    if (!*url || !strcmp(url, "widget:iptv")) {
        lm_open_list(c, 3);
        for (int i = 0; i < c->lm_n; i++) {
            int arg = c->lm_items[i].arg;
            oa_lua_pane p;
            memset(&p, 0, sizeof p);
            if (arg >= 0 && c->lua && c->lua->pane_at &&
                c->lua->pane_at(arg, &p) == 0 && title_is_iptv(p.title)) {
                c->lm_detail = arg;
                lm_fill(c, 4);
                paint(c);
                break;
            }
        }
        return;
    }
    c->api->log(c->api->priv, OA_LOG_INFO,
                "ui_omarchy: stream trigger %s", url);
    stream_play(c, url);
}

static void miracast_start(struct ctx *c)
{
    /* The helper (RTSP sink + mDNS) always launches on WiDi
     * select; only its decode-to-panel leg is opt-in
     * (ui.omarchy.miracast_decode=1). Decode is a second MFC
     * session of the boot: casts presented frames on fb0 but
     * the owner saw black/bars, and the orphaned session left
     * HDMI black until reboot (2026-12-18; lifecycle fixes in
     * oa-miracast/oa-introplay). Sink-only mode runs no MFC
     * session, so it cannot latch the plane. */
    int decode_on = 0;
    {
        const char *on = c->api->config_get(c->api->priv,
                                            "ui.omarchy.miracast_decode",
                                            "");
        decode_on = on && strcmp(on, "1") == 0;
    }
    if (c->miracast_pid > 0) {
        /* Reap a helper that already exited (zombie) so a fresh
         * cast can start without an intervening source switch. */
        int st;
        pid_t r = waitpid(c->miracast_pid, &st, WNOHANG);
        if (r == c->miracast_pid || (r < 0 && errno != EINTR))
            c->miracast_pid = 0;
        else
            return;
    }
    const char *bin = c->api->config_get(c->api->priv,
                                         "ui.omarchy.miracast_bin",
                                         "/buffer/openaurora/oa-miracast");
    pid_t pid = fork();
    if (pid == 0) {
        int devnull = open("/dev/null", O_RDONLY);
        if (devnull >= 0) {
            dup2(devnull, STDIN_FILENO);
            close(devnull);
        }
        /* Clean fd table like wp_intro's child: with the full
         * core fd set inherited, the helper's DRM/cache ioctls
         * fault EBADF and frames never reach the panel. */
        for (int fd = 3; fd < 256; fd++)
            close(fd);
        if (!decode_on)
            setenv("OA_MIRACAST_NO_DECODE", "1", 1);
        (void)setsid();
        execl(bin, "oa-miracast", (char *)NULL);
        _exit(127);
    }
    if (pid < 0) {
        c->api->log(c->api->priv, OA_LOG_WARN,
                    "ui_omarchy: miracast helper fork failed");
        return;
    }
    c->miracast_pid = pid;
    c->api->log(c->api->priv, OA_LOG_INFO,
                "ui_omarchy: miracast helper started pid=%d",
                (int)pid);
    miracast_p2p_spawn(c, "start");
}

static void intro_stop(struct ctx *c)
{
    if (c->intro_timer) {
        c->api->timer_del(c->api->priv, c->intro_timer);
        c->intro_timer = 0;
    }
    if (c->intro) {
        oa_wp_intro_stop(c->intro);
        c->intro = NULL;
    }
    c->intro_seq = 0;
    c->intro_asset[0] = '\0';
}

/* Intro playback runs on the hardware video plane (subprocess);
 * this tick only watches for completion to repaint the still.
 * Repaints are limited to the fade-in window (last 40% of the
 * clip): before that the chrome is static and the canvas is
 * transparent, so painting at 66 ms only burns the host loop and
 * queues presents ahead of key handling — the default theme felt
 * dramatically slower than the others for exactly this reason. */
static void intro_tick(void *ud)
{
    struct ctx *c = ud;
    if (!c || !c->active || c->suspended || c->boot_active || !c->intro)
        return;
    if (oa_wp_intro_done(c->intro)) {
        paint(c); /* background() stops the intro and draws the still */
        return;
    }
    /* Fade clock starts at the first presented frame, not at
     * helper spawn: spawn->first-frame latency (prime copy +
     * preroll) can exceed the pre-fade window, which made the
     * UI fade in the moment the animation appeared. */
    if (!c->intro_ready_ms && oa_wp_intro_ready(c->intro))
        c->intro_ready_ms = now_ms_of(c);
    /* Startup playbook timeout: if the helper never presents a
     * first frame, abandon the cover and show the still instead of
     * holding transparent until the 25 s watchdog. */
    if (!oa_wp_intro_ready(c->intro) && c->intro_start_ms &&
        now_ms_of(c) - c->intro_start_ms > 6000) {
        c->api->log(c->api->priv, OA_LOG_WARN,
                    "intro: no first frame in 6s; stopping to still");
        intro_stop(c);
        paint(c);
        return;
    }
    if (!oa_wp_intro_playing(c->intro) || c->source_external)
        return;
    if (c->intro_dur_ms && c->intro_ready_ms) {
        uint64_t el = now_ms_of(c) - c->intro_ready_ms;
        if (el < (uint64_t)c->intro_dur_ms * 3u / 5u)
            return;
    }
    paint(c);
}

/* Base asset name without the dim suffix ("wp2d1" -> "wp2"): intro
 * clips exist only for the undimmed base asset. */
static void intro_base(const char *asset, char *buf, size_t cap)
{
    snprintf(buf, cap, "%s", asset ? asset : "");
    size_t n = strlen(buf);
    if (n >= 3 && buf[n - 2] == 'd' && buf[n - 1] >= '0' && buf[n - 1] <= '9')
        buf[n - 2] = '\0';
}

static void intro_try_start(struct ctx *c, const char *asset)
{
    char base[32];
    intro_stop(c);
    if (!asset || !asset[0]) {
        return;
    }
    intro_base(asset, base, sizeof base);
    asset = base;
    const char *off = c->api->config_get(c->api->priv, "ui.omarchy.intro", "");
    if (off && !strcmp(off, "off")) {
        return;
    }
    const char *dirs[3];
    dirs[0] = c->api->config_get(c->api->priv, "ui.omarchy.intro_dir", "");
    dirs[1] = c->api->config_get(c->api->priv, "ui.dir", "");
    dirs[2] = "./ui";
    char path[512];
    path[0] = '\0';
    for (int i = 0; i < 3; i++) {
        if (!dirs[i] || !dirs[i][0])
            continue;
        snprintf(path, sizeof path, "%s/%sintro.h264", dirs[i], asset);
        FILE *f = fopen(path, "rb");
        if (f) {
            fclose(f);
            break;
        }
        path[0] = '\0';
    }
    if (!path[0]) {
        return;
    }
    /* Known intro geometries (assets are generated at these sizes;
     * the helper paces playback to this framerate). */
    /* Native source frame rates (mostly 24fps; totoro is 30fps).
     * All-intra encodes at native fps — see make_wallpapers.py. */
    static const struct { const char *asset; int w, h, fps_n, fps_d, frames; } dims[] = {
        { "wp0", 1920, 1080, 24, 1, 132 },
        { "wp1", 1920, 1080, 24, 1, 127 },
        { "wp2", 1920, 1080, 30, 1, 156 },
        { "wp3", 1920, 1080, 24, 1, 110 },
        { "wp4", 1920, 1080, 24, 1, 168 },
        { "wp5", 1920, 1080, 24, 1, 168 },
        { "wp6", 1920, 1080, 24, 1, 163 },
        { "wp7", 1920, 1080, 24, 1, 168 },
        { "wp8", 1920, 1080, 24, 1, 168 },
        { "wp9", 1920, 1080, 24, 1, 168 },
    };
    const void *d = NULL;
    for (size_t i = 0; i < sizeof dims / sizeof dims[0]; i++)
        if (!strcmp(dims[i].asset, asset))
            d = &dims[i];
    if (!d) {
        return;
    }
    const struct { const char *asset; int w, h, fps_n, fps_d, frames; } *dim = d;
    int irc = oa_wp_intro_start(&c->intro, path, dim->w, dim->h,
                                dim->fps_n, dim->fps_d);
    if (irc == 0) {
        snprintf(c->intro_asset, sizeof c->intro_asset, "%s", asset);
        c->intro_seq = 0;
        c->intro_logged = 0;
        c->intro_start_ms = now_ms_of(c);
        c->intro_ready_ms = 0;
        c->intro_dur_ms = dim->fps_n > 0
            ? (uint32_t)((uint64_t)dim->frames * 1000u * (uint32_t)dim->fps_d /
                         (uint32_t)dim->fps_n)
            : 0;
        if (!c->intro_timer)
            c->intro_timer = c->api->timer_add(c->api->priv, 0, 66,
                                               intro_tick, c);
        c->api->log(c->api->priv, OA_LOG_INFO, "intro: playing %s", path);
    } else {
        c->api->log(c->api->priv, OA_LOG_WARN,
                    "intro: start failed (%d) for %s", irc, path);
    }
}

static void background(struct ctx *c, int W, int H, const struct om_theme *t)
{
    char wpbuf[32];
    resolved_wp_name(c, wpbuf, sizeof wpbuf);
    char wpbase[32];
    intro_base(wpbuf, wpbase, sizeof wpbase);
    if (c->intro && !strcmp(c->intro_asset, wpbase)) {
        if (oa_wp_intro_playing(c->intro))
            return; /* transparent bg: hardware video plane shows */
        intro_stop(c); /* finished: fall through to the still */
    }
    if (c->fade_active && c->fade_prev_wp[0] && wpbuf[0] &&
        strcmp(c->fade_prev_wp, wpbuf) != 0) {
        if (blit_wp_image(c, W, H, c->fade_prev_wp, NULL)) {
            if (blit_wp_faded(c, W, H, wpbuf, c->fade_p))
                return;
            if (blit_wp_image(c, W, H, wpbuf, NULL))
                return;
            return; /* old wallpaper stays until the fade completes */
        }
    }
    if (wpbuf[0] && blit_wp_image(c, W, H, wpbuf, NULL))
        return;
    /* Theme gradient. Cheap horizontal bands avoid a large asset when no
     * wallpaper is configured. */
    for (int i = 0; i < 64; i++) {
        int r = mix(t->bg[0], t->panel[0], i * 100 / 63);
        int g = mix(t->bg[1], t->panel[1], i * 100 / 63);
        int b = mix(t->bg[2], t->panel[2], i * 100 / 63);
        c->d->fill(0, i * H / 64, W, H / 64 + 1, r, g, b);
    }
    /* A muted accent wash in the top-right, matching the browser's
     * wallpaper glow without alpha fills. */
    for (int i = 0; i < 5; i++) {
        int inset = i * 24;
        int w = W / 3 - inset;
        if (w <= 0) break;
        int pct = 5 + i * 2;
        c->d->fill(W - W / 3 + inset / 2, 60 + inset / 2, w, 4,
                   mix(t->bg[0], t->accent[0], pct),
                   mix(t->bg[1], t->accent[1], pct),
                   mix(t->bg[2], t->accent[2], pct));
    }
}

/* Animation tick: vendor APNG cadence is 30 ms (TODO cadence item;
 * measured on-TV 2026-12-17: paints hold the tick at 15-21 ms). */
#define ANIM_TICK_MS 30u
static void anim_tick(void *ud);
#define GLIDE_MS 180u
static void anim_ensure_timer(struct ctx *c)
{
    if (c->anim_timer)
        return;
    c->anim_timer = c->api->timer_add(c->api->priv, 0, ANIM_TICK_MS,
                                      anim_tick, c);
    if (!c->anim_timer) {
        c->screen_fade_active = 0;
        for (int i = 0; i < GLIDE_COUNT; i++)
            c->glides[i].active = 0;
    }
}
/* Interpolated focus rect: first sight snaps, retargets glide from
 * the last drawn rect over GLIDE_MS with smoothstep easing. */
static int glide_rect(struct ctx *c, int id, int x, int y, int w, int h,
                      int *ox, int *oy, int *ow, int *oh)
{
    oa_glide *g = &c->glides[id];
    if (oa_glide_matches(g, x, y, w, h)) {
        if (g->active)
            oa_glide_advance(g, c->frame_now_ms, GLIDE_MS);
        else
            oa_glide_snap(g, x, y, w, h);
    } else if (g->valid) {
        oa_glide_retarget(g, x, y, w, h, c->frame_now_ms);
        anim_ensure_timer(c);
    } else {
        g->valid = 1;
        oa_glide_snap(g, x, y, w, h);
    }
    *ox = g->cx;
    *oy = g->cy;
    *ow = g->cw;
    *oh = g->ch;
    return 0;
}

static void bar(struct ctx *c, int W, const struct om_theme *t)
{
    panel_fill(c, 0, 0, W, BAR_H, t->panel[0], t->panel[1], t->panel[2]);
    c->d->fill(0, BAR_H - 1, W, 1, mix(t->panel[0], t->fg[0], 18),
               mix(t->panel[1], t->fg[1], 18), mix(t->panel[2], t->fg[2], 18));

    int logo_sel = c->zone == ZONE_BAR && c->bar_focus == 0;
    int lx = 32, ly = 14;
    if (c->zone == ZONE_BAR) {
        int gx, gy, gw, gh, tx, ty, tw, th;
        if (logo_sel) {
            tx = lx - 4;
            ty = ly - 4;
            tw = 32;
            th = 32;
        } else {
            tx = 96 + (c->bar_focus - 1) * 46 - 6;
            ty = 9;
            tw = 46;
            th = 34;
        }
        (void)glide_rect(c, GLIDE_BAR, tx, ty, tw, th, &gx, &gy, &gw, &gh);
        panel_fill(c, gx, gy, gw, gh, t->panel2[0], t->panel2[1], t->panel2[2]);
    }
    /* Upstream Omarchy icon tile (logo_glyph.h): black square-spiral
     * on the brand green field (#9ECE6A sampled from pulse/omarchy.png).
     * Drawing only the ink cells inverted the mark at bar size. */
    c->d->fill(lx, ly, 24, 24, 158, 206, 106);
    draw_bitgrid(c, LOGO_GLYPH_ROWS, LOGO_GLYPH_W, LOGO_GLYPH_H,
                 lx, ly, 24, 24, 0, 0, 0);

    for (int i = 0; i < 5; i++) {
        int x = 96 + i * 46;
        int active = c->screen == i;
        if (active)
            c->d->fill(x, BAR_H - 4, 34, 3,
                       t->accent[0], t->accent[1], t->accent[2]);
        char num[4];
        snprintf(num, sizeof num, "%d", i + 1);
        text_center(c, x + 17, 17, body_font(c), num,
                    active ? t->bright[0] : t->fg[0],
                    active ? t->bright[1] : t->fg[1],
                    active ? t->bright[2] : t->fg[2], 40);
    }

    char clock[64] = "--:--";
    time_t now = time(NULL);
    struct tm tm;
    if (now != (time_t)-1 && localtime_r(&now, &tm)) {
        if (strftime(clock, sizeof clock,
                     c->time24 ? "%a %d %b  %H:%M" : "%a %d %b  %I:%M %p",
                     &tm) == 0)
            snprintf(clock, sizeof clock, "--:--");
        for (char *p = clock; *p && p < clock + 10; p++)
            if (*p >= 'A' && *p <= 'Z') *p = (char)(*p - 'A' + 'a');
    }
    text_center(c, W / 2, 17, body_font(c), clock,
                t->fg[0], t->fg[1], t->fg[2], W / 3);

    text_at(c, W - 280, 17, body_font(c), "NET", t->dim[0], t->dim[1], t->dim[2], 60);
    char vol[32];
    int shown_volume = current_volume(c);
    if (shown_volume >= 0) snprintf(vol, sizeof vol, "VOL %d", shown_volume);
    else snprintf(vol, sizeof vol, "VOL --");
    text_at(c, W - 215, 17, body_font(c), vol, t->dim[0], t->dim[1], t->dim[2], 120);
    text_at(c, W - 78, 17, body_font(c), "IN", t->dim[0], t->dim[1], t->dim[2], 40);
}

static void status_box(struct ctx *c, int x, int y, int w, int h,
                       const struct om_theme *t, const char *legend,
                       const char *l1, const char *l2, const char *l3)
{
    panel_fill(c, x, y, w, h, t->panel[0], t->panel[1], t->panel[2]);
    frame(c, x, y, w, h, 1, mix(t->panel[0], t->fg[0], 14),
          mix(t->panel[1], t->fg[1], 14), mix(t->panel[2], t->fg[2], 14));
    c->d->fill(x, y, 4, h, t->accent[0], t->accent[1], t->accent[2]);
    text_at(c, x + 22, y + 16, body_font(c), legend,
            t->accent[0], t->accent[1], t->accent[2], w - 40);
    c->d->fill(x + 22, y + 52, w - 44, 1,
               mix(t->panel[0], t->fg[0], 12),
               mix(t->panel[1], t->fg[1], 12),
               mix(t->panel[2], t->fg[2], 12));
    const char *lines[3] = { l1, l2, l3 };
    for (int i = 0; i < 3; i++)
        if (lines[i] && lines[i][0])
            text_at(c, x + 22, y + 72 + i * 44, body_font(c), lines[i],
                    i ? t->dim[0] : t->fg[0], i ? t->dim[1] : t->fg[1],
                    i ? t->dim[2] : t->fg[2], w - 44);
}

static void pane_box(struct ctx *c, int x, int y, int w, int h,
                     const struct om_theme *t, const oa_lua_pane *p)
{
    panel_fill(c, x, y, w, h, t->panel[0], t->panel[1], t->panel[2]);
    frame(c, x, y, w, h, 1, mix(t->panel[0], t->fg[0], 14),
          mix(t->panel[1], t->fg[1], 14), mix(t->panel[2], t->fg[2], 14));
    c->d->fill(x, y, 4, h, t->accent[0], t->accent[1], t->accent[2]);
    text_at(c, x + 22, y + 16, body_font(c), p->title,
            t->accent[0], t->accent[1], t->accent[2], w - 40);
    c->d->fill(x + 22, y + 50, w - 44, 1,
               mix(t->panel[0], t->fg[0], 12),
               mix(t->panel[1], t->fg[1], 12),
               mix(t->panel[2], t->fg[2], 12));
    int ly = y + 60;
    for (int i = 0; i < p->line_count; i++) {
        const oa_lua_pane_line *ln = &p->lines[i];
        int cr = t->fg[0], cg = t->fg[1], cb = t->fg[2];
        if (ln->tone == 1) {
            cr = t->green[0]; cg = t->green[1]; cb = t->green[2];
        } else if (ln->tone == 2) {
            cr = t->red[0]; cg = t->red[1]; cb = t->red[2];
        }
        if (ly + 26 > y + h - 8) break;
        if (ln->label[0]) {
            text_at(c, x + 22, ly, small_font(c), ln->label,
                    t->dim[0], t->dim[1], t->dim[2], 130);
            text_at(c, x + 160, ly, small_font(c), ln->value,
                    cr, cg, cb, w - 182);
        } else {
            text_at(c, x + 22, ly, small_font(c), ln->value,
                    cr, cg, cb, w - 44);
        }
        ly += 30;
    }
}

static const char *dock_display_name(struct ctx *c,
                                     const struct dock_entry *e)
{
    switch (e->kind) {
    case DOCK_SOURCES: return TR(c, "Sources");
    case DOCK_APPS: return TR(c, "Apps");
    case DOCK_SETTINGS: return tr(c, "SETTINGS", "Settings");
    case DOCK_ABOUT: return TR(c, "About");
    default: return e->name;
    }
}

static const char *dock_display_sub(struct ctx *c,
                                    const struct dock_entry *e)
{
    switch (e->kind) {
    case DOCK_TV: return TR(c, "watch TV");
    case DOCK_APP: return TR(c, "application");
    case DOCK_SOURCES: return TR(c, "inputs");
    case DOCK_APPS: return TR(c, "catalog");
    case DOCK_SETTINGS: return TR(c, "system");
    case DOCK_ABOUT: return TR(c, "native shell");
    default: return e->sub;
    }
}

static void dock_tile(struct ctx *c, int x, int y, int w, int h,
                      const struct om_theme *t, int i)
{
    const struct dock_entry *e = &c->dock[i];
    panel_fill(c, x, y, w, h, t->panel[0], t->panel[1], t->panel[2]);
    frame(c, x, y, w, h, 1, mix(t->panel[0], t->fg[0], 14),
          mix(t->panel[1], t->fg[1], 14), mix(t->panel[2], t->fg[2], 14));
    c->d->fill(x, y, w, 4, t->accent[0], t->accent[1], t->accent[2]);
    panel_fill(c, x + 24, y + 34, 54, 54, t->panel2[0], t->panel2[1], t->panel2[2]);
    c->d->fill(x + 40, y + 50, 22, 22, t->accent[0], t->accent[1], t->accent[2]);
    text_at(c, x + 24, y + 110, body_font(c), dock_display_name(c, e),
            t->bright[0], t->bright[1], t->bright[2], w - 48);
    text_at(c, x + 24, y + 158, body_font(c), dock_display_sub(c, e),
            t->dim[0], t->dim[1], t->dim[2], w - 48);
    /* Selection glide frame drawn by paint_home after all tiles:
     * drawn here, the next tile's panel fill would overpaint the
     * frame's right edge while gliding left. */
    if (c->arrange && e->kind == DOCK_APP &&
        !strncmp(c->arrange_name, e->name, sizeof e->name))
        frame(c, x - 8, y - 8, w + 16, h + 16, 3,
              t->yellow[0], t->yellow[1], t->yellow[2]);
}

static void paint_home(struct ctx *c, int W, int H, const struct om_theme *t)
{
    dock_build(c);
    char source[64];
    current_source_name(c, source, sizeof source);
    char vol[32];
    int shown_volume = current_volume(c);
    if (shown_volume >= 0) snprintf(vol, sizeof vol, "%d%%", shown_volume);
    else snprintf(vol, sizeof vol, "--");

    int top = BAR_H + 34;
    int term_w = 520;
    panel_fill(c, 40, top, term_w, 336, t->panel[0], t->panel[1], t->panel[2]);
    frame(c, 40, top, term_w, 336, 1, mix(t->panel[0], t->fg[0], 14),
          mix(t->panel[1], t->fg[1], 14), mix(t->panel[2], t->fg[2], 14));
    c->d->fill(40, top, 4, 336, t->accent[0], t->accent[1], t->accent[2]);
    text_at(c, 70, top + 20, head_font(c), "OMARCHY TV",
            t->accent[0], t->accent[1], t->accent[2], term_w - 60);
    text_at(c, 70, top + 74, body_font(c), "user@omarchy",
            t->fg[0], t->fg[1], t->fg[2], term_w - 60);
    c->d->fill(70, top + 112, term_w - 60, 1,
               mix(t->panel[0], t->fg[0], 14),
               mix(t->panel[1], t->fg[1], 14),
               mix(t->panel[2], t->fg[2], 14));
    char line[96];
    snprintf(line, sizeof line, "host     TELEFUNKEN-TV");
    text_at(c, 70, top + 132, body_font(c), line, t->fg[0], t->fg[1], t->fg[2],
            term_w - 60);
    snprintf(line, sizeof line, "shell    openaurora");
    text_at(c, 70, top + 176, body_font(c), line, t->fg[0], t->fg[1], t->fg[2],
            term_w - 60);
    snprintf(line, sizeof line, "%s%s", TR(c, "source   "), source);
    text_at(c, 70, top + 220, body_font(c), line, t->fg[0], t->fg[1], t->fg[2],
            term_w - 60);
    snprintf(line, sizeof line, "%s%s", TR(c, "volume   "), vol);
    text_at(c, 70, top + 264, body_font(c), line, t->fg[0], t->fg[1], t->fg[2],
            term_w - 60);

    int wx = 600, ww = W - wx - 40;
    int bw = (ww - 40) / 3;
    int pane_n = c->lua && c->lua->pane_count ? c->lua->pane_count() : 0;
    if (pane_n > 3) pane_n = 3;
    for (int i = 0; i < 3; i++) {
        int bx = wx + i * (bw + 20);
        oa_lua_pane p;
        if (i < pane_n && c->lua->pane_at && c->lua->pane_at(i, &p) == 0) {
            pane_box(c, bx, top, bw, 336, t, &p);
        } else if (i == 0) {
            status_box(c, bx, top, bw, 336, t, TR(c, "system"),
                       TR(c, "native ui.engine"), TR(c, "no telemetry"),
                       TR(c, "no advertising"));
        } else if (i == 1) {
            status_box(c, bx, top, bw, 336, t, "audio",
                       vol, c->mute == 1 ? TR(c, "mute on") : TR(c, "mute off"),
                       TR(c, "optical / SPDIF"));
        } else {
            char ch[OA_CHANNEL_NAME_MAX + 16];
            if (c->channel_name[0])
                snprintf(ch, sizeof ch, "%s", c->channel_name);
            else
                snprintf(ch, sizeof ch, "%s", TR(c, "no channel"));
            status_box(c, bx, top, bw, 336, t, TR(c, "inputs"),
                       source, ch, TR(c, "VIN path"));
        }
    }

    int wy = 700;
    int wh = H - wy - 40;
    panel_fill(c, 40, wy, W - 80, wh, t->panel[0], t->panel[1], t->panel[2]);
    frame(c, 40, wy, W - 80, wh, 1, mix(t->panel[0], t->fg[0], 14),
          mix(t->panel[1], t->fg[1], 14), mix(t->panel[2], t->fg[2], 14));
    c->d->fill(40, wy, W - 80, 3, t->accent[0], t->accent[1], t->accent[2]);
    const struct dock_entry *cur = &c->dock[c->focus < c->dock_n ? c->focus : 0];
    text_at(c, 70, wy + 18, head_font(c), dock_display_name(c, cur),
            t->bright[0], t->bright[1], t->bright[2], 600);
    text_at(c, 70, wy + 62, body_font(c),
            c->arrange ? TR(c, "Left/Right move  ·  OK save  ·  Back cancel")
            : cur->kind == DOCK_TV ? TR(c, "OK watch TV  ·  hold OK menu  ·  UP bar")
            : cur->kind == DOCK_APP ? TR(c, "OK open  ·  hold OK menu  ·  UP bar")
                                    : TR(c, "OK open  ·  UP bar  ·  1-5 workspaces"),
            t->dim[0], t->dim[1], t->dim[2], W - 140);

    int tw = (W - 80 - 100 - 5 * 20) / 6;
    for (int i = 0; i < c->dock_n; i++)
        dock_tile(c, 60 + i * (tw + 20), wy + 104, tw, wh - 144, t, i);
    if (c->focus >= 0 && c->focus < c->dock_n && tw > 0) {
        int gx, gy, gw, gh;
        (void)glide_rect(c, GLIDE_DOCK,
                         60 + c->focus * (tw + 20) - 4, wy + 104 - 4,
                         tw + 8, wh - 144 + 8, &gx, &gy, &gw, &gh);
        frame(c, gx, gy, gw, gh, 4,
              t->accent[0], t->accent[1], t->accent[2]);
    }
}

static void paint_sources(struct ctx *c, int W, int H, const struct om_theme *t)
{
    panel_fill(c, 40, BAR_H + 34, W - 80, H - BAR_H - 74,
               t->panel[0], t->panel[1], t->panel[2]);
    frame(c, 40, BAR_H + 34, W - 80, H - BAR_H - 74, 1,
          mix(t->panel[0], t->fg[0], 14), mix(t->panel[1], t->fg[1], 14),
          mix(t->panel[2], t->fg[2], 14));
    c->d->fill(40, BAR_H + 34, W - 80, 3,
               t->accent[0], t->accent[1], t->accent[2]);
    text_at(c, 70, BAR_H + 54, head_font(c), TR(c, "Inputs"),
            t->bright[0], t->bright[1], t->bright[2], 400);
    text_at(c, 70, BAR_H + 104, body_font(c),
            TR(c, "OK switch input  ·  UP bar  ·  1-5 workspaces"),
            t->dim[0], t->dim[1], t->dim[2], W - 140);

    const oa_source_iface *src = c->api->lookup(c->api->priv, OA_SVC_SOURCE, 1);
    int current = src ? src->current_type() : -1;
    int tw = (W - 140 - 3 * 20) / 4;
    int th = 260;
    for (int i = 0; i < SOURCE_ROWS; i++) {
        int col = i % SOURCE_COLS;
        int row = i / SOURCE_COLS;
        int x = 70 + col * (tw + 20);
        int y = BAR_H + 150 + row * (th + 20);
        panel_fill(c, x, y, tw, th, t->panel[0], t->panel[1], t->panel[2]);
        frame(c, x, y, tw, th, 1, mix(t->panel[0], t->fg[0], 14),
              mix(t->panel[1], t->fg[1], 14), mix(t->panel[2], t->fg[2], 14));
        if (SOURCE_TYPES[i] == current)
            c->d->fill(x, y, tw, 3, t->green[0], t->green[1], t->green[2]);
        panel_fill(c, x + 24, y + 28, 48, 48, t->panel2[0], t->panel2[1],
                   t->panel2[2]);
        c->d->fill(x + 38, y + 44, 20, 16, t->accent[0], t->accent[1],
                   t->accent[2]);
        text_at(c, x + 24, y + 100, body_font(c), SOURCE_NAMES[i],
                t->bright[0], t->bright[1], t->bright[2], tw - 48);
        {
            char sigline[64];
            const char *sub = SOURCE_TYPES[i] == 29 ? TR(c, "Miracast")
                                : SOURCE_TYPES[i] == 30 ? TR(c, "Apps")
                                : SOURCE_TYPES[i] < 0 ? TR(c, "no VIN slot")
                                                      : TR(c, "VIN input");
            if (SOURCE_TYPES[i] == current &&
                source_signal_line(c, current, sigline, sizeof sigline) == 0)
                sub = sigline;
            text_at(c, x + 24, y + 152, body_font(c), sub,
                    t->dim[0], t->dim[1], t->dim[2], tw - 48);
        }
    }
    /* Glide frame after all tiles (see paint_home). */
    if (c->source_focus >= 0 && c->source_focus < SOURCE_ROWS && tw > 0) {
        int gx, gy, gw, gh;
        int col = c->source_focus % SOURCE_COLS;
        int row = c->source_focus / SOURCE_COLS;
        (void)glide_rect(c, GLIDE_SOURCES,
                         70 + col * (tw + 20) - 4,
                         BAR_H + 150 + row * (th + 20) - 4,
                         tw + 8, th + 8, &gx, &gy, &gw, &gh);
        frame(c, gx, gy, gw, gh, 4,
              t->accent[0], t->accent[1], t->accent[2]);
    }
    if (src) c->api->release(c->api->priv, OA_SVC_SOURCE);
}

static void paint_channels(struct ctx *c, int W, int H, const struct om_theme *t)
{
    panel_fill(c, 40, BAR_H + 34, W - 80, H - BAR_H - 74,
               t->panel[0], t->panel[1], t->panel[2]);
    frame(c, 40, BAR_H + 34, W - 80, H - BAR_H - 74, 1,
          mix(t->panel[0], t->fg[0], 14), mix(t->panel[1], t->fg[1], 14),
          mix(t->panel[2], t->fg[2], 14));
    c->d->fill(40, BAR_H + 34, W - 80, 3,
               t->accent[0], t->accent[1], t->accent[2]);
    text_at(c, 70, BAR_H + 54, head_font(c), TR(c, "Channels"),
            t->bright[0], t->bright[1], t->bright[2], 400);
    text_at(c, 70, BAR_H + 104, body_font(c),
            TR(c, "UP/DOWN select  ·  OK watch  ·  PROG+/- zap  ·  EXIT back"),
            t->dim[0], t->dim[1], t->dim[2], W - 140);
    struct om_chan_view v;
    if (chan_view_open(c, &v) != 0) {
        text_at(c, 70, BAR_H + 170, body_font(c),
                TR(c, "channel list unavailable"),
                t->dim[0], t->dim[1], t->dim[2], W - 140);
        chan_view_close(c, &v);
        return;
    }
    if (v.count == 0) {
        text_at(c, 70, BAR_H + 170, body_font(c),
                TR(c, "no channel list (stored DB empty)"), t->dim[0], t->dim[1],
                t->dim[2], W - 140);
        chan_view_close(c, &v);
        return;
    }
    if (c->channel_pick < 0)
        c->channel_pick = 0;
    if ((size_t)c->channel_pick >= v.count)
        c->channel_pick = (int)v.count - 1;
    int visible = 9;
    int first = c->channel_pick - visible / 2;
    if (first < 0)
        first = 0;
    if ((size_t)(first + visible) > v.count)
        first = (int)v.count > visible ? (int)v.count - visible : 0;
    int rowy = BAR_H + 154;
    for (int row = 0; row < visible; row++) {
        size_t idx = (size_t)(first + row);
        if (idx >= v.count)
            break;
        struct om_chan_entry e;
        if (chan_view_entry(&v, idx, &e) != 0)
            break;
        int y = rowy + row * 78;
        int selected = (int)idx == c->channel_pick;
        int current = e.handle && e.handle == c->channel_handle;
        panel_fill(c, 70, y, W - 140, 68, t->panel[0], t->panel[1], t->panel[2]);
        frame(c, 70, y, W - 140, 68, 1, mix(t->panel[0], t->fg[0], 14),
              mix(t->panel[1], t->fg[1], 14), mix(t->panel[2], t->fg[2], 14));
        if (selected)
            c->d->fill(70, y, 4, 68, t->accent[0], t->accent[1], t->accent[2]);
        if (current)
            c->d->fill(70, y, W - 140, 3, t->green[0], t->green[1],
                       t->green[2]);
        char num[32];
        snprintf(num, sizeof num, "%lld", (long long)e.number);
        text_at(c, 96, y + 18, body_font(c), num,
                selected ? t->bright[0] : t->fg[0],
                selected ? t->bright[1] : t->fg[1],
                selected ? t->bright[2] : t->fg[2], 120);
        text_at(c, 230, y + 18, body_font(c), e.name,
                selected ? t->bright[0] : t->fg[0],
                selected ? t->bright[1] : t->fg[1],
                selected ? t->bright[2] : t->fg[2], W - 320);
        if (selected)
            frame(c, 66, y - 3, W - 132, 74, 3,
                  t->accent[0], t->accent[1], t->accent[2]);
    }
    chan_view_close(c, &v);
}

static void paint_apps(struct ctx *c, int W, int H, const struct om_theme *t)
{
    panel_fill(c, 40, BAR_H + 34, W - 80, H - BAR_H - 74,
               t->panel[0], t->panel[1], t->panel[2]);
    frame(c, 40, BAR_H + 34, W - 80, H - BAR_H - 74, 1,
          mix(t->panel[0], t->fg[0], 14), mix(t->panel[1], t->fg[1], 14),
          mix(t->panel[2], t->fg[2], 14));
    c->d->fill(40, BAR_H + 34, W - 80, 3,
               t->accent[0], t->accent[1], t->accent[2]);
    char title[64];
    snprintf(title, sizeof title, "%s  %d",
             c->show_hidden ? TR(c, "Hidden apps") : TR(c, "Apps"),
             c->app_total);
    text_at(c, 70, BAR_H + 54, head_font(c), title,
            t->bright[0], t->bright[1], t->bright[2], 400);
    text_at(c, 70, BAR_H + 104, body_font(c),
            c->arrange ? TR(c, "Left/Right/Up/Down move  ·  OK save  ·  Back cancel")
            : c->show_hidden ? TR(c, "OK show app  ·  UP bar  ·  1-5 workspaces")
                             : TR(c, "OK open  ·  hold OK menu  ·  UP bar"),
            t->dim[0], t->dim[1], t->dim[2], W - 140);
    int tiles = display_tile_count(c);
    if (!tiles) {
        text_at(c, 70, BAR_H + 170, body_font(c),
                c->show_hidden ? TR(c, "no hidden apps")
                               : TR(c, "launcher.db unavailable or empty"),
                t->dim[0], t->dim[1], t->dim[2], W - 140);
        return;
    }
    if (c->app_focus >= tiles) c->app_focus = tiles - 1;
    if (c->app_focus < 0) c->app_focus = 0;
    int tw = (W - 140 - 6 * 20) / 7;
    int th = 200;
    for (int i = 0; i < tiles && i < APP_ROWS; i++) {
        int col = i % APP_COLS;
        int row = i / APP_COLS;
        int x = 70 + col * (tw + 20);
        int y = BAR_H + 150 + row * (th + 20);
        int idx = display_tile_apps_idx(c, i);
        char name[64];
        display_tile_name(c, i, name, sizeof name);
        panel_fill(c, x, y, tw, th, t->panel[0], t->panel[1], t->panel[2]);
        frame(c, x, y, tw, th, 1, mix(t->panel[0], t->fg[0], 14),
              mix(t->panel[1], t->fg[1], 14), mix(t->panel[2], t->fg[2], 14));
        c->d->fill(x, y, tw, 3, t->accent2[0], t->accent2[1], t->accent2[2]);
        panel_fill(c, x + 24, y + 28, 64, 64, t->panel2[0], t->panel2[1],
                   t->panel2[2]);
        c->d->fill(x + 40, y + 44, 32, 32, t->accent[0], t->accent[1],
                   t->accent[2]);
        text_at(c, x + 24, y + 108, body_font(c), name,
                t->bright[0], t->bright[1], t->bright[2], tw - 48);
        if (c->arrange && idx >= 0 &&
            !strncmp(c->arrange_name, name, sizeof name))
            frame(c, x - 8, y - 8, tw + 16, th + 16, 3,
                  t->yellow[0], t->yellow[1], t->yellow[2]);
    }
    /* Glide frame after all tiles (see paint_home). */
    if (c->app_focus >= 0 && c->app_focus < tiles && c->app_focus < APP_ROWS &&
        tw > 0) {
        int gx, gy, gw, gh;
        int col = c->app_focus % APP_COLS;
        int row = c->app_focus / APP_COLS;
        (void)glide_rect(c, GLIDE_APPS,
                         70 + col * (tw + 20) - 4,
                         BAR_H + 150 + row * (th + 20) - 4,
                         tw + 8, th + 8, &gx, &gy, &gw, &gh);
        frame(c, gx, gy, gw, gh, 4,
              t->accent[0], t->accent[1], t->accent[2]);
    }
}

/* Timezone choices (index 0 = Auto: GeoIP zone from /buffer/oa-geo.txt,
 * else Europe/Amsterdam). Selection persists in /conf/oa_timezone
 * (zone name; absent = Auto), read by the boot hook and applied here
 * live via TZ + tzset(). */
static const char *const TZ_ZONES[] = {
    "Auto", "Europe/Amsterdam", "UTC", "Europe/London", "Europe/Berlin",
    "America/New_York", "America/Chicago", "America/Los_Angeles",
    "Asia/Dubai", "Asia/Tokyo", "Australia/Sydney"
};
#define TZ_COUNT ((int)(sizeof TZ_ZONES / sizeof TZ_ZONES[0]))
#define TZ_DEFAULT "Europe/Amsterdam"

static void tz_effective(char *out, size_t outsz)
{
    FILE *f = fopen("/buffer/oa-geo.txt", "r");
    if (f) {
        char line[128];
        int n = 0;
        while (n < 2 && fgets(line, sizeof line, f))
            n++;
        if (n == 2 && fgets(line, sizeof line, f)) {
            size_t ln = strlen(line);
            while (ln && (line[ln - 1] == '\n' || line[ln - 1] == '\r'))
                line[--ln] = '\0';
            int ok = ln > 0;
            for (size_t i = 0; i < ln && ok; i++)
                ok = (line[i] >= 'A' && line[i] <= 'Z') ||
                     (line[i] >= 'a' && line[i] <= 'z') ||
                     (line[i] >= '0' && line[i] <= '9') || line[i] == '_' ||
                     line[i] == '+' || line[i] == '-' || line[i] == '/';
            fclose(f);
            if (ok && (strchr(line, '/') || !strcmp(line, "UTC"))) {
                snprintf(out, outsz, "%s", line);
                return;
            }
        } else
            fclose(f);
    }
    snprintf(out, outsz, "%s", TZ_DEFAULT);
}

static void tz_apply(struct ctx *c)
{
    char zone[64];
    if (c->tz_idx > 0 && c->tz_idx < TZ_COUNT)
        snprintf(zone, sizeof zone, "%s", TZ_ZONES[c->tz_idx]);
    else
        tz_effective(zone, sizeof zone);
    setenv("TZ", zone, 1);
    tzset();
}

static void tz_persist(struct ctx *c)
{
    if (c->tz_idx <= 0) {
        remove("/conf/oa_timezone");
        return;
    }
    FILE *f = fopen("/conf/oa_timezone.tmp", "w");
    if (!f)
        return;
    fprintf(f, "%s\n", TZ_ZONES[c->tz_idx]);
    fclose(f);
    rename("/conf/oa_timezone.tmp", "/conf/oa_timezone");
}

static void settings_row(struct ctx *c, int W, int y, int i, const
                         struct om_theme *t, const char *label,
                         const char *value)
{
    int selected = c->settings_focus == i;
    int ry = y - c->set_first * c->set_step;
    if (i < c->set_first || i >= c->set_first + c->set_vis)
        return;
    panel_fill(c, 70, ry, W - 140, 76, t->panel[0], t->panel[1], t->panel[2]);
    frame(c, 70, ry, W - 140, 76, 1, mix(t->panel[0], t->fg[0], 14),
          mix(t->panel[1], t->fg[1], 14), mix(t->panel[2], t->fg[2], 14));
    text_at(c, 96, ry + 22, body_font(c), label,
            selected ? t->bright[0] : t->fg[0],
            selected ? t->bright[1] : t->fg[1],
            selected ? t->bright[2] : t->fg[2], 500);
    text_at(c, 700, ry + 22, body_font(c), value,
            t->dim[0], t->dim[1], t->dim[2], W - 820);
    /* Selection accent+frame drawn by paint_settings after all
     * rows: at 64px pitch the next row's fill would otherwise
     * overpaint the frame's lower edge. */
}

/* --- Picture page helpers (picture.settings + picture.levels) --- */
static int pic_slot(struct ctx *c)
{
    const oa_settings_iface *set =
        c->api->lookup(c->api->priv, OA_SVC_SETTINGS, 1);
    int src = 5; /* HDMI1 slot in shipped defaults */
    if (set) {
        int v = -1;
        if (set->get_int("m_current_source", &v) == 0 && v >= 0 && v < 20)
            src = v;
        c->api->release(c->api->priv, OA_SVC_SETTINGS);
    }
    return src;
}

static const char *pic_mode_name(int m)
{
    static const char *const names[5] = {
        "Dynamic", "Natural", "Cinema", "Game", "Sport"
    };
    return (m >= 0 && m < 5) ? names[m] : "—";
}

/* Vendor Dictionary keys for the mode names ("" = no vendor key). */
static const char *pic_mode_key(int m)
{
    switch (m) {
    case 0: return "DYNAMIC";
    case 1: return "NATURAL";
    case 2: return "CINEMA";
    case 3: return "GAME";
    case 4: return "SPORT";
    default: return "";
    }
}

static const char *pic_energy_key(int e)
{
    switch (e) {
    case 0: return "OFF";
    case 2: return "MEDIUM";
    case 4: return "AUTO";
    case 5: return "CUSTOM";
    default: return "";
    }
}

/* Zoom SettingValue ids in construction order (picture_config.h). */
static const int PIC_ZOOM_IDS[9] = { 1, 5, 6, 3, 4, 2, 11, 8, 9 };
static const char *const PIC_ZOOM_NAMES[9] = {
    "AUTO", "16:9", "Subtitles", "14:9", "14:9 Zoom",
    "4:3", "21:9", "Cinema", "Full"
};

static const char *pic_zoom_name(int id)
{
    for (int i = 0; i < 9; i++)
        if (PIC_ZOOM_IDS[i] == id)
            return PIC_ZOOM_NAMES[i];
    return "—";
}

static int pic_zoom_cycle(int id, int dir)
{
    int idx = 0;
    for (int i = 0; i < 9; i++)
        if (PIC_ZOOM_IDS[i] == id)
            idx = i;
    idx = (idx + dir + 9) % 9;
    return PIC_ZOOM_IDS[idx];
}

static const char *pic_energy_name(int e)
{
    static const char *const names[7] = {
        "Off", "Minimum", "Medium", "Maximum", "Auto", "Custom",
        "Screen off"
    };
    return (e >= 0 && e < 7) ? names[e] : "—";
}

static void paint_settings(struct ctx *c, int W, int H, const struct om_theme *t)
{
    panel_fill(c, 40, BAR_H + 34, W - 80, H - BAR_H - 74,
               t->panel[0], t->panel[1], t->panel[2]);
    frame(c, 40, BAR_H + 34, W - 80, H - BAR_H - 74, 1,
          mix(t->panel[0], t->fg[0], 14), mix(t->panel[1], t->fg[1], 14),
          mix(t->panel[2], t->fg[2], 14));
    c->d->fill(40, BAR_H + 34, W - 80, 3,
               t->accent[0], t->accent[1], t->accent[2]);
    text_at(c, 70, BAR_H + 54, head_font(c), TR(c, "System"),
            t->bright[0], t->bright[1], t->bright[2], 400);
    text_at(c, 70, BAR_H + 104, body_font(c),
            TR(c, "OK change  ·  UP bar  ·  1-5 workspaces"),
            t->dim[0], t->dim[1], t->dim[2], W - 140);

    const oa_settings_iface *set =
        c->api->lookup(c->api->priv, OA_SVC_SETTINGS, 1);
    int cec = -1;
    int sound_out = 1;
    if (set) {
        (void)set->get_int("m_cec_enabled", &cec);
        if (set->get_int("m_sound_output_mode", &sound_out) != 0 ||
            sound_out < 0 || sound_out > 4)
            sound_out = 1;
        c->api->release(c->api->priv, OA_SVC_SETTINGS);
    }
    char net_line[64];
    {
        const oa_network_iface *net =
            c->api->lookup(c->api->priv, OA_SVC_NETWORK, 2);
        int nstate = net ? net->state() : -1;
        if (net)
            c->api->release(c->api->priv, OA_SVC_NETWORK);
        snprintf(net_line, sizeof net_line, "%s",
                 nstate == 0 ? TR(c, "Wired") : nstate == 1 ? TR(c, "Wireless") :
                 nstate == 2 ? "WiFi Direct" : nstate == 3 ? tr(c, "OFF", "Off") :
                 TR(c, "unknown"));
    }
    const oa_source_iface *src =
        c->api->lookup(c->api->priv, OA_SVC_SOURCE, 1);
    int vin = src ? src->is_available() : 0;
    if (src) c->api->release(c->api->priv, OA_SVC_SOURCE);

    char theme_line[64];
    snprintf(theme_line, sizeof theme_line, "%s", THEMES[c->theme].name);
    char cec_line[32];
    snprintf(cec_line, sizeof cec_line, "%s",
             cec < 0 ? TR(c, "unknown") : cec ? TR(c, "on") : TR(c, "off"));
    char hidden_line[32];
    snprintf(hidden_line, sizeof hidden_line, "%d",
             hidden_existing_count(c));
    int y = BAR_H + 160;
    int step = (H - 40 - y - 76) / (SETTINGS_ROWS - 1);
    if (step > 92)
        step = 92;
    if (step < 64)
        step = 64;
    c->set_step = step;
    /* Scroll viewport: keep the focused row visible. */
    c->set_vis = (H - 40 - y) / step;
    if (c->set_vis < 1)
        c->set_vis = 1;
    if (c->set_vis > SETTINGS_ROWS)
        c->set_vis = SETTINGS_ROWS;
    c->set_first = c->settings_focus >= c->set_vis
                       ? c->settings_focus - c->set_vis + 1 : 0;
    settings_row(c, W, y, 0, t, TR(c, "Theme"), theme_line);
    settings_row(c, W, y + step, 1, t, "CEC", cec_line);
    settings_row(c, W, y + 2 * step, 2, t, TR(c, "Source switching"),
                 vin ? TR(c, "VIN open; switching live")
                     : TR(c, "VIN unavailable"));
    settings_row(c, W, y + 3 * step, 3, t, TR(c, "About"),
                 TR(c, "native ui.engine shell"));
    settings_row(c, W, y + 4 * step, 4, t, TR(c, "Troubleshooting"),
                 TR(c, "status + recovery"));
    settings_row(c, W, y + 5 * step, 5, t, TR(c, "Hidden apps"), hidden_line);
    settings_row(c, W, y + 6 * step, 6, t, TR(c, "Reset order"), "");
    char scale_line[48];
    snprintf(scale_line, sizeof scale_line, "%s %d%%",
             TR(c, TEXT_SCALE_LABELS[text_scale_idx(c)]),
             text_scale_permille(c) / 10);
    settings_row(c, W, y + 7 * step, 7, t, TR(c, "Text size"), scale_line);
    char wp_line[64];
    int pick = wp_pick_of(c);
    if (pick == -2)
        snprintf(wp_line, sizeof wp_line, "%s", TR(c, "Follow theme"));
    else if (pick == -1)
        snprintf(wp_line, sizeof wp_line, "%s", TR(c, "Plain"));
    else
        snprintf(wp_line, sizeof wp_line, "%s · %s",
                 WALLPAPERS[pick].theme, WALLPAPERS[pick].name);
    settings_row(c, W, y + 8 * step, 8, t, TR(c, "Wallpaper"), wp_line);
    settings_row(c, W, y + 9 * step, 9, t, TR(c, "Screensaver after"),
                 SAVER_IDLE_LABELS[saver_idle_idx(c)]);
    {
        /* Reference boot_screen row: at start / start and wake / off. */
        static const char *const boot_labels[3] = {
            "at start", "start and wake", "off"
        };
        settings_row(c, W, y + 10 * step, 10, t, TR(c, "Boot screen"),
                     TR(c, boot_labels[boot_mode_of(c)]));
    }
    {
        /* Geluid sound-output enum (m_sound_output_mode). */
        static const char *const sound_labels[5] = {
            "TV speakers", "SPDIF (optical)", "HDMI ARC",
            "Headphone", "Line out"
        };
        settings_row(c, W, y + 11 * step, 11, t, TR(c, "Sound output"),
                     TR(c, sound_labels[sound_out]));
    }
    settings_row(c, W, y + 12 * step, 12, t,
                 tr(c, "NETWORK", "Network"), net_line);
    {
        const oa_picture_settings_iface *pic =
            c->api->lookup(c->api->priv, OA_SVC_PICTURE_SETTINGS, 1);
        int mode = -1;
        if (pic) {
            (void)pic->get_mode(pic_slot(c), &mode);
            c->api->release(c->api->priv, OA_SVC_PICTURE_SETTINGS);
        }
        settings_row(c, W, y + 13 * step, 13, t,
                     tr(c, "PICTURE", "Picture"),
                     tr(c, pic_mode_key(mode), pic_mode_name(mode)));
    }
    settings_row(c, W, y + 14 * step, 14, t,
                 tr(c, "LANGUAGE", "Language"), om_locale_name(c->lang));
    {
        char opbuf[16];
        snprintf(opbuf, sizeof opbuf, "%d%%", c->panel_opacity);
        settings_row(c, W, y + 15 * step, 15, t,
                     TR(c, "Panel opacity"), opbuf);
    }
    settings_row(c, W, y + 16 * step, 16, t, TR(c, "Time format"),
                 TR(c, c->time24 ? "24-hour" : "12-hour"));
    settings_row(c, W, y + 17 * step, 17, t, TR(c, "Timezone"),
                 TZ_ZONES[c->tz_idx >= 0 && c->tz_idx < TZ_COUNT ? c->tz_idx : 0]);
    {
        /* Stock sleep timer: Off / 30-min steps to 120 (session-only). */
        char sleep_line[48];
        int smin = sleep_timer_minutes(c);

        if (smin <= 0)
            snprintf(sleep_line, sizeof sleep_line, "%s", TR(c, "Off"));
        else
            snprintf(sleep_line, sizeof sleep_line, "%d:%02d", smin / 60, smin % 60);
        settings_row(c, W, y + 18 * step, 18, t, TR(c, "Sleep timer"), sleep_line);
    }
    settings_row(c, W, y + 19 * step, 19, t, TR(c, "Network mode"),
                 TR(c, c->net_mode ? "On" : "Off"));
    if (c->settings_focus >= c->set_first &&
        c->settings_focus < c->set_first + c->set_vis) {
        int ry = y + (c->settings_focus - c->set_first) * step;
        int gx, gy, gw, gh;
        (void)glide_rect(c, GLIDE_SETTINGS, 66, ry - 3, W - 132, 82,
                         &gx, &gy, &gw, &gh);
        c->d->fill(gx + 4, gy + 3, 4, gh - 6, t->accent[0], t->accent[1], t->accent[2]);
        frame(c, gx, gy, gw, gh, 3,
              t->accent[0], t->accent[1], t->accent[2]);
    }
}

/* --- Network page (wired status, WiFi scan/connect) ----------------- */

#define NET_VISIBLE_APS 8
#define NET_ACTIONS 3 /* rescan, WPS, disconnect */

static void net_scan_run(struct ctx *c)
{
    const oa_network_iface *net =
        c->api->lookup(c->api->priv, OA_SVC_NETWORK, 2);
    c->net_scan_n = 0;
    if (!net) {
        snprintf(c->net_msg, sizeof c->net_msg, "%s",
                 TR(c, "network service not available"));
        return;
    }
    int rc = net->scan_start();
    unsigned num = 0;
    for (int i = 0; rc == 0 && num == 0 && i < 100; i++) {
        rc = net->scan_count(&num);
        if (rc == 0 && num == 0)
            usleep(100000);
    }
    if (rc == 0 && num > 0) {
        unsigned char *raw = malloc((size_t)num * 196u);
        if (!raw) {
            rc = -ENOMEM;
        } else {
            rc = net->scan_results(raw, (size_t)num * 196u);
            unsigned shown = num > 12 ? 12 : num;
            for (unsigned i = 0; i < shown; i++) {
                const unsigned char *rec = raw + (size_t)i * 196u;
                int32_t rssi;
                memcpy(&rssi, rec, sizeof rssi);
                c->net_rssi[c->net_scan_n] = rssi;
                size_t sl = 0;
                while (sl < 39 && rec[121 + sl]) {
                    unsigned char ch = rec[121 + sl];
                    c->net_ssid[c->net_scan_n][sl] =
                        (ch >= 32 && ch < 127) ? (char)ch : '.';
                    sl++;
                }
                c->net_ssid[c->net_scan_n][sl] = '\0';
                c->net_scan_n++;
            }
            free(raw);
        }
    }
    if (c->api->release)
        c->api->release(c->api->priv, OA_SVC_NETWORK);
    if (rc == 0)
        snprintf(c->net_msg, sizeof c->net_msg, TR(c, "%u networks found"), num);
    else
        snprintf(c->net_msg, sizeof c->net_msg,
                 TR(c, "WiFi scan failed (rc=%d) — is WiFi present?"), rc);
    if (c->net_focus >= (int)c->net_scan_n + NET_ACTIONS)
        c->net_focus = 0;
}

static int net_connected_ssid(struct ctx *c, char *out, size_t cap)
{
    const oa_network_iface *net =
        c->api->lookup(c->api->priv, OA_SVC_NETWORK, 3);
    if (!net || !net->connected_info)
        return -1;
    char buf[256];
    uint32_t len = 0;
    int rc = net->connected_info(buf, sizeof buf - 1, &len);
    if (net)
        c->api->release(c->api->priv, OA_SVC_NETWORK);
    if (rc != 0 || len == 0 || len >= sizeof buf)
        return -1;
    buf[len] = '\0';
    const char *s = strstr(buf, "ssid=");
    if (!s || !s[5])
        return -1;
    snprintf(out, cap, "%s", s + 5);
    return 0;
}

static void paint_network(struct ctx *c, int W, int H, const struct om_theme *t);

static void paint_about(struct ctx *c, int W, int H, const struct om_theme *t)
{
    panel_fill(c, 40, BAR_H + 34, W - 80, H - BAR_H - 74,
               t->panel[0], t->panel[1], t->panel[2]);
    frame(c, 40, BAR_H + 34, W - 80, H - BAR_H - 74, 1,
          mix(t->panel[0], t->fg[0], 14), mix(t->panel[1], t->fg[1], 14),
          mix(t->panel[2], t->fg[2], 14));
    c->d->fill(40, BAR_H + 34, W - 80, 3,
               t->accent[0], t->accent[1], t->accent[2]);
    text_at(c, 70, BAR_H + 54, head_font(c), "OmarchyTV",
            t->bright[0], t->bright[1], t->bright[2], 400);
    const char *lines[] = {
        TR(c, "Native replacement shell over ui.engine."),
        TR(c, "Drawn with the native canvas; no browser or webview."),
        TR(c, "No vendor skin assets, telemetry or advertising."),
        TR(c, "Workspace shell modelled on the browser OmarchyTV app."),
    };
    for (int i = 0; i < 4; i++)
        text_at(c, 70, BAR_H + 140 + i * 52, body_font(c), lines[i],
                t->fg[0], t->fg[1], t->fg[2], W - 140);
}

/* --- Troubleshooting: loop-safe status reads only (no BWL HAL calls,
 * whose transact can block the loop thread when privserver wedges). --- */

static int trouble_listening(const char *port_hex)
{
    static const char *const files[] = { "/proc/net/tcp", "/proc/net/tcp6" };
    char needle[16];
    if (snprintf(needle, sizeof needle, ":%s", port_hex) >= (int)sizeof needle)
        return 0;
    size_t nlen = strlen(needle);
    for (size_t i = 0; i < sizeof files / sizeof files[0]; i++) {
        FILE *f = fopen(files[i], "r");
        if (!f) continue;
        char line[512];
        int found = 0;
        while (fgets(line, sizeof line, f)) {
            const char *p = strstr(line, needle);
            if (p && (p[nlen] == ' ' || p[nlen] == '\t') &&
                strstr(p, " 0A ")) {
                found = 1;
                break;
            }
        }
        fclose(f);
        if (found) return 1;
    }
    return 0;
}

static int trouble_pid_alive(const char *pidfile, int *pid_out)
{
    FILE *f = fopen(pidfile, "r");
    if (!f) return 0;
    int pid = 0;
    int ok = fscanf(f, "%d", &pid) == 1;
    fclose(f);
    if (!ok || pid <= 0) return 0;
    if (pid_out) *pid_out = pid;
    return kill(pid, 0) == 0 || errno == EPERM;
}

/**
 * @brief Status check: any process with this argv0 basename.
 * @param name Basename to find in /proc.
 * @return 1 when running (core reset verb matches precisely).
 */
static int trouble_cmdline_alive(const char *name)
{
    DIR *d = opendir("/proc");
    if (!d) return 0;
    int found = 0;
    struct dirent *de;
    while (!found && (de = readdir(d)) != NULL) {
        const char *pname = de->d_name;
        if (pname[0] < '0' || pname[0] > '9')
            continue;
        char path[300];
        snprintf(path, sizeof path, "/proc/%s/cmdline", pname);
        FILE *f = fopen(path, "r");
        if (!f) continue;
        char buf[1024];
        size_t n = fread(buf, 1, sizeof buf - 1, f);
        fclose(f);
        if (!n) continue;
        buf[n] = '\0';
        const char *base = strrchr(buf, '/');
        found = !strcmp(base ? base + 1 : buf, name);
    }
    closedir(d);
    return found;
}

static void trouble_trim_file(const char *path, char *buf, size_t cap)
{
    buf[0] = '\0';
    FILE *f = fopen(path, "r");
    if (!f) return;
    if (fgets(buf, (int)cap, f)) {
        size_t len = strlen(buf);
        while (len && (buf[len - 1] == '\n' || buf[len - 1] == '\r' ||
                      buf[len - 1] == ' ' || buf[len - 1] == '\t'))
            buf[--len] = '\0';
    }
    fclose(f);
}

static int trouble_module_loaded(const char *name)
{
    FILE *f = fopen("/proc/modules", "r");
    if (!f) return 0;
    char line[256];
    size_t nlen = strlen(name);
    int found = 0;
    while (fgets(line, sizeof line, f)) {
        if (!strncmp(line, name, nlen) &&
            (line[nlen] == ' ' || line[nlen] == '\n' || line[nlen] == '\0')) {
            found = 1;
            break;
        }
    }
    fclose(f);
    return found;
}

static void trouble_eth0_status(char *buf, size_t cap)
{
    if (access("/sys/class/net/eth0", F_OK) != 0) {
        snprintf(buf, cap, "%s",
                 trouble_module_loaded("ntkethmac")
                     ? "eth0 absent (ntkethmac loaded)"
                     : "eth0 absent (ntkethmac not loaded)");
        return;
    }
    char addr[64] = "no address";
    struct ifaddrs *list = NULL;
    if (getifaddrs(&list) == 0) {
        for (struct ifaddrs *p = list; p; p = p->ifa_next) {
            if (p->ifa_addr && p->ifa_addr->sa_family == AF_INET &&
                p->ifa_name && !strcmp(p->ifa_name, "eth0")) {
                const struct sockaddr_in *sin =
                    (const struct sockaddr_in *)p->ifa_addr;
                if (inet_ntop(AF_INET, &sin->sin_addr, addr, sizeof addr))
                    break;
            }
        }
        freeifaddrs(list);
    }
    char carrier[16], mac[32];
    trouble_trim_file("/sys/class/net/eth0/carrier", carrier, sizeof carrier);
    trouble_trim_file("/sys/class/net/eth0/address", mac, sizeof mac);
    snprintf(buf, cap, "%s · carrier %s · %s", addr,
             !strcmp(carrier, "1") ? "up" : !strcmp(carrier, "0") ? "down" : "?",
             mac[0] ? mac : "no mac");
}

static const char *const NET_KB_ROWS[4] = {
    "abcdefghijklmnopqrstuvwxyz",
    "ABCDEFGHIJKLMNOPQRSTUVWXYZ",
    "0123456789",
    "-_.!@#$%&*+/:=?"
};
static const char *const NET_KB_ACTIONS[4] = { "SPACE", "DEL", "DONE", "CANCEL" };

static void paint_network_kb(struct ctx *c, int W, int y, const struct om_theme *t)
{
    char head[96];
    snprintf(head, sizeof head, TR(c, "Password for %s"), c->net_kb_ssid);
    text_at(c, 70, y, head_font(c), head,
            t->bright[0], t->bright[1], t->bright[2], W - 140);
    char masked[80];
    unsigned shown = c->net_kb_len > 48 ? 48 : c->net_kb_len;
    memset(masked, '*', shown);
    masked[shown] = '\0';
    char line[128];
    snprintf(line, sizeof line, "%s%s", masked,
             c->net_kb_len ? "" : TR(c, "(empty = open network)"));
    text_at(c, 70, y + 44, body_font(c), line,
            t->accent[0], t->accent[1], t->accent[2], W - 140);
    int ky = y + 96;
    for (int r = 0; r < 4; r++) {
        const char *row = NET_KB_ROWS[r];
        text_at(c, 90, ky, body_font(c), row,
                t->dim[0], t->dim[1], t->dim[2], W - 180);
        if (r == c->net_kb_row) {
            char prefix[64];
            size_t n = (size_t)c->net_kb_col < strlen(row)
                           ? (size_t)c->net_kb_col : strlen(row);
            memcpy(prefix, row, n);
            prefix[n] = '\0';
            char one[2] = { row[n], '\0' };
            int x0 = 90 + text_width(body_font(c), prefix);
            int w1 = text_width(body_font(c), one);
            c->d->fill(x0 - 3, ky - 4, w1 + 6, 34,
                       mix(t->panel[0], t->accent[0], 35),
                       mix(t->panel[1], t->accent[1], 35),
                       mix(t->panel[2], t->accent[2], 35));
            text_at(c, 90 + text_width(body_font(c), prefix), ky,
                    body_font(c), one,
                    t->bright[0], t->bright[1], t->bright[2], W - 180);
        }
        ky += 48;
    }
    /* Action row */
    int ax = 90;
    const struct oa_bitmap_font *bf = body_font(c);
    for (int a = 0; a < 4; a++) {
        const char *alab = a == 3 ? tr(c, "CANCEL", "Cancel")
                                  : TR(c, NET_KB_ACTIONS[a]);
        int w1 = text_width(bf, alab);
        if (c->net_kb_row == 4 && c->net_kb_col == a)
            c->d->fill(ax - 6, ky - 4, w1 + 12, 34,
                       mix(t->panel[0], t->accent[0], 35),
                       mix(t->panel[1], t->accent[1], 35),
                       mix(t->panel[2], t->accent[2], 35));
        text_at(c, ax, ky, bf, alab,
                t->dim[0], t->dim[1], t->dim[2], W - 180);
        ax += w1 + 36;
    }
}

static void paint_network(struct ctx *c, int W, int H, const struct om_theme *t)
{
    panel_fill(c, 40, BAR_H + 34, W - 80, H - BAR_H - 74,
               t->panel[0], t->panel[1], t->panel[2]);
    frame(c, 40, BAR_H + 34, W - 80, H - BAR_H - 74, 1,
          mix(t->panel[0], t->fg[0], 14), mix(t->panel[1], t->fg[1], 14),
          mix(t->panel[2], t->fg[2], 14));
    c->d->fill(40, BAR_H + 34, W - 80, 3,
               t->accent[0], t->accent[1], t->accent[2]);
    text_at(c, 70, BAR_H + 54, head_font(c), tr(c, "NETWORK", "Network"),
            t->bright[0], t->bright[1], t->bright[2], 400);
    text_at(c, 70, BAR_H + 104, body_font(c),
            TR(c, "OK select  ·  BACK settings"), t->dim[0], t->dim[1], t->dim[2],
            W - 140);

    char eth[160];
    trouble_eth0_status(eth, sizeof eth);
    char wifi[128];
    if (net_connected_ssid(c, wifi, sizeof wifi) == 0)
        snprintf(wifi + strlen(wifi), sizeof wifi - strlen(wifi), " (WiFi)");
    else
        snprintf(wifi, sizeof wifi, "%s", TR(c, "not connected"));
    char line[288];
    snprintf(line, sizeof line, TR(c, "Wired: %s"), eth);
    text_at(c, 70, BAR_H + 140, body_font(c), line,
            t->fg[0], t->fg[1], t->fg[2], W - 140);
    snprintf(line, sizeof line, "WiFi: %s", wifi);
    text_at(c, 70, BAR_H + 176, body_font(c), line,
            t->fg[0], t->fg[1], t->fg[2], W - 140);

    if (c->net_kb_open) {
        paint_network_kb(c, W, BAR_H + 230, t);
    } else {
        unsigned visible = c->net_scan_n > NET_VISIBLE_APS
                               ? NET_VISIBLE_APS : c->net_scan_n;
        int y = BAR_H + 220;
        if (visible == 0)
            text_at(c, 70, y, body_font(c), TR(c, "(no networks found)"),
                    t->dim[0], t->dim[1], t->dim[2], W - 140);
        for (unsigned i = 0; i < visible; i++) {
            if ((int)i == c->net_focus)
                c->d->fill(56, y - 6, W - 112, 42,
                           mix(t->panel[0], t->accent[0], 30),
                           mix(t->panel[1], t->accent[1], 30),
                           mix(t->panel[2], t->accent[2], 30));
            text_at(c, 70, y, body_font(c), c->net_ssid[i],
                    t->fg[0], t->fg[1], t->fg[2], W - 300);
            char rs[32];
            snprintf(rs, sizeof rs, "%d dBm", c->net_rssi[i]);
            int rw = text_width(body_font(c), rs);
            text_at(c, W - 70 - rw, y, body_font(c), rs,
                    t->dim[0], t->dim[1], t->dim[2], W - 140);
            y += 46;
        }
        static const char *const actions[NET_ACTIONS] = {
            "Rescan networks",
            "Connect via WPS (press router button)",
            "Disconnect WiFi"
        };
        for (int a = 0; a < NET_ACTIONS; a++) {
            if ((int)visible + a == c->net_focus)
                c->d->fill(56, y - 6, W - 112, 42,
                           mix(t->panel[0], t->accent[0], 30),
                           mix(t->panel[1], t->accent[1], 30),
                           mix(t->panel[2], t->accent[2], 30));
            text_at(c, 70, y, body_font(c), TR(c, actions[a]),
                    t->accent[0], t->accent[1], t->accent[2], W - 140);
            y += 46;
        }
    }
    if (c->net_msg[0])
        text_at(c, 70, H - 130, body_font(c), c->net_msg,
                t->dim[0], t->dim[1], t->dim[2], W - 140);
}

/* --- Picture page: mode/zoom/energy + PQ level sliders --- */
#define PIC_ROWS 9

static void pic_row(struct ctx *c, int W, int y, int i,
                    const struct om_theme *t, const char *label,
                    const char *value, int slider_pct)
{
    int selected = c->pic_focus == i;
    panel_fill(c, 70, y, W - 140, 64, t->panel[0], t->panel[1], t->panel[2]);
    frame(c, 70, y, W - 140, 64, 1, mix(t->panel[0], t->fg[0], 14),
          mix(t->panel[1], t->fg[1], 14), mix(t->panel[2], t->fg[2], 14));
    /* Selection accent+frame drawn by paint_picture after all rows
     * (next row's fill would overpaint the lower edge). */
    text_at(c, 96, y + 20, body_font(c), label,
            selected ? t->bright[0] : t->fg[0],
            selected ? t->bright[1] : t->fg[1],
            selected ? t->bright[2] : t->fg[2], 500);
    if (slider_pct >= 0) {
        int pct = slider_pct < 0 ? 0 : slider_pct > 100 ? 100 : slider_pct;
        c->d->fill(700, y + 27, 480, 10, mix(t->panel[0], t->fg[0], 22),
                   mix(t->panel[1], t->fg[1], 22),
                   mix(t->panel[2], t->fg[2], 22));
        int fw = 480 * pct / 100;
        if (fw > 0)
            c->d->fill(700, y + 27, fw, 10, t->accent[0], t->accent[1],
                       t->accent[2]);
        text_at(c, 1200, y + 20, body_font(c), value,
                t->dim[0], t->dim[1], t->dim[2], W - 1340);
    } else {
        text_at(c, 700, y + 20, body_font(c), value,
                t->dim[0], t->dim[1], t->dim[2], W - 820);
    }
}

static void paint_picture(struct ctx *c, int W, int H,
                          const struct om_theme *t)
{
    panel_fill(c, 40, BAR_H + 34, W - 80, H - BAR_H - 74,
               t->panel[0], t->panel[1], t->panel[2]);
    frame(c, 40, BAR_H + 34, W - 80, H - BAR_H - 74, 1,
          mix(t->panel[0], t->fg[0], 14), mix(t->panel[1], t->fg[1], 14),
          mix(t->panel[2], t->fg[2], 14));
    c->d->fill(40, BAR_H + 34, W - 80, 3,
               t->accent[0], t->accent[1], t->accent[2]);
    text_at(c, 70, BAR_H + 54, head_font(c), tr(c, "PICTURE", "Picture"),
            t->bright[0], t->bright[1], t->bright[2], 400);
    text_at(c, 70, BAR_H + 104, body_font(c),
            TR(c, "Arrows adjust  ·  OK cycle  ·  BACK settings"),
            t->dim[0], t->dim[1], t->dim[2], W - 140);

    int slot = pic_slot(c);
    int mode = 0, zoom = 1, energy = 0;
    const oa_picture_settings_iface *pic =
        c->api->lookup(c->api->priv, OA_SVC_PICTURE_SETTINGS, 1);
    if (pic) {
        (void)pic->get_mode(slot, &mode);
        (void)pic->get_zoom(slot, &zoom);
        (void)pic->get_energy(slot, mode, 0, &energy);
        c->api->release(c->api->priv, OA_SVC_PICTURE_SETTINGS);
    }
    const oa_picture_levels_iface *lvl =
        c->api->lookup(c->api->priv, OA_SVC_PICTURE_LEVELS, 1);
    int lv[OA_PIC_LEVEL_COUNT];
    for (int i = 0; i < OA_PIC_LEVEL_COUNT; i++)
        lv[i] = 0;
    if (lvl) {
        for (int i = 0; i < OA_PIC_LEVEL_COUNT; i++)
            (void)lvl->get_level(slot, mode, 0, i, &lv[i]);
        c->api->release(c->api->priv, OA_SVC_PICTURE_LEVELS);
    }
    const oa_panel_iface *panel =
        c->api->lookup(c->api->priv, OA_SVC_PANEL, 1);
    int backlight = panel ? panel->get_backlight_percent() : lv[OA_PIC_LEVEL_BACKLIGHT];
    if (panel)
        c->api->release(c->api->priv, OA_SVC_PANEL);
    if (backlight < 0)
        backlight = lv[OA_PIC_LEVEL_BACKLIGHT];

    char val[64];
    int y = BAR_H + 160;
    const int step = 72;
    pic_row(c, W, y, 0, t, tr(c, "PICTURE_MODE", "Picture mode"),
            tr(c, pic_mode_key(mode), pic_mode_name(mode)), -1);
    pic_row(c, W, y + step, 1, t, tr(c, "ZOOM", "Zoom"),
            zoom == 6 ? tr(c, "SUBTITLE", "Subtitles")
                      : TR(c, pic_zoom_name(zoom)), -1);
    pic_row(c, W, y + 2 * step, 2, t, tr(c, "ENERGY_SAVING", "Energy saving"),
            tr(c, pic_energy_key(energy), pic_energy_name(energy)), -1);
    snprintf(val, sizeof val, "%d%%", backlight);
    pic_row(c, W, y + 3 * step, 3, t, TR(c, "Backlight"), val, backlight);
    snprintf(val, sizeof val, "%d", lv[OA_PIC_LEVEL_BRIGHTNESS]);
    pic_row(c, W, y + 4 * step, 4, t, tr(c, "BRIGHTNESS", "Brightness"), val,
            lv[OA_PIC_LEVEL_BRIGHTNESS]);
    snprintf(val, sizeof val, "%d", lv[OA_PIC_LEVEL_CONTRAST]);
    pic_row(c, W, y + 5 * step, 5, t, tr(c, "CONTRAST", "Contrast"), val,
            lv[OA_PIC_LEVEL_CONTRAST]);
    snprintf(val, sizeof val, "%d", lv[OA_PIC_LEVEL_COLOUR]);
    pic_row(c, W, y + 6 * step, 6, t, TR(c, "Colour"), val,
            lv[OA_PIC_LEVEL_COLOUR]);
    snprintf(val, sizeof val, "%d", lv[OA_PIC_LEVEL_SHARPNESS]);
    pic_row(c, W, y + 7 * step, 7, t, tr(c, "SHARPNESS", "Sharpness"), val,
            lv[OA_PIC_LEVEL_SHARPNESS]);
    snprintf(val, sizeof val, "%d", lv[OA_PIC_LEVEL_HUE]);
    pic_row(c, W, y + 8 * step, 8, t, TR(c, "Hue"), val, lv[OA_PIC_LEVEL_HUE]);
    if (c->pic_focus >= 0 && c->pic_focus < PIC_ROWS) {
        int gx, gy, gw, gh;
        (void)glide_rect(c, GLIDE_PICTURE, 66,
                         y + c->pic_focus * step - 3, W - 132, 70,
                         &gx, &gy, &gw, &gh);
        c->d->fill(gx + 4, gy + 3, 4, gh - 6, t->accent[0], t->accent[1], t->accent[2]);
        frame(c, gx, gy, gw, gh, 3,
              t->accent[0], t->accent[1], t->accent[2]);
    }
}

static void paint_trouble_button(struct ctx *c, const struct om_theme *t,
                                 int x, int y, int w, int h, const char *label,
                                 int focused, int armed_red)
{
    if (armed_red) {
        c->d->fill(x, y, w, h, t->red[0], t->red[1], t->red[2]);
        frame(c, x, y, w, h, 3, t->bright[0], t->bright[1], t->bright[2]);
        text_at(c, x + 24, y + 28, body_font(c), label,
                t->bg[0], t->bg[1], t->bg[2], w - 48);
        return;
    }
    panel_fill(c, x, y, w, h, t->panel2[0], t->panel2[1], t->panel2[2]);
    if (focused) {
        frame(c, x, y, w, h, 3, t->accent[0], t->accent[1], t->accent[2]);
        c->d->fill(x, y, 4, h, t->accent[0], t->accent[1], t->accent[2]);
    } else {
        frame(c, x, y, w, h, 1, mix(t->panel[0], t->fg[0], 14),
              mix(t->panel[1], t->fg[1], 14), mix(t->panel[2], t->fg[2], 14));
    }
    text_at(c, x + 24, y + 28, body_font(c), label,
            focused ? t->bright[0] : t->fg[0],
            focused ? t->bright[1] : t->fg[1],
            focused ? t->bright[2] : t->fg[2], w - 48);
}

static void paint_trouble(struct ctx *c, int W, int H, const struct om_theme *t)
{
    panel_fill(c, 40, BAR_H + 34, W - 80, H - BAR_H - 74,
               t->panel[0], t->panel[1], t->panel[2]);
    frame(c, 40, BAR_H + 34, W - 80, H - BAR_H - 74, 1,
          mix(t->panel[0], t->fg[0], 14), mix(t->panel[1], t->fg[1], 14),
          mix(t->panel[2], t->fg[2], 14));
    c->d->fill(40, BAR_H + 34, W - 80, 3,
               t->accent[0], t->accent[1], t->accent[2]);
    text_at(c, 70, BAR_H + 54, head_font(c), TR(c, "Troubleshooting"),
            t->bright[0], t->bright[1], t->bright[2], 500);

    struct { const char *label; char value[160]; } rows[10];
    int n = 0;
    /* Literal, not TR: the vendor dictionary returns "stopped"
     * for this key on-TV (hash collision; SSH/Telnet rows use
     * literals for the same reason). */
    rows[n].label = "Network (eth0)";
    trouble_eth0_status(rows[n].value, sizeof rows[n].value);
    n++;
    rows[n].label = "SSH (22)";
    snprintf(rows[n].value, sizeof rows[n].value, "%s",
             trouble_listening("0016") ? TR(c, "listening")
                                       : TR(c, "not listening"));
    n++;
    rows[n].label = "Telnet (2323)";
    snprintf(rows[n].value, sizeof rows[n].value, "%s",
             trouble_listening("0913") ? TR(c, "listening")
                                       : TR(c, "not listening"));
    n++;
    {
        int pid = 0;
        int alive = trouble_pid_alive("/buffer/oa-dial.pid", &pid);
        int port = trouble_listening("DDD6") || trouble_listening("DDD5");
        rows[n].label = "DIAL daemon";
        snprintf(rows[n].value, sizeof rows[n].value,
                 "%s · %s", alive ? TR(c, "running") : TR(c, "stopped"),
                 port ? TR(c, "port open") : TR(c, "port closed"));
        if (alive)
            snprintf(rows[n].value, sizeof rows[n].value,
                     "pid %d · %s", pid,
                     port ? TR(c, "port open") : TR(c, "port closed"));
    }
    n++;
    {
        int pid = 0;
        int alive = trouble_pid_alive("/buffer/oa-nambroker.pid", &pid);
        int sock = access("/tmp/.NPC.COM.NVT.PRIVSERVER", F_OK) == 0;
        rows[n].label = "NAM broker";
        snprintf(rows[n].value, sizeof rows[n].value,
                 "%s · socket %s", alive ? TR(c, "running") : TR(c, "stopped"),
                 sock ? TR(c, "present") : TR(c, "missing"));
        if (alive)
            snprintf(rows[n].value, sizeof rows[n].value,
                     "pid %d · socket %s", pid,
                     sock ? TR(c, "present") : TR(c, "missing"));
    }
    n++;
    {
        int pid = 0;
        int alive = trouble_pid_alive("/buffer/oa-keepalive.pid", &pid);
        rows[n].label = "Keepalive";
        snprintf(rows[n].value, sizeof rows[n].value, "%s",
                 alive ? TR(c, "running") : TR(c, "stopped"));
        if (alive)
            snprintf(rows[n].value, sizeof rows[n].value, "pid %d", pid);
    }
    n++;
    {
        const oa_plat_iface *plat =
            c->api->lookup(c->api->priv, OA_SVC_PLAT, 1);
        rows[n].label = "HAL (plat)";
        if (!plat) {
            snprintf(rows[n].value, sizeof rows[n].value, "%s",
                     TR(c, "absent"));
        } else {
            int ready = plat->is_ready ? plat->is_ready() : -1;
            int errs = plat->stage_errors ? plat->stage_errors() : -1;
            snprintf(rows[n].value, sizeof rows[n].value,
                     "%s (errors %#x)",
                     ready == 1 ? TR(c, "ready") : TR(c, "not ready"),
                     (unsigned)errs);
            c->api->release(c->api->priv, OA_SVC_PLAT);
        }
    }
    n++;
    {
        const oa_source_iface *src =
            c->api->lookup(c->api->priv, OA_SVC_SOURCE, 1);
        rows[n].label = TR(c, "Source service");
        if (!src) {
            snprintf(rows[n].value, sizeof rows[n].value, "%s",
                     TR(c, "absent"));
        } else {
            int cur = src->current_type ? src->current_type() : -1;
            int avail = src->is_available ? src->is_available() : 0;
            snprintf(rows[n].value, sizeof rows[n].value,
                     "type %d · VIN %s", cur,
                     avail ? TR(c, "open") : TR(c, "unavailable"));
            c->api->release(c->api->priv, OA_SVC_SOURCE);
        }
    }
    n++;
    {
        const oa_network_iface *net =
            c->api->lookup(c->api->priv, OA_SVC_NETWORK, 1);
        rows[n].label = TR(c, "Network service");
        if (!net) {
            snprintf(rows[n].value, sizeof rows[n].value, "%s",
                     TR(c, "absent"));
        } else {
            int state = net->state ? net->state() : -1;
            snprintf(rows[n].value, sizeof rows[n].value,
                     "present, state %d", state);
            c->api->release(c->api->priv, OA_SVC_NETWORK);
        }
    }
    n++;
    {
        int rtsp = trouble_listening("1C44"); /* 7236 */
        int playing = access("/tmp/oa-miracast.playing", F_OK) == 0;
        int p2p = trouble_cmdline_alive("wpa_supplicant");
        rows[n].label = TR(c, "Miracast / P2P");
        snprintf(rows[n].value, sizeof rows[n].value,
                 "RTSP %s%s · P2P %s",
                 rtsp ? TR(c, "listening") : TR(c, "idle"),
                 playing ? TR(c, " · casting") : "",
                 p2p ? TR(c, "running") : TR(c, "stopped"));
    }
    n++;

    for (int i = 0; i < n; i++) {
        int y = BAR_H + 120 + i * 44;
        text_at(c, 70, y, body_font(c), rows[i].label,
                t->dim[0], t->dim[1], t->dim[2], 300);
        text_at(c, 390, y, body_font(c), rows[i].value,
                t->fg[0], t->fg[1], t->fg[2], W - 460);
    }

    const int bx = 70, bw = 560, bh = 64;
    /* Buttons spaced so each hint line sits between its button
     * and the next (previously hint 1 overlapped button 2). */
    const int by1 = BAR_H + 584, by2 = by1 + 132, by3 = by2 + 132;
    paint_trouble_button(c, t, bx, by1, bw, bh, TR(c, "Reactivate network"),
                         c->trouble_focus == 0, 0);
    text_at(c, bx, by1 + bh + 30, small_font(c),
            TR(c, "Loads ntkethmac if eth0 is absent, brings eth0 up, requests the lease."),
            t->dim[0], t->dim[1], t->dim[2], W - 140);
    paint_trouble_button(c, t, bx, by2, bw, bh, TR(c, "Reset Miracast"),
                         c->trouble_focus == 1, 0);
    text_at(c, bx, by2 + bh + 30, small_font(c),
            TR(c, "Kills leftover Miracast/P2P processes and clears session markers. Re-select Wireless Display afterwards."),
            t->dim[0], t->dim[1], t->dim[2], W - 140);
    paint_trouble_button(c, t, bx, by3, bw, bh,
                         c->trouble_armed ? TR(c, "Failsafe to stock (confirm)")
                                          : TR(c, "Failsafe to stock"),
                         c->trouble_focus == 2, c->trouble_armed);
    text_at(c, bx, by3 + bh + 30, small_font(c),
            TR(c, "Last resort: sets oa_safe, removes oa_boot, syncs and reboots to stock."),
            t->dim[0], t->dim[1], t->dim[2], W - 140);
}

/* Long-press tile menu (reference openTileMenu): Move / Hide / Cancel. */
static void paint_menu(struct ctx *c, int W, int H, const struct om_theme *t)
{
    int w = 560, h = 280;
    if (w > W - 80) w = W - 80;
    if (h > H - 80) h = H - 80;
    int x = (W - w) / 2, y = (H - h) / 2;
    panel_fill(c, x, y, w, h, t->panel[0], t->panel[1], t->panel[2]);
    frame(c, x, y, w, h, 3, t->accent[0], t->accent[1], t->accent[2]);
    text_at(c, x + 28, y + 24, head_font(c), c->menu_title,
            t->bright[0], t->bright[1], t->bright[2], w - 56);
    c->d->fill(x + 28, y + 72, w - 56, 1,
               mix(t->panel[0], t->fg[0], 14),
               mix(t->panel[1], t->fg[1], 14),
               mix(t->panel[2], t->fg[2], 14));
    for (int i = 0; i < 3; i++) {
        int ry = y + 88 + i * 52;
        int sel = c->menu_sel == i;
        const char *ilab;
        switch (i) {
        case 0: ilab = TR(c, "Move"); break;
        case 1: ilab = TR(c, "Hide"); break;
        default: ilab = tr(c, "CANCEL", "Cancel"); break;
        }
        if (sel) {
            c->d->fill(x + 20, ry - 6, w - 40, 44,
                       t->panel2[0], t->panel2[1], t->panel2[2]);
            c->d->fill(x + 20, ry - 6, 4, 44,
                       t->accent[0], t->accent[1], t->accent[2]);
        }
        text_at(c, x + 40, ry + 4, body_font(c), ilab,
                sel ? t->bright[0] : t->fg[0],
                sel ? t->bright[1] : t->fg[1],
                sel ? t->bright[2] : t->fg[2], w - 160);
        if (i == 0)
            text_at(c, x + w - 110, ry + 4, small_font(c), "L/R",
                    t->dim[0], t->dim[1], t->dim[2], 90);
    }
    text_at(c, x + 28, y + h - 40, small_font(c),
            TR(c, "Up/Down choose  ·  OK select  ·  Back cancel"),
            t->dim[0], t->dim[1], t->dim[2], w - 56);
}

/* Generic list modal (bar logo Omarchy menu, theme/wallpaper pickers). */
static void paint_list(struct ctx *c, int W, int H, const struct om_theme *t)
{
    int w = 560, h = 140 + c->lm_n * 52;
    if (w > W - 80) w = W - 80;
    if (h > H - 80) h = H - 80;
    int x = (W - w) / 2, y = (H - h) / 2;
    if (y < BAR_H + 8) y = BAR_H + 8;
    panel_fill(c, x, y, w, h, t->panel[0], t->panel[1], t->panel[2]);
    frame(c, x, y, w, h, 3, t->accent[0], t->accent[1], t->accent[2]);
    text_at(c, x + 28, y + 24, head_font(c), c->lm_title,
            t->bright[0], t->bright[1], t->bright[2], w - 56);
    c->d->fill(x + 28, y + 72, w - 56, 1,
               mix(t->panel[0], t->fg[0], 14),
               mix(t->panel[1], t->fg[1], 14),
               mix(t->panel[2], t->fg[2], 14));
    for (int i = 0; i < c->lm_n; i++) {
        int ry = y + 88 + i * 52;
        if (ry + 40 > y + h - 48) break;
        int sel = c->lm_sel == i;
        if (sel) {
            c->d->fill(x + 20, ry - 6, w - 40, 44,
                       t->panel2[0], t->panel2[1], t->panel2[2]);
            c->d->fill(x + 20, ry - 6, 4, 44,
                       t->accent[0], t->accent[1], t->accent[2]);
        }
        text_at(c, x + 40, ry + 4, body_font(c), c->lm_items[i].label,
                sel ? t->bright[0] : t->fg[0],
                sel ? t->bright[1] : t->fg[1],
                sel ? t->bright[2] : t->fg[2], w - 160);
        if (c->lm_items[i].right[0])
            text_at(c, x + w - 40 -
                    text_width(body_font(c), c->lm_items[i].right),
                    ry + 4, body_font(c), c->lm_items[i].right,
                    t->dim[0], t->dim[1], t->dim[2], 220);
    }
    text_at(c, x + 28, y + h - 40, small_font(c),
            TR(c, "Up/Down choose  ·  OK select  ·  Back cancel"),
            t->dim[0], t->dim[1], t->dim[2], w - 56);
}

/* Arrange banner (reference move_hint), drawn over the screen top. */
static void paint_arrange_banner(struct ctx *c, int W, const struct om_theme *t)
{
    const char *hint = c->arrange_origin == 1
        ? TR(c, "Left/Right/Up/Down move  ·  OK save  ·  Back cancel")
        : TR(c, "Left/Right move  ·  OK save  ·  Back cancel");
    int w = W - 80;
    panel_fill(c, 40, BAR_H + 6, w, 30, t->panel2[0], t->panel2[1], t->panel2[2]);
    frame(c, 40, BAR_H + 6, w, 30, 2, t->yellow[0], t->yellow[1], t->yellow[2]);
    text_center(c, W / 2, BAR_H + 12, small_font(c), hint,
                t->bright[0], t->bright[1], t->bright[2], w - 40);
}

static const char *source_type_name(int type)
{
    switch (type) {
    case 0: return "TV";
    case 15: return "BACK AV";
    case 17: return "HDMI 1";
    case 18: return "HDMI 2";
    case 19: return "HDMI 3";
    case 22: return "HDMI 4";
    case 20: return "YPbPr";
    case 16: return "VGA / PC";
    case 29: return "Wireless Display";
    case 30: return "AV Share";
    default: return "Source";
    }
}

/* Source toast: shown briefly on source/state, then removed so the
 * external video plane is unobstructed. */
/* Lock state for the no-signal dialog: 1 ready, 0 lost, -1 unknown. */
static int source_lock_state(struct ctx *c)
{
    const oa_source_iface *src =
        c->api->lookup(c->api->priv, OA_SVC_SOURCE, 1);
    if (!src) return -1;
    int st = src->video_status ? src->video_status() : -1;
    c->api->release(c->api->priv, OA_SVC_SOURCE);
    return st;
}

static int source_is_hdmi_type(int type)
{
    return type == 17 || type == 18 || type == 19 || type == 22;
}

static void stream_err_show(struct ctx *c, const char *msg);

/* No-signal auto-standby timeout (stock AUTO_TV_OFF analogue;
 * shipped DB default is off, we default 10 min when unset).
 * ui.autostandby_ms: 0 disables. */
static long autostandby_ms(struct ctx *c)
{
    const char *v = c->api->config_get(c->api->priv, "ui.autostandby_ms", "600000");
    long ms = v ? strtol(v, NULL, 10) : 600000;

    if (ms < 0)
        ms = 0;
    if (ms > 86400000L)
        ms = 86400000L;
    return ms;
}

/* Power-service standby (shared by POWER key and auto-standby). */
static int ui_power_standby(struct ctx *c)
{
    const oa_power_iface *power = c->api->lookup(c->api->priv, OA_SVC_POWER, 1);
    int rc = power ? power->standby() : -1;

    if (power)
        c->api->release(c->api->priv, OA_SVC_POWER);
    return rc;
}

/* Network (display-off) mode via power v2. Entry refused while the
 * power.network_mode gate is off; exit is the wake path. */
static int ui_power_network_mode(struct ctx *c, int on)
{
    const oa_power_iface *power = c->api->lookup(c->api->priv, OA_SVC_POWER, 2);
    int rc = -1;

    if (power && power->network_mode)
        rc = power->network_mode(on);
    if (power)
        c->api->release(c->api->priv, OA_SVC_POWER);
    return rc;
}

/* HDMI inputs dialog on definite loss (video_status == 0). Other
 * external inputs have no lock seam in this tree, so they dialog when
 * the status query is unavailable instead of showing VIU bars. */
static int update_source_nosignal(struct ctx *c)
{
    if (c->stream_pid > 0) {
        /* Stream helper owns the panel (fb0 video plane):
         * never dialog over it; reap on exit back to UI. */
        int st = 0;
        pid_t r = waitpid(c->stream_pid, &st, WNOHANG);
        if (r == c->stream_pid || (r < 0 && errno != EINTR)) {
            if (r == c->stream_pid &&
                (!WIFEXITED(st) || WEXITSTATUS(st) != 0)) {
                /* Helper died or reported failure (e.g. oa-yt
                 * 502 with no frames): surface it instead of a
                 * silent black/EOF exit. */
                c->api->log(c->api->priv, OA_LOG_WARN,
                            "ui_omarchy: stream helper failed rc=%d sig=%d",
                            WIFEXITED(st) ? WEXITSTATUS(st) : -1,
                            WIFSIGNALED(st) ? WTERMSIG(st) : 0);
                stream_err_show(c, TR(c, "Playback failed"));
            }
            cine_stream_finish(c, r == c->stream_pid && WIFEXITED(st) &&
                               WEXITSTATUS(st) == 0);
            c->stream_pid = 0;
            if (c->panel_yield) {
                c->panel_yield = 0;
                cobalt_plane_yield(c, 0);
            }
            stream_restore_source(c);
        } else {
            c->source_nosignal = 0;
            return 0;
        }
    }
    if (!c->source_external) {
        /* TV tuner viewing: no-signal dialog until the tuner
         * reports lock (stock behaviour on an unselected/no-RF
         * channel). */
        if (c->tv_active && watching_type(c) == 0) {
            const oa_tuner_iface *tuner =
                c->api->lookup(c->api->priv, OA_SVC_TUNER, 1);
            int locked = 0;
            if (tuner && tuner->status) {
                struct oa_tuner_status st;
                if (tuner->status(&st) == 0)
                    locked = st.locked;
            }
            if (tuner)
                c->api->release(c->api->priv, OA_SVC_TUNER);
            c->source_nosignal = !locked;
            return c->source_nosignal;
        }
        c->source_nosignal = 0;
        return 0;
    }
    if (c->source_overlay_type == 29) {
        /* Wireless Display: waiting screen until the miracast
         * helper reports an active cast (marker file). */
        c->source_nosignal = access("/tmp/oa-miracast.playing", F_OK) != 0;
        return c->source_nosignal;
    }
    int st = source_lock_state(c);
    c->source_nosignal = source_is_hdmi_type(c->source_overlay_type)
        ? (st == 0)
        : (st != 1);
    return c->source_nosignal;
}

static void paint_no_signal(struct ctx *c, int W, int H,
                            const struct om_theme *t)
{
    /* Opaque even for Wireless Display: this dialog only paints
     * while WAITING (no cast). Transparency here let the viu2
     * scaler plane's test bars show through around the panel;
     * during an actual cast the no-signal state flips off and
     * the external-source frame is transparent instead. */
    c->d->clear_rgba(t->bg[0], t->bg[1], t->bg[2], 255);
    int w = 760, h = 300;
    if (w > W - 80) w = W - 80;
    if (h > H - 80) h = H - 80;
    int x = (W - w) / 2, y = (H - h) / 2;
    panel_fill(c, x, y, w, h, t->panel[0], t->panel[1], t->panel[2]);
    frame(c, x, y, w, h, 3, t->accent[0], t->accent[1], t->accent[2]);
    c->d->fill(x, y, w, 3, t->accent[0], t->accent[1], t->accent[2]);
    text_at(c, x + 40, y + 70, head_font(c),
            c->source_overlay_type == 29 ? TR(c, "Wireless Display")
                                         : TR(c, "No Signal"),
            t->bright[0], t->bright[1], t->bright[2], w - 80);
    char line[96];
    if (c->source_overlay_type == 29)
        snprintf(line, sizeof line,
                 "%s", TR(c, "Waiting for a Miracast connection..."));
    else
        snprintf(line, sizeof line, TR(c, "%s has no signal."),
                 source_type_name(c->source_overlay_type));
    text_at(c, x + 40, y + 140, body_font(c), line,
            t->fg[0], t->fg[1], t->fg[2], w - 80);
    text_at(c, x + 40, y + 196, small_font(c),
            c->source_overlay_type == 29
                ? TR(c, "Open screen mirroring on your phone and connect to this TV.")
                : TR(c, "Check the cable or select another input."),
            t->dim[0], t->dim[1], t->dim[2], w - 80);
    if (c->nosignal_since_ms) {
        long limit = autostandby_ms(c);
        uint64_t now = now_ms_of(c);

        if (limit > 0 && now >= c->nosignal_since_ms &&
            now - c->nosignal_since_ms < (uint64_t)limit) {
            uint64_t remain = (uint64_t)limit - (now - c->nosignal_since_ms);

            if (remain < 60000) {
                char cd[72];

                snprintf(cd, sizeof cd,
                         TR(c, "Turning off in %llu:%02llu - press any key to cancel"),
                         (unsigned long long)(remain / 60000),
                         (unsigned long long)((remain / 1000) % 60));
                text_at(c, x + 40, y + 244, small_font(c), cd, t->accent[0], t->accent[1],
                        t->accent[2], w - 80);
            }
        }
    }
}

static int is_ok_id(int id);
static int is_back_id(int id);

/* Live watched type: the overlay type goes stale on same-type
 * re-selects (no source-changed event), so ask the service. */
static int watching_type(struct ctx *c)
{
    const oa_source_iface *src =
        c->api->lookup(c->api->priv, OA_SVC_SOURCE, 1);
    int type = c->source_overlay_type;
    if (src) {
        if (src->current_type)
            type = src->current_type();
        c->api->release(c->api->priv, OA_SVC_SOURCE);
    }
    return type;
}

/* Quick-settings side pane while watching an external source:
 * source info header + profile/brightness/contrast/colour/
 * audio-source rows. Left key opens on the left, Right on the
 * right; Up/Down move, Left/Right/OK adjust, BACK closes. */
#define QUICK_ROWS 5
static void paint_quick(struct ctx *c, int W, int H,
                        const struct om_theme *t)
{
    static const char *const sound_labels[5] = {
        "TV speakers", "SPDIF (optical)", "HDMI ARC", "Headphone", "Line out",
    };
    int pw = W / 4;
    int x, y = BAR_H + 16, ph = H - BAR_H - 32;
    char sigline[64] = "";
    int slot = pic_slot(c);
    int mode = 0;
    const oa_picture_settings_iface *pic =
        c->api->lookup(c->api->priv, OA_SVC_PICTURE_SETTINGS, 1);
    const oa_picture_levels_iface *lvl =
        c->api->lookup(c->api->priv, OA_SVC_PICTURE_LEVELS, 1);
    const oa_settings_iface *set =
        c->api->lookup(c->api->priv, OA_SVC_SETTINGS, 1);
    int lv[3] = { 0, 0, 0 };
    int sound_out = 1;
    static const int fields[3] = {
        OA_PIC_LEVEL_BRIGHTNESS, OA_PIC_LEVEL_CONTRAST, OA_PIC_LEVEL_COLOUR,
    };
    int i;
    if (pw < 420) pw = 420;
    if (pw > 560) pw = 560;
    if (pw > W - 48) pw = W - 48;
    x = c->quick_side ? W - pw - 24 : 24;
    if (pic)
        (void)pic->get_mode(slot, &mode);
    if (lvl)
        for (i = 0; i < 3; i++)
            (void)lvl->get_level(slot, mode, 0, fields[i], &lv[i]);
    if (set && set->get_int("m_sound_output_mode", &sound_out) != 0)
        sound_out = 1;
    if (sound_out < 0 || sound_out > 4)
        sound_out = 1;
    int wtype = watching_type(c);
    (void)source_signal_line(c, wtype, sigline, sizeof sigline);

    ph = 140 + QUICK_ROWS * 64 + 28;
    if (ph > H - BAR_H - 32)
        ph = H - BAR_H - 32;
    panel_fill(c, x, y, pw, ph, t->panel[0], t->panel[1], t->panel[2]);
    frame(c, x, y, pw, ph, 1, mix(t->panel[0], t->fg[0], 14),
          mix(t->panel[1], t->fg[1], 14), mix(t->panel[2], t->fg[2], 14));
    c->d->fill(x, y, pw, 3, t->accent[0], t->accent[1], t->accent[2]);
    text_at(c, x + 24, y + 22, body_font(c),
            source_type_name(wtype),
            t->bright[0], t->bright[1], t->bright[2], pw - 48);
    if (*sigline)
        text_at(c, x + 24, y + 58, small_font(c), sigline,
                t->dim[0], t->dim[1], t->dim[2], pw - 48);
    text_at(c, x + 24, y + 92, small_font(c),
            TR(c, "Quick settings · BACK close"),
            t->dim[0], t->dim[1], t->dim[2], pw - 48);
    for (i = 0; i < QUICK_ROWS; i++) {
        int ry = y + 140 + i * 64;
        const char *label, *vstr;
        char numbuf[16];
        switch (i) {
        case 0:
            label = TR(c, "Profile");
            vstr = tr(c, pic_mode_key(mode), pic_mode_name(mode));
            break;
        case 1:
            label = tr(c, "BRIGHTNESS", "Brightness");
            snprintf(numbuf, sizeof numbuf, "%d", lv[0]);
            vstr = numbuf;
            break;
        case 2:
            label = tr(c, "CONTRAST", "Contrast");
            snprintf(numbuf, sizeof numbuf, "%d", lv[1]);
            vstr = numbuf;
            break;
        case 3:
            label = TR(c, "Colour");
            snprintf(numbuf, sizeof numbuf, "%d", lv[2]);
            vstr = numbuf;
            break;
        default:
            label = TR(c, "Audio source");
            vstr = TR(c, sound_labels[sound_out]);
            break;
        }
        if (i == c->quick_focus)
            frame(c, x + 8, ry - 8, pw - 16, 52, 3,
                  t->accent[0], t->accent[1], t->accent[2]);
        text_at(c, x + 24, ry + 12, body_font(c), label,
                t->bright[0], t->bright[1], t->bright[2], pw / 2);
        text_at(c, x + pw / 2, ry + 12, body_font(c), vstr,
                t->bright[0], t->bright[1], t->bright[2], pw / 2 - 24);
    }
    if (pic)
        c->api->release(c->api->priv, OA_SVC_PICTURE_SETTINGS);
    if (lvl)
        c->api->release(c->api->priv, OA_SVC_PICTURE_LEVELS);
    if (set)
        c->api->release(c->api->priv, OA_SVC_SETTINGS);
}

/* Re-apply stored per-mode levels after a profile switch
 * (stock re-applies via ICE setters around
 * RestoreToDefault). Safe now that plat.pq runs the full
 * connect-order tail on mode change — earlier poisoned
 * attempts re-applied after Hal-only switches, leaving
 * MPFW in an inconsistent latch (see PICTURE-UI addendum
 * 5). Brightness/contrast/colour only: sharpness/hue Hal
 * setters are not live-verified in this position. */
static void pic_reapply_levels(struct ctx *c, int slot, int mode)
{
    const oa_picture_levels_iface *lvl =
        c->api->lookup(c->api->priv, OA_SVC_PICTURE_LEVELS, 1);
    const oa_plat_pq_iface *pq =
        c->api->lookup(c->api->priv, OA_SVC_PLAT_PQ, 1);
    int v, i;
    if (lvl && pq) {
        static const int fields[3] = {
            OA_PIC_LEVEL_BRIGHTNESS, OA_PIC_LEVEL_CONTRAST,
            OA_PIC_LEVEL_COLOUR,
        };
        for (i = 0; i < 3; i++) {
            if (lvl->get_level(slot, mode, 0, fields[i], &v) != 0)
                continue;
            switch (fields[i]) {
            case OA_PIC_LEVEL_BRIGHTNESS:
                (void)pq->set_brightness(v);
                break;
            case OA_PIC_LEVEL_CONTRAST:
                (void)pq->set_contrast(v);
                break;
            case OA_PIC_LEVEL_COLOUR:
                (void)pq->set_colour(v);
                break;
            default:
                break;
            }
        }
    }
    if (lvl)
        c->api->release(c->api->priv, OA_SVC_PICTURE_LEVELS);
    if (pq)
        c->api->release(c->api->priv, OA_SVC_PLAT_PQ);
}

static int key_quick(struct ctx *c, int id)
{
    if (is_back_id(id)) {
        c->quick_show = 0;
        paint(c);
        return 0;
    }
    if (id == 20 || id == 19) { /* Up/Down */
        int n = c->quick_focus + (id == 19 ? 1 : -1);
        if (n < 0)
            n = 0;
        if (n >= QUICK_ROWS)
            n = QUICK_ROWS - 1;
        if (n != c->quick_focus) {
            c->quick_focus = n;
            paint(c);
        }
        return 0;
    }
    int dir = 0;
    if (id == 21)
        dir = -1;
    else if (id == 22 || is_ok_id(id))
        dir = 1;
    else {
        c->quick_show = 0;
        paint(c);
        return 0;
    }
    int slot = pic_slot(c);
    const oa_picture_settings_iface *pic =
        c->api->lookup(c->api->priv, OA_SVC_PICTURE_SETTINGS, 1);
    const oa_picture_levels_iface *lvl =
        c->api->lookup(c->api->priv, OA_SVC_PICTURE_LEVELS, 1);
    const oa_plat_pq_iface *pq =
        c->api->lookup(c->api->priv, OA_SVC_PLAT_PQ, 1);
    int mode = 0;
    if (pic)
        (void)pic->get_mode(slot, &mode);
    if (c->quick_focus == 0) {
        int nm = ((mode + dir) % 5 + 5) % 5;
        if (pic)
            (void)pic->set_mode(slot, nm);
        if (pq)
            (void)pq->set_picture_mode(nm);
        pic_reapply_levels(c, slot, nm);
    } else if (c->quick_focus == 4) {
        static const char *const sound_labels[5] = {
            "TV speakers", "SPDIF (optical)", "HDMI ARC",
            "Headphone", "Line out"
        };
        const oa_settings_iface *set =
            c->api->lookup(c->api->priv, OA_SVC_SETTINGS, 1);
        int m = 1;
        if (set) {
            if (set->get_int("m_sound_output_mode", &m) != 0 || m < 0 || m > 4)
                m = 1;
            m = ((m + dir) % 5 + 5) % 5;
            if (set->set_int)
                (void)set->set_int("m_sound_output_mode", m);
            c->api->release(c->api->priv, OA_SVC_SETTINGS);
        }
        const oa_audio_source_iface *as =
            c->api->lookup(c->api->priv, OA_SVC_AUDIO_SOURCE, 3);
        if (as && as->set_sound_output)
            (void)as->set_sound_output(m);
        if (as)
            c->api->release(c->api->priv, OA_SVC_AUDIO_SOURCE);
        c->api->log(c->api->priv, OA_LOG_INFO, "quick: sound output %s",
                    sound_labels[m]);
    } else {
        static const int fields[3] = {
            OA_PIC_LEVEL_BRIGHTNESS, OA_PIC_LEVEL_CONTRAST,
            OA_PIC_LEVEL_COLOUR,
        };
        int field = fields[c->quick_focus - 1];
        int cur = 0;
        if (lvl)
            (void)lvl->get_level(slot, mode, 0, field, &cur);
        int nv = cur + dir;
        if (nv < 0)
            nv = 0;
        if (nv > 100)
            nv = 100;
        if (lvl)
            (void)lvl->set_level(slot, mode, 0, field, nv);
        if (pq) {
            switch (field) {
            case OA_PIC_LEVEL_BRIGHTNESS:
                (void)pq->set_brightness(nv);
                break;
            case OA_PIC_LEVEL_CONTRAST:
                (void)pq->set_contrast(nv);
                break;
            case OA_PIC_LEVEL_COLOUR:
                (void)pq->set_colour(nv);
                break;
            default:
                break;
            }
        }
    }
    if (pic)
        c->api->release(c->api->priv, OA_SVC_PICTURE_SETTINGS);
    if (lvl)
        c->api->release(c->api->priv, OA_SVC_PICTURE_LEVELS);
    if (pq)
        c->api->release(c->api->priv, OA_SVC_PLAT_PQ);
    paint(c);
    return 0;
}

static void paint_source_overlay(struct ctx *c, int W, int H,
                                 int ar, int ag, int ab)
{
    char line[48];
    char sigline[64];
    int have_sig = source_signal_line(c, c->source_overlay_type,
                                      sigline, sizeof sigline) == 0;
    snprintf(line, sizeof line, "Input: %s",
             source_type_name(c->source_overlay_type));
    int w = 300, h = have_sig ? 92 : 64;
    if (w > W - 80) w = W - 80;
    if (h > H - 80) h = H - 80;
    int x = 40, y = 40;
    c->d->fill(x, y, w, h, 18, 21, 28);
    c->d->fill(x, y, 6, h, ar, ag, ab);
    text_at(c, x + 24, y + (have_sig ? 14 : (h - 26) / 2),
            c->font_on ? &c->font : NULL, line, 235, 238, 242, w - 40);
    if (have_sig)
        text_at(c, x + 24, y + 52, small_font(c), sigline,
                170, 178, 190, w - 40);
}

static void volume_hide(void *ud)
{
    struct ctx *c = ud;
    if (!c) return;
    c->volume_timer = 0;
    c->volume_show = 0;
    if (c->active && !c->suspended) paint(c);
}

static void volume_show(struct ctx *c, int volume, int mute)
{
    c->volume_show = 1;
    c->volume_value = volume < 0 ? 0 : volume > 100 ? 100 : volume;
    c->overlay_mute = mute;
    if (c->volume_timer) {
        c->api->timer_del(c->api->priv, c->volume_timer);
        c->volume_timer = 0;
    }
    /* Reference showToast hides after 2600 ms (app.js:1832). */
    c->volume_timer = c->api->timer_add(c->api->priv, 2600, 0, volume_hide, c);
    paint(c);
}

/* Playback-failure toast (stream reap sets it when the helper
 * exits nonzero/without frames; mirrors the volume toast). */
static void stream_err_hide(void *ud)
{
    struct ctx *c = ud;
    if (!c) return;
    c->stream_err_timer = 0;
    c->stream_err[0] = '\0';
    if (c->active && !c->suspended) paint(c);
}

static void stream_err_show(struct ctx *c, const char *msg)
{
    snprintf(c->stream_err, sizeof c->stream_err, "%s", msg);
    if (c->stream_err_timer) {
        c->api->timer_del(c->api->priv, c->stream_err_timer);
        c->stream_err_timer = 0;
    }
    c->stream_err_timer = c->api->timer_add(c->api->priv, 4000, 0,
                                            stream_err_hide, c);
    paint(c);
}

static void paint_stream_err(struct ctx *c, int W, int H)
{
    int w = 520, h = 64;
    (void)H;
    if (!c->stream_err[0])
        return;
    if (w > W - 80) w = W - 80;
    int x = (W - w) / 2;
    int y = 24;
    c->d->fill(x, y, w, h, 60, 18, 22);
    text_at(c, x + 16, y + 20, c->font_on ? &c->font : NULL,
            c->stream_err, 245, 238, 240, w - 32);
}

static void paint_volume(struct ctx *c, int W, int H, int ar, int ag, int ab)
{
    int w = 360, h = 96;
    if (w > W - 80) w = W - 80;
    if (h > H - 80) h = H - 80;
    int x = W - w - 40;
    int y = H - h - 40;
    c->d->fill(x, y, w, h, 18, 21, 28);
    c->d->fill(x + 16, y + h - 24, w - 32, 8, 40, 45, 55);
    int fillw = (w - 32) * c->volume_value / 100;
    if (fillw > 0)
        c->d->fill(x + 16, y + h - 24, fillw, 8, ar, ag, ab);
    char line[64];
    if (c->overlay_mute)
        snprintf(line, sizeof line, "%s", TR(c, "Mute"));
    else
        snprintf(line, sizeof line, TR(c, "Volume %d%%"), c->volume_value);
    text_at(c, x + 16, y + 16, c->font_on ? &c->font : NULL, line,
            235, 238, 242, w - 32);
}

/* Volume keys are global to the shell: code 16 up, 17 down, 13 mute. The
 * audio service can refuse (disabled/CEC); consume the key either way so it
 * does not move the current screen selection. */
static int volume_key(struct ctx *c, int id)
{
    const oa_audio_iface *a = c->api->lookup(c->api->priv, OA_SVC_AUDIO, 1);
    if (!a) return 0;
    int rc = 0;
    if (id == 13) {
        int on = c->mute == 1 ? 0 : 1;
        rc = a->set_mute(on);
        if (rc == 0) {
            c->mute = on;
            volume_show(c, c->volume, on);
        }
    } else {
        int v = c->volume;
        if (v < 0 && a->get_volume) v = a->get_volume();
        if (v < 0) v = 50;
        v += id == 16 ? 2 : -2;
        if (v < 0) v = 0;
        if (v > 100) v = 100;
        rc = a->set_volume(v);
        if (rc == 0) {
            c->volume = v;
            c->mute = 0;
            volume_show(c, v, 0);
        }
    }
    c->api->release(c->api->priv, OA_SVC_AUDIO);
    if (rc != 0)
        c->api->log(c->api->priv, OA_LOG_WARN,
                    "volume/mute key %d failed (%d)", id, rc);
    return 0;
}

/* Screensaver: realtime procedural theme animation around the
 * upstream OMARCHY block wordmark (logo_glyph.h, width fraction
 * 0.65 per OmarchySaver) + clock. Any key dismisses it (fade-out
 * handled in skin_key_ex/saver_set). */
/* Lerp a theme color toward the background by visibility f (0..1). */
static void saver_lerp(const int bg[3], const int col[3], float f, int out[3])
{
    for (int i = 0; i < 3; i++)
        out[i] = bg[i] + (int)((col[i] - bg[i]) * f);
}

/** @brief Stable 0..1 hash for a wordmark cell. */
static float word_hash(int col, int row)
{
    uint32_t h = (uint32_t)(col + 1) * 2654435761u ^ (uint32_t)(row + 3) * 40503u;
    h ^= h >> 13;
    h *= 0x5bd1e995u;
    h ^= h >> 15;
    return (float)(h >> 8) / 16777216.0f;
}

#define WORD_HOLD 6.5f
#define WORD_MORPH 1.4f
#define WORD_PARTS 5

/** @brief 0..1 progress through one wordmark part, clamped past the hold. */
static float word_mode_u(float t, int mode)
{
    const float slot = WORD_HOLD + WORD_MORPH;
    float cycle = slot * (float)WORD_PARTS;
    float local = t - floorf(t / cycle) * cycle;
    float into = local - (float)mode * slot;
    if (into < 0.0f)
        return 0.0f;
    into /= WORD_HOLD;
    if (into > 1.0f)
        return 1.0f;
    return into;
}

/** @brief Empty, full rebuild, hold, full break, empty. Ends at 0 and 1 are gone. */
static float word_build(float u)
{
    float b;
    int phase = 4;
    if (u < 0.08f)
        phase = 0;
    if (u >= 0.08f && u < 0.42f)
        phase = 1;
    if (u >= 0.42f && u < 0.62f)
        phase = 2;
    if (u >= 0.62f && u < 0.92f)
        phase = 3;
    switch (phase) {
        case 0:
            b = 0.0f;
            break;
        case 1:
            b = (u - 0.08f) / 0.34f;
            break;
        case 2:
            b = 1.0f;
            break;
        case 3:
            b = 1.0f - (u - 0.62f) / 0.30f;
            break;
        default:
            b = 0.0f;
            break;
    }
    if (b < 0.0f)
        b = 0.0f;
    if (b > 1.0f)
        b = 1.0f;
    return b * b * (3.0f - 2.0f * b);
}

/** @brief Pixel offset of one wordmark cell. vis is 0 when the cell is fully gone.
 *  scl scales the cell; z is depth for painter order (+z is farther). */
static void word_delta(int mode, int col, int row, int cols, int rows, float t, float cw, float ch,
                       float spread, float *dx, float *dy, float *vis, float *scl, float *z)
{
    float build, local, ang, sc, cs, sn, rx, ry, nx, ny, side;
    int band;
    *dx = 0.0f;
    *dy = 0.0f;
    *vis = 1.0f;
    *scl = 1.0f;
    *z = 0.0f;
    switch (mode) {
        case 0: { /* whole-logo wobble: rigid roll/bob/sway of the
                   * entire wordmark (letters stay intact) */
            float rxp = ((float)col + 0.5f - (float)cols * 0.5f) * cw;
            float ryp = ((float)row + 0.5f - (float)rows * 0.5f) * ch;
            float roll = 0.055f * sinf(t * 0.9f) + 0.028f * sinf(t * 1.37f + 1.3f);
            float cs = cosf(roll), sn = sinf(roll);
            *dx = (rxp * cs - ryp * sn) - rxp +
                  cw * (float)cols * 0.018f * sinf(t * 0.53f + 0.7f);
            *dy = (rxp * sn + ryp * cs) - ryp +
                  ch * (float)rows * 0.05f * sinf(t * 0.71f);
            *scl = 1.0f + 0.025f * sinf(t * 0.83f + 2.1f);
            break;
        }
        case 1: /* slices leave the screen, the word returns whole, then leaves again */
            build = word_build(word_mode_u(t, 1));
            band = row / 2;
            side = word_hash(band, 3) < 0.5f ? -1.0f : 1.0f;
            *dx = side * (spread * 2.2f + word_hash(band, 8) * 400.0f) * (1.0f - build);
            *dy = (word_hash(band, 5) - 0.5f) * spread * (1.0f - build);
            *vis = build;
            break;
        case 2: /* every block is off, then the whole word, then off again */
            build = word_build(word_mode_u(t, 2));
            if (build <= 0.0f)
                local = 0.0f;
            else if (build >= 1.0f)
                local = 1.0f;
            else {
                local = build * 1.15f - (float)col / (float)cols * 0.15f;
                if (local < 0.0f)
                    local = 0.0f;
                if (local > 1.0f)
                    local = 1.0f;
            }
            side = word_hash(col, row) < 0.5f ? -1.0f : 1.0f;
            *dx = side * (1400.0f + word_hash(col, row + 7) * 900.0f) * (1.0f - local);
            *dy = (word_hash(row, col + 41) - 0.5f) * 1600.0f * (1.0f - local);
            *vis = local;
            break;
        case 3: /* flat rotozoom; the 3D tumble is the next part */
            (void)rows;
            (void)spread;
            sc = 0.42f + 0.95f * (0.5f + 0.5f * sinf(t * 1.15f));
            ang = t * 1.2f;
            rx = (float)col - (float)cols * 0.5f;
            ry = (float)row - (float)rows * 0.5f;
            cs = cosf(ang);
            sn = sinf(ang);
            nx = (cs * rx - sn * ry) * sc;
            ny = (sn * rx + cs * ry) * sc;
            *dx = (nx - rx) * cw;
            *dy = (ny - ry) * ch;
            *scl = sc;
            break;
        default: { /* perspective tumble: yaw and pitch, cell size follows depth */
            float rxp = ((float)col + 0.5f - (float)cols * 0.5f) * cw;
            float ryp = ((float)row + 0.5f - (float)rows * 0.5f) * ch;
            float yaw = t * 0.9f;
            float pitch = t * 0.55f;
            float cyaw = cosf(yaw), syaw = sinf(yaw), cp = cosf(pitch), sp = sinf(pitch);
            float x1 = rxp * cyaw;
            float z1 = rxp * syaw;
            float y2 = ryp * cp - z1 * sp;
            float z2 = ryp * sp + z1 * cp;
            { /* ribbon twist: rotate around the x axis by an
               * angle growing from center, oscillating slowly */
                float tw = (rxp / ((float)cols * cw)) * 0.9f * sinf(t * 0.85f);
                float y3 = y2 * cosf(tw) - z2 * sinf(tw);
                float z3 = y2 * sinf(tw) + z2 * cosf(tw);
                y2 = y3;
                z2 = z3;
            }
            float dist = cw * (float)cols * 1.35f;
            float d = dist + z2;
            float p;
            (void)rows;
            (void)spread;
            (void)ch;
            if (d < cw * 6.0f)
                d = cw * 6.0f;
            p = dist / d;
            *dx = x1 * p - rxp;
            *dy = y2 * p - ryp;
            *scl = p;
            *z = z2;
            break;
        }
    }
}

/* Four wordmark parts. 6.5 s each, then a 1.4 s blend of the cell offsets. */
static void word_schedule(float t, int *a, int *b, float *wa, float *wb)
{
    const float slot = WORD_HOLD + WORD_MORPH;
    float u = t / (slot * (float)WORD_PARTS);
    float local, m;
    int i;
    u = u - floorf(u);
    local = u * slot * (float)WORD_PARTS;
    i = (int)(local / slot);
    if (i < 0)
        i = 0;
    if (i > WORD_PARTS - 1)
        i = WORD_PARTS - 1;
    *a = i;
    *b = (i + 1) % WORD_PARTS;
    local -= (float)i * slot;
    if (local <= WORD_HOLD) {
        *wa = 1.0f;
        *wb = 0.0f;
        return;
    }
    m = (local - WORD_HOLD) / WORD_MORPH;
    if (m < 0.0f)
        m = 0.0f;
    if (m > 1.0f)
        m = 1.0f;
    m = m * m * (3.0f - 2.0f * m);
    *wa = 1.0f - m;
    *wb = m;
}

/** @brief OMARCHY wordmark as per-cell quads: wobble, glitch, assemble, rotozoom, tumble. */
static void draw_word_demo(struct ctx *c, int x, int y, int tw, int th, float tsec, float fade,
                           const int bg[3], const int accent[3], const int accent2[3])
{
    const int cols = LOGO_WORD_W;
    const int rows = LOGO_WORD_H;
    int cw, ch, row, col, mode_a, mode_b;
    float wa, wb, spread;
    if (!c || !c->d || !c->d->fill || cols < 1 || rows < 1 || tw < cols || th < rows)
        return;
    cw = tw / cols;
    ch = th / rows;
    if (cw < 1)
        cw = 1;
    if (ch < 1)
        ch = 1;
    spread = (float)tw * 0.85f;
    word_schedule(tsec, &mode_a, &mode_b, &wa, &wb);
    for (row = 0; row < rows; row++) {
        for (col = 0; col < cols; col++) {
            float dx0, dy0, dx1, dy1, v0, v1, s0, s1, z0, z1, vis, sc, shade;
            int dx, dy, sw, sh, px, py, k, a, fg[3], ink[3];
            if (LOGO_WORD_ROWS[row][col] != '1')
                continue;
            word_delta(mode_a, col, row, cols, rows, tsec, (float)cw, (float)ch, spread, &dx0, &dy0,
                       &v0, &s0, &z0);
            word_delta(mode_b, col, row, cols, rows, tsec, (float)cw, (float)ch, spread, &dx1, &dy1,
                       &v1, &s1, &z1);
            vis = v0 * wa + v1 * wb;
            if (vis < 0.04f)
                continue;
            sc = s0 * wa + s1 * wb;
            if (sc < 0.18f)
                sc = 0.18f;
            dx = (int)(dx0 * wa + dx1 * wb);
            dy = (int)(dy0 * wa + dy1 * wb);
            if (wb > 0.0f && wb < 1.0f) {
                /* Twist through the axis shift: cells arc
                 * perpendicular to their travel direction and
                 * dip edge-on (scale) at mid-morph, so the word
                 * appears to rotate between parts instead of
                 * sliding. */
                float tw = sinf(wb * 3.14159265f);
                float vx = dx1 - dx0, vy = dy1 - dy0;
                float vl = sqrtf(vx * vx + vy * vy);
                float rad;
                if (vl > 1.0f) {
                    vx /= vl;
                    vy /= vl;
                } else {
                    vx = 1.0f;
                    vy = 0.0f;
                }
                rad = (float)cw * (1.0f + word_hash(col, row) * 4.0f) * tw *
                      (word_hash(col + 9, row) < 0.5f ? -1.0f : 1.0f);
                dx += (int)(-vy * rad);
                dy += (int)(vx * rad);
                sc *= 1.0f - 0.62f * tw;
                if (sc < 0.18f)
                    sc = 0.18f;
            }
            sw = (int)((float)cw * sc + 0.5f);
            sh = (int)((float)ch * sc + 0.5f);
            if (sw < 1)
                sw = 1;
            if (sh < 1)
                sh = 1;
            px = x + col * cw + dx + (cw - sw) / 2;
            py = y + row * ch + dy + (ch - sh) / 2;
            (void)z0;
            (void)z1;
            shade = 0.5f + 0.5f * sinf(tsec * 2.6f + (float)col * 0.28f + (float)row * 0.18f);
            for (k = 0; k < 3; k++)
                ink[k] = accent[k] + (int)((float)(accent2[k] - accent[k]) * shade);
            saver_lerp(bg, ink, fade, fg);
            a = (int)(255.0f * fade * vis);
            if (a <= 0)
                continue;
            if (a > 255)
                a = 255;
            if (c->d->fill_rgba && a < 250) {
                int gx = x + col * cw + (int)((float)dx * 0.45f);
                int gy = y + row * ch + (int)((float)dy * 0.45f) + ch;
                int ga = (int)(120.0f * fade * vis);
                if (ga > 0)
                    c->d->fill_rgba(gx, gy, sw, sh, accent2[0], accent2[1], accent2[2], ga);
                c->d->fill_rgba(px, py, sw, sh, fg[0], fg[1], fg[2], a);
            } else {
                c->d->fill(px, py, sw, sh, fg[0], fg[1], fg[2]);
            }
        }
    }
}

/** @brief Paint the saver using elapsed activation time and a shared entry/exit fade. */
/* Idle auto-standby countdown pill: over the screensaver for its
 * whole run, over UI panes in the final minute only; same gate
 * as the tick check. */
static void paint_autostandby_countdown(struct ctx *c, int W, int H, int saver_ctx)
{
    long limit = autostandby_ms(c);
    uint64_t now, remain;
    char cd[72];
    int w = 560, h = 48, x, y;

    if (limit <= 0 || !c->last_input_ms || c->stream_pid > 0)
        return;
    if (c->source_external && source_lock_state(c) == 1)
        return;
    now = now_ms_of(c);
    if (now < c->last_input_ms || now - c->last_input_ms >= (uint64_t)limit)
        return;
    remain = (uint64_t)limit - (now - c->last_input_ms);
    if (!saver_ctx && remain >= 60000)
        return;
    snprintf(cd, sizeof cd, TR(c, "Turning off in %llu:%02llu - press any key to cancel"),
             (unsigned long long)(remain / 60000), (unsigned long long)((remain / 1000) % 60));
    if (w > W - 80)
        w = W - 80;
    if (w < 0)
        w = 0;
    x = (W - w) / 2;
    y = H - h - 40;
    if (y < 0)
        y = 0;
    c->d->fill(x, y, w, h, 18, 21, 28);
    c->d->fill(x, y, 6, h, theme_of(c)->accent[0], theme_of(c)->accent[1], theme_of(c)->accent[2]);
    text_at(c, x + 24, y + 14, small_font(c), cd, 235, 238, 242, w - 40);
}

/* Sleep-timer final-minute warning pill (stock WarningDialog at
 * 60 s remaining; any key cancels, handled in skin_key). */
static void paint_sleep_countdown(struct ctx *c, int W, int H)
{
    char cd[72];
    int w = 560, h = 48, x, y;

    if (c->sleep_sec <= 0 || c->sleep_sec > 60)
        return;
    snprintf(cd, sizeof cd, TR(c, "Sleep timer off in 0:%02d - press any key to cancel"),
             c->sleep_sec);
    if (w > W - 80)
        w = W - 80;
    if (w < 0)
        w = 0;
    x = (W - w) / 2;
    y = H - h - 40;
    if (y < 0)
        y = 0;
    c->d->fill(x, y, w, h, 18, 21, 28);
    c->d->fill(x, y, 6, h, theme_of(c)->accent[0], theme_of(c)->accent[1], theme_of(c)->accent[2]);
    text_at(c, x + 24, y + 14, small_font(c), cd, 235, 238, 242, w - 40);
}

static void paint_saver(struct ctx *c, int W, int H, const struct om_theme *t)
{
    char clock[64] = "--:--";
    time_t now = time(NULL);
    struct tm tm;
    if (now != (time_t)-1 && localtime_r(&now, &tm) &&
        strftime(clock, sizeof clock, c->time24 ? "%H:%M" : "%I:%M %p", &tm) == 0)
        snprintf(clock, sizeof clock, "%s", "--:--");
    /* Procedural theme animation (realtime canvas shapes; no decode
     * pipeline). Fade: 700 ms in, 550 ms out (saver_fading). */
    float f = 1.0f;
    uint64_t nowms = now_ms_of(c);
    if (c->saver_fading) {
        uint64_t start = c->saver_fade_deadline_ms - 550;
        if (nowms <= start)
            f = 1.0f;
        else if (nowms >= c->saver_fade_deadline_ms)
            f = 0.0f;
        else
            f = (float)(c->saver_fade_deadline_ms - nowms) / 550.0f;
    } else if (c->saver_start_ms && nowms >= c->saver_start_ms) {
        uint64_t e = nowms - c->saver_start_ms;
        f = e >= 700 ? 1.0f : (float)e / 700.0f;
    }
    float tsec = nowms >= c->saver_start_ms ? (float)(nowms - c->saver_start_ms) / 1000.0f : 0.0f;
    c->d->clear_rgba(t->bg[0], t->bg[1], t->bg[2], 255);
    {
        const oa_saver_iface *sv = c->api->lookup(c->api->priv, OA_SVC_SAVER, 1);
        if (sv && sv->paint) {
            const int cols[3][3] = {{t->accent[0], t->accent[1], t->accent[2]},
                                    {t->accent2[0], t->accent2[1], t->accent2[2]},
                                    {t->bright[0], t->bright[1], t->bright[2]}};
            sv->paint(c->d, t->bg, cols, c->theme, W, H, tsec, f);
        }
        /* Release every successful lookup, including an incomplete provider. */
        if (sv)
            c->api->release(c->api->priv, OA_SVC_SAVER);
    }
    int w = W * 65 / 100;
    int cell = w / LOGO_WORD_W;
    if (cell < 1) cell = 1;
    int tw = cell * LOGO_WORD_W;
    int th = cell * LOGO_WORD_H;
    int x = (W - tw) / 2;
    int y = (H - th) / 2 - 40;
    draw_word_demo(c, x, y, tw, th, tsec, f, t->bg, t->accent, t->accent2);
    int bc[3];
    saver_lerp(t->bg, t->bright, f, bc);
    text_center(c, W / 2, y + th + 24, head_font(c), clock, bc[0], bc[1], bc[2], W - 80);
}

/* ---- Theme/wallpaper crossfade (upstream transition 250ms) ---- */

#define FADE_MS 250

static void fade_finish(struct ctx *c)
{
    if (c->fade_timer) {
        c->api->timer_del(c->api->priv, c->fade_timer);
        c->fade_timer = 0;
    }
    c->fade_active = 0;
    c->fade_p = 255;
}

static void fade_tick(void *ud)
{
    struct ctx *c = ud;
    if (!c || !c->active || c->suspended || c->boot_active || !c->fade_active)
        return;
    uint64_t now = now_ms_of(c);
    int p = (int)((now - c->fade_start_ms) * 255u / FADE_MS);
    if (p >= 255) {
        fade_finish(c);
        paint(c);
        return;
    }
    c->fade_p = p;
    paint(c);
}

#define SCREEN_FADE_MS 700u
static void anim_tick(void *ud)
{
    struct ctx *c = ud;
    int any = 0;
    if (!c || !c->active || c->suspended || c->boot_active)
        return;
    if (c->screen_fade_active)
        any = 1;
    for (int i = 0; i < GLIDE_COUNT; i++)
        if (c->glides[i].active)
            any = 1;
    if (any) {
        paint(c);
    } else if (c->anim_timer) {
        c->api->timer_del(c->api->priv, c->anim_timer);
        c->anim_timer = 0;
    }
}

static void fade_start(struct ctx *c)
{
    c->fade_active = 1;
    c->fade_p = 0;
    c->fade_start_ms = now_ms_of(c);
    if (c->fade_timer)
        c->api->timer_del(c->api->priv, c->fade_timer);
    c->fade_timer = c->api->timer_add(c->api->priv, 0, 33, fade_tick, c);
    if (!c->fade_timer)
        fade_finish(c); /* no timer: hard-swap, never strand a fade */
}

/* Record the current theme/wallpaper; start a fade when either changes. */
static void fade_detect(struct ctx *c)
{
    char cur[32];
    resolved_wp_name(c, cur, sizeof cur);
    if (!c->theme_seen) {
        c->theme_seen = 1;
        c->last_theme = c->theme;
        snprintf(c->wp_last, sizeof c->wp_last, "%s", cur);
        c->wp_last_valid = 1;
        return;
    }
    if (!c->fade_active &&
        (c->theme != c->last_theme ||
         (c->wp_last_valid && strcmp(cur, c->wp_last) != 0))) {
        c->fade_prev_theme = c->last_theme;
        snprintf(c->fade_prev_wp, sizeof c->fade_prev_wp, "%s",
                 c->wp_last_valid ? c->wp_last : "");
        fade_start(c);
        /* No intro replay on theme/wallpaper switch: stop/start
         * churn of the MFC helper (SIGKILLed predecessor still
         * releasing its frontend while the next helper opens it)
         * wedged the kernel decoder and reset the set,
         * intermittently, on theme change (owner reports
         * 2026-12-18, reproduced with capture logs). Boot-time
         * playback (first session, boot_finish) is stable;
         * switches crossfade only. */
        intro_stop(c);
    }
    c->last_theme = c->theme;
    snprintf(c->wp_last, sizeof c->wp_last, "%s", cur);
    c->wp_last_valid = 1;
}

static void lerp3(int dst[3], const int a[3], const int b[3], int p255)
{
    for (int i = 0; i < 3; i++)
        dst[i] = a[i] + (b[i] - a[i]) * p255 / 255;
}

static void lerp_theme(struct om_theme *dst, const struct om_theme *from,
                       const struct om_theme *to, int p255)
{
    dst->name = to->name;
    lerp3(dst->bg, from->bg, to->bg, p255);
    lerp3(dst->panel, from->panel, to->panel, p255);
    lerp3(dst->panel2, from->panel2, to->panel2, p255);
    lerp3(dst->fg, from->fg, to->fg, p255);
    lerp3(dst->bright, from->bright, to->bright, p255);
    lerp3(dst->dim, from->dim, to->dim, p255);
    lerp3(dst->accent, from->accent, to->accent, p255);
    lerp3(dst->accent2, from->accent2, to->accent2, p255);
    lerp3(dst->green, from->green, to->green, p255);
    lerp3(dst->red, from->red, to->red, p255);
    lerp3(dst->yellow, from->yellow, to->yellow, p255);
}

/* Paint targets: OA_UI_TARGET_PANEL (real OSD plane) and
 * OA_UI_TARGET_VIRTUAL (off-screen memory framebuffer) from
 * ui_engine.h, plus NONE = record only (canvas stays pending for
 * a later target, e.g. the boot-fade underlay). */
#define OA_PAINT_NONE (-1)
/* Present the just-painted canvas to a target. PANEL applies the
 * screen-fade ramp (except during intro playback, which manages
 * its own transform); VIRTUAL captures without presenting. */
static int frame_present(struct ctx *c, int target, uint8_t *rgba, size_t size)
{
    const oa_ui_engine_iface *d = c ? c->d : NULL;
    if (!d)
        return -1;
    switch (target) {
        case OA_PAINT_NONE:
            return 0; /* record only */
        case OA_UI_TARGET_VIRTUAL:
            if (!d->present_to) {
                errno = ENOTSUP;
                return -1;
            }
            return d->present_to(OA_UI_TARGET_VIRTUAL, rgba, size);
        case OA_UI_TARGET_PANEL:
            break;
        default:
            errno = EINVAL;
            return -1;
    }
    if (c->screen_fade_active && d->set_scene_transform &&
        !(c->intro && oa_wp_intro_playing(c->intro))) {
        int rc;
        d->set_scene_transform(OA_FS_UNIFORM_ONLY, c->frame_alpha);
        rc = d->present();
        d->set_scene_transform(OA_FS_NONE, 1.0f);
        return rc;
    }
    return d->present();
}

/* ---- Cinemarchy (fullscreen media centre, drawer app) ----
 * Sources pane (Live TV / IPTV / Streaming / Player & tools) with an
 * item list; mirrors the reference Cinemarchy layout at native scale.
 * Live TV reuses apply_source_type, IPTV reuses the Lua widget pane
 * (play: actions -> stream_play), Streaming reuses drawer app
 * activation. Three panes (sources · library · details, live
 * details for the selection) + resume positions (pos-only
 * store, seek by drop in oa-player) per the reference. */

/* IPTV channel store (written by the Lua widget fetch):
 * name<TAB>group<TAB>url per line. Favourites: cine-favs.txt
 * (1-based channel indices). Queue: cine-queue.txt (URLs).
 * Last played: cine-last.txt (one URL). All under /buffer. */
#define CINE_CHAN_MAX 128
#define CINE_CHAN_FILE "/buffer/openaurora/lua-data/iptv-channels.txt"
#define CINE_FAV_FILE "/buffer/openaurora/lua-data/cine-favs.txt"
#define CINE_QUEUE_FILE "/buffer/openaurora/cine-queue.txt"
#define CINE_LAST_FILE "/buffer/openaurora/cine-last.txt"
#define CINE_QUEUE_MAX 32
struct cine_chan {
    char name[64];
    char group[32];
    char url[256];
};

static int cine_load_channels(struct cine_chan *out, int max)
{
    FILE *f = fopen(CINE_CHAN_FILE, "r");
    if (!f)
        return 0;
    char line[512];
    int n = 0;
    while (fgets(line, sizeof line, f) && n < max) {
        size_t len = strlen(line);
        while (len && (line[len - 1] == '\n' || line[len - 1] == '\r'))
            line[--len] = '\0';
        char *t1 = strchr(line, '\t');
        if (!t1)
            continue;
        *t1++ = '\0';
        char *t2 = strchr(t1, '\t');
        const char *url = "";
        if (t2) {
            *t2++ = '\0';
            url = t2;
        }
        snprintf(out[n].name, sizeof out[n].name, "%s", line);
        snprintf(out[n].group, sizeof out[n].group, "%s", t1);
        snprintf(out[n].url, sizeof out[n].url, "%s", url);
        n++;
    }
    fclose(f);
    return n;
}

static int cine_load_favs(int *idxs, int max)
{
    FILE *f = fopen(CINE_FAV_FILE, "r");
    if (!f)
        return 0;
    char line[32];
    int n = 0;
    while (fgets(line, sizeof line, f) && n < max) {
        int v = atoi(line);
        if (v > 0)
            idxs[n++] = v;
    }
    fclose(f);
    return n;
}

static int cine_is_fav(const int *favs, int nfavs, int ch1)
{
    for (int i = 0; i < nfavs; i++)
        if (favs[i] == ch1)
            return 1;
    return 0;
}

static void cine_toggle_fav(struct ctx *c, int ch1)
{
    int favs[CINE_CHAN_MAX];
    int n = cine_load_favs(favs, CINE_CHAN_MAX), at = -1;
    for (int i = 0; i < n; i++)
        if (favs[i] == ch1)
            at = i;
    if (at >= 0) {
        favs[at] = favs[--n];
    } else if (n < CINE_CHAN_MAX) {
        favs[n++] = ch1;
    }
    FILE *f = fopen(CINE_FAV_FILE, "w");
    if (f) {
        for (int i = 0; i < n; i++)
            fprintf(f, "%d\n", favs[i]);
        fclose(f);
    }
    c->api->log(c->api->priv, OA_LOG_INFO,
                "cinemarchy: favourite ch%d %s", ch1,
                at >= 0 ? "removed" : "added");
}

static int cine_chan_matches(struct ctx *c, const struct cine_chan *ch,
                             int ch1, const int *favs, int nfavs)
{
    if (!c->cine_grp[0])
        return 1;
    if (!strcmp(c->cine_grp, "FAV"))
        return cine_is_fav(favs, nfavs, ch1);
    return !strcmp(ch->group, c->cine_grp);
}

static int cine_filtered_count(struct ctx *c)
{
    struct cine_chan chans[CINE_CHAN_MAX];
    int favs[CINE_CHAN_MAX];
    int nch = cine_load_channels(chans, CINE_CHAN_MAX);
    int nf = cine_load_favs(favs, CINE_CHAN_MAX), n = 0;
    for (int i = 0; i < nch; i++)
        if (cine_chan_matches(c, &chans[i], i + 1, favs, nf))
            n++;
    return n;
}

/* Filtered ordinal -> channel (0-based file index), or -1. */
static int cine_filtered_chan(struct ctx *c, int ordinal)
{
    struct cine_chan chans[CINE_CHAN_MAX];
    int favs[CINE_CHAN_MAX];
    int nch = cine_load_channels(chans, CINE_CHAN_MAX);
    int nf = cine_load_favs(favs, CINE_CHAN_MAX);
    for (int i = 0; i < nch; i++) {
        if (!cine_chan_matches(c, &chans[i], i + 1, favs, nf))
            continue;
        if (ordinal == 0)
            return i;
        ordinal--;
    }
    return -1;
}

static void cine_cycle_group(struct ctx *c)
{
    struct cine_chan chans[CINE_CHAN_MAX];
    char groups[34][32];
    int gn = 0, nch = cine_load_channels(chans, CINE_CHAN_MAX);
    snprintf(groups[gn++], sizeof groups[0], "%s", ""); /* ALL */
    for (int i = 0; i < nch; i++) {
        if (!chans[i].group[0])
            continue;
        int dup = 0;
        for (int g = 0; g < gn; g++)
            if (!strcmp(groups[g], chans[i].group))
                dup = 1;
        if (!dup && gn < 33)
            snprintf(groups[gn++], sizeof groups[0], "%s", chans[i].group);
    }
    snprintf(groups[gn++], sizeof groups[0], "%s", "FAV");
    int cur = 0;
    for (int g = 0; g < gn; g++)
        if (!strcmp(groups[g], c->cine_grp))
            cur = g;
    cur = (cur + 1) % gn;
    snprintf(c->cine_grp, sizeof c->cine_grp, "%s", groups[cur]);
    c->cine_sel = 0;
    c->cine_off = 0;
}

static int cine_load_queue(char urls[][256], int max)
{
    FILE *f = fopen(CINE_QUEUE_FILE, "r");
    if (!f)
        return 0;
    char line[300];
    int n = 0;
    while (fgets(line, sizeof line, f) && n < max) {
        size_t len = strlen(line);
        while (len && (line[len - 1] == '\n' || line[len - 1] == '\r' ||
                       line[len - 1] == ' '))
            line[--len] = '\0';
        if (line[0])
            snprintf(urls[n++], 256, "%s", line);
    }
    fclose(f);
    return n;
}

static void cine_queue_add(struct ctx *c, const char *url)
{
    char urls[CINE_QUEUE_MAX][256];
    int n = cine_load_queue(urls, CINE_QUEUE_MAX);
    for (int i = 0; i < n; i++)
        if (!strcmp(urls[i], url)) {
            c->api->log(c->api->priv, OA_LOG_INFO,
                        "cinemarchy: already queued");
            return;
        }
    if (n >= CINE_QUEUE_MAX)
        return;
    FILE *f = fopen(CINE_QUEUE_FILE, "a");
    if (f) {
        fprintf(f, "%s\n", url);
        fclose(f);
    }
    c->api->log(c->api->priv, OA_LOG_INFO, "cinemarchy: queued %s", url);
}

static void cine_queue_remove(struct ctx *c, int idx0)
{
    char urls[CINE_QUEUE_MAX][256];
    int n = cine_load_queue(urls, CINE_QUEUE_MAX);
    if (idx0 < 0 || idx0 >= n)
        return;
    FILE *f = fopen(CINE_QUEUE_FILE, "w");
    if (f) {
        for (int i = 0; i < n; i++)
            if (i != idx0)
                fprintf(f, "%s\n", urls[i]);
        fclose(f);
    }
    c->api->log(c->api->priv, OA_LOG_INFO, "cinemarchy: queue removed %d",
                idx0);
    if (c->cine_sel >= n - 1 && c->cine_sel > 0)
        c->cine_sel--;
}

static void cine_write_last(struct ctx *c, const char *url)
{
    (void)c;
    FILE *f = fopen(CINE_LAST_FILE, "w");
    if (f) {
        fprintf(f, "%s\n", url);
        fclose(f);
    }
}

static int cine_read_last(char *buf, size_t cap)
{
    buf[0] = '\0';
    FILE *f = fopen(CINE_LAST_FILE, "r");
    if (!f)
        return 0;
    if (!fgets(buf, (int)cap, f))
        buf[0] = '\0';
    fclose(f);
    size_t len = strlen(buf);
    while (len && (buf[len - 1] == '\n' || buf[len - 1] == '\r'))
        buf[--len] = '\0';
    return buf[0] != '\0';
}

/* Resume positions (reference Resume store): pos-only entries
 * (TS streams carry no duration; playback EOS deletes the
 * entry, <20 s deletes, max 200 by age). File lines:
 * pos_ms<TAB>at_epoch<TAB>url. The player reports position
 * via /tmp/oa-player-pos.txt (ms, periodic + at teardown);
 * the UI saves on stop (BACK) and deletes on natural EOS.
 * Seek: OA_PLAYER_START_MS env at spawn (player drops AUs
 * before the offset until the first IDR). Live sources are
 * excluded (no meaningful resume). */
#define CINE_RESUME_FILE "/buffer/openaurora/cine-resume.txt"
#define CINE_RESUME_MAX 200
struct cine_resume {
    char url[256];
    long pos_ms;
    long at;
};

static int cine_resume_load(struct cine_resume *out, int max)
{
    FILE *f = fopen(CINE_RESUME_FILE, "r");
    if (!f)
        return 0;
    char line[512];
    int n = 0;
    while (fgets(line, sizeof line, f) && n < max) {
        size_t len = strlen(line);
        while (len && (line[len - 1] == '\n' || line[len - 1] == '\r'))
            line[--len] = '\0';
        char *t1 = strchr(line, '\t');
        if (!t1)
            continue;
        *t1++ = '\0';
        char *t2 = strchr(t1, '\t');
        if (!t2)
            continue;
        *t2++ = '\0';
        out[n].pos_ms = strtol(line, NULL, 10);
        out[n].at = strtol(t1, NULL, 10);
        snprintf(out[n].url, sizeof out[n].url, "%s", t2);
        if (out[n].url[0])
            n++;
    }
    fclose(f);
    return n;
}

static long cine_resume_find(const struct cine_resume *rs, int n,
                             const char *url)
{
    for (int i = 0; i < n; i++)
        if (!strcmp(rs[i].url, url))
            return rs[i].pos_ms;
    return 0;
}

static long cine_resume_get(const char *url)
{
    struct cine_resume rs[CINE_RESUME_MAX];
    int n = cine_resume_load(rs, CINE_RESUME_MAX);
    return cine_resume_find(rs, n, url);
}

static void cine_resume_put(const char *url, long pos_ms)
{
    struct cine_resume rs[CINE_RESUME_MAX];
    int n = cine_resume_load(rs, CINE_RESUME_MAX);
    int at = -1;
    for (int i = 0; i < n; i++)
        if (!strcmp(rs[i].url, url))
            at = i;
    if (pos_ms < 20000) {
        if (at < 0)
            return;
        rs[at] = rs[--n];
    } else if (at >= 0) {
        rs[at].pos_ms = pos_ms;
        rs[at].at = (long)time(NULL);
    } else if (n < CINE_RESUME_MAX) {
        snprintf(rs[n].url, sizeof rs[n].url, "%s", url);
        rs[n].pos_ms = pos_ms;
        rs[n].at = (long)time(NULL);
        n++;
    } else {
        return; /* store full: drop the new entry */
    }
    while (n > CINE_RESUME_MAX) {
        int old = 0;
        for (int i = 1; i < n; i++)
            if (rs[i].at < rs[old].at)
                old = i;
        rs[old] = rs[--n];
    }
    FILE *f = fopen(CINE_RESUME_FILE, "w");
    if (!f)
        return;
    for (int i = 0; i < n; i++)
        fprintf(f, "%ld\t%ld\t%s\n", rs[i].pos_ms, rs[i].at, rs[i].url);
    fclose(f);
}

static long cine_player_pos_ms(void)
{
    FILE *f = fopen("/tmp/oa-player-pos.txt", "r");
    if (!f)
        return -1; /* no position reported (never presented) */
    long v = 0;
    if (fscanf(f, "%ld", &v) != 1)
        v = 0;
    fclose(f);
    return v < 0 ? 0 : v;
}

/* Save/delete resume for the just-stopped stream. Called from
 * stream_stop (BACK: save last reported position) and the
 * reap path (natural EOS: delete; failure: save). */
static void cine_stream_finish(struct ctx *c, int natural_eos)
{
    if (!c->stream_url[0])
        return;
    if (!c->stream_live) {
        if (natural_eos) {
            cine_resume_put(c->stream_url, 0);
        } else {
            long p = cine_player_pos_ms();
            if (p >= 0) /* -1: player never presented; keep old entry */
                cine_resume_put(c->stream_url, p);
        }
    }
    c->stream_url[0] = '\0';
}

/* PC companion store (widgets/pc.lua fetches listings from
 * the PC companion into lua-data/pc-list.txt: header
 * "#<TAB>path", then D/F TSV lines). */
#define CINE_PC_FILE "/buffer/openaurora/lua-data/pc-list.txt"
#define CINE_PC_MAX 128
struct cine_pc {
    char name[80];
    char path[200];
    int is_dir;
    int kind; /* 0 file 1 video 2 audio 3 image */
};

static int cine_load_pc(struct cine_pc *out, int max, char *curpath,
                        size_t cap)
{
    FILE *f = fopen(CINE_PC_FILE, "r");
    char line[512];
    int n = 0;

    if (!f)
        return -1;
    if (cap)
        curpath[0] = '\0';
    while (fgets(line, sizeof line, f) && n < max) {
        size_t len = strlen(line);
        char *t1, *t2;
        while (len && (line[len - 1] == '\n' || line[len - 1] == '\r'))
            line[--len] = '\0';
        if (line[0] == '#') {
            t1 = strchr(line, '\t');
            if (t1 && cap)
                snprintf(curpath, cap, "%s", t1 + 1);
            continue;
        }
        t1 = strchr(line, '\t');
        if (!t1)
            continue;
        *t1++ = '\0';
        t2 = strchr(t1, '\t');
        if (!t2)
            continue;
        *t2++ = '\0';
        out[n].is_dir = line[0] == 'D';
        out[n].kind = 0;
        if (!out[n].is_dir) {
            char *t3 = strchr(t2, '\t');
            const char *kind = "";
            if (t3) {
                *t3 = '\0';
                kind = t3 + 1;
            }
            out[n].kind = !strcmp(kind, "video") ? 1
                          : !strcmp(kind, "audio") ? 2
                          : !strcmp(kind, "image") ? 3
                                                   : 0;
        }
        snprintf(out[n].name, sizeof out[n].name, "%s", t1);
        snprintf(out[n].path, sizeof out[n].path, "%s", t2);
        n++;
    }
    fclose(f);
    return n;
}

static void cine_pc_base(char *buf, size_t cap)
{
    snprintf(buf, cap, "%s", "http://192.168.178.108:8781");
    FILE *f = fopen("/buffer/openaurora/pc.url", "r");
    if (!f)
        return;
    char line[512];
    while (fgets(line, sizeof line, f)) {
        char *p = line;
        while (*p == ' ' || *p == '\t')
            p++;
        if (*p == '#' || *p == '\n' || *p == '\r' || *p == '\0')
            continue;
        size_t n = strlen(p);
        while (n && (p[n - 1] == '\n' || p[n - 1] == '\r' ||
                      p[n - 1] == ' ' || p[n - 1] == '\t'))
            p[--n] = '\0';
        while (n > 1 && p[n - 1] == '/')
            p[--n] = '\0';
        if (n)
            snprintf(buf, cap, "%s", p);
        break;
    }
    fclose(f);
}

/* Drive the pc widget to a new directory via the REPL eval
 * file (same mechanism as kb_apply / dhh refresh). Path
 * charset restricted: it lands inside a Lua string literal. */
static void cine_pc_set_path(struct ctx *c, const char *path)
{
    const char *p;
    FILE *e;

    for (p = path; *p; p++) {
        unsigned char ch = (unsigned char)*p;
        int ok = (ch >= 'A' && ch <= 'Z') || (ch >= 'a' && ch <= 'z') ||
                 (ch >= '0' && ch <= '9') || ch == '.' || ch == '_' ||
                 ch == '-' || ch == '/' || ch == ' ';
        if (!ok) {
            c->api->log(c->api->priv, OA_LOG_WARN,
                        "cinemarchy: pc path rejected (%s)", path);
            return;
        }
    }
    e = fopen("/tmp/oa-lua-eval", "w");
    if (e) {
        fprintf(e, "oa.state.pc_path=\"%s\";oa.state.pc_at=0", path);
        fclose(e);
    } else {
        c->api->log(c->api->priv, OA_LOG_WARN,
                    "cinemarchy: pc eval write failed");
    }
}

static void cine_url_escape(const char *in, char *out, size_t cap)
{
    size_t o = 0;
    const unsigned char *p;

    for (p = (const unsigned char *)in; *p && o + 3 < cap; p++) {
        unsigned char ch = *p;
        if ((ch >= 'A' && ch <= 'Z') || (ch >= 'a' && ch <= 'z') ||
            (ch >= '0' && ch <= '9') || ch == '-' || ch == '.' ||
            ch == '_' || ch == '~' || ch == '/')
            out[o++] = (char)ch;
        else
            o += (size_t)snprintf(out + o, cap - o, "%%%02X", ch);
    }
    out[o] = '\0';
}

/* Open-movie demos (reference DEMO list, CC BY Blender films)
 * + the bundled offline test clip (ui/oa-test.ts, 24 s). */
static const char *CINE_DEMO_NAMES[3] = {
    "Big Buck Bunny", "Tears of Steel", "Elephants Dream"
};
static const char *CINE_DEMO_URLS[3] = {
    "https://archive.org/download/BigBuckBunny_124/Content/big_buck_bunny_720p_surround.mp4",
    "https://download.blender.org/demo/movies/ToS/tears_of_steel_720p.mov",
    "https://download.blender.org/ED/elephantsdream-720-h264-st-aac.mov"
};
#define CINE_TEST_CLIP "/buffer/openaurora/ui/oa-test.ts"

static void cine_fmt_time(long ms, char *buf, size_t cap)
{
    long s = ms / 1000;
    long h, m, x;
    if (s < 0)
        s = 0;
    h = s / 3600;
    m = (s / 60) % 60;
    x = s % 60;
    if (h)
        snprintf(buf, cap, "%.10ld:%02ld:%02ld", h, m, x);
    else
        snprintf(buf, cap, "%.2ld:%02ld", m, x);
}

static void cine_url_host(const char *url, char *buf, size_t cap)
{
    const char *p = strstr(url, "://");
    const char *e;
    size_t n;
    buf[0] = '\0';
    if (!p)
        return;
    p += 3;
    e = p;
    while (*e && *e != '/' && *e != '?' && *e != '#')
        e++;
    n = (size_t)(e - p);
    if (n >= cap)
        n = cap - 1;
    memcpy(buf, p, n);
    buf[n] = '\0';
}

/* @dhh37 videos (written by widgets/dhh.lua from the host yt-dlp
 * resolver): id<TAB>title per line in lua-data/dhh-channels.txt. */
#define CINE_DHH_FILE "/buffer/openaurora/lua-data/dhh-channels.txt"
#define CINE_DHH_MAX 64
struct cine_dhh {
    char id[24];
    char title[80];
};

static int cine_load_dhh(struct cine_dhh *out, int max)
{
    FILE *f = fopen(CINE_DHH_FILE, "r");
    if (!f)
        return 0;
    char line[256];
    int n = 0;
    while (fgets(line, sizeof line, f) && n < max) {
        size_t len = strlen(line);
        while (len && (line[len - 1] == '\n' || line[len - 1] == '\r'))
            line[--len] = '\0';
        char *t1 = strchr(line, '\t');
        if (!t1)
            continue;
        *t1 = '\0';
        snprintf(out[n].id, sizeof out[n].id, "%s", line);
        snprintf(out[n].title, sizeof out[n].title, "%s", t1 + 1);
        n++;
    }
    fclose(f);
    return n;
}

static void cine_dhh_base(char *buf, size_t cap)
{
    snprintf(buf, cap, "%s", "http://192.168.178.108:8780");
    FILE *f = fopen("/buffer/openaurora/dhh.url", "r");
    if (!f)
        return;
    char line[512];
    while (fgets(line, sizeof line, f)) {
        char *p = line;
        while (*p == ' ' || *p == '\t')
            p++;
        if (*p == '#' || *p == '\n' || *p == '\r' || *p == '\0')
            continue;
        size_t n = strlen(p);
        while (n && (p[n - 1] == '\n' || p[n - 1] == '\r' ||
                     p[n - 1] == ' ' || p[n - 1] == '\t'))
            p[--n] = '\0';
        while (n > 1 && p[n - 1] == '/')
            p[--n] = '\0';
        if (n)
            snprintf(buf, cap, "%s", p);
        break;
    }
    fclose(f);
}

static void cine_dhh_refresh(struct ctx *c)
{
    /* Clearing dh_at in the live Lua state forces a refetch on the
     * next paint (same REPL file mechanism as the OSK apply). */
    FILE *e = fopen("/tmp/oa-lua-eval", "w");
    if (e) {
        fprintf(e, "oa.state.dh_at=0");
        fclose(e);
    }
    c->api->log(c->api->priv, OA_LOG_INFO, "cinemarchy: dhh refresh");
}

static int cine_stream_idx(struct ctx *c, int item)
{
    for (int vis = 0;; vis++) {
        int idx = visible_app_at(c, vis);
        if (idx < 0)
            return -1;
        if (!strcmp(c->apps[idx], "Cinemarchy"))
            continue;
        if (item == 0)
            return idx;
        item--;
    }
}

static int cine_count(struct ctx *c)
{
    switch (c->cine_src) {
    case CINE_SRC_DHH: {
        struct cine_dhh vids[CINE_DHH_MAX];
        return 1 + cine_load_dhh(vids, CINE_DHH_MAX);
    }
    case CINE_SRC_LIVE:
        return SOURCE_ROWS;
    case CINE_SRC_IPTV:
        /* Item 0: "+ Add playlist URL…" (OSK). Item 1: group cycle. */
        return 2 + cine_filtered_count(c);
    case CINE_SRC_QUEUE: {
        char urls[CINE_QUEUE_MAX][256];
        return cine_load_queue(urls, CINE_QUEUE_MAX);
    }
    case CINE_SRC_STREAM: {
        int n = 0;
        for (int vis = 0;; vis++) {
            int idx = visible_app_at(c, vis);
            if (idx < 0)
                break;
            if (strcmp(c->apps[idx], "Cinemarchy"))
                n++;
        }
        return n;
    }
    case CINE_SRC_PC: {
        struct cine_pc ents[CINE_PC_MAX];
        char pth[200];
        int n = cine_load_pc(ents, CINE_PC_MAX, pth, sizeof pth);
        if (n < 0)
            return 1; /* companion-unavailable row */
        return (pth[0] ? 1 : 0) + n;
    }
    case CINE_SRC_DEMO:
        return 4; /* test clip + 3 open movies */
    default:
        return 3; /* Player & tools: saver preview, random channel, add link */
    }
}

/* Selected-item details for the Cinemarchy details pane. */
struct cine_sel_info {
    char label[288], sub[64], url[320], badge[16], info[96];
    int live, kind; /* kind: 1 play 2 chan 3 queue 4 youtube 5 open */
};

static void cine_capture_selected(struct ctx *c, int idx,
                                  const struct cine_chan *chans, int nch,
                                  const int *favs, int nfav,
                                  const struct cine_dhh *vids, int nvid,
                                  const char *dhhbase, const char *qurl,
                                  const struct cine_pc *pents, int nent,
                                  const char *pcpath, const char *pcbase,
                                  struct cine_sel_info *si)
{
    memset(si, 0, sizeof *si);
    switch (c->cine_src) {
    case CINE_SRC_DHH:
        snprintf(si->sub, sizeof si->sub, "@dhh37");
        if (idx == 0) {
            snprintf(si->badge, sizeof si->badge, "[R]");
        } else if (idx - 1 < nvid) {
            snprintf(si->badge, sizeof si->badge, "[▶]");
            snprintf(si->url, sizeof si->url, "%s/play?id=%s", dhhbase,
                     vids[idx - 1].id);
            snprintf(si->info, sizeof si->info, "youtube.com/watch?v=%s",
                     vids[idx - 1].id);
            si->kind = 4;
        }
        break;
    case CINE_SRC_LIVE:
        snprintf(si->badge, sizeof si->badge, "[TV]");
        si->kind = 5;
        break;
    case CINE_SRC_IPTV:
        if (idx == 0) {
            snprintf(si->badge, sizeof si->badge, "[+M3U]");
            snprintf(si->sub, sizeof si->sub, "IPTV");
        } else if (idx == 1) {
            snprintf(si->badge, sizeof si->badge, "[GRP]");
            snprintf(si->sub, sizeof si->sub, "IPTV");
        } else {
            int ci = cine_filtered_chan(c, idx - 2);
            snprintf(si->badge, sizeof si->badge, "%s",
                     (ci >= 0 && ci < nch && cine_is_fav(favs, nfav, ci + 1))
                         ? "[★]"
                         : "[LIVE]");
            if (ci >= 0 && ci < nch) {
                snprintf(si->url, sizeof si->url, "%s", chans[ci].url);
                snprintf(si->sub, sizeof si->sub, "%s",
                         chans[ci].group[0] ? chans[ci].group
                                             : TR(c, "Live"));
                si->live = 1;
                si->kind = 2;
            }
        }
        break;
    case CINE_SRC_QUEUE:
        snprintf(si->badge, sizeof si->badge, "[▶]");
        snprintf(si->url, sizeof si->url, "%s", qurl ? qurl : "");
        snprintf(si->sub, sizeof si->sub, "%s",
                 CINE_SRC_NAMES[CINE_SRC_QUEUE]);
        si->kind = 3;
        break;
    case CINE_SRC_STREAM:
        snprintf(si->badge, sizeof si->badge, "[APP]");
        si->kind = 5;
        break;
    case CINE_SRC_PC: {
        int off = (nent >= 0 && pcpath[0]) ? 1 : 0;
        if (nent < 0) {
            snprintf(si->badge, sizeof si->badge, "[PC]");
            snprintf(si->sub, sizeof si->sub, "omarchy-pc://");
        } else if (idx < off) {
            snprintf(si->badge, sizeof si->badge, "[..]");
            snprintf(si->sub, sizeof si->sub, "omarchy-pc://%s", pcpath);
        } else if (idx - off < nent) {
            const struct cine_pc *e = &pents[idx - off];
            snprintf(si->sub, sizeof si->sub, "omarchy-pc://%s", pcpath);
            if (e->is_dir) {
                snprintf(si->badge, sizeof si->badge, "[DIR]");
            } else if (e->kind == 1) {
                char eu[256];
                cine_url_escape(e->path, eu, sizeof eu);
                snprintf(si->badge, sizeof si->badge, "[▶]");
                snprintf(si->url, sizeof si->url, "%.120s/play/%.180s",
                         pcbase, eu);
                si->kind = 1;
            } else if (e->kind == 2) {
                snprintf(si->badge, sizeof si->badge, "[AUD]");
            } else if (e->kind == 3) {
                snprintf(si->badge, sizeof si->badge, "[IMG]");
            } else {
                snprintf(si->badge, sizeof si->badge, "[FILE]");
            }
        }
        break;
    }
    case CINE_SRC_DEMO:
        snprintf(si->sub, sizeof si->sub, "Open movies");
        if (idx == 0) {
            snprintf(si->badge, sizeof si->badge, "[TEST]");
            snprintf(si->url, sizeof si->url, "%s", CINE_TEST_CLIP);
            si->kind = 1;
        } else if (idx >= 1 && idx <= 3) {
            char eu[512];
            cine_url_escape(CINE_DEMO_URLS[idx - 1], eu, sizeof eu);
            snprintf(si->badge, sizeof si->badge, "[OPEN]");
            snprintf(si->url, sizeof si->url, "%.120s/remux?url=%.180s",
                     pcbase, eu);
            si->kind = 1;
        }
        break;
    case CINE_SRC_TOOLS:
        snprintf(si->badge, sizeof si->badge, "%s",
                 idx == 2 ? "[URL]" : "[▶]");
        si->kind = (idx == 1) ? 1 : 5;
        break;
    default:
        break;
    }
}

static void paint_cine_details(struct ctx *c, const struct om_theme *t,
                               int dx, int dw, int top, int ph,
                               const struct cine_sel_info *si,
                               const struct cine_resume *resumes, int nres)
{
    int dy = top + 110;
    char line[192];
    const char *hints[3] = { 0, 0, 0 };
    int nh = 1;

    if (dw <= 140)
        return;
    c->d->fill(dx - 12, top + 100, 2, ph - 150,
               mix(t->panel[0], t->fg[0], 14), mix(t->panel[1], t->fg[1], 14),
               mix(t->panel[2], t->fg[2], 14));
    text_at(c, dx, top + 62, body_font(c), TR(c, "Details"), t->dim[0],
            t->dim[1], t->dim[2], dw);
    if (!si->label[0])
        return;
    {
        /* Long titles exceed the pane (measured text_at draws
         * nothing then): truncate to a safe length first. */
        char tbuf[288];
        const char *lt = si->label;
        if (strlen(lt) > 36) {
            memcpy(tbuf, lt, 33);
            memcpy(tbuf + 33, "...", 4);
            lt = tbuf;
        }
        text_at(c, dx, dy, head_font(c), lt, t->bright[0], t->bright[1],
                t->bright[2], dw);
    }
    dy += 46;
    snprintf(line, sizeof line, "%s · %s", si->badge,
             CINE_SRC_NAMES[c->cine_src]);
    text_at(c, dx, dy, body_font(c), line, t->dim[0], t->dim[1], t->dim[2],
            dw);
    dy += 34;
    if (si->sub[0]) {
        text_at(c, dx, dy, body_font(c), si->sub, t->fg[0], t->fg[1],
                t->fg[2], dw);
        dy += 34;
    }
    if (si->url[0]) {
        char host[128];
        cine_url_host(si->url, host, sizeof host);
        snprintf(line, sizeof line, "%s%s", si->live ? "LIVE · " : "",
                 host);
        text_at(c, dx, dy, body_font(c), line, t->dim[0], t->dim[1],
                t->dim[2], dw);
        dy += 34;
    }
    if (si->info[0]) {
        text_at(c, dx, dy, body_font(c), si->info, t->dim[0], t->dim[1],
                t->dim[2], dw);
        dy += 34;
    }
    if (si->url[0] && !si->live) {
        long rp = cine_resume_find(resumes, nres, si->url);
        if (rp > 0) {
            char tb[24];
            cine_fmt_time(rp, tb, sizeof tb);
            snprintf(line, sizeof line, TR(c, "Resume at %s"), tb);
            text_at(c, dx, dy, body_font(c), line, t->accent[0],
                    t->accent[1], t->accent[2], dw);
            dy += 34;
        }
    }
    dy += 12;
    switch (si->kind) {
    case 4:
        hints[0] = TR(c, "OK play");
        break;
    case 2:
        hints[0] = TR(c, "OK play");
        hints[1] = TR(c, "GREEN favourite");
        nh = 2;
        break;
    case 3:
        hints[0] = TR(c, "OK play");
        hints[1] = TR(c, "RED remove from queue");
        nh = 2;
        break;
    case 5:
        hints[0] = TR(c, "OK open");
        break;
    case 1:
        hints[0] = TR(c, "OK play");
        hints[1] = TR(c, "RED queue (Up next)");
        nh = 2;
        break;
    default:
        hints[0] = TR(c, "OK select");
        break;
    }
    for (int hi = 0; hi < nh; hi++) {
        text_at(c, dx, dy, body_font(c), hints[hi], t->fg[0], t->fg[1],
                t->fg[2], dw);
        dy += 34;
    }
}

static void paint_cinemarchy(struct ctx *c, int W, int H,
                             const struct om_theme *t)
{
    int top = BAR_H + 34, ph = H - top - 40;
    panel_fill(c, 40, top, W - 80, ph, t->panel[0], t->panel[1], t->panel[2]);
    frame(c, 40, top, W - 80, ph, 1, mix(t->panel[0], t->fg[0], 14),
          mix(t->panel[1], t->fg[1], 14), mix(t->panel[2], t->fg[2], 14));
    c->d->fill(40, top, W - 80, 3, t->accent[0], t->accent[1], t->accent[2]);
    text_at(c, 70, top + 18, head_font(c), "Cinemarchy",
            t->accent[0], t->accent[1], t->accent[2], 600);
    text_at(c, 70, top + 62, body_font(c),
            c->cine_src == CINE_SRC_IPTV
                ? TR(c, "OK select  ·  GREEN favourite  ·  RED queue  ·  Back exit")
                : c->cine_src == CINE_SRC_QUEUE
                      ? TR(c, "OK play  ·  RED remove  ·  Back exit")
                      : TR(c, "Left/Right source  ·  Up/Down choose  ·  OK select  ·  Back exit"),
            t->dim[0], t->dim[1], t->dim[2], W - 140);

    for (int s = 0; s < CINE_SRC_COUNT; s++) {
        int y = top + 110 + s * 56, sel = s == c->cine_src;
        int focused = sel && c->cine_pane == 0;
        if (sel)
            c->d->fill(70, y, 4, 44, t->accent[0], t->accent[1], t->accent[2]);
        if (focused)
            frame(c, 66, y - 4, 300, 52, 3,
                  t->accent[0], t->accent[1], t->accent[2]);
        text_at(c, 92, y + 8, body_font(c), CINE_SRC_NAMES[s],
                sel ? t->bright[0] : t->dim[0],
                sel ? t->bright[1] : t->dim[1],
                sel ? t->bright[2] : t->dim[2], 280);
    }
    c->d->fill(390, top + 100, 2, ph - 150, mix(t->panel[0], t->fg[0], 14),
               mix(t->panel[1], t->fg[1], 14), mix(t->panel[2], t->fg[2], 14));

    int ix = 420, iw = (W - 80) * 44 / 100, iy = top + 110;
    int count = cine_count(c);
    if (c->cine_sel >= count)
        c->cine_sel = count > 0 ? count - 1 : 0;
    if (c->cine_sel < 0)
        c->cine_sel = 0;
    int visible = (ph - 170) / 52;
    if (visible < 1)
        visible = 1;
    if (c->cine_sel < c->cine_off)
        c->cine_off = c->cine_sel;
    if (c->cine_sel >= c->cine_off + visible)
        c->cine_off = c->cine_sel - visible + 1;
    if (c->cine_off < 0)
        c->cine_off = 0;
    if (count > visible && c->cine_off > count - visible)
        c->cine_off = count - visible;

    int cur_type = -1;
    if (c->cine_src == CINE_SRC_LIVE) {
        const oa_source_iface *src =
            c->api->lookup(c->api->priv, OA_SVC_SOURCE, 1);
        if (src) {
            if (src->current_type)
                cur_type = src->current_type();
            c->api->release(c->api->priv, OA_SVC_SOURCE);
        }
    }
    if (!count) {
        text_at(c, ix, iy + 10, body_font(c),
                c->cine_src == CINE_SRC_QUEUE
                    ? TR(c, "Queue empty — RED queues from IPTV")
                    : TR(c, "No apps"),
                t->dim[0], t->dim[1], t->dim[2], iw);
        return;
    }
    struct cine_chan chans[CINE_CHAN_MAX];
    int favs[CINE_CHAN_MAX];
    char qurls[CINE_QUEUE_MAX][256];
    struct cine_dhh vids[CINE_DHH_MAX];
    int nch = 0, nfav = 0, nvid = 0;
    char lasturl[256] = "";
    if (c->cine_src == CINE_SRC_IPTV) {
        nch = cine_load_channels(chans, CINE_CHAN_MAX);
        nfav = cine_load_favs(favs, CINE_CHAN_MAX);
        cine_read_last(lasturl, sizeof lasturl);
    } else if (c->cine_src == CINE_SRC_QUEUE) {
        cine_load_queue(qurls, CINE_QUEUE_MAX);
    } else if (c->cine_src == CINE_SRC_DHH) {
        nvid = cine_load_dhh(vids, CINE_DHH_MAX);
    }
    struct cine_pc pents[CINE_PC_MAX];
    char pcpath[200] = "";
    int npe = -1;
    if (c->cine_src == CINE_SRC_PC)
        npe = cine_load_pc(pents, CINE_PC_MAX, pcpath, sizeof pcpath);
    static struct cine_resume resumes[CINE_RESUME_MAX];
    int nres = 0;
    char dhhbase[128] = "", pcbase[128] = "";
    if (c->cine_src == CINE_SRC_DHH || c->cine_src == CINE_SRC_QUEUE ||
        c->cine_src == CINE_SRC_PC || c->cine_src == CINE_SRC_DEMO)
        nres = cine_resume_load(resumes, CINE_RESUME_MAX);
    if (c->cine_src == CINE_SRC_DHH)
        cine_dhh_base(dhhbase, sizeof dhhbase);
    if (c->cine_src == CINE_SRC_PC || c->cine_src == CINE_SRC_DEMO)
        cine_pc_base(pcbase, sizeof pcbase);
    /* Selected-item capture for the details pane (filled in
     * the row loop when idx == cine_sel). */
    struct cine_sel_info sel_info;
    memset(&sel_info, 0, sizeof sel_info);
    int seen = -1;
    for (int row = 0; row < visible; row++) {
        int idx = c->cine_off + row;
        if (idx >= count)
            break;
        int y = iy + row * 52, sel = idx == c->cine_sel;
        char label[288] = "", right[64] = "";
        switch (c->cine_src) {
        case CINE_SRC_DHH:
            if (idx == 0) {
                snprintf(label, sizeof label, "%s",
                         TR(c, "Refresh channel list"));
                snprintf(right, sizeof right, "[R]");
            } else if (idx - 1 < nvid) {
                char u[320];
                snprintf(label, sizeof label, "%.80s", vids[idx - 1].title);
                snprintf(u, sizeof u, "%s/play?id=%s", dhhbase,
                         vids[idx - 1].id);
                snprintf(right, sizeof right, "%s",
                         cine_resume_find(resumes, nres, u) > 0
                             ? "resume ›"
                             : "play ›");
            }
            break;
        case CINE_SRC_LIVE:
            snprintf(label, sizeof label, "%s", SOURCE_NAMES[idx]);
            snprintf(right, sizeof right, "%s",
                     SOURCE_TYPES[idx] == cur_type ? "● watching" : "watch ›");
            break;
        case CINE_SRC_IPTV:
            if (idx == 0) {
                snprintf(label, sizeof label, "%s",
                         TR(c, "+ Add playlist URL…"));
                snprintf(right, sizeof right, "[+M3U]");
                break;
            }
            if (idx == 1) {
                snprintf(label, sizeof label, "Group: %s",
                         c->cine_grp[0] ? c->cine_grp : "ALL");
                snprintf(right, sizeof right, "cycle ›");
                break;
            }
            for (int i = 0; i < nch; i++) {
                if (!cine_chan_matches(c, &chans[i], i + 1, favs, nfav))
                    continue;
                if (++seen == idx - 2) {
                    snprintf(label, sizeof label, "%s%.60s",
                             cine_is_fav(favs, nfav, i + 1) ? "* " : "",
                             chans[i].name);
                    snprintf(right, sizeof right, "%.40s%s",
                             chans[i].group[0] ? chans[i].group : "Live",
                             lasturl[0] && !strcmp(chans[i].url, lasturl)
                                 ? " · last" : "");
                    break;
                }
            }
            break;
        case CINE_SRC_QUEUE:
            snprintf(label, sizeof label, "%.200s", qurls[idx]);
            snprintf(right, sizeof right, "%s",
                     cine_resume_find(resumes, nres, qurls[idx]) > 0
                         ? "resume ›"
                         : "play ›");
            break;
        case CINE_SRC_STREAM: {
            int ai = cine_stream_idx(c, idx);
            if (ai >= 0)
                snprintf(label, sizeof label, "%s", c->apps[ai]);
            snprintf(right, sizeof right, "open ›");
            break;
        }
        case CINE_SRC_PC: {
            int off = (npe >= 0 && pcpath[0]) ? 1 : 0;
            if (npe < 0) {
                snprintf(label, sizeof label, "%s",
                         TR(c, "omarchy-pc unavailable"));
                snprintf(right, sizeof right, "[PC]");
            } else if (idx < off) {
                snprintf(label, sizeof label, "..");
                snprintf(right, sizeof right, "[UP]");
            } else if (idx - off < npe) {
                const struct cine_pc *e = &pents[idx - off];
                if (e->is_dir) {
                    snprintf(label, sizeof label, "%.60s/", e->name);
                    snprintf(right, sizeof right, "[DIR]");
                } else if (e->kind == 1) {
                    char eu[256], u[512];
                    cine_url_escape(e->path, eu, sizeof eu);
                    snprintf(u, sizeof u, "%s/play/%s", pcbase, eu);
                    snprintf(label, sizeof label, "%.60s", e->name);
                    snprintf(right, sizeof right, "%s",
                             cine_resume_find(resumes, nres, u) > 0
                                 ? "resume ›"
                                 : "play ›");
                } else if (e->kind == 2) {
                    snprintf(label, sizeof label, "%.60s", e->name);
                    snprintf(right, sizeof right, "[AUD]");
                } else if (e->kind == 3) {
                    snprintf(label, sizeof label, "%.60s", e->name);
                    snprintf(right, sizeof right, "[IMG]");
                } else {
                    snprintf(label, sizeof label, "%.60s", e->name);
                    snprintf(right, sizeof right, "[FILE]");
                }
            }
            break;
        }
        case CINE_SRC_DEMO:
            if (idx == 0) {
                snprintf(label, sizeof label, "%s",
                         TR(c, "OmarchyTV test clip (24 s)"));
                snprintf(right, sizeof right, "[TEST]");
            } else if (idx >= 1 && idx <= 3) {
                snprintf(label, sizeof label, "%s",
                         CINE_DEMO_NAMES[idx - 1]);
                snprintf(right, sizeof right, "[OPEN]");
            }
            break;
        case CINE_SRC_TOOLS:
            if (idx == 0) {
                snprintf(label, sizeof label, "%s",
                         TR(c, "Screensaver preview"));
                snprintf(right, sizeof right, "▶");
            } else if (idx == 1) {
                snprintf(label, sizeof label, "%s",
                         TR(c, "Random channel"));
                snprintf(right, sizeof right, "play ›");
            } else {
                snprintf(label, sizeof label, "%s",
                         TR(c, "+ Add stream link…"));
                snprintf(right, sizeof right, "[URL]");
            }
            break;
        }
        if (sel) {
            cine_capture_selected(c, idx, chans, nch, favs, nfav, vids, nvid,
                                  dhhbase,
                                  c->cine_src == CINE_SRC_QUEUE
                                      ? qurls[idx]
                                      : NULL,
                                  pents, npe, pcpath, pcbase,
                                  &sel_info);
            snprintf(sel_info.label, sizeof sel_info.label, "%s", label);
        }
        panel_fill(c, ix, y, iw, 42, t->panel[0], t->panel[1], t->panel[2]);
        frame(c, ix, y, iw, 42, 1, mix(t->panel[0], t->fg[0], 14),
              mix(t->panel[1], t->fg[1], 14), mix(t->panel[2], t->fg[2], 14));
        if (sel && c->cine_pane == 1) {
            c->d->fill(ix, y, 4, 42, t->accent[0], t->accent[1], t->accent[2]);
            frame(c, ix - 4, y - 3, iw + 8, 48, 3,
                  t->accent[0], t->accent[1], t->accent[2]);
        }
        text_at(c, ix + 24, y + 10, body_font(c), label,
                sel && c->cine_pane == 1 ? t->bright[0]
                : c->cine_pane == 1 ? t->fg[0] : t->dim[0],
                sel && c->cine_pane == 1 ? t->bright[1]
                : c->cine_pane == 1 ? t->fg[1] : t->dim[1],
                sel && c->cine_pane == 1 ? t->bright[2]
                : c->cine_pane == 1 ? t->fg[2] : t->dim[2], iw - 240);
        text_at(c, ix + iw - 220, y + 10, body_font(c), right,
                t->dim[0], t->dim[1], t->dim[2], 200);
    }

    /* Details pane (reference pane 3): live details for the
     * selected item — display only, no focus. */
    paint_cine_details(c, t, ix + iw + 24, W - 40 - (ix + iw + 24), top, ph,
                       &sel_info, resumes, nres);
}

/* ---- Generic on-screen keyboard (modal text entry) ----
 * Grid+actions layout mirrors the network password keyboard.
 * Targets: IPTV playlist URL (persisted to iptv.url + live Lua
 * oa.state.iptv_url via the REPL eval file) and one-off stream
 * links (played immediately). The OSK charset contains no quote
 * or backslash, so the eval chunk string literal is safe. */
enum { KB_TGT_IPTV_URL = 1, KB_TGT_STREAM_LINK = 2 };

static void cine_read_iptv_url(char *buf, size_t cap)
{
    buf[0] = '\0';
    FILE *f = fopen("/buffer/openaurora/iptv.url", "r");
    if (!f)
        return;
    char line[512];
    while (fgets(line, sizeof line, f)) {
        char *p = line;
        while (*p == ' ' || *p == '\t')
            p++;
        if (*p == '#' || *p == '\n' || *p == '\r' || *p == '\0')
            continue;
        size_t n = strlen(p);
        while (n && (p[n - 1] == '\n' || p[n - 1] == '\r' ||
                     p[n - 1] == ' ' || p[n - 1] == '\t'))
            p[--n] = '\0';
        snprintf(buf, cap, "%s", p);
        break;
    }
    fclose(f);
}

static void kb_apply(struct ctx *c)
{
    if (c->kb_target == KB_TGT_IPTV_URL) {
        if (!c->kb_len) {
            c->api->log(c->api->priv, OA_LOG_WARN,
                        "cinemarchy: empty iptv url ignored");
            return;
        }
        FILE *f = fopen("/buffer/openaurora/iptv.url", "w");
        if (f) {
            fprintf(f, "%s\n", c->kb_text);
            fclose(f);
        }
        FILE *e = fopen("/tmp/oa-lua-eval", "w");
        if (e) {
            fprintf(e, "oa.state.iptv_url=\"%s\"", c->kb_text);
            fclose(e);
        }
        c->api->log(c->api->priv, OA_LOG_INFO,
                    "cinemarchy: iptv url set (%u chars)", c->kb_len);
    } else if (c->kb_target == KB_TGT_STREAM_LINK && c->kb_len) {
        stream_play(c, c->kb_text);
    }
}

static void kb_open_for(struct ctx *c, int target, const char *title,
                        const char *prefill)
{
    c->kb_open = 1;
    c->kb_target = target;
    c->kb_layer = 0;
    c->kb_shift = 0;
    c->kb_caps = 0;
    c->kb_row = 0;
    c->kb_col = 0;
    snprintf(c->kb_title, sizeof c->kb_title, "%s", title ? title : "");
    c->kb_len = 0;
    c->kb_text[0] = '\0';
    if (prefill) {
        size_t n = strlen(prefill);
        if (n > sizeof c->kb_text - 1)
            n = sizeof c->kb_text - 1;
        memcpy(c->kb_text, prefill, n);
        c->kb_text[n] = '\0';
        c->kb_len = (unsigned)n;
    }
    paint(c);
}

/* Layout adapted from ekollof's omarchy-osk KeyboardLayout.js
 * (US fallback grid + special layer), with ASCII labels for the
 * native bitmap font. Layers: 0 = QWERTY, 1 = symbols. */
enum { KBA_CHAR, KBA_SHIFT, KBA_CAPS, KBA_DEL, KBA_SPACE, KBA_DONE,
       KBA_CANCEL, KBA_LAYER };
struct kb_key {
    const char *l;  /* unshifted label */
    const char *s;  /* shifted label (NULL = same) */
    float w;        /* width in units */
    int act;
    int scheme;     /* function-key styling */
};
#define KBCH(l, s) { l, s, 1.0f, KBA_CHAR, 0 }
#define KBW(l, s, w) { l, s, w, KBA_CHAR, 0 }
#define KBA(a, l, w) { l, NULL, w, a, 1 }
static const struct kb_key KB_MAIN[5][15] = {
    { KBA(KBA_CANCEL, "Esc", 0.75f),
      KBCH("1", "!"), KBCH("2", "@"), KBCH("3", "#"), KBCH("4", "$"),
      KBCH("5", "%"), KBCH("6", "^"), KBCH("7", "&"), KBCH("8", "*"),
      KBCH("9", "("), KBCH("0", ")"), KBCH("-", "_"), KBCH("=", "+"),
      KBCH("`", "~"), KBA(KBA_DEL, "Del", 1.5f) },
    { KBA(KBA_LAYER, "?123", 1.25f),
      KBCH("q", "Q"), KBCH("w", "W"), KBCH("e", "E"), KBCH("r", "R"),
      KBCH("t", "T"), KBCH("y", "Y"), KBCH("u", "U"), KBCH("i", "I"),
      KBCH("o", "O"), KBCH("p", "P"), KBCH("[", "{"), KBCH("]", "}"),
      KBCH("\\", "|") },
    { KBA(KBA_CAPS, "Caps", 1.25f),
      KBCH("a", "A"), KBCH("s", "S"), KBCH("d", "D"), KBCH("f", "F"),
      KBCH("g", "G"), KBCH("h", "H"), KBCH("j", "J"), KBCH("k", "K"),
      KBCH("l", "L"), KBCH(";", ":"), KBCH("'", "\""),
      KBA(KBA_DONE, "Enter", 1.75f) },
    { KBA(KBA_SHIFT, "Shift", 1.5f),
      KBCH("z", "Z"), KBCH("x", "X"), KBCH("c", "C"), KBCH("v", "V"),
      KBCH("b", "B"), KBCH("n", "N"), KBCH("m", "M"), KBCH(",", "<"),
      KBCH(".", ">"), KBCH("/", "?"), KBA(KBA_SHIFT, "Shift", 1.5f) },
    { KBA(KBA_LAYER, "?123", 1.5f), KBA(KBA_SPACE, "Space", 4.0f),
      KBA(KBA_DEL, "Del", 1.5f), KBA(KBA_DONE, "Done", 2.0f),
      KBA(KBA_CANCEL, "Cancel", 1.5f) },
};
static const struct kb_key KB_SYM[4][15] = {
    { KBCH("1", "!"), KBCH("2", "@"), KBCH("3", "#"), KBCH("4", "$"),
      KBCH("5", "%"), KBCH("6", "^"), KBCH("7", "&"), KBCH("8", "*"),
      KBCH("9", "("), KBCH("0", ")") },
    { KBCH("`", "~"), KBCH("'", "\""), KBCH("-", "_"), KBCH("=", "+"),
      KBCH("[", "{"), KBCH("]", "}"), KBCH("\\", "|"),
      KBA(KBA_DEL, "Del", 1.5f) },
    { KBA(KBA_SHIFT, "Shift", 2.0f), KBCH(";", ":"), KBCH("/", "?"),
      KBCH("<", NULL), KBCH(">", NULL), KBCH(":", NULL), KBCH("@", NULL),
      KBCH("#", NULL) },
    { KBA(KBA_LAYER, "Abc", 1.5f), KBA(KBA_SPACE, "Space", 4.0f),
      KBA(KBA_DEL, "Del", 1.5f), KBA(KBA_DONE, "Done", 2.0f),
      KBA(KBA_CANCEL, "Cancel", 1.5f) },
};
static const int KB_MAIN_N[5] = { 15, 14, 13, 12, 5 };
static const int KB_SYM_N[4] = { 10, 8, 8, 5 };

static int kb_nrows(int layer)
{
    return layer ? 4 : 5;
}
static int kb_row_len(int layer, int r)
{
    return layer ? KB_SYM_N[r] : KB_MAIN_N[r];
}
static const struct kb_key *kb_key_at(int layer, int r, int col)
{
    return layer ? &KB_SYM[r][col] : &KB_MAIN[r][col];
}

static int key_kb(struct ctx *c, int id)
{
    if (id == 10 || id == 37 || id == 48) { /* Back: cancel */
        c->kb_open = 0;
        c->kb_len = 0;
        c->kb_text[0] = '\0';
        c->kb_shift = c->kb_caps = 0;
        paint(c);
        return 0;
    }
    if (id == 20) {
        if (c->kb_row > 0)
            c->kb_row--;
    } else if (id == 19) {
        if (c->kb_row < kb_nrows(c->kb_layer) - 1)
            c->kb_row++;
    } else if (id == 21) {
        if (c->kb_col > 0)
            c->kb_col--;
    } else if (id == 22) {
        if (c->kb_col < kb_row_len(c->kb_layer, c->kb_row) - 1)
            c->kb_col++;
    } else if (id == 53 || id == 0x8a) {
        const struct kb_key *k =
            kb_key_at(c->kb_layer, c->kb_row, c->kb_col);
        int eff_shift = c->kb_shift || c->kb_caps;
        switch (k->act) {
        case KBA_CHAR: {
            char ch = eff_shift && k->s ? k->s[0] : k->l[0];
            if (c->kb_len < sizeof c->kb_text - 1) {
                c->kb_text[c->kb_len++] = ch;
                c->kb_text[c->kb_len] = '\0';
            }
            if (c->kb_shift && !c->kb_caps)
                c->kb_shift = 0;
            break;
        }
        case KBA_SHIFT:
            if (c->kb_caps) {
                c->kb_caps = 0;
                c->kb_shift = 0;
            } else if (c->kb_shift) {
                c->kb_caps = 1;
                c->kb_shift = 0;
            } else {
                c->kb_shift = 1;
            }
            break;
        case KBA_CAPS:
            c->kb_caps = !c->kb_caps;
            if (c->kb_caps)
                c->kb_shift = 0;
            break;
        case KBA_LAYER:
            c->kb_layer = !c->kb_layer;
            c->kb_row = 0;
            c->kb_col = 0;
            break;
        case KBA_SPACE:
            if (c->kb_len < sizeof c->kb_text - 1) {
                c->kb_text[c->kb_len++] = ' ';
                c->kb_text[c->kb_len] = '\0';
            }
            if (c->kb_shift && !c->kb_caps)
                c->kb_shift = 0;
            break;
        case KBA_DEL:
            if (c->kb_len > 0)
                c->kb_text[--c->kb_len] = '\0';
            break;
        case KBA_CANCEL:
            c->kb_open = 0;
            c->kb_len = 0;
            c->kb_text[0] = '\0';
            c->kb_shift = c->kb_caps = 0;
            paint(c);
            return 0;
        default: /* DONE */
            kb_apply(c);
            c->kb_open = 0;
            c->kb_len = 0;
            c->kb_text[0] = '\0';
            c->kb_shift = c->kb_caps = 0;
            paint(c);
            return 0;
        }
    }
    if (c->kb_col >= kb_row_len(c->kb_layer, c->kb_row))
        c->kb_col = kb_row_len(c->kb_layer, c->kb_row) - 1;
    paint(c);
    return 0;
}

static void paint_kb(struct ctx *c, int W, int H, const struct om_theme *t)
{
    int bw = W - 80;
    if (bw > 1320)
        bw = 1320;
    int bh = 640;
    int bx = (W - bw) / 2, by = (H - bh) / 2;
    if (by < BAR_H + 34)
        by = BAR_H + 34;
    panel_fill(c, bx, by, bw, bh, t->panel[0], t->panel[1], t->panel[2]);
    frame(c, bx, by, bw, bh, 3, t->accent[0], t->accent[1], t->accent[2]);
    text_at(c, bx + 30, by + 18, head_font(c), c->kb_title,
            t->accent[0], t->accent[1], t->accent[2], bw - 60);
    /* Text field with tail window + cursor block */
    panel_fill(c, bx + 30, by + 66, bw - 60, 48,
               t->panel2[0], t->panel2[1], t->panel2[2]);
    frame(c, bx + 30, by + 66, bw - 60, 48, 1,
          mix(t->panel[0], t->fg[0], 14), mix(t->panel[1], t->fg[1], 14),
          mix(t->panel[2], t->fg[2], 14));
    unsigned start = c->kb_len > 52 ? c->kb_len - 52 : 0;
    char shown[56];
    snprintf(shown, sizeof shown, "%s", c->kb_text + start);
    text_at(c, bx + 44, by + 80, body_font(c), shown,
            t->accent[0], t->accent[1], t->accent[2], bw - 110);
    int cx = bx + 44 + text_width(body_font(c), shown);
    c->d->fill(cx, by + 82, 12, 26, mix(t->panel[0], t->accent[0], 35),
               mix(t->panel[1], t->accent[1], 35),
               mix(t->panel[2], t->accent[2], 35));
    text_at(c, bx + 30, by + 128, small_font(c),
            TR(c, "Arrows choose  ·  OK type  ·  Shift/Caps case  ·  Back cancel"),
            t->dim[0], t->dim[1], t->dim[2], bw - 60);
    /* Keycaps: proportional widths (osk-omarchy style); the focused
     * key is accent-filled with inverted label, latched Shift/Caps
     * stay highlighted, scheme (function) keys get a border. The
     * visible glyph swaps to the shifted label while Shift/Caps is on. */
    int ky = by + 164;
    int eff_shift = c->kb_shift || c->kb_caps;
    for (int r = 0; r < kb_nrows(c->kb_layer); r++) {
        int n = kb_row_len(c->kb_layer, r);
        float total = 0;
        for (int i = 0; i < n; i++)
            total += kb_key_at(c->kb_layer, r, i)->w;
        float unit = (float)(bw - 60 - (n - 1) * 8) / total;
        int x = bx + 30;
        for (int i = 0; i < n; i++) {
            const struct kb_key *k = kb_key_at(c->kb_layer, r, i);
            int kw = (int)(k->w * unit);
            int sel = r == c->kb_row && i == c->kb_col;
            int latched = (k->act == KBA_SHIFT && eff_shift) ||
                          (k->act == KBA_CAPS && c->kb_caps);
            if (sel || latched) {
                panel_fill(c, x, ky, kw, 44,
                           t->accent[0], t->accent[1], t->accent[2]);
            } else if (k->scheme) {
                panel_fill(c, x, ky, kw, 44,
                           mix(t->panel[0], t->fg[0], 14),
                           mix(t->panel[1], t->fg[1], 14),
                           mix(t->panel[2], t->fg[2], 14));
                frame(c, x, ky, kw, 44, 1,
                      mix(t->panel[0], t->fg[0], 25),
                      mix(t->panel[1], t->fg[1], 25),
                      mix(t->panel[2], t->fg[2], 25));
            } else {
                panel_fill(c, x, ky, kw, 44,
                           mix(t->panel[0], t->fg[0], 6),
                           mix(t->panel[1], t->fg[1], 6),
                           mix(t->panel[2], t->fg[2], 6));
            }
            if (sel)
                frame(c, x, ky, kw, 44, 3,
                      t->accent[0], t->accent[1], t->accent[2]);
            const char *lab = eff_shift && k->s ? k->s : k->l;
            const struct oa_bitmap_font *bf =
                strlen(lab) > 2 ? small_font(c) : body_font(c);
            int tw = text_width(bf, lab);
            text_at(c, x + (kw - tw) / 2, ky + 11, bf, lab,
                    sel || latched ? t->bg[0] : t->bright[0],
                    sel || latched ? t->bg[1] : t->bright[1],
                    sel || latched ? t->bg[2] : t->bright[2], kw);
            x += kw + 8;
        }
        ky += 56;
    }
}

static int paint_frame(struct ctx *c, int target, uint8_t *rgba, size_t size)
{
    const oa_ui_engine_iface *d = c ? c->d : NULL;
    int W = 0, H = 0;
    int br, bg, bb, ba, ar, ag, ab, lx, ly, lw, lh;
    if (!c || !d || !c->active || !c->state || c->suspended)
        return -1;
    if (d->info(&W, &H, NULL, NULL) != 0 || W <= 0 || H <= 0)
        return -1;
    c->frame_now_ms = now_ms_of(c);
    /* Screen-change detection at entry (all present paths below go
     * through frame_present): start the fade and sample its alpha
     * from the frame-start timestamp, not after a slow paint. */
    c->frame_alpha = 1.0f;
    if (c->screen != c->last_painted_screen) {
        c->screen_fade_active = 1;
        c->screen_fade_start_ms = c->frame_now_ms;
        if (!c->anim_timer) {
            c->anim_timer = c->api->timer_add(c->api->priv, 0, ANIM_TICK_MS,
                                              anim_tick, c);
            if (!c->anim_timer)
                c->screen_fade_active = 0;
        }
    }
    c->last_painted_screen = c->screen;
    if (c->screen_fade_active) {
        uint64_t el = c->frame_now_ms - c->screen_fade_start_ms;
        float p;
        if (el >= SCREEN_FADE_MS) {
            p = 1.0f;
            c->screen_fade_active = 0;
        } else {
            p = (float)el / (float)SCREEN_FADE_MS;
        }
        c->frame_alpha = p * p * (3.0f - 2.0f * p); /* smoothstep */
    }
    /* TV tuner viewing on the Home screen: fullscreen tuner
     * plane like an external source (stock shows the channel
     * full-screen, launcher returns via bar/navigation). */
    int tv_watch = (!c->source_external && c->tv_active &&
                    c->screen == SCREEN_HOME &&
                    c->zone == ZONE_CONTENT && !c->menu_open &&
                    !c->lm_open && !c->quick_show &&
                    watching_type(c) == 0);
    if (c->source_external || tv_watch) {
        /* External VIN source (HDMI/AV/...) owns the panel via
         * the hardware video plane. Clear transparent so it shows
         * through; draw only overlays that must stay visible. When
         * the input has no lock, paint the opaque no-signal dialog
         * instead of the VIU bars. */
        const struct om_theme *ot = theme_of(c);
        if (update_source_nosignal(c)) {
            paint_no_signal(c, W, H, ot);
            if (c->volume_show)
                paint_volume(c, W, H, ot->accent[0], ot->accent[1], ot->accent[2]);
            return frame_present(c, target, rgba, size);
        }
        d->clear_rgba(0, 0, 0, 0);
        if (c->volume_show)
            paint_volume(c, W, H, ot->accent[0], ot->accent[1], ot->accent[2]);
        paint_stream_err(c, W, H);
        if (c->source_overlay_show)
            paint_source_overlay(c, W, H, ot->accent[0], ot->accent[1],
                                 ot->accent[2]);
        if (c->quick_show)
            paint_quick(c, W, H, ot);
        if (c->menu_open)
            paint_menu(c, W, H, ot);
        if (c->lm_open)
            paint_list(c, W, H, ot);
        paint_sleep_countdown(c, W, H);
        return frame_present(c, target, rgba, size);
    }
    if (c->saver_on) {
        paint_saver(c, W, H, theme_of(c));
        paint_autostandby_countdown(c, W, H, 1);
        paint_sleep_countdown(c, W, H);
        return frame_present(c, target, rgba, size);
    }
    if (!c->boot_active)
        fade_detect(c);
    oa_omarchy_state *st = c->state;
    st->screen[0] = W;
    st->screen[1] = H;
    st->have_screen = 1;

    const struct om_theme *base = theme_of(c);
    struct om_theme t = *base;
    if (c->fade_active) {
        uint64_t now = now_ms_of(c);
        int p = (int)((now - c->fade_start_ms) * 255u / FADE_MS);
        if (p < 0)
            p = 0;
        if (p > 255)
            p = 255;
        c->fade_p = p;
        int fi = c->fade_prev_theme;
        if (fi < 0 || fi >= THEME_COUNT)
            fi = c->theme;
        lerp_theme(&t, &THEMES[fi], base, p);
    }
    br = t.bg[0];
    bg = t.bg[1];
    bb = t.bg[2];
    ba = 255;
    ar = t.accent[0];
    ag = t.accent[1];
    ab = t.accent[2];
    lx = ly = 0;
    lw = lh = 0;
    int have_lua = 0;
    if (c->lua) {
        take_lua_paint(c, &br, &bg, &bb, &ba, &ar, &ag, &ab,
                       &lx, &ly, &lw, &lh);
        have_lua = st->have_colors || st->have_layout;
    }
    if (st->have_colors) {
        t.bg[0] = br; t.bg[1] = bg; t.bg[2] = bb;
        t.accent[0] = ar; t.accent[1] = ag; t.accent[2] = ab;
        t.panel[0] = mix(br, 255, 6);
        t.panel[1] = mix(bg, 255, 6);
        t.panel[2] = mix(bb, 255, 6);
        t.panel2[0] = mix(br, 255, 12);
        t.panel2[1] = mix(bg, 255, 12);
        t.panel2[2] = mix(bb, 255, 12);
    }

    /* Intro clip owns the video plane. A theme-coloured shell here
     * tints the clip and leaves the previous UI in the OSD. Clear
     * to transparent and keep only overlays. During the last 40% of
     * the expected clip duration, paint the full UI under a
     * UNIFORM_ONLY scene alpha ramp so it fades in on top of the
     * still-playing intro instead of cutting in at EOS. */
    /* Sequenced intro playbook: the transparent cover holds from
     * intro start until the helper reports its first presented
     * frame (ready) and throughout playback; only EOS (done) falls
     * through to the still. No home frame can present in the
     * boot-fade -> intro gap. Compare base asset names so a dim
     * suffix (wp1d2 vs wp1) cannot miss the branch either. */
    {
        int intro_live = c->intro &&
            (oa_wp_intro_ready(c->intro) || !oa_wp_intro_done(c->intro));
        char cur[32], curb[32];
        if (intro_live)
            resolved_wp_name(c, cur, sizeof cur);
        intro_base(intro_live ? cur : "", curb, sizeof curb);
        if (intro_live && !strcmp(curb, c->intro_asset)) {
            const struct om_theme *ot = theme_of(c);
            uint64_t el = c->intro_ready_ms
                ? now_ms_of(c) - c->intro_ready_ms : 0;
            uint32_t dur = c->intro_dur_ms;
            uint32_t fade_start = dur ? dur * 3u / 5u : 0;
            d->clear_rgba(0, 0, 0, 0);
            if (dur && el >= fade_start) {
                float p = (float)(el - fade_start) /
                          (float)(dur - fade_start);
                float a;
                if (p < 0.0f) p = 0.0f;
                if (p > 1.0f) p = 1.0f;
                a = p * p * (3.0f - 2.0f * p); /* smoothstep */
                background(c, W, H, &t); /* transparent while playing */
                bar(c, W, &t);
                switch (c->screen) {
                case SCREEN_SOURCES: paint_sources(c, W, H, &t); break;
                case SCREEN_CHANNELS: paint_channels(c, W, H, &t); break;
                case SCREEN_APPS: paint_apps(c, W, H, &t); break;
                case SCREEN_SETTINGS: paint_settings(c, W, H, &t); break;
                case SCREEN_ABOUT: paint_about(c, W, H, &t); break;
                case SCREEN_TROUBLE: paint_trouble(c, W, H, &t); break;
                case SCREEN_NETWORK: paint_network(c, W, H, &t); break;
                case SCREEN_PICTURE: paint_picture(c, W, H, &t); break;
                case SCREEN_CINEMARCHY: paint_cinemarchy(c, W, H, &t); break;
                default: paint_home(c, W, H, &t); break;
                }
                if (c->volume_show)
                    paint_volume(c, W, H, t.accent[0], t.accent[1], t.accent[2]);
                if (c->source_overlay_show)
                    paint_source_overlay(c, W, H, t.accent[0], t.accent[1],
                                         t.accent[2]);
                if (c->quick_show)
                    paint_quick(c, W, H, &t);
                if (c->menu_open)
                    paint_menu(c, W, H, &t);
                if (c->lm_open)
                    paint_list(c, W, H, &t);
                if (c->kb_open)
                    paint_kb(c, W, H, &t);
                paint_autostandby_countdown(c, W, H, 0);
                paint_sleep_countdown(c, W, H);
                if (d->set_scene_transform)
                    d->set_scene_transform(OA_FS_UNIFORM_ONLY, a);
                {
                    int rc = frame_present(c, target, rgba, size);
                    if (d->set_scene_transform)
                        d->set_scene_transform(OA_FS_NONE, 1.0f);
                    return rc;
                }
            }
            if (c->volume_show)
                paint_volume(c, W, H, ot->accent[0], ot->accent[1], ot->accent[2]);
            if (c->source_overlay_show)
                paint_source_overlay(c, W, H, ot->accent[0], ot->accent[1],
                                     ot->accent[2]);
            if (c->quick_show)
                paint_quick(c, W, H, ot);
            if (c->menu_open)
                paint_menu(c, W, H, ot);
            if (c->lm_open)
                paint_list(c, W, H, ot);
            paint_autostandby_countdown(c, W, H, 0);
            paint_sleep_countdown(c, W, H);
            return frame_present(c, target, rgba, size);
        }
    }
    if (c->intro && !oa_wp_intro_done(c->intro) && !c->intro_logged) {
        char cur[32];
        c->intro_logged = 1;
        resolved_wp_name(c, cur, sizeof cur);
        c->api->log(c->api->priv, OA_LOG_WARN,
                    "intro fallthrough paint: playing=%d ready=%d asset=%s cur=%s "
                    "start_ms=%llu screen=%d boot_active=%d source_ext=%d",
                    oa_wp_intro_playing(c->intro), oa_wp_intro_ready(c->intro),
                    c->intro_asset, cur,
                    (unsigned long long)c->intro_start_ms, c->screen,
                    c->boot_active, c->source_external);
    }
    d->clear_rgba(br, bg, bb, ba);
    if (have_lua && st->have_layout)
        d->fill(lx, ly, lw, lh, ar, ag, ab);
    background(c, W, H, &t);
    bar(c, W, &t);
    switch (c->screen) {
    case SCREEN_SOURCES: paint_sources(c, W, H, &t); break;
    case SCREEN_CHANNELS: paint_channels(c, W, H, &t); break;
    case SCREEN_APPS: paint_apps(c, W, H, &t); break;
    case SCREEN_SETTINGS: paint_settings(c, W, H, &t); break;
    case SCREEN_ABOUT: paint_about(c, W, H, &t); break;
    case SCREEN_TROUBLE: paint_trouble(c, W, H, &t); break;
    case SCREEN_NETWORK: paint_network(c, W, H, &t); break;
    case SCREEN_PICTURE: paint_picture(c, W, H, &t); break;
    case SCREEN_CINEMARCHY: paint_cinemarchy(c, W, H, &t); break;
    default: paint_home(c, W, H, &t); break;
    }
    if (c->volume_show)
        paint_volume(c, W, H, t.accent[0], t.accent[1], t.accent[2]);
    paint_stream_err(c, W, H);
    if (c->source_overlay_show)
        paint_source_overlay(c, W, H, t.accent[0], t.accent[1], t.accent[2]);
    if (c->arrange && c->zone == ZONE_CONTENT)
        paint_arrange_banner(c, W, &t);
    if (c->menu_open)
        paint_menu(c, W, H, &t);
    if (c->lm_open)
        paint_list(c, W, H, &t);
    if (c->kb_open)
        paint_kb(c, W, H, &t);
    return frame_present(c, target, rgba, size);
}

/* ---- Off-screen shot (virtual framebuffer test capture) ----
 * Trigger: write /tmp/oa-shot with first line = output path under
 * /tmp/ or /buffer/, rest = space/comma separated tokens: key ids
 * to press (PRESS+RELEASE through skin_key_ex) before capturing,
 * plus frames=<1..120> fps=<1..15> w=<0|160..1920> (output width,
 * 0=full) for multi-frame grabs. Presents are suppressed for the
 * whole sequence (paint() no-ops, frames painted straight to
 * OA_UI_TARGET_VIRTUAL), nav + settings state are snapshotted and
 * restored at the end, and the panel keeps showing whatever it
 * showed before. Video frames are appended on a timer after the
 * first; output is written to "<path>.part" and renamed into
 * place only when complete (pollers see only finished files).
 * Output: "OASHOT1 <w> <h>\n" + top-down RGBA frames. Video is
 * capped at 40 MB total (storage: /tmp 36 MB tmpfs, /buffer ~44
 * MB free) — use w=960 or 640 for clips; fetch + remux off-TV.
 * Zero-key captures are allowed while the saver runs (the
 * animated saver is the prime video subject; panel shows its
 * last presented frame frozen during the grab).
 * Refused while boot/stream/miracast/intro owns the panel (saver
 * only when keys were requested),
 * while an external source is showing if keys were requested
 * (any key would wake the UI), and for keys with hardware side
 * effects (power 12, volume 13/16/17, channel step 32/33, saver
 * 39, skin switch 0xf0). Settings-adjusting keys can still apply
 * live hardware values (e.g. picture); this is a navigation
 * capture aid, not a sandbox. */
#define SHOT_TRIGGER "/tmp/oa-shot"
#define SHOT_MAX_KEYS 16
struct shot_snap {
    int screen, zone, focus, bar_focus, source_focus, app_focus;
    int settings_focus, trouble_focus, trouble_armed;
    int cine_src, cine_sel, cine_off, cine_pane;
    char cine_grp[32];
    int kb_open, kb_row, kb_col, kb_target;
    int kb_layer, kb_shift, kb_caps;
    unsigned kb_len;
    char kb_text[256];
    char kb_title[48];
    int pic_focus, net_focus, net_kb_open, net_kb_row, net_kb_col;
    unsigned net_kb_len;
    char net_kb_ssid[40], net_kb_pass[64];
    int menu_open, menu_sel, menu_origin;
    char menu_title[64];
    int lm_open, lm_sel, lm_kind, lm_detail;
    char lm_title[48];
    int quick_show, quick_side, quick_focus;
    int arrange, arrange_origin, snap_order_n, snap_focus, show_hidden;
    char arrange_name[64];
    char snap_order[OA_OMARCHY_ORDER_MAX][64];
    int volume_show, volume_value, overlay_mute;
    int source_external, tv_active, source_overlay_show, source_overlay_type;
    int saver_on, theme, panel_opacity, time24, tz_idx;
    int set_step, set_first, set_vis;
    char lang[8];
    int lang_idx, lang_resolved, font_on, title_on, small_on;
    int fade_active, fade_prev_theme, fade_p, theme_seen, last_theme;
    char wp_last[32], fade_prev_wp[32];
    int wp_last_valid;
    int screen_fade_active;
    uint64_t screen_fade_start_ms;
    float frame_alpha;
    int last_painted_screen;
    int channel_pick, channel_sel;
    uint32_t channel_handle;
    int64_t channel_number;
    char channel_name[OA_CHANNEL_NAME_MAX];
};

static void shot_snap_take(struct ctx *c, struct shot_snap *s)
{
    memset(s, 0, sizeof *s);
    s->screen = c->screen;
    s->zone = c->zone;
    s->focus = c->focus;
    s->bar_focus = c->bar_focus;
    s->source_focus = c->source_focus;
    s->app_focus = c->app_focus;
    s->settings_focus = c->settings_focus;
    s->cine_src = c->cine_src;
    s->cine_sel = c->cine_sel;
    s->cine_off = c->cine_off;
    s->cine_pane = c->cine_pane;
    snprintf(s->cine_grp, sizeof s->cine_grp, "%s", c->cine_grp);
    s->kb_open = c->kb_open;
    s->kb_row = c->kb_row;
    s->kb_col = c->kb_col;
    s->kb_target = c->kb_target;
    s->kb_layer = c->kb_layer;
    s->kb_shift = c->kb_shift;
    s->kb_caps = c->kb_caps;
    s->kb_len = c->kb_len;
    snprintf(s->kb_text, sizeof s->kb_text, "%s", c->kb_text);
    snprintf(s->kb_title, sizeof s->kb_title, "%s", c->kb_title);
    s->trouble_focus = c->trouble_focus;
    s->trouble_armed = c->trouble_armed;
    s->pic_focus = c->pic_focus;
    s->net_focus = c->net_focus;
    s->net_kb_open = c->net_kb_open;
    s->net_kb_row = c->net_kb_row;
    s->net_kb_col = c->net_kb_col;
    s->net_kb_len = c->net_kb_len;
    snprintf(s->net_kb_ssid, sizeof s->net_kb_ssid, "%s", c->net_kb_ssid);
    snprintf(s->net_kb_pass, sizeof s->net_kb_pass, "%s", c->net_kb_pass);
    s->menu_open = c->menu_open;
    s->menu_sel = c->menu_sel;
    s->menu_origin = c->menu_origin;
    snprintf(s->menu_title, sizeof s->menu_title, "%s", c->menu_title);
    s->lm_open = c->lm_open;
    s->lm_sel = c->lm_sel;
    s->lm_kind = c->lm_kind;
    s->lm_detail = c->lm_detail;
    snprintf(s->lm_title, sizeof s->lm_title, "%s", c->lm_title);
    s->quick_show = c->quick_show;
    s->quick_side = c->quick_side;
    s->quick_focus = c->quick_focus;
    s->arrange = c->arrange;
    s->arrange_origin = c->arrange_origin;
    s->snap_order_n = c->snap_order_n;
    s->snap_focus = c->snap_focus;
    s->show_hidden = c->show_hidden;
    snprintf(s->arrange_name, sizeof s->arrange_name, "%s", c->arrange_name);
    memcpy(s->snap_order, c->snap_order, sizeof s->snap_order);
    s->volume_show = c->volume_show;
    s->volume_value = c->volume_value;
    s->overlay_mute = c->overlay_mute;
    s->source_external = c->source_external;
    s->tv_active = c->tv_active;
    s->source_overlay_show = c->source_overlay_show;
    s->source_overlay_type = c->source_overlay_type;
    s->saver_on = c->saver_on;
    s->theme = c->theme;
    s->panel_opacity = c->panel_opacity;
    s->time24 = c->time24;
    s->tz_idx = c->tz_idx;
    s->set_step = c->set_step;
    s->set_first = c->set_first;
    s->set_vis = c->set_vis;
    snprintf(s->lang, sizeof s->lang, "%s", c->lang);
    s->lang_idx = c->lang_idx;
    s->lang_resolved = c->lang_resolved;
    s->font_on = c->font_on;
    s->title_on = c->title_on;
    s->small_on = c->small_on;
    s->fade_active = c->fade_active;
    s->fade_prev_theme = c->fade_prev_theme;
    s->fade_p = c->fade_p;
    s->theme_seen = c->theme_seen;
    s->last_theme = c->last_theme;
    s->wp_last_valid = c->wp_last_valid;
    snprintf(s->wp_last, sizeof s->wp_last, "%s", c->wp_last);
    snprintf(s->fade_prev_wp, sizeof s->fade_prev_wp, "%s", c->fade_prev_wp);
    s->screen_fade_active = c->screen_fade_active;
    s->screen_fade_start_ms = c->screen_fade_start_ms;
    s->frame_alpha = c->frame_alpha;
    s->last_painted_screen = c->last_painted_screen;
    s->channel_pick = c->channel_pick;
    s->channel_sel = c->channel_sel;
    s->channel_handle = c->channel_handle;
    s->channel_number = c->channel_number;
    snprintf(s->channel_name, sizeof s->channel_name, "%s", c->channel_name);
}

static void shot_snap_restore(struct ctx *c, const struct shot_snap *s)
{
    if (c->saver_on != s->saver_on)
        saver_set(c, s->saver_on);
    c->screen = s->screen;
    c->zone = s->zone;
    c->focus = s->focus;
    c->bar_focus = s->bar_focus;
    c->source_focus = s->source_focus;
    c->app_focus = s->app_focus;
    c->settings_focus = s->settings_focus;
    c->cine_src = s->cine_src;
    c->cine_sel = s->cine_sel;
    c->cine_off = s->cine_off;
    c->cine_pane = s->cine_pane;
    snprintf(c->cine_grp, sizeof c->cine_grp, "%s", s->cine_grp);
    c->kb_open = s->kb_open;
    c->kb_row = s->kb_row;
    c->kb_col = s->kb_col;
    c->kb_target = s->kb_target;
    c->kb_layer = s->kb_layer;
    c->kb_shift = s->kb_shift;
    c->kb_caps = s->kb_caps;
    c->kb_len = s->kb_len;
    snprintf(c->kb_text, sizeof c->kb_text, "%s", s->kb_text);
    snprintf(c->kb_title, sizeof c->kb_title, "%s", s->kb_title);
    c->trouble_focus = s->trouble_focus;
    c->trouble_armed = s->trouble_armed;
    c->pic_focus = s->pic_focus;
    c->net_focus = s->net_focus;
    c->net_kb_open = s->net_kb_open;
    c->net_kb_row = s->net_kb_row;
    c->net_kb_col = s->net_kb_col;
    c->net_kb_len = s->net_kb_len;
    snprintf(c->net_kb_ssid, sizeof c->net_kb_ssid, "%s", s->net_kb_ssid);
    snprintf(c->net_kb_pass, sizeof c->net_kb_pass, "%s", s->net_kb_pass);
    c->menu_open = s->menu_open;
    c->menu_sel = s->menu_sel;
    c->menu_origin = s->menu_origin;
    snprintf(c->menu_title, sizeof c->menu_title, "%s", s->menu_title);
    c->lm_kind = s->lm_kind;
    c->lm_detail = s->lm_detail;
    snprintf(c->lm_title, sizeof c->lm_title, "%s", s->lm_title);
    c->lm_open = 0;
    if (s->lm_open) {
        lm_fill(c, s->lm_kind);
        c->lm_open = 1;
        c->lm_sel = (s->lm_sel >= 0 && s->lm_sel < c->lm_n) ? s->lm_sel : 0;
    }
    c->quick_show = s->quick_show;
    c->quick_side = s->quick_side;
    c->quick_focus = s->quick_focus;
    c->arrange = s->arrange;
    c->arrange_origin = s->arrange_origin;
    c->snap_order_n = s->snap_order_n;
    c->snap_focus = s->snap_focus;
    c->show_hidden = s->show_hidden;
    snprintf(c->arrange_name, sizeof c->arrange_name, "%s", s->arrange_name);
    memcpy(c->snap_order, s->snap_order, sizeof c->snap_order);
    c->volume_show = s->volume_show;
    c->volume_value = s->volume_value;
    c->overlay_mute = s->overlay_mute;
    c->source_external = s->source_external;
    c->tv_active = s->tv_active;
    c->source_overlay_show = s->source_overlay_show;
    c->source_overlay_type = s->source_overlay_type;
    c->theme = s->theme;
    c->panel_opacity = s->panel_opacity;
    c->time24 = s->time24;
    c->tz_idx = s->tz_idx;
    c->set_step = s->set_step;
    c->set_first = s->set_first;
    c->set_vis = s->set_vis;
    snprintf(c->lang, sizeof c->lang, "%s", s->lang);
    c->lang_idx = s->lang_idx;
    c->lang_resolved = s->lang_resolved;
    c->font_on = s->font_on;
    c->title_on = s->title_on;
    c->small_on = s->small_on;
    c->fade_active = s->fade_active;
    c->fade_prev_theme = s->fade_prev_theme;
    c->fade_p = s->fade_p;
    c->theme_seen = s->theme_seen;
    c->last_theme = s->last_theme;
    c->wp_last_valid = s->wp_last_valid;
    snprintf(c->wp_last, sizeof c->wp_last, "%s", s->wp_last);
    snprintf(c->fade_prev_wp, sizeof c->fade_prev_wp, "%s", s->fade_prev_wp);
    c->screen_fade_active = s->screen_fade_active;
    c->screen_fade_start_ms = s->screen_fade_start_ms;
    c->frame_alpha = s->frame_alpha;
    c->last_painted_screen = s->last_painted_screen;
    c->channel_pick = s->channel_pick;
    c->channel_sel = s->channel_sel;
    c->channel_handle = c->channel_handle;
    c->channel_number = s->channel_number;
    snprintf(c->channel_name, sizeof c->channel_name, "%s", s->channel_name);
}

static int shot_key_refused(int id)
{
    switch (id) {
        case 12: /* RC power -> standby */
        case 13:
        case 16:
        case 17: /* volume */
        case 32:
        case 33:   /* channel step (tunes) */
        case 39:   /* Netflix: saver on */
        case 0xf0: /* skin switch */
            return 1;
        default:
            return 0;
    }
}

/** @brief Nearest-neighbour downscale of a full RGBA frame. */
static void shot_downscale(const uint8_t *in, int W, int H, uint8_t *out, int ow, int oh)
{
    for (int y = 0; y < oh; y++) {
        const uint8_t *srow = in + (size_t)(y * H / oh) * (size_t)W * 4u;
        uint8_t *drow = out + (size_t)y * (size_t)ow * 4u;
        for (int x = 0; x < ow; x++)
            memcpy(drow + (size_t)x * 4u, srow + (size_t)(x * W / ow) * 4u, 4);
    }
}

/** @brief Capture one virtual frame (downscaled if requested) to the .part file. */
static int shot_write_frame(struct ctx *c)
{
    const uint8_t *px;
    if (paint_frame(c, OA_UI_TARGET_VIRTUAL, c->shot_buf, c->shot_full) != 0)
        return -1;
    if (c->shot_out)
        shot_downscale(c->shot_buf, c->shot_fw, c->shot_fh, c->shot_out, c->shot_w, c->shot_h);
    px = c->shot_out ? c->shot_out : c->shot_buf;
    if (fwrite(px, 1, c->shot_bytes, c->shot_file) != c->shot_bytes)
        return -1;
    return fflush(c->shot_file) == 0 ? 0 : -1;
}

/** @brief End a multi-frame capture: restore nav, publish via rename. */
static void shot_video_finish(struct ctx *c, int ok)
{
    int active, good = ok;
    if (!c)
        return;
    active = c->shot_snap != NULL;
    if (c->shot_timer) {
        c->api->timer_del(c->api->priv, c->shot_timer);
        c->shot_timer = 0;
    }
    if (c->shot_file) {
        good = ok && fclose(c->shot_file) == 0;
        c->shot_file = NULL;
        if (good && rename(c->shot_part, c->shot_path) != 0)
            good = 0;
        if (!good)
            unlink(c->shot_part);
    }
    if (active && c->shot_snap && c->shot_state) {
        shot_snap_restore(c, c->shot_snap);
        *c->state = *(oa_omarchy_state *)c->shot_state;
    }
    free(c->shot_buf);
    free(c->shot_out);
    free(c->shot_snap);
    free(c->shot_state);
    c->shot_buf = c->shot_out = NULL;
    c->shot_snap = c->shot_state = NULL;
    c->shot_active = 0;
    if (active && good)
        c->api->log(c->api->priv, OA_LOG_INFO, "oa-shot: video done %s (%dx%d)", c->shot_path,
                    c->shot_w, c->shot_h);
    else if (active)
        c->api->log(c->api->priv, OA_LOG_WARN, "oa-shot: video aborted %s", c->shot_path);
}

/** @brief Periodic multi-frame capture tick (loop thread). */
static void shot_video_tick(void *ud)
{
    struct ctx *c = ud;
    if (!c || !c->shot_file)
        return;
    if (!c->active || c->suspended || shot_write_frame(c) != 0) {
        c->api->log(c->api->priv, OA_LOG_WARN, "oa-shot: video capture failed/aborted");
        shot_video_finish(c, 0);
        return;
    }
    if (--c->shot_left <= 0)
        shot_video_finish(c, 1);
}

static void shot_poll(struct ctx *c)
{
    char buf[640];
    int fd = open(SHOT_TRIGGER, O_RDONLY | O_CLOEXEC);
    if (fd < 0)
        return;
    ssize_t n = read(fd, buf, sizeof buf - 1);
    close(fd);
    unlink(SHOT_TRIGGER); /* one-shot, even when refused below */
    if (n <= 0)
        return;
    buf[n] = '\0';
    /* First line: output path. Rest: key ids. */
    char path[200] = "";
    char *eol = strchr(buf, '\n');
    size_t plen = eol ? (size_t)(eol - buf) : strlen(buf);
    if (plen == 0 || plen >= sizeof path) {
        c->api->log(c->api->priv, OA_LOG_WARN, "oa-shot: bad output path");
        return;
    }
    memcpy(path, buf, plen);
    path[plen] = '\0';
    while (plen && (path[plen - 1] == '\r' || path[plen - 1] == ' '))
        path[--plen] = '\0';
    if ((strncmp(path, "/tmp/", 5) != 0 && strncmp(path, "/buffer/", 8) != 0) ||
        strstr(path, "..") || (plen > 5 && path[plen - 1] == '/')) {
        c->api->log(c->api->priv, OA_LOG_WARN, "oa-shot: path not under /tmp/ or /buffer/: %s",
                    path);
        return;
    }
    int keys[SHOT_MAX_KEYS];
    int nkeys = 0, bad = 0;
    int want_frames = 1, want_fps = 5, want_w = 0;
    if (eol) {
        char *save = NULL;
        for (char *tok = strtok_r(eol + 1, " \t\r\n,", &save); tok;
             tok = strtok_r(NULL, " \t\r\n,", &save)) {
            if (!strncmp(tok, "frames=", 7) || !strncmp(tok, "fps=", 4) || !strncmp(tok, "w=", 2)) {
                const char *src = !strncmp(tok, "frames=", 7) ? tok + 7
                                  : !strncmp(tok, "fps=", 4)  ? tok + 4
                                                              : tok + 2;
                char *end = NULL;
                long v = strtol(src, &end, 10);
                long lo = !strncmp(tok, "frames=", 7) ? 1 : !strncmp(tok, "fps=", 4) ? 1 : 0;
                long hi = !strncmp(tok, "frames=", 7) ? 120 : !strncmp(tok, "fps=", 4) ? 15 : 1920;
                if (!end || *end || v < lo || v > hi || (hi == 1920 && v > 0 && v < 160)) {
                    bad = 1;
                    break;
                }
                if (hi == 120)
                    want_frames = (int)v;
                else if (hi == 15)
                    want_fps = (int)v;
                else
                    want_w = (int)v;
                continue;
            }
            char *end = NULL;
            long v = strtol(tok, &end, 0);
            if (!end || *end || v < 0 || v > 1024 || shot_key_refused((int)v) ||
                nkeys >= SHOT_MAX_KEYS) {
                bad = 1;
                break;
            }
            keys[nkeys++] = (int)v;
        }
    }
    if (bad) {
        c->api->log(c->api->priv, OA_LOG_WARN, "oa-shot: bad/refused key list");
        return;
    }
    const char *why = NULL;
    if (!c->active || c->suspended)
        why = "not active";
    else if (c->boot_active)
        why = "boot screen active";
    else if (c->saver_on && nkeys)
        why = "saver on (keys would dismiss it)";
    else if (c->stream_pid > 0)
        why = "stream playing";
    else if (c->miracast_pid > 0)
        why = "miracast playing";
    else if (c->intro && oa_wp_intro_playing(c->intro))
        why = "intro playing";
    else if (!c->d || !c->state)
        why = "no engine/state";
    else if (c->shot_file)
        why = "video capture already running";
    else if (nkeys && c->source_external)
        why = "external source showing (keys would wake UI)";
    if (why) {
        c->api->log(c->api->priv, OA_LOG_WARN, "oa-shot: refused (%s)", why);
        return;
    }
    int W = 0, H = 0;
    if (c->d->info(&W, &H, NULL, NULL) != 0 || W <= 0 || H <= 0 || W > 8192 || H > 8192) {
        c->api->log(c->api->priv, OA_LOG_WARN, "oa-shot: no display info");
        return;
    }
    int ow = W, oh = H;
    if (want_w > 0 && want_w < W) {
        ow = want_w;
        oh = (int)((long)H * ow / W);
        if (oh < 1)
            oh = 1;
    }
    size_t full_bytes = (size_t)W * (size_t)H * 4u;
    size_t frame_bytes = (size_t)ow * (size_t)oh * 4u;
    /* Storage caps: /tmp is 36 MB tmpfs, /buffer ~44 MB free. */
    if (want_frames > 1 && frame_bytes * (size_t)want_frames > (40u << 20)) {
        c->api->log(c->api->priv, OA_LOG_WARN, "oa-shot: video too large (%d frames x %d bytes)",
                    want_frames, (int)frame_bytes);
        return;
    }

    char part[208];
    if (snprintf(part, sizeof part, "%s.part", path) >= (int)sizeof part) {
        c->api->log(c->api->priv, OA_LOG_WARN, "oa-shot: path too long");
        return;
    }
    if (want_frames == 1) {
        struct shot_snap snap;
        oa_omarchy_state state_copy = *c->state;
        int rc = -1;
        shot_snap_take(c, &snap);
        c->shot_active = 1;
        for (int i = 0; i < nkeys; i++) {
            (void)skin_key_ex(c, keys[i], OA_KEY_PRESS, 0);
            (void)skin_key_ex(c, keys[i], OA_KEY_RELEASE, 0);
        }
        /* Paint with the post-key state first (like the video path);
         * restoring before paint_frame would capture the pre-key
         * screen and make key navigation useless. */
        uint8_t *px = malloc(full_bytes);
        if (px) {
            uint8_t *out = px;
            size_t out_bytes = full_bytes;
            if (paint_frame(c, OA_UI_TARGET_VIRTUAL, px, full_bytes) == 0) {
                if (ow < W) {
                    out = malloc(frame_bytes);
                    if (out) {
                        shot_downscale(px, W, H, out, ow, oh);
                        out_bytes = frame_bytes;
                    }
                }
                if (out) {
                    FILE *f = fopen(part, "wb");
                    if (f) {
                        int failed = fprintf(f, "OASHOT1 %d %d\n", ow, oh) < 0 ||
                                     fwrite(out, 1, out_bytes, f) != out_bytes;
                        if (fclose(f) != 0)
                            failed = 1;
                        if (!failed && rename(part, path) == 0)
                            rc = 0;
                        else
                            unlink(part);
                    }
                }
            }
            if (out != px)
                free(out);
            free(px);
        }
        shot_snap_restore(c, &snap);
        *c->state = state_copy;
        c->shot_active = 0;
        if (rc == 0)
            c->api->log(c->api->priv, OA_LOG_INFO, "oa-shot: %s (%dx%d, %d keys, screen=%d)", path,
                        ow, oh, nkeys, c->screen);
        else
            c->api->log(c->api->priv, OA_LOG_WARN,
                        "oa-shot: capture failed (engine/display v4/v5?)");
        return;
    }

    /* Multi-frame: snapshot persists in ctx until the timer ends it. */
    struct shot_snap *snap = malloc(sizeof *snap);
    oa_omarchy_state *state_p = malloc(sizeof *state_p);
    if (!snap || !state_p) {
        free(snap);
        free(state_p);
        c->api->log(c->api->priv, OA_LOG_WARN, "oa-shot: video alloc failed");
        return;
    }
    *state_p = *c->state;
    shot_snap_take(c, snap);
    c->shot_snap = snap;
    c->shot_state = state_p;
    snprintf(c->shot_path, sizeof c->shot_path, "%s", path);
    snprintf(c->shot_part, sizeof c->shot_part, "%s", part);
    c->shot_active = 1;
    for (int i = 0; i < nkeys; i++) {
        (void)skin_key_ex(c, keys[i], OA_KEY_PRESS, 0);
        (void)skin_key_ex(c, keys[i], OA_KEY_RELEASE, 0);
    }
    c->shot_fw = W;
    c->shot_fh = H;
    c->shot_w = ow;
    c->shot_h = oh;
    c->shot_bytes = frame_bytes;
    c->shot_full = full_bytes;
    c->shot_buf = malloc(full_bytes);
    c->shot_out = ow < W ? malloc(frame_bytes) : NULL;
    if (!c->shot_buf || (ow < W && !c->shot_out)) {
        c->api->log(c->api->priv, OA_LOG_WARN, "oa-shot: video alloc failed");
        shot_video_finish(c, 0);
        return;
    }
    c->shot_file = fopen(c->shot_part, "wb");
    if (!c->shot_file || fprintf(c->shot_file, "OASHOT1 %d %d\n", ow, oh) < 0 ||
        shot_write_frame(c) != 0) {
        c->api->log(c->api->priv, OA_LOG_WARN, "oa-shot: video first frame failed");
        shot_video_finish(c, 0);
        return;
    }
    c->shot_left = want_frames - 1;
    if (c->shot_left <= 0) {
        shot_video_finish(c, 1);
        return;
    }
    c->shot_timer = c->api->timer_add(c->api->priv, 0, 1000 / want_fps, shot_video_tick, c);
    if (!c->shot_timer) {
        c->api->log(c->api->priv, OA_LOG_WARN, "oa-shot: video timer failed");
        shot_video_finish(c, 0);
        return;
    }
    c->api->log(c->api->priv, OA_LOG_INFO,
                "oa-shot: video started %s (%dx%d, %d frames @%dfps, %d keys)", path, ow, oh,
                want_frames, want_fps, nkeys);
}

/* ---- Boot screen (upstream boot.js): script in common/boot_screen,
 * painted here with engine primitives (fill/blit/text canvas). Any
 * key skips into the fade; the clock holds on the network probe. ---- */

static void boot_rect(struct ctx *c, int x, int y, int w, int h,
                      int r, int g, int b, int alpha)
{
    if (w <= 0 || h <= 0)
        return;
    if (alpha >= 255 || !c->d->blit_scaled) {
        c->d->fill(x, y, w, h, r, g, b);
        return;
    }
    unsigned char px[4] = { (uint8_t)r, (uint8_t)g, (uint8_t)b,
                            (uint8_t)(alpha < 0 ? 0 : alpha) };
    if (c->d->blit_scaled(x, y, w, h, 1, 1, px) != 0)
        c->d->fill(x, y, w, h, r, g, b);
}

/* Draw one text segment at the boot permille; returns scaled advance. */
static int boot_seg(struct ctx *c, int x, int y, const struct oa_bitmap_font *font,
                    const char *s, const int col[3], int permille, int alpha, int W)
{
    int adv = text_width(font, s) * permille / 1000;
    if (s[0])
        text_at_p(c, x, y, font, s, col[0], col[1], col[2], W - x, permille, alpha);
    return adv;
}

static void boot_blocks(struct ctx *c, int x, int y, const char *row,
                        int cell_w, int cell_h, int split, const int col_a[3],
                        const int col_b[3], int alpha, int expand)
{
    for (int i = 0; row[i]; i++) {
        if (row[i] != '#')
            continue;
        const int *col = (split < 0 || i < split) ? col_a : col_b;
        boot_rect(c, x + i * cell_w - expand, y - expand,
                  cell_w + 2 * expand, cell_h + 2 * expand,
                  col[0], col[1], col[2], alpha);
    }
}

/* Upstream bootFx glow: box-shadow 0 0 0.45em <block color>. Two
 * expanded translucent passes approximate the blur falloff. */
static void boot_blocks_glow(struct ctx *c, int x, int y, const char *row,
                             int cell_w, int cell_h, int split,
                             const int col_a[3], const int col_b[3],
                             int alpha, int glow_r)
{
    if (glow_r < 2 || alpha <= 0)
        return;
    boot_blocks(c, x, y, row, cell_w, cell_h, split, col_a, col_b,
                alpha * 55 / 255, glow_r);
    boot_blocks(c, x, y, row, cell_w, cell_h, split, col_a, col_b,
                alpha * 100 / 255, glow_r / 2);
}

static void paint_boot(struct ctx *c, int W, int H, int alpha, int ms)
{
    const struct om_theme *t = theme_of(c);
    const struct oa_bitmap_font *font = small_font(c);
    int h0 = 0;
    if (!font || oa_bitmap_font_height(font, &h0) || h0 < 1)
        return;
    /* Upstream size: min(w*0.86/(72*0.6), h/30/1.35) px font size. */
    int adv1 = text_width(font, "x");
    if (adv1 < 1)
        adv1 = h0 * 3 / 5;
    float target = (float)W * 0.86f / (72.0f * 0.6f);
    float by_h = (float)H / 30.0f / 1.35f;
    if (by_h < target)
        target = by_h;
    if (target < 4.0f)
        target = 4.0f;
    int permille = (int)(target * 1000.0f / (float)h0);
    int permille_w = (int)(target * 0.6f * 1000.0f / (float)adv1);
    if (permille_w < permille)
        permille = permille_w;
    if (permille < 200)
        permille = 200;
    if (permille > 4000)
        permille = 4000;
    int font_px = h0 * permille / 1000;
    if (font_px < 4)
        font_px = 4;
    int line_h = font_px * 135 / 100;
    int logo_step = font_px * 120 / 100;
    int cell = adv1 * permille / 1000;
    if (cell < 2)
        cell = 2;
    /* Block rows are contiguous (cell height = row pitch): any
     * shorter cell leaves visible gaps between wordmark rows. */
    int block_h = logo_step;
    if (block_h < 2)
        block_h = 2;
    int x0 = W * 7 / 100, y0 = H * 7 / 100;

    if (alpha >= 255 && ms < OA_BOOT_CRT_MS) {
        /* CRT power-on: bright line grows, then opens with a flash. */
        float p = oa_boot_crt(ms);
        if (p < 0.5f) {
            float q = p / 0.5f;
            int w = (int)((float)W * q * q);
            c->d->fill(0, 0, W, H, 0, 0, 0);
            boot_rect(c, (W - w) / 2, (H - 3) / 2, w, 3, 255, 255, 255, 255);
        } else {
            float q2 = (p - 0.5f) / 0.5f;
            float ease = 1.0f - (1.0f - q2) * (1.0f - q2);
            int flash = (int)(0.55f * (1.0f - q2) * 100.0f);
            int fr = mix(t->bg[0], 255, flash), fg = mix(t->bg[1], 255, flash),
                fb = mix(t->bg[2], 255, flash);
            int hh = (int)((float)H * ease);
            if (hh < 3)
                hh = 3;
            c->d->fill(0, 0, W, H, fr, fg, fb);
            c->d->fill(0, (H - hh) / 2, W, hh, t->bg[0], t->bg[1], t->bg[2]);
        }
        return;
    }

    if (alpha >= 255 && c->boot_bg) {
        /* Pre-rendered bg + scanlines: one blit instead of 360 row fills
         * (per-row blits at 30fps starved the loop on-TV, acc19). */
        c->d->blit(0, 0, W, H, c->boot_bg);
    } else {
        boot_rect(c, 0, 0, W, H, t->bg[0], t->bg[1], t->bg[2], alpha);
    }
    if (alpha >= 255 && oa_boot_flickering(&c->boot, ms))
        return; /* dark half of the post-BIOS flicker: blank text */

    const oa_boot_line *vis[OA_BOOT_MAX_LINES];
    int nvis = oa_boot_visible(&c->boot, ms, vis, OA_BOOT_MAX_LINES);
    int y = y0;
    for (int i = 0; i < nvis; i++) {
        const oa_boot_line *l = vis[i];
        int step = l->kind == OA_BOOT_LOGO ? logo_step : line_h;
        switch (l->kind) {
        case OA_BOOT_BLANK:
            break;
        case OA_BOOT_POST:
            boot_seg(c, x0, y, font, l->text, t->dim, permille, alpha, W);
            break;
        case OA_BOOT_MEMTEST: {
            char buf[96];
            oa_boot_mem_text(l, ms, buf, sizeof buf);
            boot_seg(c, x0, y, font, buf, t->fg, permille, alpha, W);
            break;
        }
        case OA_BOOT_TITLE:
            boot_seg(c, x0, y, font, l->text, t->accent, permille, alpha, W);
            break;
        case OA_BOOT_INFO:
            boot_seg(c, x0, y, font, l->text, t->fg, permille, alpha, W);
            break;
        case OA_BOOT_OK: {
            int x = x0;
            if (oa_boot_spinning(l, ms)) {
                char tail[96];
                snprintf(tail, sizeof tail, "] A start job is running for %s", l->detail);
                x += boot_seg(c, x, y, font, "[", t->fg, permille, alpha, W);
                x += boot_seg(c, x, y, font, oa_boot_spinner(ms - l->at), t->red,
                              permille, alpha, W);
                boot_seg(c, x, y, font, tail, t->fg, permille, alpha, W);
            } else if (oa_boot_done_ok(l)) {
                char tail[96];
                snprintf(tail, sizeof tail, "  ] %s", oa_boot_done_text(l));
                x += boot_seg(c, x, y, font, "[  ", t->fg, permille, alpha, W);
                x += boot_seg(c, x, y, font, "OK", t->green, permille, alpha, W);
                boot_seg(c, x, y, font, tail, t->fg, permille, alpha, W);
            } else {
                char tail[96];
                snprintf(tail, sizeof tail, " ] %s", oa_boot_done_text(l));
                x += boot_seg(c, x, y, font, "[ ", t->fg, permille, alpha, W);
                x += boot_seg(c, x, y, font, "WARN", t->yellow, permille, alpha, W);
                boot_seg(c, x, y, font, tail, t->fg, permille, alpha, W);
            }
            break;
        }
        case OA_BOOT_PROMPT: {
            int x = x0;
            int typed = oa_boot_typed_chars(l, ms);
            int dlen = (int)strlen(l->detail);
            char done[OA_BOOT_TEXT_MAX + 1];
            if (typed > dlen)
                typed = dlen;
            memcpy(done, l->detail, (size_t)typed);
            done[typed] = '\0';
            x += boot_seg(c, x, y, font, l->text, t->green, permille, alpha, W);
            x += boot_seg(c, x, y, font, done, t->bright, permille, alpha, W);
            int cursor = typed < dlen ||
                         (i == nvis - 1 && (ms / 400) % 2 == 0);
            if (cursor)
                boot_rect(c, x + 1, y + 1, cell * 3 / 5, font_px,
                          t->fg[0], t->fg[1], t->fg[2], alpha);
            break;
        }
        case OA_BOOT_LOGO: {
            int glow_r = font_px * 45 / 100; /* upstream 0.45em */
            boot_blocks_glow(c, x0, y, l->text, cell, block_h,
                             c->boot.logo_split, t->accent, t->accent2,
                             alpha, glow_r);
            boot_blocks(c, x0, y, l->text, cell, block_h, c->boot.logo_split,
                        t->accent, t->accent2, alpha, 0);
            break;
        }
        default:
            break;
        }
        y += step;
    }

    if (ms < c->boot.bios_end) {
        /* OTV badge, top right, during the BIOS phase. */
        char rows[5][80];
        int bw = 0;
        oa_boot_block_rows("OTV", rows);
        bw = (int)strlen(rows[0]);
        for (int r = 0; r < 5; r++) {
            int bx = W - x0 - bw * cell, by = y0 + r * logo_step;
            boot_blocks_glow(c, bx, by, rows[r], cell, block_h, -1,
                             t->accent, t->accent, alpha, font_px * 45 / 100);
            boot_blocks(c, bx, by, rows[r], cell, block_h, -1,
                        t->accent, t->accent, alpha, 0);
        }
    }
    /* Scanlines are baked into boot_bg (alpha>=255 path above); the
     * alpha fade path skips them, like upstream's fading overlay. */
}

/* While the input list is open (Sources screen, not yet viewing
 * the picked source), hold source acquisition: no relatch/retry
 * refetches behind the picker. Released on select (external
 * viewing) or on leaving the list; synchronous selects acquire
 * through change_input regardless. */
static void source_acquire_hold_sync(struct ctx *c)
{
    int want = (c->screen == SCREEN_SOURCES && !c->source_external) ? 1 : 0;
    const oa_source_iface *src;

    if (want == c->acquire_held)
        return;
    src = c->api->lookup(c->api->priv, OA_SVC_SOURCE, 5);
    if (src && src->set_acquire_hold)
        (void)src->set_acquire_hold(want);
    if (src && c->api->release)
        c->api->release(c->api->priv, OA_SVC_SOURCE);
    c->acquire_held = want;
}

static void paint(struct ctx *c)
{
    const oa_ui_engine_iface *d = c ? c->d : NULL;
    int W = 0, H = 0;
    if (!c || !d || !c->active || !c->state || c->suspended)
        return;
    if (c->net_mode)
        return; /* display/scaler suspended underneath us */
    source_acquire_hold_sync(c);
    if (c->shot_active)
        return; /* off-screen shot sequence: presents fully suppressed */
    if (c->panel_yield)
        return; /* Cobalt owns fb1 (EGL): no fb1 presents from us */
    if (!c->boot_active && !c->boot_entered_once && !c->have_saved &&
        oa_boot_should_play(boot_mode_of(c), 0)) {
        /* First paint after activation (the engine may paint before
         * enter()): start here so frame 0 is already the boot screen,
         * never a flash of home. */
        c->boot_entered_once = 1;
        boot_start(c);
        return;
    }
    if (c->boot_active) {
        if (d->info(&W, &H, NULL, NULL) != 0 || W <= 0 || H <= 0)
            return;
        if (c->boot_fading) {
            uint64_t now = now_ms_of(c);
            float p = (float)(now - c->boot_fade_ms) / (float)OA_BOOT_FADE_MS;
            int alpha;
            if (p < 0.0f)
                p = 0.0f;
            if (p > 1.0f)
                p = 1.0f;
            float lat = 1.0f - p;
            alpha = (int)(255.0f * lat * lat * lat + 0.5f); /* ease-out */
            paint_frame(c, OA_PAINT_NONE, NULL, 0);
            paint_boot(c, W, H, alpha, c->boot.end_at);
        } else {
            uint64_t now = now_ms_of(c);
            int real_ms = (int)(now - c->boot_start_ms);
            int ms = oa_boot_clock(&c->boot, real_ms < 0 ? 0 : real_ms);
            paint_boot(c, W, H, 255, ms);
        }
        (void)d->present();
        return;
    }
    {
        uint64_t pt0 = now_ms_of(c);
        paint_frame(c, OA_UI_TARGET_PANEL, NULL, 0);
        uint64_t pdt = now_ms_of(c) - pt0;
        if (pdt > 120 && pt0 - c->slow_paint_last_ms >= 5000) {
            c->api->log(c->api->priv, OA_LOG_WARN,
                        "paint took %llu ms screen=%d zone=%d",
                        (unsigned long long)pdt, c->screen, c->zone);
            c->slow_paint_last_ms = pt0;
        }
    }
}

/* The net probe must never transact on the loop thread: is_up
 * reaches the BWL HAL, whose transact can block for tens of seconds
 * when privserver is wedged (acc23 reload starved the supervisor
 * heartbeat). A detached thread does the one lookup; the boot clock
 * only reads the cached result (down until the probe lands). */
static int boot_probe(void *ud, const char *key, int timed_out, int *ok,
                      char *text, size_t cap)
{
    struct ctx *c = ud;
    if (!strcmp(key, "pc")) {
        *ok = 1;
        snprintf(text, cap, "Started omarchy-link.service (no PC paired yet).");
        return 1;
    }
    if (!strcmp(key, "net")) {
        if (c && c->boot_net_state && c->boot_net_state[1] && c->boot_net_state[0]) {
            *ok = 1;
            snprintf(text, cap, "Network online.");
            return 1;
        }
        if (timed_out) {
            *ok = 0;
            snprintf(text, cap, "Network Manager: no connection yet.");
            return 1;
        }
        return 0;
    }
    return 0;
}

struct boot_net_probe {
    const oa_host_api *api;
    volatile int *state; /* [0]=up [1]=done; owned by ctx, never freed */
};

static void *boot_net_thread(void *v)
{
    struct boot_net_probe *p = v;
    const oa_network_iface *net =
        p->api ? p->api->lookup(p->api->priv, OA_SVC_NETWORK, 2) : NULL;
    int up = 0, have = 0;
    if (net) {
        have = net->is_up(&up) == 0;
        p->api->release(p->api->priv, OA_SVC_NETWORK);
    }
    p->state[0] = have && up;
    p->state[1] = 1;
    free(p);
    return NULL;
}

static void boot_query_net_async(struct ctx *c)
{
    volatile int *state = calloc(2, sizeof *state);
    struct boot_net_probe *p = malloc(sizeof *p);
    pthread_t th;
    c->boot_net_state = state;
    if (!state || !p) {
        free(p);
        if (state)
            state[1] = 1; /* down */
        return;
    }
    p->api = c->api;
    p->state = state;
    if (pthread_create(&th, NULL, boot_net_thread, p) != 0) {
        free(p);
        state[1] = 1; /* down */
        return;
    }
    pthread_detach(th);
}

static void boot_finish(struct ctx *c)
{
    if (c->boot_timer) {
        c->api->timer_del(c->api->priv, c->boot_timer);
        c->boot_timer = 0;
    }
    free(c->boot_bg);
    c->boot_bg = NULL;
    c->boot_active = 0;
    c->boot_fading = 0;
    {
        char b[32];
        resolved_wp_name(c, b, sizeof b);
        intro_try_start(c, b); /* theme-load intro after the boot */
        c->api->log(c->api->priv, OA_LOG_INFO,
                    "boot_finish: intro=%p playing=%d asset=%s resolved=%s",
                    (void *)c->intro,
                    c->intro ? oa_wp_intro_playing(c->intro) : 0,
                    c->intro_asset, b);
    }
    paint(c);
}

static void boot_tick_body(struct ctx *c)
{
    uint64_t now = now_ms_of(c);
    if (c->boot_fading) {
        if (now - c->boot_fade_ms >= OA_BOOT_FADE_MS) {
            boot_finish(c);
            return;
        }
        paint(c);
        return;
    }
    int real_ms = (int)(now - c->boot_start_ms);
    int ms = oa_boot_clock(&c->boot, real_ms < 0 ? 0 : real_ms);
    if (real_ms > 20000)
        ms = c->boot.fade_at; /* hard cap: upstream worst case ~15 s */
    if (ms >= c->boot.fade_at) {
        c->boot_fading = 1;
        c->boot_fade_ms = now;
        paint(c);
        return;
    }
    /* Skip repaint when nothing visible changed (spinner frame,
     * typed chars, memtest bucket, cursor phase, line set). At slow
     * frame times this keeps the loop idle between real changes
     * instead of saturating it with identical 100 ms repaints. */
    {
        const oa_boot_line *vis[OA_BOOT_MAX_LINES];
        int nvis = oa_boot_visible(&c->boot, ms, vis, OA_BOOT_MAX_LINES);
        unsigned sig = (unsigned)nvis * 2654435761u ^ (unsigned)(ms / 50);
        for (int i = 0; i < nvis; i++) {
            const oa_boot_line *l = vis[i];
            if (oa_boot_spinning(l, ms))
                sig = sig * 131u + (unsigned)((ms - l->at) / 60 + 1);
            else if (l->kind == OA_BOOT_PROMPT)
                sig = sig * 131u + (unsigned)oa_boot_typed_chars(l, ms);
            else if (l->kind == OA_BOOT_MEMTEST) {
                char mb[96];
                oa_boot_mem_text(l, ms, mb, sizeof mb);
                sig = sig * 131u + (unsigned)atoi(mb + 18);
            }
        }
        if (sig == c->boot_sig)
            return;
        c->boot_sig = sig;
    }
    paint(c);
}

/* Tick wrapper: if a frame overruns its budget on slow hardware,
 * back the tick off to 100 ms instead of starving the loop (the
 * acc19 on-TV supervisor fallback). The first frame pays one-off
 * costs (lazy EGL worker start ~600 ms with the EGL renderer), so
 * fast frames afterwards restore the 33 ms tick instead of staying
 * slowed for the whole boot splash. */
static void boot_tick(void *ud)
{
    struct ctx *c = ud;
    if (!c || !c->active || c->suspended || !c->boot_active)
        return;
    uint64_t t0 = now_ms_of(c);
    boot_tick_body(c);
    uint64_t dt = now_ms_of(c) - t0;
    if (!c->boot_active || !c->boot_timer)
        return;
    if (dt > 120 && c->boot_tick_ms < 100) {
        if (!c->boot_slow_logged) {
            c->api->log(c->api->priv, OA_LOG_WARN,
                        "boot frame took %llu ms; tick slowed to 100ms",
                        (unsigned long long)dt);
            c->boot_slow_logged = 1;
        }
        c->api->timer_del(c->api->priv, c->boot_timer);
        c->boot_timer = c->api->timer_add(c->api->priv, 100, 100, boot_tick, c);
        if (!c->boot_timer) {
            boot_finish(c);
            return;
        }
        c->boot_tick_ms = 100;
        c->boot_fast_frames = 0;
    } else if (dt <= 120 && c->boot_tick_ms >= 100) {
        if (++c->boot_fast_frames >= 5) {
            c->api->timer_del(c->api->priv, c->boot_timer);
            c->boot_timer = c->api->timer_add(c->api->priv, 33, 33, boot_tick, c);
            if (!c->boot_timer) {
                boot_finish(c);
                return;
            }
            c->boot_tick_ms = 33;
            c->boot_fast_frames = 0;
            c->boot_slow_logged = 0;
            c->api->log(c->api->priv, OA_LOG_INFO,
                        "boot tick restored to 33ms after fast frames");
        }
    } else if (dt > 120) {
        c->boot_fast_frames = 0;
    }
}

static void boot_skip(struct ctx *c)
{
    if (!c->boot_active || c->boot_fading)
        return;
    c->boot_fading = 1;
    c->boot_fade_ms = now_ms_of(c);
    paint(c);
}

static int boot_ram_mb(void)
{
    FILE *f = fopen("/proc/meminfo", "r");
    if (!f)
        return 0;
    char line[64];
    int mb = 0;
    while (fgets(line, sizeof line, f)) {
        long kb = 0;
        if (sscanf(line, "MemTotal: %ld kB", &kb) == 1) {
            mb = (int)(kb / 1024);
            break;
        }
    }
    fclose(f);
    return mb;
}

static void boot_start(struct ctx *c)
{
    int W = 0, H = 0;
    if (!c->d || c->d->info(&W, &H, NULL, NULL) != 0)
        return;
    char display[32];
    snprintf(display, sizeof display, "%dx%d", W, H);
    oa_boot_opts o;
    memset(&o, 0, sizeof o);
    o.version = "0.3"; /* module version, as on About */
    o.theme = THEMES[c->theme].name;
    o.model = "TELEFUNKEN D65U546A";
    o.ram_mb = boot_ram_mb();
    o.display = display;
    o.apps = c->app_total > 0 ? c->app_total : -1;
    o.user = "user";
    o.host = "omarchy";
    o.probe = boot_probe;
    o.probe_ud = c;
    boot_query_net_async(c);
    oa_boot_build(&c->boot, &o);
    /* Pre-render bg + scanlines once (one blit per frame on-TV). */
    free(c->boot_bg);
    c->boot_bg = NULL;
    c->boot_slow_logged = 0;
    c->boot_tick_ms = 33;
    c->boot_fast_frames = 0;
    c->boot_sig = 0;
    {
        const struct om_theme *t = theme_of(c);
        size_t npx = (size_t)W * (size_t)H;
        unsigned char *bg = malloc(npx * 4);
        if (bg) {
            for (int yy = 0; yy < H; yy++) {
                int r = t->bg[0], g = t->bg[1], b = t->bg[2];
                if (yy % 3 == 2) { /* scanline: 22% black overlay */
                    r = r * 78 / 100;
                    g = g * 78 / 100;
                    b = b * 78 / 100;
                }
                unsigned char *row = bg + (size_t)yy * (size_t)W * 4;
                for (int xx = 0; xx < W; xx++) {
                    row[xx * 4 + 0] = (unsigned char)r;
                    row[xx * 4 + 1] = (unsigned char)g;
                    row[xx * 4 + 2] = (unsigned char)b;
                    row[xx * 4 + 3] = 255;
                }
            }
            c->boot_bg = bg;
        }
    }
    c->boot_start_ms = now_ms_of(c);
    c->boot_fading = 0;
    c->boot_active = 1;
    if (c->boot_timer)
        c->api->timer_del(c->api->priv, c->boot_timer);
    c->boot_timer = c->api->timer_add(c->api->priv, 0, 33, boot_tick, c);
    if (!c->boot_timer) {
        /* No timer: never strand the UI on the boot frame. */
        boot_finish(c);
        return;
    }
    paint(c);
}

static int enter(void *ud)
{
    struct ctx *c = ud;
    if (!c || !c->active) return 0;
    if (c->lua)
        (void)c->lua->call("enter", "omarchy", 0, NULL);
    {
        uint64_t now = now_ms_of(c);
        /* Reload handoff (have_saved) is a warm resume, not a cold
         * boot: never replay the boot screen/intro for it. */
        int reason = (c->boot_entered_once || c->have_saved) ? 1 : 0;
        int gap = c->boot_hidden_ms && now >= c->boot_hidden_ms &&
                  now - c->boot_hidden_ms >= 60000;
        if (oa_boot_should_play(boot_mode_of(c), reason) &&
            (reason == 0 || gap)) {
            c->boot_entered_once = 1;
            boot_start(c);
            return 0;
        }
        c->boot_entered_once = 1;
    }
    paint(ud);
    return 0;
}

static void leave(void *ud)
{
    struct ctx *c = ud;
    if (!c || !c->active) return;
    if (c->lua)
        (void)c->lua->call("leave", "omarchy", 0, NULL);
    c->boot_hidden_ms = now_ms_of(c);
    if (c->boot_timer) {
        c->api->timer_del(c->api->priv, c->boot_timer);
        c->boot_timer = 0;
    }
    free(c->boot_bg);
    c->boot_bg = NULL;
    c->boot_active = 0;
    c->boot_fading = 0;
    if (c->fade_timer) {
        c->api->timer_del(c->api->priv, c->fade_timer);
        c->fade_timer = 0;
    }
    c->fade_active = 0;
    intro_stop(c);
}

static void skin_paint(void *ud)
{
    paint(ud);
}

static void emit_action(struct ctx *c, uint8_t kind, int index, const char *name)
{
    /* Cinemarchy is a native fullscreen screen, not a spawned helper:
     * its drawer tile opens it directly instead of app_launch. */
    if (kind == OA_ACTION_SELECT && name && !strcmp(name, "Cinemarchy")) {
        cine_open(c);
        return;
    }
    oa_action_event act;
    memset(&act, 0, sizeof act);
    act.kind = kind;
    act.index = (uint8_t)index;
    act.name = name;
    c->api->log(c->api->priv, OA_LOG_INFO, "action kind=%u index=%d name=%s",
                (unsigned)kind, index, name ? name : "-");
    c->api->emit(c->api->priv, OA_TOPIC_ACTION, &act);
}

static void go_content(struct ctx *c)
{
    c->zone = ZONE_CONTENT;
    paint(c);
}

/* --- Long-press OK (reference pressOk/openTileMenu/startMove) --- */
static int is_ok_id(int id) { return id == 53 || id == 0x8a; }
static int is_back_id(int id) { return id == 10 || id == 37 || id == 48; }

static void press_cancel_timer(struct ctx *c)
{
    if (c->long_timer) {
        c->api->timer_del(c->api->priv, c->long_timer);
        c->long_timer = 0;
    }
}

/* Transient press/menu/arrange state does not survive a lifecycle
 * transition; the saved order/hidden lists (state blob) do. */
static void press_clear_transient(struct ctx *c)
{
    press_cancel_timer(c);
    c->press_active = 0;
    c->press_opened = 0;
    c->menu_open = 0;
    c->lm_open = 0;
    saver_set(c, 0);
    c->arrange = 0;
}

static void long_press_fire(void *ud)
{
    struct ctx *c = ud;
    if (!c) return;
    c->long_timer = 0;
    if (!c->active || c->suspended || !c->press_active) return;
    c->press_opened = 1;
    /* The reference opens Walker for the TV tile on release; the
     * native shell has no Walker, so a held TV press is inert. */
    if (c->press_kind == DOCK_TV) return;
    c->menu_open = 1;
    c->menu_sel = 0;
    c->menu_origin = c->press_origin;
    snprintf(c->menu_title, sizeof c->menu_title, "%s", c->press_name);
    c->api->log(c->api->priv, OA_LOG_INFO, "tile menu: %s", c->menu_title);
    paint(c);
}

/* Tracked-press launch on release (short press). Captured by name so a
 * focus move during the hold cannot retarget the launch. */
static void press_activate(struct ctx *c)
{
    int idx = -1;
    for (int i = 0; i < c->app_n; i++)
        if (!strncmp(c->apps[i], c->press_name, sizeof c->press_name)) {
            idx = i; break;
        }
    if (c->press_origin == 0 && c->press_kind == DOCK_TV) {
        activate_tv(c);
        return;
    }
    if (idx < 0) return;
    emit_action(c, OA_ACTION_SELECT, idx, c->apps[idx]);
}

/* Eligible tiles for a tracked press: TV/app dock entries on Home and
 * real visible app tiles on the Apps screen (pseudo-tiles excluded). */
static int press_target(struct ctx *c, int *origin, int *kind,
                        char *name, size_t cap)
{
    if (!c || c->zone != ZONE_CONTENT || c->menu_open || c->arrange)
        return 0;
    if (c->screen == SCREEN_HOME) {
        if (c->focus < 0 || c->focus >= c->dock_n) return 0;
        const struct dock_entry *e = &c->dock[c->focus];
        if (e->kind != DOCK_TV && e->kind != DOCK_APP) return 0;
        *origin = 0;
        *kind = e->kind;
        snprintf(name, cap, "%s", e->name);
        return 1;
    }
    if (c->screen == SCREEN_APPS && !c->show_hidden) {
        int idx = display_tile_apps_idx(c, c->app_focus);
        if (idx < 0) return 0;
        *origin = 1;
        *kind = DOCK_APP;
        snprintf(name, cap, "%s", c->apps[idx]);
        return 1;
    }
    return 0;
}

static void hide_app_named(struct ctx *c, const char *name, int origin)
{
    if (!c->state || !name || !name[0]) return;
    if (app_is_hidden(c, name)) return;
    int n = state_count(c->state->hidden_n);
    if (n >= OA_OMARCHY_ORDER_MAX) {
        c->api->log(c->api->priv, OA_LOG_WARN,
                    "tile menu: hidden list full, cannot hide %s", name);
        return;
    }
    snprintf(c->state->hidden[n], sizeof c->state->hidden[n], "%s", name);
    c->state->hidden_n = n + 1;
    c->api->log(c->api->priv, OA_LOG_INFO, "app hidden: %s", name);
    if (origin == 1) {
        int tiles = display_tile_count(c);
        if (c->app_focus >= tiles) c->app_focus = tiles > 0 ? tiles - 1 : 0;
    } else {
        dock_build(c);
        if (c->focus >= c->dock_n) c->focus = c->dock_n > 0 ? c->dock_n - 1 : 0;
    }
}

static void start_arrange(struct ctx *c)
{
    if (!c->state) return;
    snprintf(c->arrange_name, sizeof c->arrange_name, "%s", c->menu_title);
    c->arrange_origin = c->menu_origin;
    c->snap_order_n = state_count(c->state->order_n);
    for (int i = 0; i < c->snap_order_n; i++)
        snprintf(c->snap_order[i], sizeof c->snap_order[i], "%s",
                 c->state->order[i]);
    c->snap_focus = c->arrange_origin == 1 ? c->app_focus : c->focus;
    /* Pin the current order (reference startMove). */
    apps_apply_order(c);
    int n = 0;
    for (int i = 0; i < c->app_n && n < OA_OMARCHY_ORDER_MAX; i++)
        snprintf(c->state->order[n++], sizeof c->state->order[n], "%s",
                 c->apps[i]);
    c->state->order_n = n;
    c->arrange = 1;
    c->api->log(c->api->priv, OA_LOG_INFO, "arrange start: %s",
                c->arrange_name);
}

static void finish_arrange(struct ctx *c, int save)
{
    if (!c->state) { c->arrange = 0; return; }
    if (!save) {
        for (int i = 0; i < c->snap_order_n; i++)
            snprintf(c->state->order[i], sizeof c->state->order[i], "%s",
                     c->snap_order[i]);
        c->state->order_n = c->snap_order_n;
    }
    c->arrange = 0;
    apps_apply_order(c);
    if (!save) {
        if (c->arrange_origin == 1) c->app_focus = c->snap_focus;
        else c->focus = c->snap_focus;
    }
    if (c->arrange_origin == 1) {
        int tiles = display_tile_count(c);
        if (c->app_focus >= tiles) c->app_focus = tiles > 0 ? tiles - 1 : 0;
        if (c->app_focus < 0) c->app_focus = 0;
    } else {
        dock_build(c);
        if (c->focus >= c->dock_n) c->focus = c->dock_n > 0 ? c->dock_n - 1 : 0;
        if (c->focus < 0) c->focus = 0;
    }
    c->api->log(c->api->priv, OA_LOG_INFO, "%s: %s",
                save ? "arrange save" : "arrange cancel", c->arrange_name);
    paint(c);
}

/* Reference moveBy: splice the moving name in the pinned order around
 * the visible anchor; hidden apps keep their order slots. */
static void move_by(struct ctx *c, int delta)
{
    if (!c->arrange || !c->state) return;
    int vis[APP_ROWS], nv = 0, from = -1;
    for (int i = 0; i < c->app_n; i++)
        if (!app_is_hidden(c, c->apps[i])) vis[nv++] = i;
    for (int v = 0; v < nv; v++)
        if (!strncmp(c->apps[vis[v]], c->arrange_name,
                     sizeof c->arrange_name)) from = v;
    if (from < 0 || nv == 0) return;
    int to = from + delta;
    if (to < 0) to = 0;
    if (to > nv - 1) to = nv - 1;
    if (to == from) return;
    int on = state_count(c->state->order_n);
    int oi = -1;
    for (int i = 0; i < on; i++)
        if (!strncmp(c->state->order[i], c->arrange_name,
                     sizeof c->arrange_name)) oi = i;
    if (oi < 0) return;
    char moving[64];
    snprintf(moving, sizeof moving, "%s", c->arrange_name);
    for (int i = oi; i + 1 < on; i++)
        memmove(c->state->order[i], c->state->order[i + 1],
                sizeof c->state->order[i]);
    on--;
    int anchor = -1;
    const char *anchor_name = c->apps[vis[to]];
    for (int i = 0; i < on; i++)
        if (!strncmp(c->state->order[i], anchor_name, 64)) anchor = i;
    if (anchor < 0) {
        /* Pinned order lost the anchor; restore the moving slot. */
        for (int i = on; i > oi; i--)
            memmove(c->state->order[i], c->state->order[i - 1],
                    sizeof c->state->order[i]);
        snprintf(c->state->order[oi], sizeof c->state->order[oi], "%s",
                 moving);
        c->state->order_n = on + 1;
        return;
    }
    int at = to > from ? anchor + 1 : anchor;
    if (at > on) at = on;
    for (int i = on; i > at; i--)
        memmove(c->state->order[i], c->state->order[i - 1],
                sizeof c->state->order[i]);
    snprintf(c->state->order[at], sizeof c->state->order[at], "%s", moving);
    c->state->order_n = on + 1;
    apps_apply_order(c);
    if (c->arrange_origin == 1) {
        c->app_focus = to;
    } else {
        dock_build(c);
        for (int d = 0; d < c->dock_n; d++)
            if (c->dock[d].kind == DOCK_APP &&
                !strncmp(c->dock[d].name, c->arrange_name,
                         sizeof c->dock[d].name))
                c->focus = d;
    }
    paint(c);
}

static int menu_key(struct ctx *c, int id)
{
    if (id == 20) {                     /* Up: previous (wraps) */
        c->menu_sel = (c->menu_sel + 2) % 3;
        paint(c);
        return 0;
    }
    if (id == 19) {                     /* Down: next (wraps) */
        c->menu_sel = (c->menu_sel + 1) % 3;
        paint(c);
        return 0;
    }
    if (is_back_id(id)) {
        c->menu_open = 0;
        paint(c);
        return 0;
    }
    if (is_ok_id(id)) {
        int choice = c->menu_sel, origin = c->menu_origin;
        char name[64];
        snprintf(name, sizeof name, "%s", c->menu_title);
        c->menu_open = 0;
        if (choice == 0) {
            c->menu_origin = origin;
            start_arrange(c);
        } else if (choice == 1) {
            hide_app_named(c, name, origin);
        }
        paint(c);
        return 0;
    }
    return 0;
}

static void lm_add(struct ctx *c, const char *label, const char *right, int arg)
{
    if (c->lm_n >= (int)(sizeof c->lm_items / sizeof c->lm_items[0])) return;
    struct lm_item *it = &c->lm_items[c->lm_n++];
    snprintf(it->label, sizeof it->label, "%s", label);
    snprintf(it->right, sizeof it->right, "%s", right ? right : "");
    it->arg = arg;
}

static void lm_fill(struct ctx *c, int kind)
{
    c->lm_kind = kind;
    c->lm_n = 0;
    c->lm_sel = 0;
    if (kind == 0) {
        snprintf(c->lm_title, sizeof c->lm_title, "%s",
                 TR(c, "Omarchy Menu"));
        lm_add(c, TR(c, "Walker (app launcher)"), "›", 0);
        lm_add(c, TR(c, "Themes"), THEMES[c->theme].name, 1);
        lm_add(c, TR(c, "Wallpaper"), "›", 2);
        lm_add(c, TR(c, "Widgets (Lua)"), "›", 5);
        lm_add(c, TR(c, "Screensaver"), "›", 6);
        lm_add(c, TR(c, "All settings"), "›", 3);
        lm_add(c, TR(c, "About"), "›", 4);
    } else if (kind == 3) {
        /* Widget panes published by the Lua paint hook (lua/omarchy.lua). */
        snprintf(c->lm_title, sizeof c->lm_title, "%s",
                 TR(c, "Widgets (Lua)"));
        int n = c->lua && c->lua->pane_count ? c->lua->pane_count() : 0;
        for (int i = 0; i < n; i++) {
            oa_lua_pane p;
            if (!c->lua->pane_at || c->lua->pane_at(i, &p) != 0) continue;
            lm_add(c, p.title, "›", i);
        }
        if (!c->lm_n) lm_add(c, TR(c, "no Lua panes published"), "", -1);
    } else if (kind == 4) {
        oa_lua_pane p;
        memset(&p, 0, sizeof p);
        if (!c->lua || !c->lua->pane_at ||
            c->lua->pane_at(c->lm_detail, &p) != 0 ||
            p.title[0] == '\0') {
            lm_fill(c, 3);
            return;
        }
        snprintf(c->lm_title, sizeof c->lm_title, "%s", p.title);
        for (int i = 0; i < p.line_count; i++) {
            char label[48], right[24] = "";
            if (p.lines[i].label[0])
                snprintf(label, sizeof label, "%s", p.lines[i].label);
            else
                snprintf(label, sizeof label, "%s", p.lines[i].value);
            if (p.lines[i].label[0])
                snprintf(right, sizeof right, "%s", p.lines[i].value);
            lm_add(c, label, right, i);
        }
        if (!c->lm_n) lm_add(c, TR(c, "(empty pane)"), "", -1);
    } else if (kind == 1) {
        snprintf(c->lm_title, sizeof c->lm_title, "%s", TR(c, "Themes"));
        for (int i = 0; i < THEME_COUNT; i++)
            lm_add(c, THEMES[i].name, i == c->theme ? "✓" : "", i);
        c->lm_sel = c->theme;
    } else if (kind == 2) {
        snprintf(c->lm_title, sizeof c->lm_title, "%s", TR(c, "Wallpaper"));
        int pick = wp_pick_of(c);
        lm_add(c, TR(c, "Follow theme"), pick == -2 ? "✓" : "", -2);
        lm_add(c, TR(c, "Plain"), pick == -1 ? "✓" : "", -1);
        for (int i = 0; i < WP_COUNT; i++) {
            char label[48];
            snprintf(label, sizeof label, "%s · %s",
                     WALLPAPERS[i].theme, WALLPAPERS[i].name);
            lm_add(c, label, pick == i ? "✓" : "", i);
        }
        char dim[16];
        snprintf(dim, sizeof dim, "%d%%", wp_dim_of(c) * 25);
        lm_add(c, TR(c, "Wallpaper dimming"), dim, 100);
        c->lm_sel = pick == -2 ? 0 : pick == -1 ? 1 : 2 + pick;
    }
    if (c->lm_sel >= c->lm_n) c->lm_sel = c->lm_n > 0 ? c->lm_n - 1 : 0;
}

static void lm_open_list(struct ctx *c, int kind)
{
    lm_fill(c, kind);
    c->lm_open = 1;
    c->api->log(c->api->priv, OA_LOG_INFO, "list modal kind %d", kind);
    paint(c);
}

static void lm_goto(struct ctx *c, int screen)
{
    c->lm_open = 0;
    c->screen = screen;
    c->zone = ZONE_CONTENT;
    if (screen == SCREEN_APPS) apps_load(c);
    paint(c);
}

static int lm_key(struct ctx *c, int id)
{
    if (!c->lm_n) { c->lm_open = 0; paint(c); return 0; }
    if (id == 20) {                     /* Up */
        c->lm_sel = (c->lm_sel + c->lm_n - 1) % c->lm_n;
        paint(c);
        return 0;
    }
    if (id == 19) {                     /* Down */
        c->lm_sel = (c->lm_sel + 1) % c->lm_n;
        paint(c);
        return 0;
    }
    if (is_back_id(id)) {
        if (c->lm_kind == 4) {          /* detail -> widget list */
            lm_fill(c, 3);
            paint(c);
            return 0;
        }
        c->lm_open = 0;
        paint(c);
        return 0;
    }
    if (!is_ok_id(id)) return 0;
    int arg = c->lm_items[c->lm_sel].arg;
    switch (c->lm_kind) {
        case 0:
            switch (arg) {
                case 0:
                    lm_goto(c, SCREEN_APPS);
                    break; /* Walker */
                case 1:
                    lm_open_list(c, 1);
                    break; /* Themes */
                case 2:
                    lm_open_list(c, 2);
                    break; /* Wallpaper */
                case 5:
                    lm_open_list(c, 3);
                    break; /* Lua widgets */
                case 6:    /* Screensaver */
                    c->lm_open = 0;
                    saver_set(c, 1);
                    c->api->log(c->api->priv, OA_LOG_INFO, "saver on (menu)");
                    paint(c);
                    break;
                case 3:
                    lm_goto(c, SCREEN_SETTINGS);
                    break;
                default:
                    lm_goto(c, SCREEN_ABOUT);
                    break;
            }
            break;
        case 3: {
            if (arg >= 0) {
                c->lm_detail = arg;
                lm_fill(c, 4);
                paint(c);
            }
        } break;
        case 4: {
            /* OK on a pane line: play its action if it has one,
         * otherwise just close the detail view. */
            oa_lua_pane p;
            memset(&p, 0, sizeof p);
            int played = 0;
            if (c->lua && c->lua->pane_at && arg >= 0 && c->lua->pane_at(c->lm_detail, &p) == 0 &&
                arg < p.line_count && p.lines[arg].action[0]) {
                const char *act = p.lines[arg].action;
                if (!strncmp(act, "play:", 5)) {
                    stream_play(c, act + 5);
                    played = 1;
                } else if (!strncmp(act, "cine:", 5)) {
                    int s = cine_src_from_name(act + 5);
                    cine_open_src(c, s >= 0 ? s : CINE_SRC_LIVE);
                    played = 1;
                } else {
                    c->api->log(c->api->priv, OA_LOG_WARN, "ui_omarchy: unknown pane action '%s'",
                                act);
                }
            }
            if (!played)
                lm_fill(c, 3); /* OK closes detail */
            paint(c);
        } break;
        case 1: {
            set_theme(c, arg);
            c->api->log(c->api->priv, OA_LOG_INFO, "theme -> %s", THEMES[c->theme].name);
            c->lm_open = 0;
            paint(c);
        } break;
        default:
            if (arg == 100) {
                if (c->state)
                    c->state->wp_dim = (wp_dim_of(c) + 1) % WP_DIM_PERCENTS;
                c->api->log(c->api->priv, OA_LOG_INFO, "wallpaper dim %d%%", wp_dim_of(c) * 25);
                int sel = c->lm_sel;
                lm_fill(c, 2);
                c->lm_sel = sel < c->lm_n ? sel : c->lm_n - 1;
                paint(c);
            } else {
                if (c->state)
                    c->state->wp_pick = arg;
                c->api->log(c->api->priv, OA_LOG_INFO, "wallpaper pick %d", arg);
                c->lm_open = 0;
                paint(c);
            }
            break;
    }
    return 0;
}

static int arrange_key(struct ctx *c, int id)
{
    switch (id) {
        case 21:
            move_by(c, -1);
            break;
        case 22:
            move_by(c, 1);
            break;
        case 20:
            if (c->arrange_origin == 1)
                move_by(c, -APP_COLS);
            break;
        case 19:
            if (c->arrange_origin == 1)
                move_by(c, APP_COLS);
            break;
        default:
            if (is_ok_id(id))
                finish_arrange(c, 1);
            else if (is_back_id(id))
                finish_arrange(c, 0);
            break;
    }
    return 0;
}

/* Legacy (untracked) activation of an Apps-screen display tile. */
static int activate_display_tile(struct ctx *c, int tile)
{
    if (c->show_hidden) {
        int idx = display_tile_apps_idx(c, tile);
        if (idx >= 0) {
            char name[64];
            snprintf(name, sizeof name, "%s", c->apps[idx]);
            (void)app_unhide(c, name);
            c->api->log(c->api->priv, OA_LOG_INFO, "app shown: %s", name);
            if (!hidden_existing_count(c)) c->show_hidden = 0;
            int tiles = display_tile_count(c);
            if (c->app_focus >= tiles)
                c->app_focus = tiles > 0 ? tiles - 1 : 0;
            paint(c);
            return 0;
        }
        if (c->state) c->state->hidden_n = 0;
        c->show_hidden = 0;
        c->api->log(c->api->priv, OA_LOG_INFO, "all hidden apps shown");
        paint(c);
        return 0;
    }
    int idx = display_tile_apps_idx(c, tile);
    if (idx < 0) {
        c->show_hidden = 1;
        c->app_focus = 0;
        paint(c);
        return 0;
    }
    emit_action(c, OA_ACTION_SELECT, idx, c->apps[idx]);
    return 0;
}

static int activate_dock(struct ctx *c)
{
    if (c->focus < 0 || c->focus >= c->dock_n) return 0;
    const struct dock_entry *e = &c->dock[c->focus];
    switch (e->kind) {
    case DOCK_TV:
        activate_tv(c);
        return 0;
    case DOCK_APP:
        emit_action(c, OA_ACTION_SELECT, e->app, e->name);
        return 0;
    case DOCK_SOURCES: c->screen = SCREEN_SOURCES; break;
    case DOCK_APPS: c->screen = SCREEN_APPS; apps_load(c); break;
    case DOCK_SETTINGS: c->screen = SCREEN_SETTINGS; break;
    default: c->screen = SCREEN_ABOUT; break;
    }
    paint(c);
    return 0;
}

static int key_bar(struct ctx *c, int id)
{
    if (id == 21) {
        if (c->bar_focus > 0) { c->bar_focus--; paint(c); }
        return 0;
    }
    if (id == 22) {
        if (c->bar_focus < 5) { c->bar_focus++; paint(c); }
        return 0;
    }
    if (id == 10 || id == 37 || id == 48) {
        go_content(c);
        return 0;
    }
    if (id == 19 || id == 53 || id == 0x8a) {
        /* Logo button: reference activateBarItem(0) opens the Omarchy
         * menu (only on OK, not on Down). */
        if (c->bar_focus == 0 && (id == 53 || id == 0x8a)) {
            lm_open_list(c, 0);
            return 0;
        }
        c->screen = c->bar_focus == 0 ? SCREEN_HOME : c->bar_focus - 1;
        if (c->screen == SCREEN_APPS) apps_load(c);
        c->zone = ZONE_CONTENT;
        paint(c);
        return 0;
    }
    return 0;
}

static int key_home(struct ctx *c, int id)
{
    if (id == 20) {                 /* Up (ICE 0x20a) */
        c->zone = ZONE_BAR;
        c->bar_focus = c->screen + 1;
        paint(c);
        return 0;
    }
    if (id == 21) {                 /* Left */
        if (c->focus > 0) { c->focus--; paint(c); }
        return 0;
    }
    if (id == 22) {                 /* Right */
        if (c->focus + 1 < c->dock_n) { c->focus++; paint(c); }
        return 0;
    }
    if (id == 53 || id == 0x8a) {   /* Select */
        return activate_dock(c);
    }
    if (id == 10) {                 /* Exit: leave the launcher */
        emit_action(c, OA_ACTION_BACK, c->screen, NULL);
        return 0;
    }
    return 0;
}

/* Select an external source type and adopt its viewing state.
 * Returns 0 on success (flags + action emitted), rc otherwise. */
static int apply_source_type(struct ctx *c, int type, const char *name)
{
    const oa_source_iface *src =
        c->api->lookup(c->api->priv, OA_SVC_SOURCE, 1);
    if (!src) {
        c->api->log(c->api->priv, OA_LOG_WARN, "source: no VIN service");
        return -1;
    }
    int rc = src->select_type(type);
    c->api->release(c->api->priv, OA_SVC_SOURCE);
    if (rc == 0) {
        /* APM (30) is the internal apps source: launcher UI stays
         * up (no external plane). */
        c->source_external = (type != 0 && type != 30);
        c->tv_active = (type == 0);
        c->source_overlay_type = type;
        if (type == 29)
            miracast_start(c);
        else
            miracast_stop(c);
        emit_action(c, OA_ACTION_SOURCE, type, name);
    }
    return rc;
}

static int key_sources(struct ctx *c, int id)
{
    if (id == 10 || id == 37 || id == 48) {
        c->screen = SCREEN_HOME;
        c->zone = ZONE_CONTENT;
        paint(c);
        return 0;
    }
    if (id == 20 || id == 19 || id == 21 || id == 22) {
        int col = c->source_focus % SOURCE_COLS;
        int row = c->source_focus / SOURCE_COLS;
        if (id == 20 && row > 0) row--;
        else if (id == 19 && row < (SOURCE_ROWS - 1) / SOURCE_COLS) row++;
        else if (id == 21 && col > 0) col--;
        else if (id == 22 && col < SOURCE_COLS - 1) col++;
        else if (id == 20 && c->zone == ZONE_CONTENT) {
            c->zone = ZONE_BAR;
            c->bar_focus = c->screen + 1;
            paint(c);
            return 0;
        }
        int n = row * SOURCE_COLS + col;
        if (n >= 0 && n < SOURCE_ROWS && n != c->source_focus) {
            c->source_focus = n;
            paint(c);
        }
        return 0;
    }
    if ((id == 53 || id == 0x8a) && c->source_focus < SOURCE_ROWS) {
        int type = SOURCE_TYPES[c->source_focus];
        if (type < 0) {
            c->api->log(c->api->priv, OA_LOG_INFO,
                        "source: tile %s has no VIN slot",
                        SOURCE_NAMES[c->source_focus]);
            return 0;
        }
        int rc = apply_source_type(c, type, SOURCE_NAMES[c->source_focus]);
        if (rc == 0)
            paint(c);
        else
            c->api->log(c->api->priv, OA_LOG_INFO,
                        "source: type %d refused (%d)", type, rc);
        return 0;
    }
    return 0;
}

static int key_channels(struct ctx *c, int id)
{
    if (id == 10 || id == 37 || id == 48) {
        c->screen = SCREEN_HOME;
        c->zone = ZONE_CONTENT;
        paint(c);
        return 0;
    }
    struct om_chan_view v;
    if (chan_view_open(c, &v) != 0) {
        chan_view_close(c, &v);
        return 0;
    }
    if (v.count > 0 && (id == 19 || id == 20)) {
        if (c->channel_pick < 0)
            c->channel_pick = 0;
        if ((size_t)c->channel_pick >= v.count)
            c->channel_pick = (int)v.count - 1;
        c->channel_pick += id == 19 ? 1 : -1;
        if (c->channel_pick < 0)
            c->channel_pick = 0;
        if ((size_t)c->channel_pick >= v.count)
            c->channel_pick = (int)v.count - 1;
        paint(c);
    } else if (v.count > 0 && (id == 53 || id == 0x8a)) {
        struct om_chan_entry e;
        if (c->channel_pick >= 0 && (size_t)c->channel_pick < v.count &&
            chan_view_entry(&v, (size_t)c->channel_pick, &e) == 0) {
            c->channel_sel = c->channel_pick;
            c->screen = SCREEN_HOME;
            c->zone = ZONE_CONTENT;
            chan_apply(c, &e);
        }
    }
    chan_view_close(c, &v);
    return 0;
}

static int key_apps(struct ctx *c, int id)
{
    int tiles = display_tile_count(c);
    if (id == 10 || id == 37 || id == 48) {
        if (c->show_hidden) {
            c->show_hidden = 0;
            c->app_focus = 0;
        } else {
            c->screen = SCREEN_HOME;
            c->zone = ZONE_CONTENT;
        }
        paint(c);
        return 0;
    }
    if (id == 20 || id == 19 || id == 21 || id == 22) {
        if (!tiles) return 0;
        int n = c->app_focus;
        if (n < 0) n = 0;
        if (n >= tiles) n = tiles - 1;
        if (id == 21 && n > 0) n--;
        else if (id == 22 && n + 1 < tiles) n++;
        else if (id == 20) {
            if (n >= APP_COLS) n -= APP_COLS;
            else {
                c->zone = ZONE_BAR;
                c->bar_focus = c->screen + 1;
                paint(c);
                return 0;
            }
        }
        else if (id == 19 && n + APP_COLS < tiles) n += APP_COLS;
        else if (id == 19) n = tiles - 1;
        if (n != c->app_focus) {
            c->app_focus = n;
            paint(c);
        }
        return 0;
    }
    if ((id == 53 || id == 0x8a) && c->app_focus >= 0 &&
        c->app_focus < tiles) {
        return activate_display_tile(c, c->app_focus);
    }
    return 0;
}

static void failsafe_stock(struct ctx *c)
{
    char reply[128];
    reply[0] = '\0';
    int rc = c->api->control
        ? c->api->control(c->api->priv, "failsafe-stock", reply, sizeof reply)
        : -1;
    c->api->log(c->api->priv, OA_LOG_WARN,
                "ui_omarchy: failsafe to stock rc=%d reply=%s", rc, reply);
}

static void net_reactivate(struct ctx *c)
{
    char reply[256];
    reply[0] = '\0';
    int rc = c->api->control
        ? c->api->control(c->api->priv, "net-reactivate", reply, sizeof reply)
        : -1;
    c->api->log(c->api->priv, OA_LOG_INFO,
                "ui_omarchy: net-reactivate rc=%d reply=%s", rc, reply);
}

/**
 * @brief Run the miracast-reset control verb and forget our pid.
 * @param c Module ctx.
 */
static void miracast_reset(struct ctx *c)
{
    char reply[256];
    reply[0] = '\0';
    int rc = c->api->control
        ? c->api->control(c->api->priv, "miracast-reset", reply, sizeof reply)
        : -1;
    c->api->log(c->api->priv, OA_LOG_INFO,
                "ui_omarchy: miracast-reset rc=%d reply=%s", rc, reply);
    /* Any UI-spawned helper just died; forget its pid so the
     * WiDi toggle respawns cleanly instead of waiting on it. */
    c->miracast_pid = 0;
}

static int key_about(struct ctx *c, int id)
{
    if (is_back_id(id)) {
        c->screen = SCREEN_HOME;
        c->zone = ZONE_CONTENT;
        paint(c);
    }
    return 0;
}

static int net_visible_aps(struct ctx *c)
{
    return c->net_scan_n > NET_VISIBLE_APS ? NET_VISIBLE_APS
                                            : (int)c->net_scan_n;
}

static int key_network_kb(struct ctx *c, int id)
{
    static const int row_len[5] = { 26, 26, 10, 15, 4 };
    if (id == 20) {          /* Up */
        if (c->net_kb_row > 0)
            c->net_kb_row--;
    } else if (id == 19) {   /* Down */
        if (c->net_kb_row < 4)
            c->net_kb_row++;
    } else if (id == 21) {   /* Left */
        if (c->net_kb_col > 0)
            c->net_kb_col--;
    } else if (id == 22) {   /* Right */
        if (c->net_kb_col < row_len[c->net_kb_row] - 1)
            c->net_kb_col++;
    } else if (is_ok_id(id)) {
        if (c->net_kb_row < 4) {
            if (c->net_kb_len < sizeof c->net_kb_pass - 1) {
                c->net_kb_pass[c->net_kb_len++] =
                    NET_KB_ROWS[c->net_kb_row][c->net_kb_col];
                c->net_kb_pass[c->net_kb_len] = '\0';
            }
        } else if (c->net_kb_col == 0) { /* SPACE */
            if (c->net_kb_len < sizeof c->net_kb_pass - 1) {
                c->net_kb_pass[c->net_kb_len++] = ' ';
                c->net_kb_pass[c->net_kb_len] = '\0';
            }
        } else if (c->net_kb_col == 1) { /* DEL */
            if (c->net_kb_len > 0)
                c->net_kb_pass[--c->net_kb_len] = '\0';
        } else if (c->net_kb_col == 3) { /* CANCEL */
            c->net_kb_open = 0;
            c->net_kb_len = 0;
            c->net_kb_pass[0] = '\0';
            snprintf(c->net_msg, sizeof c->net_msg, "%s",
                     TR(c, "cancelled"));
        } else { /* DONE: build vendor 132-byte credential record */
            unsigned char cred[132];
            memset(cred, 0, sizeof cred);
            uint32_t one = 1, sec = c->net_kb_len ? 2 : 0;
            memcpy(cred + 0, &one, sizeof one);
            memcpy(cred + 4, &sec, sizeof sec);
            memcpy(cred + 28, c->net_kb_pass, c->net_kb_len);
            memcpy(cred + 93, c->net_kb_ssid, strlen(c->net_kb_ssid));
            const oa_network_iface *net =
                c->api->lookup(c->api->priv, OA_SVC_NETWORK, 2);
            int rc = net ? net->connect_ap(cred) : -ENODEV;
            if (net)
                c->api->release(c->api->priv, OA_SVC_NETWORK);
            c->api->log(c->api->priv, OA_LOG_INFO,
                        "ui_omarchy: wifi connect %s rc=%d",
                        c->net_kb_ssid, rc);
            snprintf(c->net_msg, sizeof c->net_msg, "%s",
                     rc == 0 ? TR(c, "connected")
                             : TR(c, "connect failed — check password"));
            c->net_kb_open = 0;
            c->net_kb_len = 0;
            c->net_kb_pass[0] = '\0';
        }
    }
    if (c->net_kb_col >= row_len[c->net_kb_row])
        c->net_kb_col = row_len[c->net_kb_row] - 1;
    paint(c);
    return 0;
}

static int key_network(struct ctx *c, int id)
{
    if (is_back_id(id)) {
        if (c->net_kb_open) {
            c->net_kb_open = 0;
            paint(c);
            return 0;
        }
        c->screen = SCREEN_SETTINGS;
        c->zone = ZONE_CONTENT;
        paint(c);
        return 0;
    }
    if (c->net_kb_open)
        return key_network_kb(c, id);
    int visible = net_visible_aps(c);
    int total = visible + NET_ACTIONS;
    if (id == 19) {          /* Down */
        if (c->net_focus < total - 1)
            c->net_focus++;
        paint(c);
        return 0;
    }
    if (id == 20) {          /* Up */
        if (c->net_focus > 0)
            c->net_focus--;
        paint(c);
        return 0;
    }
    if (is_ok_id(id)) {
        if (c->net_focus < visible) {
            snprintf(c->net_kb_ssid, sizeof c->net_kb_ssid, "%s",
                     c->net_ssid[c->net_focus]);
            c->net_kb_len = 0;
            c->net_kb_pass[0] = '\0';
            c->net_kb_row = 0;
            c->net_kb_col = 0;
            c->net_kb_open = 1;
        } else if (c->net_focus == visible) {
            net_scan_run(c);
        } else if (c->net_focus == visible + 1) {
            const oa_network_iface *net =
                c->api->lookup(c->api->priv, OA_SVC_NETWORK, 3);
            snprintf(c->net_msg, sizeof c->net_msg, "%s",
                     TR(c, "Press the WPS button on your router now…"));
            paint(c);
            int rc = net ? net->wps_start(2, NULL, NULL) : -ENODEV;
            if (net)
                c->api->release(c->api->priv, OA_SVC_NETWORK);
            c->api->log(c->api->priv, OA_LOG_INFO,
                        "ui_omarchy: wifi WPS rc=%d", rc);
            snprintf(c->net_msg, sizeof c->net_msg, "%s",
                     rc == 0 ? TR(c, "WPS connected")
                             : TR(c, "WPS failed or timed out"));
        } else {
            const oa_network_iface *net =
                c->api->lookup(c->api->priv, OA_SVC_NETWORK, 3);
            int rc = net ? net->disconnect() : -ENODEV;
            if (net)
                c->api->release(c->api->priv, OA_SVC_NETWORK);
            snprintf(c->net_msg, sizeof c->net_msg, "%s",
                     rc == 0 ? TR(c, "WiFi disconnected")
                             : TR(c, "disconnect failed"));
        }
        paint(c);
        return 0;
    }
    return 0;
}

static int cine_src_from_name(const char *s)
{
    if (!s)
        return -1;
    for (int i = 0; i < CINE_SRC_COUNT; i++) {
        const char *want = i == CINE_SRC_DHH ? "dhh" :
                           i == CINE_SRC_LIVE ? "live" :
                           i == CINE_SRC_IPTV ? "iptv" :
                           i == CINE_SRC_STREAM ? "stream" :
                           i == CINE_SRC_QUEUE ? "queue" : "tools";
        if (!strcmp(s, want))
            return i;
    }
    return -1;
}

static void cine_open_pane(struct ctx *c, int src, int pane)
{
    apps_load(c);
    c->screen = SCREEN_CINEMARCHY;
    c->zone = ZONE_CONTENT;
    c->lm_open = 0;
    c->menu_open = 0;
    c->cine_src = src >= 0 && src < CINE_SRC_COUNT ? src : CINE_SRC_LIVE;
    c->cine_pane = pane ? 1 : 0;
    c->cine_sel = 0;
    c->cine_off = 0;
    c->api->log(c->api->priv, OA_LOG_INFO, "cinemarchy open src=%d pane=%d",
                c->cine_src, c->cine_pane);
    paint(c);
}

static void cine_open_src(struct ctx *c, int src)
{
    cine_open_pane(c, src, 1);
}

static void cine_open(struct ctx *c)
{
    cine_open_pane(c, c->cine_src, 0);
}

static void cine_random_play(struct ctx *c)
{
    struct cine_chan chans[CINE_CHAN_MAX];
    int nch = cine_load_channels(chans, CINE_CHAN_MAX);
    if (nch > 0) {
        int pick = (int)((now_ms_of(c) >> 10) % (unsigned)nch);
        if (chans[pick].url[0]) {
            cine_write_last(c, chans[pick].url);
            stream_play(c, chans[pick].url);
        }
    }
}

static int key_cinemarchy(struct ctx *c, int id)
{
    /* Two-pane model (reference Cinemarchy): pane 0 = sources,
     * pane 1 = item list. BACK unwinds list -> sources -> home.
     * Digit keys 1..5 jump straight to a source's list (handled
     * in native_key, ahead of the workspace shortcuts). */
    if (id == 10 || id == 37 || id == 48) {
        if (c->cine_pane == 1) {
            c->cine_pane = 0;
            paint(c);
            return 0;
        }
        c->screen = SCREEN_HOME;
        c->zone = ZONE_CONTENT;
        paint(c);
        return 0;
    }
    if (c->cine_pane == 0) {
        if (id == 20 || id == 19) {
            c->cine_src = (c->cine_src +
                           (id == 19 ? 1 : CINE_SRC_COUNT - 1)) % CINE_SRC_COUNT;
            c->cine_sel = 0;
            c->cine_off = 0;
            paint(c);
        } else if (id == 22 || id == 53 || id == 0x8a) {
            c->cine_pane = 1;
            paint(c);
        }
        return 0;
    }
    if (id == 21) { /* Left: back to sources */
        c->cine_pane = 0;
        paint(c);
        return 0;
    }
    if (id == 22)
        return 0;
    if (id == 52) { /* BLUE: roulette (reference) */
        cine_random_play(c);
        return 0;
    }
    if (id == 50 && c->cine_src == CINE_SRC_IPTV) { /* YELLOW: group cycle */
        cine_cycle_group(c);
        paint(c);
        return 0;
    }
    int count = cine_count(c);
    if (c->cine_sel >= count)
        c->cine_sel = count > 0 ? count - 1 : 0;
    if (id == 20 || id == 19) {
        int n = c->cine_sel + (id == 19 ? 1 : -1);
        if (n < 0)
            n = 0;
        if (n >= count)
            n = count > 0 ? count - 1 : 0;
        if (n != c->cine_sel) {
            c->cine_sel = n;
            paint(c);
        }
        return 0;
    }
    if ((id == 54 || id == 55) && count > 0) { /* GREEN favourite / RED queue */
        if (c->cine_src == CINE_SRC_IPTV && c->cine_sel >= 2) {
            int ci = cine_filtered_chan(c, c->cine_sel - 2);
            if (ci >= 0) {
                struct cine_chan chans[CINE_CHAN_MAX];
                int nch = cine_load_channels(chans, CINE_CHAN_MAX);
                if (ci < nch && chans[ci].url[0]) {
                    if (id == 54)
                        cine_toggle_fav(c, ci + 1);
                    else
                        cine_queue_add(c, chans[ci].url);
                }
            }
            paint(c);
            return 0;
        }
        if (c->cine_src == CINE_SRC_QUEUE && id == 55) {
            cine_queue_remove(c, c->cine_sel);
            paint(c);
            return 0;
        }
        if (id == 55 && c->cine_src == CINE_SRC_DEMO) {
            if (c->cine_sel == 0) {
                cine_queue_add(c, CINE_TEST_CLIP);
            } else if (c->cine_sel >= 1 && c->cine_sel <= 3) {
                char base[128], eu[512], url[768];
                cine_pc_base(base, sizeof base);
                cine_url_escape(CINE_DEMO_URLS[c->cine_sel - 1], eu,
                                sizeof eu);
                snprintf(url, sizeof url, "%s/remux?url=%s", base, eu);
                cine_queue_add(c, url);
            }
            paint(c);
            return 0;
        }
        if (id == 55 && c->cine_src == CINE_SRC_PC) {
            struct cine_pc ents[CINE_PC_MAX];
            char pth[200];
            int n = cine_load_pc(ents, CINE_PC_MAX, pth, sizeof pth);
            int off = (n >= 0 && pth[0]) ? 1 : 0;
            int ei = c->cine_sel - off;
            if (n >= 0 && ei >= 0 && ei < n && !ents[ei].is_dir &&
                ents[ei].kind == 1) {
                char base[128], eu[256], url[512];
                cine_pc_base(base, sizeof base);
                cine_url_escape(ents[ei].path, eu, sizeof eu);
                snprintf(url, sizeof url, "%s/play/%s", base, eu);
                cine_queue_add(c, url);
            }
            paint(c);
            return 0;
        }
    }
    if ((id == 53 || id == 0x8a) && count > 0) {
        switch (c->cine_src) {
        case CINE_SRC_DHH: {
            if (c->cine_sel == 0) {
                cine_dhh_refresh(c);
                paint(c);
                break;
            }
            struct cine_dhh vids[CINE_DHH_MAX];
            int nv = cine_load_dhh(vids, CINE_DHH_MAX);
            int vi = c->cine_sel - 1;
            if (vi >= 0 && vi < nv) {
                char base[128], url[320];
                cine_dhh_base(base, sizeof base);
                snprintf(url, sizeof url, "%s/play?id=%s", base, vids[vi].id);
                cine_write_last(c, url);
                stream_play(c, url);
            }
            break;
        }
        case CINE_SRC_LIVE: {
            int type = SOURCE_TYPES[c->cine_sel];
            int rc = apply_source_type(c, type, SOURCE_NAMES[c->cine_sel]);
            if (rc == 0)
                paint(c);
            else
                c->api->log(c->api->priv, OA_LOG_INFO,
                            "source: type %d refused (%d)", type, rc);
            break;
        }
        case CINE_SRC_IPTV: {
            if (c->cine_sel == 0) {
                char pre[256];
                cine_read_iptv_url(pre, sizeof pre);
                kb_open_for(c, KB_TGT_IPTV_URL, TR(c, "Playlist URL"), pre);
                break;
            }
            if (c->cine_sel == 1) {
                cine_cycle_group(c);
                paint(c);
                break;
            }
            int ci = cine_filtered_chan(c, c->cine_sel - 2);
            if (ci >= 0) {
                struct cine_chan chans[CINE_CHAN_MAX];
                int nch = cine_load_channels(chans, CINE_CHAN_MAX);
                if (ci < nch && chans[ci].url[0]) {
                    cine_write_last(c, chans[ci].url);
                    stream_play(c, chans[ci].url);
                }
            }
            break;
        }
        case CINE_SRC_QUEUE: {
            char qurls[CINE_QUEUE_MAX][256];
            int nq = cine_load_queue(qurls, CINE_QUEUE_MAX);
            if (c->cine_sel >= 0 && c->cine_sel < nq) {
                cine_write_last(c, qurls[c->cine_sel]);
                stream_play(c, qurls[c->cine_sel]);
            }
            break;
        }
        case CINE_SRC_STREAM: {
            int ai = cine_stream_idx(c, c->cine_sel);
            if (ai >= 0)
                emit_action(c, OA_ACTION_SELECT, ai, c->apps[ai]);
            break;
        }
        case CINE_SRC_PC: {
            struct cine_pc ents[CINE_PC_MAX];
            char pth[200];
            int n = cine_load_pc(ents, CINE_PC_MAX, pth, sizeof pth);
            int off = (n >= 0 && pth[0]) ? 1 : 0;
            if (n < 0)
                break;
            if (off && c->cine_sel == 0) {
                char par[200];
                char *sl;
                snprintf(par, sizeof par, "%s", pth);
                sl = strrchr(par, '/');
                if (sl)
                    *sl = '\0';
                else
                    par[0] = '\0';
                cine_pc_set_path(c, par);
                paint(c);
                break;
            }
            int ei = c->cine_sel - off;
            if (ei < 0 || ei >= n)
                break;
            if (ents[ei].is_dir) {
                cine_pc_set_path(c, ents[ei].path);
                paint(c);
            } else if (ents[ei].kind == 1) {
                char base[128], eu[256], url[512];
                cine_pc_base(base, sizeof base);
                cine_url_escape(ents[ei].path, eu, sizeof eu);
                snprintf(url, sizeof url, "%s/play/%s", base, eu);
                cine_write_last(c, url);
                stream_play(c, url);
            }
            break;
        }
        case CINE_SRC_DEMO: {
            if (c->cine_sel == 0) {
                cine_write_last(c, CINE_TEST_CLIP);
                stream_play(c, CINE_TEST_CLIP);
            } else if (c->cine_sel >= 1 && c->cine_sel <= 3) {
                char base[128], eu[512], url[768];
                cine_pc_base(base, sizeof base);
                cine_url_escape(CINE_DEMO_URLS[c->cine_sel - 1], eu,
                                sizeof eu);
                snprintf(url, sizeof url, "%s/remux?url=%s", base, eu);
                cine_write_last(c, url);
                stream_play(c, url);
            }
            break;
        }
        case CINE_SRC_TOOLS:
            if (c->cine_sel == 0) {
                saver_set(c, 1);
                c->api->log(c->api->priv, OA_LOG_INFO,
                            "cinemarchy: saver preview");
                paint(c);
            } else if (c->cine_sel == 1) {
                cine_random_play(c);
            } else {
                kb_open_for(c, KB_TGT_STREAM_LINK, TR(c, "Stream URL"), "");
            }
            break;
        }
        return 0;
    }
    return 0;
}

static int key_picture(struct ctx *c, int id)
{
    if (is_back_id(id)) {
        c->screen = SCREEN_SETTINGS;
        c->zone = ZONE_CONTENT;
        paint(c);
        return 0;
    }
    if (id == 19 || id == 20) {           /* Down/Up */
        int n = c->pic_focus + (id == 19 ? 1 : -1);
        if (n < 0)
            n = 0;
        if (n >= PIC_ROWS)
            n = PIC_ROWS - 1;
        if (n != c->pic_focus) {
            c->pic_focus = n;
            paint(c);
        }
        return 0;
    }
    int dir = 0;
    if (id == 21)
        dir = -1;
    else if (id == 22 || is_ok_id(id))
        dir = 1;
    else
        return 0;

    int slot = pic_slot(c);
    const oa_picture_settings_iface *pic =
        c->api->lookup(c->api->priv, OA_SVC_PICTURE_SETTINGS, 1);
    const oa_picture_levels_iface *lvl =
        c->api->lookup(c->api->priv, OA_SVC_PICTURE_LEVELS, 1);
    const oa_plat_pq_iface *pq =
        c->api->lookup(c->api->priv, OA_SVC_PLAT_PQ, 1);
    int mode = 0;
    if (pic)
        (void)pic->get_mode(slot, &mode);

    if (c->pic_focus == 0) {
        int nm = ((mode + dir) % 5 + 5) % 5;
        if (pic)
            (void)pic->set_mode(slot, nm);
        if (pq)
            (void)pq->set_picture_mode(nm);
        pic_reapply_levels(c, slot, nm);
    } else if (c->pic_focus == 1) {
        int zoom = 1;
        if (pic && pic->get_zoom(slot, &zoom) == 0)
            (void)pic->set_zoom(slot, pic_zoom_cycle(zoom, dir));
        /* Zoom application (VIU scaling) deferred; value persists. */
    } else if (c->pic_focus == 2) {
        int en = 0;
        if (pic && pic->get_energy(slot, mode, 0, &en) == 0) {
            en = ((en + dir) % 7 + 7) % 7;
            (void)pic->set_energy(slot, mode, 0, en);
        }
        /* Energy application (backlight curve) deferred. */
    } else {
        static const int fields[6] = {
            OA_PIC_LEVEL_BACKLIGHT, OA_PIC_LEVEL_BRIGHTNESS,
            OA_PIC_LEVEL_CONTRAST, OA_PIC_LEVEL_COLOUR,
            OA_PIC_LEVEL_SHARPNESS, OA_PIC_LEVEL_HUE
        };
        int field = fields[c->pic_focus - 3];
        int cur = 0;
        if (lvl)
            (void)lvl->get_level(slot, mode, 0, field, &cur);
        if (c->pic_focus == 3) {
            const oa_panel_iface *panel =
                c->api->lookup(c->api->priv, OA_SVC_PANEL, 1);
            if (panel) {
                int p = panel->get_backlight_percent();
                if (p >= 0)
                    cur = p;
                c->api->release(c->api->priv, OA_SVC_PANEL);
            }
        }
        int step = c->pic_focus == 3 ? 2 : 1;
        int nv = cur + dir * step;
        if (nv < 0)
            nv = 0;
        if (nv > 100)
            nv = 100;
        if (lvl)
            (void)lvl->set_level(slot, mode, 0, field, nv);
        if (c->pic_focus == 3) {
            const oa_panel_iface *panel =
                c->api->lookup(c->api->priv, OA_SVC_PANEL, 1);
            if (panel) {
                (void)panel->set_backlight_percent(nv);
                c->api->release(c->api->priv, OA_SVC_PANEL);
            }
        } else if (pq) {
            switch (field) {
            case OA_PIC_LEVEL_BRIGHTNESS:
                (void)pq->set_brightness(nv);
                break;
            case OA_PIC_LEVEL_CONTRAST:
                (void)pq->set_contrast(nv);
                break;
            case OA_PIC_LEVEL_COLOUR:
                (void)pq->set_colour(nv);
                break;
            case OA_PIC_LEVEL_SHARPNESS:
                (void)pq->set_sharpness(nv);
                break;
            case OA_PIC_LEVEL_HUE:
                (void)pq->set_hue(nv);
                break;
            default:
                break;
            }
        }
    }
    if (pic)
        c->api->release(c->api->priv, OA_SVC_PICTURE_SETTINGS);
    if (lvl)
        c->api->release(c->api->priv, OA_SVC_PICTURE_LEVELS);
    if (pq)
        c->api->release(c->api->priv, OA_SVC_PLAT_PQ);
    paint(c);
    return 0;
}

static int key_trouble(struct ctx *c, int id)
{
    if (is_back_id(id)) {
        c->trouble_armed = 0;
        c->screen = SCREEN_SETTINGS;
        c->zone = ZONE_CONTENT;
        paint(c);
        return 0;
    }
    if (id == 19 || id == 20) {           /* Down/Up move focus */
        /* Directional, clamped, never wraps: Up must land on
         * the top button (Reactivate), Failsafe (bottom) needs
         * deliberate Down presses — owner armed failsafe
         * accidentally via toggle/wrap (2026-12-18). */
        if (id == 19 && c->trouble_focus < 2)
            c->trouble_focus++;
        if (id == 20 && c->trouble_focus > 0)
            c->trouble_focus--;
        c->trouble_armed = 0;
        paint(c);
        return 0;
    }
    if (is_ok_id(id)) {
        if (c->trouble_focus == 0) {
            net_reactivate(c);
            paint(c);
            return 0;
        }
        if (c->trouble_focus == 1) {
            miracast_reset(c);
            paint(c);
            return 0;
        }
        if (!c->trouble_armed) {
            c->trouble_armed = 1;
            c->api->log(c->api->priv, OA_LOG_INFO,
                        "ui_omarchy: failsafe armed; OK again to confirm");
            paint(c);
            return 0;
        }
        c->trouble_armed = 0;
        failsafe_stock(c);
        return 0;
    }
    return 0;
}

static int key_settings(struct ctx *c, int id)
{
    if (id == 10 || id == 37 || id == 48) {
        c->screen = SCREEN_HOME;
        c->zone = ZONE_CONTENT;
        paint(c);
        return 0;
    }
    if (id == 20 || id == 19) {
        if (id == 20 && c->settings_focus == 0) {
            c->zone = ZONE_BAR;
            c->bar_focus = c->screen + 1;
            paint(c);
            return 0;
        }
        int n = c->settings_focus + (id == 20 ? -1 : 1);
        if (n < 0) n = 0;
        if (n >= SETTINGS_ROWS) n = SETTINGS_ROWS - 1;
        if (n != c->settings_focus) {
            c->settings_focus = n;
            paint(c);
        }
        return 0;
    }
    if (id == 21 || id == 22 || id == 53 || id == 0x8a) {
        if (c->settings_focus == 19) {
            /* Network (display-off) mode: select or OK enters;
             * wake with any remote key, WoL, or ssh control verb. */
            int rc = ui_power_network_mode(c, 1);

            c->api->log(c->api->priv, OA_LOG_INFO,
                        "ui_omarchy: network mode request rc=%d", rc);
            if (rc != 0)
                paint(c);
            return 0;
        }
        if (c->settings_focus == 18) {
            /* Sleep timer: stock 30-min steps 0..120. Left steps
             * down, Right/OK step up (wrap to Off past 120), from
             * the current value rounded down to a multiple of 30
             * (SubLauncherDialog::updateSleepTimerSelection). */
            int cur = sleep_timer_minutes(c);
            int base = cur > 0 ? cur - (cur % 30) : 0;
            int next = id == 21 ? base - 30 : base + 30;

            if (next < 1 || next > 120)
                next = 0;
            sleep_timer_set_minutes(c, next);
            c->api->log(c->api->priv, OA_LOG_INFO, "ui_omarchy: sleep timer %d min", next);
            paint(c);
            return 0;
        }
        if (c->settings_focus == 17) {
            /* Timezone: cycle zones (0 = Auto), persist + apply live. */
            int n = c->tz_idx + (id == 21 ? TZ_COUNT - 1 : 1);
            c->tz_idx = n % TZ_COUNT;
            tz_persist(c);
            tz_apply(c);
            paint(c);
            return 0;
        }
        if (c->settings_focus == 16) {
            /* Time format: toggle 12h/24h, persisted. */
            const oa_settings_iface *set =
                c->api->lookup(c->api->priv, OA_SVC_SETTINGS, 1);
            c->time24 = c->time24 ? 0 : 1;
            if (set && set->set_int)
                (void)set->set_int("m_omarchy_time24", c->time24);
            if (set)
                c->api->release(c->api->priv, OA_SVC_SETTINGS);
            paint(c);
            return 0;
        }
        if (c->settings_focus == 15) {
            /* Panel opacity: Left/Right/OK step 10%, clamped. */
            const oa_settings_iface *set =
                c->api->lookup(c->api->priv, OA_SVC_SETTINGS, 1);
            int po = c->panel_opacity + (id == 21 ? -10 : 10);
            if (po < 20) po = 20;
            if (po > 100) po = 100;
            c->panel_opacity = po;
            if (set && set->set_int)
                (void)set->set_int("m_omarchy_panel_opacity", po);
            if (set)
                c->api->release(c->api->priv, OA_SVC_SETTINGS);
            paint(c);
            return 0;
        }
        if (c->settings_focus == 14) {
            /* Language: cycle i18n locales; persist the index. */
            const oa_i18n_iface *i18n =
                c->api->lookup(c->api->priv, OA_SVC_I18N, 1);
            if (i18n && i18n->locale_count() > 0 && i18n->locale) {
                unsigned n = i18n->locale_count();
                int idx = c->lang_idx;
                const char *code;
                if (idx < 0 || idx >= (int)n)
                    idx = i18n->find_locale
                              ? i18n->find_locale(c->lang) : -1;
                if (idx < 0)
                    idx = 0;
                idx = id == 21 ? (idx + (int)n - 1) % (int)n
                               : (idx + 1) % (int)n;
                code = i18n->locale((unsigned)idx);
                if (code) {
                    const oa_settings_iface *set =
                        c->api->lookup(c->api->priv, OA_SVC_SETTINGS, 1);
                    snprintf(c->lang, sizeof c->lang, "%s", code);
                    c->lang_idx = idx;
                    if (set && set->set_int)
                        (void)set->set_int("m_omarchy_language", idx);
                    if (set)
                        c->api->release(c->api->priv, OA_SVC_SETTINGS);
                }
            }
            if (i18n)
                c->api->release(c->api->priv, OA_SVC_I18N);
            paint(c);
            return 0;
        }
        if (c->settings_focus == 0) {
            if (id == 21) set_theme(c, (c->theme + THEME_COUNT - 1) % THEME_COUNT);
            else set_theme(c, (c->theme + 1) % THEME_COUNT);
            paint(c);
        } else if (c->settings_focus == 1 && (id == 53 || id == 0x8a)) {
            const oa_settings_iface *set =
                c->api->lookup(c->api->priv, OA_SVC_SETTINGS, 1);
            if (set) {
                int cec = 0;
                if (set->get_int("m_cec_enabled", &cec) == 0)
                    (void)set->set_int("m_cec_enabled", cec ? 0 : 1);
                c->api->release(c->api->priv, OA_SVC_SETTINGS);
                paint(c);
            }
        } else if (c->settings_focus == 3 && (id == 53 || id == 0x8a)) {
            c->screen = SCREEN_ABOUT;
            paint(c);
        } else if (c->settings_focus == 4 && (id == 53 || id == 0x8a)) {
            c->trouble_focus = 0;
            c->trouble_armed = 0;
            c->screen = SCREEN_TROUBLE;
            c->zone = ZONE_CONTENT;
            paint(c);
        } else if (c->settings_focus == 5 && (id == 53 || id == 0x8a)) {
            /* Reference openHiddenAppsModal: list hidden apps to show. */
            c->screen = SCREEN_APPS;
            c->zone = ZONE_CONTENT;
            c->show_hidden = 1;
            c->app_focus = 0;
            paint(c);
        } else if (c->settings_focus == 6 && (id == 53 || id == 0x8a)) {
            /* Reference reset_order: drop the saved app order. */
            if (c->state) c->state->order_n = 0;
            apps_apply_order(c);
            c->api->log(c->api->priv, OA_LOG_INFO, "app order reset");
            paint(c);
        } else if (c->settings_focus == 7) {
            /* Reference sys_text_size cycles on OK; Left steps back
             * (native row convention, cf. Theme). */
            int i = text_scale_idx(c);
            if (id == 21)
                i = (i + TEXT_SCALE_COUNT - 1) % TEXT_SCALE_COUNT;
            else
                i = (i + 1) % TEXT_SCALE_COUNT;
            if (c->state) c->state->text_scale_idx = i;
            c->api->log(c->api->priv, OA_LOG_INFO, "text scale %d%%",
                        TEXT_SCALES[i] / 10);
            paint(c);
        } else if (c->settings_focus == 8 && (id == 53 || id == 0x8a)) {
            lm_open_list(c, 2);
        } else if (c->settings_focus == 9 && (id == 53 || id == 0x8a)) {
            int i = (saver_idle_idx(c) + 1) % SAVER_IDLE_COUNT;
            if (c->state) c->state->saver_idle_idx = i;
            c->api->log(c->api->priv, OA_LOG_INFO, "saver idle %s",
                        SAVER_IDLE_LABELS[i]);
            paint(c);
        } else if (c->settings_focus == 10) {
            /* Reference boot_screen cycles boot -> wake -> off on OK;
             * Left steps back (native row convention, cf. Theme). */
            static const char *const boot_labels[3] = {
                "at start", "start and wake", "off"
            };
            int m = boot_mode_of(c);
            m = id == 21 ? (m + 2) % 3 : (m + 1) % 3;
            if (c->state) c->state->boot_mode = m;
            c->api->log(c->api->priv, OA_LOG_INFO, "boot screen %s",
                        boot_labels[m]);
            paint(c);
        } else if (c->settings_focus == 11) {
            /* Sound output cycles on OK; Left steps back. Persisted
             * as m_sound_output_mode and applied live through the
             * audio_source v3 setter (SwitchHP mode select). */
            static const char *const sound_labels[5] = {
                "TV speakers", "SPDIF (optical)", "HDMI ARC",
                "Headphone", "Line out"
            };
            const oa_settings_iface *set =
                c->api->lookup(c->api->priv, OA_SVC_SETTINGS, 1);
            int m = 1;
            if (set) {
                if (set->get_int("m_sound_output_mode", &m) != 0 ||
                    m < 0 || m > 4)
                    m = 1;
                m = id == 21 ? (m + 4) % 5 : (m + 1) % 5;
                if (set->set_int)
                    (void)set->set_int("m_sound_output_mode", m);
                c->api->release(c->api->priv, OA_SVC_SETTINGS);
            }
            const oa_audio_source_iface *as =
                c->api->lookup(c->api->priv, OA_SVC_AUDIO_SOURCE, 3);
            if (as && as->set_sound_output)
                (void)as->set_sound_output(m);
            if (as)
                c->api->release(c->api->priv, OA_SVC_AUDIO_SOURCE);
            c->api->log(c->api->priv, OA_LOG_INFO, "sound output %s",
                        sound_labels[m]);
            paint(c);
        } else if (c->settings_focus == 12 && (id == 53 || id == 0x8a)) {
            /* Network page: scan on entry (cached list + keyboard). */
            c->screen = SCREEN_NETWORK;
            c->zone = ZONE_CONTENT;
            c->net_focus = 0;
            c->net_kb_open = 0;
            c->net_msg[0] = '\0';
            net_scan_run(c);
            paint(c);
        } else if (c->settings_focus == 13 && (id == 53 || id == 0x8a)) {
            c->screen = SCREEN_PICTURE;
            c->zone = ZONE_CONTENT;
            c->pic_focus = 0;
            paint(c);
        }
        return 0;
    }
    return 0;
}

static int native_key(struct ctx *c, int id)
{
    if (c->screen != SCREEN_TROUBLE) c->trouble_armed = 0;
    /* Digits are the browser workspace shortcuts (RC codes 1..5);
     * in Cinemarchy they jump straight to a source's list. */
    if ((id >= 1 && id <= 5) ||
        (c->screen == SCREEN_CINEMARCHY && id >= 1 && id <= CINE_SRC_COUNT)) {
        if (c->screen == SCREEN_CINEMARCHY && id <= CINE_SRC_COUNT) {
            c->cine_src = id - 1;
            c->cine_pane = 1;
            c->cine_sel = 0;
            c->cine_off = 0;
            paint(c);
            return 0;
        }
        c->screen = id - 1;
        c->zone = ZONE_CONTENT;
        if (c->screen == SCREEN_APPS) apps_load(c);
        paint(c);
        return 0;
    }
    if (id == 32 || id == 33) {     /* ProgramUp/Down: next/previous TV channel */
        chan_step(c, id == 32 ? 1 : -1);
        return 0;
    }
    if (id == 56) {                 /* Aux / source key opens the input picker */
        c->screen = SCREEN_SOURCES;
        c->zone = ZONE_CONTENT;
        paint(c);
        return 0;
    }
    if (id == 0xf1 || id == 47) {   /* KeyChannels (DIAL) / KeyEpg (RC 47):
                                     * stock opens the guide/channel list */
        struct om_chan_view v;
        if (chan_view_open(c, &v) == 0 && v.count > 0)
            c->channel_pick = chan_view_find(&v, c->channel_handle,
                                             c->channel_name,
                                             c->channel_sel);
        chan_view_close(c, &v);
        c->screen = SCREEN_CHANNELS;
        c->zone = ZONE_CONTENT;
        paint(c);
        return 0;
    }
    if (c->zone == ZONE_BAR)
        return key_bar(c, id);
    switch (c->screen) {
    case SCREEN_SOURCES: return key_sources(c, id);
    case SCREEN_CHANNELS: return key_channels(c, id);
    case SCREEN_APPS: return key_apps(c, id);
    case SCREEN_SETTINGS: return key_settings(c, id);
    case SCREEN_ABOUT:
        return key_about(c, id);
    case SCREEN_TROUBLE:
        return key_trouble(c, id);
    case SCREEN_NETWORK:
        return key_network(c, id);
    case SCREEN_PICTURE:
        return key_picture(c, id);
    case SCREEN_CINEMARCHY:
        return key_cinemarchy(c, id);
    default:
        return key_home(c, id);
    }
}

static int skin_key(void *ud, int id)
{
    struct ctx *c = ud;
    int handled = 0;
    if (!c || !c->active)
        return 1;
    if (c->boot_active && id != 0xf0) {
        boot_skip(c);
        return 0;
    }
    /* Project control key (emit-key 240): delegate the switch to the host so
     * the current skin is removed only after this callback returns. */
    if (id == 0xf0) {
        char reply[64];
        (void)c->api->control(c->api->priv, "skin diag", reply, sizeof reply);
        return 0;
    }
    if (c->net_mode) {
        /* Wake-only press: exit display-off mode, consume the key
         * (any key, including POWER/volume, wakes first). */
        int rc = ui_power_network_mode(c, 0);

        c->api->log(c->api->priv, OA_LOG_INFO,
                    "ui_omarchy: network mode key wake rc=%d", rc);
        return 0;
    }
    if (id == 13 || id == 16 || id == 17)
        return volume_key(c, id);
    if (id == 12) {
        /* RC Power: enter RAM standby via the power service (stock
         * uses MCU poweroff + cold wake; see SUSPEND-RESUME report).
         * Works from any screen including external viewing. */
        int rc = ui_power_standby(c);

        c->api->log(c->api->priv, OA_LOG_INFO,
                    "ui_omarchy: power key -> standby rc=%d", rc);
        return 0;
    }
    if (c->sleep_sec > 0 && c->sleep_sec <= 60) {
        /* Sleep-timer final minute (stock WarningDialog): any key
         * cancels the timer (wake-only press). */
        sleep_timer_set_minutes(c, 0);
        c->api->log(c->api->priv, OA_LOG_INFO,
                    "ui_omarchy: sleep timer cancelled (final-minute keypress)");
        paint(c);
        return 0;
    }
    if (c->quick_show)
        return key_quick(c, id);
    if (c->source_external) {
        /* Left/Right pops the quick-settings side pane; any other
         * key returns to the UI (wake-only press). A playing
         * stream stops on the way out (not a live source). */
        if (id == 21 || id == 22) {
            c->quick_show = 1;
            c->quick_side = id == 22;
            c->quick_focus = 0;
            paint(c);
            return 0;
        }
        if (c->stream_pid > 0)
            stream_stop(c);
        c->source_external = 0;
        paint(c);
        return 0;
    }
    /* Scripts may change theme/key semantics first, then native navigation
     * applies the resulting colours. */
    if (c->lua && c->lua->call("key", "omarchy", id, &handled) == 0 && handled) {
        (void)native_key(c, id);
        paint(c);
        return 0;
    }
    return native_key(c, id);
}

static int skin_key_ex(void *ud, int id, int kind, uint64_t ts_ms)
{
    (void)ts_ms;    /* IR timestamps are 0; the hold is timer-based. */
    struct ctx *c = ud;
    if (!c || !c->active)
        return 1;
    if (c->boot_active && id != 0xf0) {
        /* Boot screen: any remote key skips (into the fade) and is
         * swallowed. The internal skin-switch key (240) passes. */
        if (kind == OA_KEY_PRESS)
            boot_skip(c);
        return 0;
    }
    if (c->net_mode) {
        /* First press wakes (wake-only, consumed); repeats/releases
         * fall through only once the mode has actually exited. */
        if (kind == OA_KEY_PRESS) {
            int rc = ui_power_network_mode(c, 0);

            c->api->log(c->api->priv, OA_LOG_INFO,
                        "ui_omarchy: network mode key wake rc=%d", rc);
            return 0;
        }
        return 1;
    }
    if (kind == OA_KEY_REPEAT) {
        if (!c->saver_on) c->last_input_ms = now_ms_of(c);
        return 1;
    }
    if (kind == OA_KEY_PRESS) {
        c->last_input_ms = now_ms_of(c);
        if (c->saver_on) {
            /* Reference: any key stops the saver and is swallowed. */
            if (!c->saver_fading)
                saver_set(c, 0);
            c->api->log(c->api->priv, OA_LOG_INFO, "saver off");
            paint(c);
            return 0;
        }
        if (id == 39) { /* Netflix button: start the saver. */
            saver_set(c, 1);
            c->api->log(c->api->priv, OA_LOG_INFO, "saver on (netflix button)");
            paint(c);
            return 1;
        }
    }
    if (kind == OA_KEY_RELEASE) {
        if (c->press_active && id == c->press_id) {
            int opened = c->press_opened;
            press_cancel_timer(c);
            c->press_active = 0;
            c->press_opened = 0;
            if (!opened) press_activate(c);
        }
        return 1;
    }
    /* PRESS. Volume and the project switch key stay global. */
    if (id == 0xf0 || id == 13 || id == 16 || id == 17)
        return skin_key(ud, id);
    /* Auto-repeat (or a second press frame) of the held OK: drop it,
     * including while the menu it opened is up (reference okHeld). */
    if (c->press_active && is_ok_id(id))
        return 0;
    if (c->quick_show)
        return skin_key(ud, id);
    if (c->menu_open)
        return menu_key(c, id);
    if (c->lm_open)
        return lm_key(c, id);
    if (c->kb_open)
        return key_kb(c, id);
    if (c->arrange)
        return arrange_key(c, id);
    if (c->long_ms > 0 && is_ok_id(id)) {
        int origin, pkind;
        char name[64];
        if (press_target(c, &origin, &pkind, name, sizeof name)) {
            c->press_active = 1;
            c->press_opened = 0;
            c->press_id = id;
            c->press_origin = origin;
            c->press_kind = pkind;
            snprintf(c->press_name, sizeof c->press_name, "%s", name);
            c->long_timer = c->api->timer_add(c->api->priv, c->long_ms, 0,
                                              long_press_fire, c);
            /* Activate on PRESS, not RELEASE: the vendor BLAST
             * receiver synthesizes RELEASE ~1.5 s after a tap, which
             * made every OK click feel a second late. A held press
             * still opens the tile menu at long_ms (press_opened
             * only suppresses the release re-activate). */
            c->press_opened = 1;
            press_activate(c);
            return 0;
        }
    }
    return skin_key(ud, id);
}

static const oa_ui_skin g_skin = { "omarchy", enter, leave, skin_paint, skin_key,
                                   skin_key_ex };

static void rebind(void *ud)
{
    struct ctx *c = ud;
    if (!c) return;
    c->rebind = 0;
    if (!c->active || c->suspended || c->d) return;
    c->d = c->api->lookup(c->api->priv, OA_SVC_UI_ENGINE, 2);
    if (!c->d) return;
    if (c->d->register_skin_dispatch(&g_skin, c, dispatch)) {
        c->api->release(c->api->priv, OA_SVC_UI_ENGINE);
        c->d = NULL;
        return;
    }
    if (!c->lua)
        c->lua = c->api->lookup(c->api->priv, OA_SVC_UI_LUA, OA_LUA_API_VERSION);
}
static void source_overlay_hide(void *ud)
{
    struct ctx *c = ud;
    if (!c) return;
    c->source_overlay_timer = 0;
    c->source_overlay_show = 0;
    if (c->active && !c->suspended) paint(c);
}

static void source_overlay_show(struct ctx *c, int type)
{
    c->source_overlay_show = 1;
    c->source_overlay_type = type;
    if (c->source_overlay_timer) {
        c->api->timer_del(c->api->priv, c->source_overlay_timer);
        c->source_overlay_timer = 0;
    }
    c->source_overlay_timer =
        c->api->timer_add(c->api->priv, 3000, 0, source_overlay_hide, c);
}

/**
 * @brief ui/goto topic handler: jump directly to a screen.
 * @param ev oa_ui_goto_event payload.
 * @param ud Module ctx.
 */
static void ui_goto_changed(const void *ev, void *ud)
{
    const oa_ui_goto_event *e = ev;
    struct ctx *c = ud;
    if (!c || !c->active || !c->d || !e)
        return;
    if (e->screen > SCREEN_PICTURE)
        return; /* enum sync: events.h */
    c->screen = e->screen;
    c->zone = ZONE_CONTENT;
    c->trouble_armed = 0;
    c->trouble_focus = 0;
    paint(c);
}

static void power_changed(const void *ev, void *ud)
{
    const oa_power_event *e = ev;
    struct ctx *c = ud;

    if (!c || !e)
        return;
    switch (e->state) {
    case OA_POWER_NETWORK_ON:
        c->net_mode = 1;
        break;
    case OA_POWER_NETWORK_OFF:
    case OA_POWER_ON:
    case OA_POWER_RESUMING:
        c->net_mode = 0;
        break;
    default:
        break;
    }
}

static void source_changed(const void *ev, void *ud)
{
    const oa_source_event *e = ev;
    struct ctx *c = ud;
    if (!c || !c->active || !c->d) return;
    if (e) {
        /* Same-type events (RX-edge refetch, HDR retries, relatch
         * reconnects) must not flip the user back to external
         * viewing after BACK deliberately left it — the watcher
         * emits those routinely while acquiring. Only an actual
         * source change moves the external flag. */
        if (e->type != c->source_overlay_type)
            c->source_external = (e->type != 0);
        source_overlay_show(c, e->type);
    }
    paint(c);
}

static void changed(const void *ev, void *ud)
{
    (void)ev;
    struct ctx *c = ud;
    if (!c || !c->active) return;
    if (!c->lua)
        c->lua = c->api->lookup(c->api->priv, OA_SVC_UI_LUA,
                                OA_LUA_API_VERSION);
    if (c->screen == SCREEN_APPS || c->screen == SCREEN_HOME) {
        apps_load(c);
        if (!c->suspended) paint(c);
    }
    if (!c->suspended && !c->d && !c->rebind)
        c->rebind = c->api->timer_add(c->api->priv, 0, 0, rebind, c);
}
static void removed(const void *ev, void *ud)
{
    const oa_service_removed_event *e = ev;
    struct ctx *c = ud;
    if (!c || !c->active || !e || !e->name)
        return;
    if (!strcmp(e->name, OA_SVC_UI_LUA)) {
        c->lua = NULL;
        return;
    }
    if (!strcmp(e->name, OA_SVC_LAUNCHER_DB) && c->screen == SCREEN_APPS) {
        c->app_n = 0;
        c->app_total = 0;
        c->show_hidden = 0;
        c->app_focus = 0;
        if (!c->suspended) paint(c);
        return;
    }
    if (!strcmp(e->name, OA_SVC_UI_ENGINE)) {
        c->d = NULL;
        changed(NULL, c);
    }
}

static oa_omarchy_state *state_new(void)
{
    oa_omarchy_state *st = calloc(1, sizeof *st);
    if (st) {
        st->magic = OA_OMARCHY_STATE_MAGIC;
        st->version = OA_OMARCHY_STATE_VERSION;
        st->text_scale_idx = TEXT_SCALE_DEFAULT;
        st->wp_pick = -2;
        st->wp_dim = 0;
        st->saver_idle_idx = SAVER_IDLE_DEFAULT;
        st->theme_idx = -1; /* follow ui.omarchy.theme config */
    }
    return st;
}

static int m_init(const oa_host_api *api, void **out)
{
    if (!api || api->size < sizeof(oa_host_api) || api->abi != OA_ABI_VERSION)
        return -1;
    struct ctx *c = calloc(1, sizeof *c);
    if (!c)
        return -1;
    c->state = state_new();
    if (!c->state) { free(c); return -1; }
    c->api = api;
    c->volume = -1;
    c->mute = -1;
    *out = c;
    return 0;
}

/** @brief Release the hook-spawned oa-splash at first paint.
 *
 * Cold boot only: the hook starts oa-splash (pidfile
 * /tmp/oa-splash.pid) to cover the pre-core black window on the
 * main OSD plane; takeover leaves it running through core load.
 * Removing the pidfile tells the tool to exit (after a grace
 * period) WITHOUT unbinding its plane, so the splash image
 * stays up until our first present rebinds the plane: splash ->
 * boot screen with no black gap. Verified by cmdline;
 * absent/stale pidfile is a no-op (runtime boots; the tool also
 * self-expires and removes the pidfile itself).
 *
 * @param c module context (for logging)
 */
static void splash_stop(struct ctx *c)
{
    FILE *f = fopen("/tmp/oa-splash.pid", "r");
    if (!f)
        return;
    char buf[32];
    int pid = 0;
    if (fgets(buf, sizeof buf, f))
        pid = atoi(buf);
    fclose(f);
    if (pid <= 1)
        return;
    char path[64];
    snprintf(path, sizeof path, "/proc/%d/cmdline", pid);
    FILE *cf = fopen(path, "r");
    if (!cf)
        return;
    char cmd[256];
    size_t n = fread(cmd, 1, sizeof cmd - 1, cf);
    fclose(cf);
    cmd[n] = '\0';
    if (!strstr(cmd, "oa-splash"))
        return;
    if (remove("/tmp/oa-splash.pid") == 0 &&
        c && c->api && c->api->log)
        c->api->log(c->api->priv, OA_LOG_INFO,
                    "ui_omarchy: boot splash released pid=%d", pid);
}

/* Transient navigation snapshot for reload handoff (v9 blob):
 * screen/zone/focus/menu/external-source state as left at
 * unload, restored in m_start so a module reload resumes where
 * the user (or a test drive) left off instead of resetting to
 * HOME. Settings themselves already lived in the blob. */
static void nav_snapshot(struct ctx *c, oa_omarchy_state *st)
{
    st->nav_screen = c->screen;
    st->nav_zone = c->zone;
    st->nav_focus = c->focus;
    st->nav_bar_focus = c->bar_focus;
    st->nav_app_focus = c->app_focus;
    st->nav_settings_focus = c->settings_focus;
    st->nav_lm_open = c->lm_open;
    st->nav_lm_kind = c->lm_kind;
    st->nav_lm_sel = c->lm_sel;
    st->nav_lm_detail = c->lm_detail;
    st->nav_source_external = c->source_external;
    st->nav_tv_active = c->tv_active;
    st->nav_source_overlay_type = c->source_overlay_type;
}

static void nav_apply(struct ctx *c)
{
    const oa_omarchy_state *sv = c->state;
    if (!sv)
        return;
    if (sv->nav_screen >= 0 && sv->nav_screen <= SCREEN_CINEMARCHY)
        c->screen = sv->nav_screen;
    c->zone = sv->nav_zone == ZONE_BAR ? ZONE_BAR : ZONE_CONTENT;
    c->focus = sv->nav_focus;
    c->bar_focus = sv->nav_bar_focus;
    c->app_focus = sv->nav_app_focus;
    c->settings_focus = sv->nav_settings_focus;
    c->source_external = sv->nav_source_external != 0;
    c->tv_active = sv->nav_tv_active != 0;
    c->source_overlay_type = sv->nav_source_overlay_type;
    if (sv->nav_lm_open) {
        c->lm_kind = sv->nav_lm_kind;
        c->lm_detail = sv->nav_lm_detail;
        c->lm_open = 1;
        lm_fill(c, c->lm_kind);
        if (sv->nav_lm_sel >= 0 && sv->nav_lm_sel < c->lm_n)
            c->lm_sel = sv->nav_lm_sel;
    }
}

static int m_start(void *v)
{
    struct ctx *c = v;
    if (c->active || c->cleanup_task || c->cleanup_state) return -EBUSY;
    long delay = atol(c->api->config_get(c->api->priv,
                                         "ui_omarchy.cleanup_delay_ms", "0"));
    c->cleanup_delay_ms = delay > 0 ? (unsigned)delay : 0;
    if (!c->state && !(c->state = state_new())) return -ENOMEM;
    if (c->have_saved) *c->state = c->saved;
    state_sanitize(c->state);
    {
        long lp = atol(c->api->config_get(c->api->priv,
                                         "ui.omarchy.long_press_ms", "600"));
        c->long_ms = lp > 0 ? (unsigned)lp : 0;
    }
    const char *tn = c->api->config_get(c->api->priv,
                                        "ui.omarchy.theme", "last-horizon");
    c->theme = 0;
    for (int i = 0; i < THEME_COUNT; i++)
        if (!strcmp(THEMES[i].name, tn)) { c->theme = i; break; }
    /* A previously persisted choice wins over the config default:
     * state blob (reload handoff) first, then the settings DB
     * (cold-boot truth). */
    if (c->state && c->state->theme_idx >= 0)
        c->theme = c->state->theme_idx;
    {
        const oa_settings_iface *set =
            c->api->lookup(c->api->priv, OA_SVC_SETTINGS, 1);
        int ti;
        if (set && set->get_int &&
            set->get_int("m_omarchy_theme", &ti) == 0 &&
            ti >= 0 && ti < THEME_COUNT)
            c->theme = ti;
        if (set)
            c->api->release(c->api->priv, OA_SVC_SETTINGS);
    }
    lang_resolve(c);
    {
        const oa_settings_iface *set =
            c->api->lookup(c->api->priv, OA_SVC_SETTINGS, 1);
        int po = -1, t24 = 0;
        if (set && set->get_int &&
            set->get_int("m_omarchy_panel_opacity", &po) == 0 &&
            po >= 20 && po <= 100)
            c->panel_opacity = po;
        else
            c->panel_opacity = 80;
        if (set && set->get_int &&
            set->get_int("m_omarchy_time24", &t24) == 0)
            c->time24 = t24 == 1; /* column default -1 = unset = 12h */
        if (set)
            c->api->release(c->api->priv, OA_SVC_SETTINGS);
    }
    {
        /* Timezone selection persists in /conf/oa_timezone (absent =
         * Auto); the boot hook already exported TZ, re-apply here so
         * UI reloads keep the user's choice. */
        c->tz_idx = 0;
        FILE *tf = fopen("/conf/oa_timezone", "r");
        if (tf) {
            char zbuf[64];
            if (fgets(zbuf, sizeof zbuf, tf)) {
                size_t ln = strlen(zbuf);
                while (ln && (zbuf[ln - 1] == '\n' || zbuf[ln - 1] == '\r'))
                    zbuf[--ln] = '\0';
                for (int i = 1; i < TZ_COUNT; i++)
                    if (!strcmp(zbuf, TZ_ZONES[i]))
                        c->tz_idx = i;
            }
            fclose(tf);
        }
        tz_apply(c);
    }
    c->d = c->api->lookup(c->api->priv, OA_SVC_UI_ENGINE, 2);
    if (!c->d)
        return -1;
    c->active = 1;
    if (c->d->register_skin_dispatch(&g_skin, c, dispatch) != 0) {
        c->active = 0;
        c->api->release(c->api->priv, OA_SVC_UI_ENGINE);
        c->d = NULL;
        return -1;
    }
    c->removed = c->api->subscribe(c->api->priv, OA_TOPIC_SERVICE_REMOVED, removed, c);
    c->changed = c->api->subscribe(c->api->priv, OA_TOPIC_MODULE_CHANGED, changed, c);
    c->src_key = c->api->subscribe(c->api->priv, OA_TOPIC_SOURCE, source_changed, c);
    c->goto_key = c->api->subscribe(c->api->priv, OA_TOPIC_UI_GOTO, ui_goto_changed, c);
    c->pwr_key = c->api->subscribe(c->api->priv, OA_TOPIC_POWER, power_changed, c);
    if (!c->removed || !c->changed || !c->src_key || !c->goto_key || !c->pwr_key)
        return -1;
    c->lua = c->api->lookup(c->api->priv, OA_SVC_UI_LUA, OA_LUA_API_VERSION);
    if (atoi(c->api->config_get(c->api->priv, "ui.omarchy.lua", "0")) == 1) {
        oa_lua_status st;
        if (!c->lua || c->lua->status(&st) != 0 || !st.loaded)
            return -1;
    }
    fonts_load(c);
    apps_load(c);
    dock_build(c);
    c->last_input_ms = now_ms_of(c);
    /* 1 s: the top-bar clock shows seconds (upstream bar clock). */
    c->clock_timer = c->api->timer_add(c->api->priv, 1000, 1000, clock_tick, c);
    if (c->have_saved)
        nav_apply(c);
    splash_stop(c);
    if (c->api->config_get(c->api->priv, "ui.paint", "1")[0] == '1')
        paint(c);
    return 0;
}

static int cleanup_step(void *v, uint32_t *delay_ms)
{
    (void)delay_ms;
    struct ctx *c = v;
    free(c->cleanup_state);
    c->cleanup_state = NULL;
    c->cleanup_task = 0;
    return OA_SCHED_DONE;
}

static void cancel_cleanup(struct ctx *c)
{
    if (c->cleanup_task) {
        const oa_sched_iface *s =
            c->api->lookup(c->api->priv, OA_SVC_SCHED, 1);
        if (s) {
            (void)s->cancel(s->context, c->cleanup_task);
            c->api->release(c->api->priv, OA_SVC_SCHED);
        }
        c->cleanup_task = 0;
    }
    free(c->cleanup_state);
    c->cleanup_state = NULL;
}

/* ABI 3 gate: invalidate callbacks and tear down the engine/lua registrations
 * synchronously, snapshot/detach the cached skin state, then free it from a
 * scheduler slice after ui_omarchy.cleanup_delay_ms. */
static int m_quiesce(void *v)
{
    struct ctx *c = v;
    if (!c) return 0;
    if (c->cleanup_task || c->cleanup_state) return -EAGAIN;
    c->active = 0;
    if (c->rebind) {
        c->api->timer_del(c->api->priv, c->rebind);
        c->rebind = 0;
    }
    if (c->removed) {
        c->api->unsubscribe(c->api->priv, c->removed);
        c->removed = 0;
    }
    if (c->changed) {
        c->api->unsubscribe(c->api->priv, c->changed);
        c->changed = 0;
    }
    if (c->src_key) {
        c->api->unsubscribe(c->api->priv, c->src_key);
        c->src_key = 0;
    }
    if (c->goto_key) {
        c->api->unsubscribe(c->api->priv, c->goto_key);
        c->goto_key = 0;
    }
    if (c->pwr_key) {
        c->api->unsubscribe(c->api->priv, c->pwr_key);
        c->pwr_key = 0;
    }
    if (c->d) {
        c->d->unregister_skin(&g_skin);
        c->api->release(c->api->priv, OA_SVC_UI_ENGINE);
        c->d = NULL;
    }
    if (c->lua) {
        c->api->release(c->api->priv, OA_SVC_UI_LUA);
        c->lua = NULL;
    }
    if (c->clock_timer) {
        c->api->timer_del(c->api->priv, c->clock_timer);
        c->clock_timer = 0;
    }
    if (c->volume_timer) {
        c->api->timer_del(c->api->priv, c->volume_timer);
        c->volume_timer = 0;
    }
    if (c->source_overlay_timer) {
        c->api->timer_del(c->api->priv, c->source_overlay_timer);
        c->source_overlay_timer = 0;
    }
    c->source_overlay_show = 0;
    c->sleep_sec = 0; /* stock clearTimers on standby/stop entry */
    c->volume_show = 0;
    press_clear_transient(c);
    fonts_free(c);
    c->suspended = 0;
    oa_omarchy_state *st = c->state;
    c->state = NULL;
    if (!st) return 0;
    c->saved = *st;
    nav_snapshot(c, &c->saved);
    c->have_saved = 1;
    if (!c->cleanup_delay_ms) {
        free(st);
        return 0;
    }
    c->cleanup_state = st;
    const oa_sched_iface *s =
        c->api->lookup(c->api->priv, OA_SVC_SCHED, 1);
    if (!s) {
        free(st);
        c->cleanup_state = NULL;
        return 0;
    }
    uint32_t id = 0;
    int rc = s->submit(s->context, cleanup_step, c, c->cleanup_delay_ms, &id);
    c->api->release(c->api->priv, OA_SVC_SCHED);
    if (rc) {
        free(st);
        c->cleanup_state = NULL;
        return -EIO;
    }
    c->cleanup_task = id;
    return -EAGAIN;
}

static void m_stop(void *v)
{
    struct ctx *c = v;
    c->active = 0;
    if (c->removed) c->api->unsubscribe(c->api->priv, c->removed);
    if (c->changed) c->api->unsubscribe(c->api->priv, c->changed);
    if (c->src_key) c->api->unsubscribe(c->api->priv, c->src_key);
    if (c->goto_key)
        c->api->unsubscribe(c->api->priv, c->goto_key);
    if (c->pwr_key)
        c->api->unsubscribe(c->api->priv, c->pwr_key);
    c->removed = c->changed = c->src_key = c->goto_key = c->pwr_key = 0;
    if (c->rebind) c->api->timer_del(c->api->priv, c->rebind);
    c->rebind = 0;
    if (c->d) {
        c->d->unregister_skin(&g_skin);
        c->api->release(c->api->priv, OA_SVC_UI_ENGINE);
        c->d = NULL;
    }
    if (c->lua) {
        c->api->release(c->api->priv, OA_SVC_UI_LUA);
        c->lua = NULL;
    }
    if (c->clock_timer) {
        c->api->timer_del(c->api->priv, c->clock_timer);
        c->clock_timer = 0;
    }
    if (c->volume_timer) {
        c->api->timer_del(c->api->priv, c->volume_timer);
        c->volume_timer = 0;
    }
    if (c->source_overlay_timer) {
        c->api->timer_del(c->api->priv, c->source_overlay_timer);
        c->source_overlay_timer = 0;
    }
    c->source_overlay_show = 0;
    c->volume_show = 0;
    if (c->boot_timer) {
        c->api->timer_del(c->api->priv, c->boot_timer);
        c->boot_timer = 0;
    }
    free(c->boot_bg);
    c->boot_bg = NULL;
    c->boot_active = 0;
    c->boot_fading = 0;
    if (c->fade_timer) {
        c->api->timer_del(c->api->priv, c->fade_timer);
        c->fade_timer = 0;
    }
    if (c->anim_timer) {
        c->api->timer_del(c->api->priv, c->anim_timer);
        c->anim_timer = 0;
    }
    c->screen_fade_active = 0;
    c->fade_active = 0;
    free(c->wp_scratch);
    c->wp_scratch = NULL;
    c->wp_scratch_len = 0;
    free(c->wp_dim_buf);
    c->wp_dim_buf = NULL;
    c->wp_dim_len = 0;
    c->wp_dim_key[0] = 0;
    intro_stop(c);
    miracast_stop(c);
    stream_stop(c);
    shot_video_finish(c, 0); /* abort any in-flight multi-frame capture */
    press_clear_transient(c);
    fonts_free(c);
    c->suspended = 0;
    cancel_cleanup(c);
    free(c->state);
    c->state = NULL;
}

static void m_destroy(void *v)
{
    struct ctx *c = v;
    cancel_cleanup(c);
    for (int i = 0; i < c->text_cache_n; i++) {
        free(c->text_cache[i].buf);
        free(c->text_cache[i].line);
    }
    fonts_free(c);
    free(c->state);
    free(c);
}

static size_t m_save(void *v, void *buf, size_t cap)
{
    struct ctx *c = v;
    oa_omarchy_state *st = c->state;
    oa_omarchy_state tmp;
    if (!st) {
        if (!c->have_saved) return 0;
        st = &c->saved;
    }
    tmp = *st;
    nav_snapshot(c, &tmp);
    if (buf && cap >= sizeof tmp) memcpy(buf, &tmp, sizeof tmp);
    return sizeof tmp;
}

static int m_restore(void *v, const void *buf, size_t len)
{
    struct ctx *c = v;
    if (!buf) return -1;
    oa_omarchy_state in;
    int keep_theme = 0;
    memset(&in, 0, sizeof in);
    if (len == sizeof(oa_omarchy_state)) {
        memcpy(&in, buf, sizeof in);
        if (in.magic != OA_OMARCHY_STATE_MAGIC ||
            in.version != OA_OMARCHY_STATE_VERSION)
            return -1;
    } else if (len == OA_OMARCHY_STATE_V8_SIZE) {
        /* v8 blob: + persisted theme index; nav fields start
         * zeroed (HOME screen, focus 0) via the memset above. */
        memcpy(&in, buf, OA_OMARCHY_STATE_V8_SIZE);
        if (in.magic != OA_OMARCHY_STATE_MAGIC || in.version != 8u)
            return -1;
        in.version = OA_OMARCHY_STATE_VERSION;
        keep_theme = 1;
    } else if (len == OA_OMARCHY_STATE_V7_SIZE) {
        /* v7 blob: + persisted theme index (follow config). */
        memcpy(&in, buf, OA_OMARCHY_STATE_V7_SIZE);
        if (in.magic != OA_OMARCHY_STATE_MAGIC || in.version != 7u)
            return -1;
        in.version = OA_OMARCHY_STATE_VERSION;
        in.theme_idx = -1;
    } else if (len == OA_OMARCHY_STATE_V6_SIZE) {
        /* v6 blob: vendor-junk default-hide seeds on first apps load
         * (junk_seeded stays 0 after the zeroed copy). */
        memcpy(&in, buf, OA_OMARCHY_STATE_V6_SIZE);
        if (in.magic != OA_OMARCHY_STATE_MAGIC || in.version != 6u)
            return -1;
        in.version = OA_OMARCHY_STATE_VERSION;
    } else if (len == OA_OMARCHY_STATE_V5_SIZE) {
        /* v5 blob: + screensaver idle; boot screen starts at start. */
        memcpy(&in, buf, OA_OMARCHY_STATE_V5_SIZE);
        if (in.magic != OA_OMARCHY_STATE_MAGIC || in.version != 5u)
            return -1;
        in.version = OA_OMARCHY_STATE_VERSION;
        in.boot_mode = 0;
    } else if (len == OA_OMARCHY_STATE_V4_SIZE) {
        /* v4 blob: + wallpaper; saver idle starts at 2.5 min. */
        memcpy(&in, buf, OA_OMARCHY_STATE_V4_SIZE);
        if (in.magic != OA_OMARCHY_STATE_MAGIC || in.version != 4u)
            return -1;
        in.version = OA_OMARCHY_STATE_VERSION;
        in.saver_idle_idx = SAVER_IDLE_DEFAULT;
    } else if (len == OA_OMARCHY_STATE_V3_SIZE) {
        /* v3 blob: + text scale; wallpaper starts at Follow theme. */
        memcpy(&in, buf, OA_OMARCHY_STATE_V3_SIZE);
        if (in.magic != OA_OMARCHY_STATE_MAGIC || in.version != 3u)
            return -1;
        in.version = OA_OMARCHY_STATE_VERSION;
        in.wp_pick = -2;
        in.wp_dim = 0;
        in.saver_idle_idx = SAVER_IDLE_DEFAULT;
    } else if (len == OA_OMARCHY_STATE_V2_SIZE) {
        /* v2 blob: + order/hidden; text scale starts at Normal. */
        memcpy(&in, buf, OA_OMARCHY_STATE_V2_SIZE);
        if (in.magic != OA_OMARCHY_STATE_MAGIC || in.version != 2u)
            return -1;
        in.version = OA_OMARCHY_STATE_VERSION;
        in.text_scale_idx = TEXT_SCALE_DEFAULT;
        in.wp_pick = -2;
        in.wp_dim = 0;
        in.saver_idle_idx = SAVER_IDLE_DEFAULT;
    } else if (len == OA_OMARCHY_STATE_V1_SIZE) {
        /* v1 blob: colors/layout/screen only; order/hidden start empty. */
        memcpy(&in, buf, OA_OMARCHY_STATE_V1_SIZE);
        if (in.magic != OA_OMARCHY_STATE_MAGIC || in.version != 1u)
            return -1;
        in.version = OA_OMARCHY_STATE_VERSION;
        in.text_scale_idx = TEXT_SCALE_DEFAULT;
        in.wp_pick = -2;
        in.wp_dim = 0;
        in.saver_idle_idx = SAVER_IDLE_DEFAULT;
    } else {
        return -1;
    }
    if (len != sizeof(oa_omarchy_state) && !keep_theme)
        in.theme_idx = -1; /* migrated blobs follow the config theme */
    state_sanitize(&in);
    c->saved = in;
    c->have_saved = 1;
    if (!c->state && !(c->state = state_new())) return -1;
    *c->state = in;
    return 0;
}

static int m_suspend(void *v)
{
    struct ctx *c = v;
    if (!c->active) return 0;
    c->suspended = 1;
    if (c->rebind) c->api->timer_del(c->api->priv, c->rebind);
    c->rebind = 0;
    if (c->volume_timer) {
        c->api->timer_del(c->api->priv, c->volume_timer);
        c->volume_timer = 0;
    }
    if (c->source_overlay_timer) {
        c->api->timer_del(c->api->priv, c->source_overlay_timer);
        c->source_overlay_timer = 0;
    }
    c->source_overlay_show = 0;
    c->sleep_sec = 0; /* stock clearTimers on standby/stop entry */
    c->volume_show = 0;
    press_clear_transient(c);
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
    if (!c->active || !c->state || c->d) return -1;
    c->d = c->api->lookup(c->api->priv, OA_SVC_UI_ENGINE, 2);
    if (!c->d)
        return -1;
    if (c->d->register_skin_dispatch(&g_skin, c, dispatch) != 0) {
        c->api->release(c->api->priv, OA_SVC_UI_ENGINE);
        c->d = NULL;
        return -1;
    }
    c->suspended = 0;
    c->net_mode = 0; /* RAM-standby resume is never a network-mode wake */
    paint(c);
    return 0;
}

static const oa_module g_module = {
    .magic = OA_MODULE_MAGIC,
    .abi = OA_ABI_VERSION,
    .size = sizeof(oa_module),
    .name = "ui_omarchy",
    .version = "0.3",
    .requires = { OA_SVC_UI_ENGINE, "" },
    .init = m_init,
    .start = m_start,
    .stop = m_stop,
    .suspend = m_suspend,
    .resume = m_resume,
    .destroy = m_destroy,
    .save = m_save,
    .restore = m_restore,
    .quiesce = m_quiesce,
};

OA_MODULE_EXPORT(g_module)

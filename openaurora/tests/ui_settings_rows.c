/* Picture-settings row selection over ui.engine: Up/Down moves the FA row
 * highlight (settings_focus_N at 20, row_y), skips the disabled "Beeld zoomen"
 * row 6, clamps at both ends, and Exit returns to the quick tiles. Synthetic
 * 4x4 blobs stand in for the real assets; the recorder checks blit positions. */
#include <assert.h>
#include <stdio.h>
#include <string.h>

#include "host.h"
#include "openaurora/events.h"
#include "openaurora/services.h"
#include "ui_nav_trace.h"

static char g_dir[256];
static int g_sat_ready; /* satellite vt+0x50 ready model (antenna segment: 0) */

static const char *config(void *ud, const char *key, const char *def)
{
    (void)ud;
    if (!strcmp(key, "ui.screen")) return "settings_list";
    if (!strcmp(key, "ui.dir")) return g_dir;
    if (!strcmp(key, "ui.ok_file")) return "";
    if (!strcmp(key, "ui.fps")) return "0";
    if (!strcmp(key, "ui.rail_hl")) return "0";
    if (!strcmp(key, "satellite.ready")) return g_sat_ready ? "1" : "0";
    if (!strcmp(key, "installation.usb_present")) return "1";
    return def;
}

static int command(oa_host *host, const char *text, char *out, size_t cap)
{
    char line[160];
    snprintf(line, sizeof line, "%s", text);
    return oa_control_command(host, line, out, cap);
}

static void blob(const char *name)
{
    char path[320];
    snprintf(path, sizeof path, "%s/%s.rgba", g_dir, name);
    FILE *f = fopen(path, "wb");
    assert(f);
    unsigned char hdr[12] = { 'O', 'A', 'I', '1', 4, 0, 0, 0, 4, 0, 0, 0 };
    assert(fwrite(hdr, 1, sizeof hdr, f) == sizeof hdr);
    for (int i = 0; i < 4 * 4; i++) {
        unsigned char px[4] = { 10, 20, 30, 255 };
        assert(fwrite(px, 1, sizeof px, f) == sizeof px);
    }
    assert(fclose(f) == 0);
}

static int blit_at(const oa_nav_trace *trace, int x, int y)
{
    int n = trace->blit_count();
    for (int i = 0; i < n; i++) {
        int bx, by, bw, bh;
        if (trace->blit_at(i, &bx, &by, &bw, &bh) == 0 && bx == x && by == y && bw == 4 && bh == 4)
            return 1;
    }
    return 0;
}

static int last_blit_at(const oa_nav_trace *trace, int x, int y)
{
    int n = trace->blit_count();
    if (n <= 0) return 0;
    int bx, by, bw, bh;
    return trace->blit_at(n - 1, &bx, &by, &bw, &bh) == 0 &&
           bx == x && by == y && bw == 4 && bh == 4;
}

static void key(oa_host *host, int id)
{
    oa_key_event ev = { .id = (uint8_t)id, .kind = OA_KEY_PRESS };
    host->api.emit(host, OA_TOPIC_KEY, &ev);
    oa_host_dispatch_posts(host);
}

static int row_y(int sel) { return 186 + 70 * sel; } /* firmware listBox+insets */

int main(int argc, char **argv)
{
    assert(argc == 3);
    snprintf(g_dir, sizeof g_dir, "%s", argv[2]);
    blob("settings_panel");
    for (int i = 0; i < 16; i++) {
        char name[32];
        snprintf(name, sizeof name, "settings_focus_%d", i);
        blob(name);
    }

    oa_host host;
    assert(!oa_host_init(&host, argv[1], NULL));
    host.log_level = OA_LOG_ERROR;
    host.api.config_get = config;
    char out[256];

    assert(!command(&host, "load nav_display", out, sizeof out) && strstr(out, "ok"));
    assert(!command(&host, "start nav_display", out, sizeof out) && !strcmp(out, "ok\n"));
    assert(!command(&host, "load ui_engine", out, sizeof out) && strstr(out, "ok"));
    assert(!command(&host, "start ui_engine", out, sizeof out) && !strcmp(out, "ok\n"));
    assert(!command(&host, "load ui_vendor", out, sizeof out) && strstr(out, "ok"));
    assert(!command(&host, "start ui_vendor", out, sizeof out) && !strcmp(out, "ok\n"));

    const oa_nav_trace *trace = host.api.lookup(&host, OA_SVC_NAV_TRACE, 1);
    const oa_portal_iface *portal = host.api.lookup(&host, OA_SVC_PORTAL, 1);
    assert(trace && portal);
    assert(portal->screen() == 4);
    assert(blit_at(trace, 0, 0) && last_blit_at(trace, 0, 0)); /* panel, no row */
    assert(!blit_at(trace, 20, row_y(0))); /* no row focused at start */

    /* Geluid tab first (from the unfocused start): Right switches to
     * the tab bar, Down walks the 12 visible catalogue rows and clamps,
     * Up at row 0 returns to the tab bar, Left switches back. */
    key(&host, 22);                               /* Right -> Geluid tab */
    assert(portal->screen() == 4);
    assert(last_blit_at(trace, 0, 0));            /* panel, no row focused */
    for (int i = 0; i < 12; i++) key(&host, 19);
    assert(last_blit_at(trace, 20, row_y(11)));
    key(&host, 19);                               /* clamp at last row */
    assert(last_blit_at(trace, 20, row_y(11)));
    /* Select on ADVANCE_SETTINGS opens the advanced dialog (9 visible
     * rows); Exit returns to the Geluid list unfocused. */
    key(&host, 53);                               /* Select -> Advanced */
    assert(portal->screen() == 10);
    assert(last_blit_at(trace, 0, 0));
    for (int i = 0; i < 9; i++) key(&host, 19);
    assert(last_blit_at(trace, 20, row_y(8)));
    key(&host, 19);                               /* clamp */
    assert(last_blit_at(trace, 20, row_y(8)));
    for (int i = 0; i < 8; i++) key(&host, 20);   /* to EQUALIZER row0 */
    key(&host, 53);                               /* Select -> equalizer */
    assert(portal->screen() == 11);
    assert(last_blit_at(trace, 0, 0));
    for (int i = 0; i < 6; i++) key(&host, 19);
    assert(last_blit_at(trace, 20, row_y(5)));
    key(&host, 10);                               /* Exit -> advanced sound */
    assert(portal->screen() == 10);
    key(&host, 10);                               /* Exit -> Geluid list */
    assert(portal->screen() == 4);
    /* BT row (visible 4) Select opens the bluetooth select screen. */
    for (int i = 0; i < 5; i++) key(&host, 19);
    key(&host, 53);                               /* Select -> BT select */
    assert(portal->screen() == 12);
    assert(last_blit_at(trace, 0, 0));
    key(&host, 19);                               /* Down -> enable row */
    assert(last_blit_at(trace, 20, row_y(0)));
    key(&host, 10);                               /* Exit -> Geluid list */
    assert(portal->screen() == 4);
    /* Netwerk tab (2): Right from Geluid, 4 default-visible rows;
     * Installation (3): Right again, 16 rows; System (4): Right again,
     * 12 rows; Left walks back through all three. */
    key(&host, 22);                               /* Right -> Netwerk tab */
    assert(last_blit_at(trace, 0, 0));
    for (int i = 0; i < 4; i++) key(&host, 19);
    assert(last_blit_at(trace, 20, row_y(3)));
    for (int i = 0; i < 4; i++) key(&host, 20);   /* back to tab bar */
    assert(last_blit_at(trace, 0, 0));
    key(&host, 22);                               /* Right -> Installation */
    assert(last_blit_at(trace, 0, 0));
    for (int i = 0; i < 16; i++) key(&host, 19);
    assert(last_blit_at(trace, 20, row_y(15)));
    for (int i = 0; i < 16; i++) key(&host, 20);  /* back to tab bar */
    assert(last_blit_at(trace, 0, 0));
    /* TKGS row Select opens the TKGS settings screen (19). */
    key(&host, 19);                               /* Down -> TKGS row */
    assert(last_blit_at(trace, 20, row_y(0)));
    key(&host, 53);                               /* Select -> tkgs settings */
    assert(portal->screen() == 19);
    key(&host, 10);                               /* Exit -> Installation list */
    assert(portal->screen() == 4);
    assert(last_blit_at(trace, 0, 0));
    /* SIGNAL_INFORMATION row (visible 14) Select opens the signal
     * information selection screen (13). */
    for (int i = 0; i < 15; i++) key(&host, 19);
    assert(last_blit_at(trace, 20, row_y(14)));
    key(&host, 53);                               /* Select -> signal info */
    assert(portal->screen() == 13);
    key(&host, 10);                               /* Exit -> Installation list */
    assert(portal->screen() == 4);
    /* MANUAL_SEARCH row (visible 3) Select opens the manual search
     * screen (14) with the Box A search-type rows. */
    for (int i = 0; i < 4; i++) key(&host, 19);
    assert(last_blit_at(trace, 20, row_y(3)));
    key(&host, 53);                               /* Select -> manual search */
    assert(portal->screen() == 14);
    key(&host, 10);                               /* Exit -> Installation list */
    assert(portal->screen() == 4);
    /* INSTALLATION_SETTINGS row (visible 7) Select opens the
     * installation-settings screen (15); Right toggles standby. */
    for (int i = 0; i < 8; i++) key(&host, 19);
    assert(last_blit_at(trace, 20, row_y(7)));
    key(&host, 53);                               /* Select -> installation settings */
    assert(portal->screen() == 15);
    key(&host, 22);                               /* Right: toggle standby search */
    assert(portal->screen() == 15);
    key(&host, 10);                               /* Exit -> Installation list */
    assert(portal->screen() == 4);
    /* AUTO_SEARCH row (visible 2) Select opens the auto-search
     * type menu (16). */
    for (int i = 0; i < 3; i++) key(&host, 19);
    assert(last_blit_at(trace, 20, row_y(2)));
    key(&host, 53);                               /* Select -> auto search */
    assert(portal->screen() == 16);
    key(&host, 10);                               /* Exit -> Installation list */
    assert(portal->screen() == 4);
    /* NETWORK_SEARCH row (visible 4) Select opens the network
     * search menu (17). */
    for (int i = 0; i < 5; i++) key(&host, 19);
    assert(last_blit_at(trace, 20, row_y(4)));
    key(&host, 53);                               /* Select -> network search */
    assert(portal->screen() == 17);
    key(&host, 10);                               /* Exit -> Installation list */
    assert(portal->screen() == 4);
    /* FIRST_TIME_INSTALLATION row (visible 15) Select opens the
     * confirm-prompt screen (18). */
    for (int i = 0; i < 16; i++) key(&host, 19);
    assert(last_blit_at(trace, 20, row_y(15)));
    key(&host, 53);                               /* Select -> first install */
    assert(portal->screen() == 18);
    key(&host, 10);                               /* Exit -> Installation list */
    assert(portal->screen() == 4);
    /* TKGS_SETTINGS_TITLE row (visible 0) Select opens the TKGS
     * settings screen (19); Down+Right edits operating mode. */
    key(&host, 19);                               /* Down -> TKGS row */
    assert(last_blit_at(trace, 20, row_y(0)));
    key(&host, 53);                               /* Select -> tkgs settings */
    assert(portal->screen() == 19);
    key(&host, 19);                               /* Down -> Operating Mode */
    key(&host, 22);                               /* Right: cycle mode */
    assert(portal->screen() == 19);
    key(&host, 10);                               /* Exit -> Installation list */
    assert(portal->screen() == 4);
    /* FRANSAT row (visible 1) Select opens the Fransat menu (20). */
    key(&host, 19);
    key(&host, 19);                               /* Down x2 -> FRANSAT row */
    assert(last_blit_at(trace, 20, row_y(1)));
    key(&host, 53);                               /* Select -> fransat menu */
    assert(portal->screen() == 20);
    key(&host, 10);                               /* Exit -> Installation list */
    assert(portal->screen() == 4);
    /* CHANGE_PIN_CODE row (visible 9) Select opens PIN change (21). */
    for (int i = 0; i < 10; i++) key(&host, 19);
    assert(last_blit_at(trace, 20, row_y(9)));
    key(&host, 53);                               /* Select -> password gate */
    assert(portal->screen() == 32);
    key(&host, 10);                               /* Exit -> Installation list */
    assert(portal->screen() == 4);
    /* SATELLITE_SETTINGS row (visible 6) Select opens the satellite
     * settings screen (22). */
    for (int i = 0; i < 7; i++) key(&host, 19);
    assert(last_blit_at(trace, 20, row_y(6)));
    key(&host, 53);                               /* Select -> satellite settings */
    assert(portal->screen() == 22);
    key(&host, 53);                               /* Select -> satellite list */
    assert(portal->screen() == 23);
    key(&host, 10);                               /* Exit -> satellite settings */
    assert(portal->screen() == 22);
    /* ANTENNA_INSTALLATION (visible 1, not ready) Select opens the
     * antenna-type screen (24). */
    key(&host, 19);                               /* Down -> antenna row */
    key(&host, 53);                               /* Select -> antenna type */
    assert(portal->screen() == 24);
    key(&host, 53);                               /* Select -> antenna dialog */
    assert(portal->screen() == 30);
    key(&host, 10);                               /* Exit -> antenna type */
    assert(portal->screen() == 24);
    key(&host, 10);                               /* Exit -> satellite settings */
    assert(portal->screen() == 22);
    /* TUNER_CONFIGURATION (visible 3) Select opens SatCable (25). */
    key(&host, 19);
    key(&host, 19);                               /* Down x2 -> tuner config */
    key(&host, 53);                               /* Select -> sat cable */
    assert(portal->screen() == 25);
    key(&host, 22);                               /* Right: toggle DUAL */
    assert(portal->screen() == 25);
    key(&host, 10);                               /* Exit -> satellite settings */
    assert(portal->screen() == 22);
    /* SATCODX (visible 2) Select opens the SatcoDX screen (26)
     * when the satellite check passes. */
    g_sat_ready = 1;
    key(&host, 20);                               /* Up -> SATCODX row */
    key(&host, 53);                               /* Select -> satcodx */
    assert(portal->screen() == 26);
    key(&host, 10);                               /* Exit -> satellite settings */
    assert(portal->screen() == 22);
    g_sat_ready = 0;
    key(&host, 10);                               /* Exit -> Installation list */
    assert(portal->screen() == 4);
    /* POLSAT_HOME_TRANSPONDER row (visible 13) Select opens the
     * transponder list screen (27). */
    for (int i = 0; i < 14; i++) key(&host, 19);
    assert(last_blit_at(trace, 20, row_y(13)));
    key(&host, 53);                               /* Select -> polsat list */
    assert(portal->screen() == 27);
    key(&host, 53);                               /* Select -> TP edit */
    assert(portal->screen() == 31);
    key(&host, 10);                               /* Exit -> transponder list */
    assert(portal->screen() == 27);
    key(&host, 22);                               /* Right: delete (empty list, no-op) */
    assert(portal->screen() == 27);
    key(&host, 10);                               /* Exit -> Installation list */
    assert(portal->screen() == 4);
    /* CLEAR_SERVICE_LIST row (visible 8) Select opens the clear
     * prompt screen (28). */
    for (int i = 0; i < 9; i++) key(&host, 19);
    assert(last_blit_at(trace, 20, row_y(8)));
    key(&host, 53);                               /* Select -> clear services */
    assert(portal->screen() == 28);
    key(&host, 10);                               /* Exit -> Installation list */
    assert(portal->screen() == 4);
    /* EXPORT_CHANNEL_LIST_TO_USB row (visible 11) Select opens the
     * USB operation screen (29). */
    for (int i = 0; i < 12; i++) key(&host, 19);
    assert(last_blit_at(trace, 20, row_y(11)));
    key(&host, 53);                               /* Select -> channel list USB */
    assert(portal->screen() == 29);
    key(&host, 10);                               /* Exit -> Installation list */
    assert(portal->screen() == 4);
    key(&host, 22);                               /* Right -> System tab */
    assert(last_blit_at(trace, 0, 0));
    for (int i = 0; i < 12; i++) key(&host, 19);
    assert(last_blit_at(trace, 20, row_y(11)));
    for (int i = 0; i < 12; i++) key(&host, 20);  /* back to tab bar */
    assert(last_blit_at(trace, 0, 0));
    key(&host, 21);                               /* Left -> Installation */
    assert(last_blit_at(trace, 0, 0));
    key(&host, 21);                               /* Left -> Netwerk tab */
    assert(last_blit_at(trace, 0, 0));
    key(&host, 21);                               /* Left -> Geluid tab */
    assert(last_blit_at(trace, 0, 0));
    key(&host, 19);                               /* Down -> Geluid row0 */
    assert(last_blit_at(trace, 20, row_y(0)));
    key(&host, 20);                               /* Up -> tab bar */
    assert(last_blit_at(trace, 0, 0));
    key(&host, 21);                               /* Left -> Beeld tab */
    assert(last_blit_at(trace, 0, 0));

    key(&host, 19);                               /* Down: first row */
    assert(last_blit_at(trace, 20, row_y(0)));
    key(&host, 19);
    assert(last_blit_at(trace, 20, row_y(1)));
    key(&host, 19);
    key(&host, 19);
    key(&host, 19);
    assert(last_blit_at(trace, 20, row_y(4)));
    key(&host, 19);
    assert(last_blit_at(trace, 20, row_y(5)));
    key(&host, 19);                               /* skip disabled row 6 */
    assert(last_blit_at(trace, 20, row_y(7)));
    assert(!last_blit_at(trace, 20, row_y(6)));
    key(&host, 19);
    assert(last_blit_at(trace, 20, row_y(8)));
    key(&host, 19);                               /* clamp */
    assert(last_blit_at(trace, 20, row_y(8)));

    key(&host, 20);                               /* Up */
    assert(last_blit_at(trace, 20, row_y(7)));
    key(&host, 20);
    assert(last_blit_at(trace, 20, row_y(5)));
    for (int i = 0; i < 5; i++) key(&host, 20);
    assert(last_blit_at(trace, 20, row_y(0)));
    key(&host, 20);                               /* clamp at the top */
    assert(last_blit_at(trace, 20, row_y(0)));

    key(&host, 10);                               /* Exit -> quick tiles */
    assert(portal->screen() == 3);

    puts("  ok   Up/Down selects settings rows at the 70 px pitch, skips row 6 and clamps; Exit returns");
    return 0;
}

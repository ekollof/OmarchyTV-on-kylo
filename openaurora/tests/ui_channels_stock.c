/* Stock channel-list mode (ui.channels_stock=1): layout fills, tab/row text
 * and selection over a synthetic analog service DB. The recorder is not
 * scanout evidence. */
#include "host.h"
#include "openaurora/channels.h"
#include "openaurora/channel_layout.h"
#include "openaurora/svg_scrollbar.h"
#include "openaurora/events.h"
#include "openaurora/goto_service.h"
#include "openaurora/services.h"
#include "openaurora/ui_engine.h"
#include "ui_nav_trace.h"
#include <assert.h>
#include <ftw.h>
#include <sqlite3.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <unistd.h>

#define FONT_RECORDS 19

static char g_modules[256], g_db[512], g_ui_dir[512], g_tmp[256];
static char g_font_index[512], g_font_pack[512], g_capture[512];
static int g_portal;
static int g_actions;
static char g_action_name[64];
/* ui.anim needs ui.clock, which needs a raw clock provider; the host loop has
 * no ticker module in this fixture, so publish monotonic milliseconds here. */
static uint64_t stock_raw_now(void) { return oa_now_ms(); }
static const oa_clock_iface stock_raw = { stock_raw_now };

static const char *config(void *p, const char *key, const char *def)
{
    (void)p;
    if (!strcmp(key, "ui.dir")) return g_ui_dir;
    if (!strcmp(key, "ui.paint")) return "1";
    if (!strcmp(key, "ui.fps")) return "0";
    if (!strcmp(key, "ui.screen")) return g_portal ? "portal" : "channels";
    if (!strcmp(key, "ui.focus")) return g_portal ? "3" : "2";
    if (!strcmp(key, "ui.text")) return "1";
    if (!strcmp(key, "ui.channels_stock")) return "1";
    if (!strcmp(key, "ui.channels_filter")) return "1";
    if (!strcmp(key, "ui.channels_edit")) return "1";
    if (!strcmp(key, "ui.channels_goto")) return "1";
    if (!strcmp(key, "ui.goto_max_digits")) return "4";
    if (!strcmp(key, "ui.goto_digit_base")) return "100";
    if (!strcmp(key, "ui.goto_timeout_ms")) return "90";
    if (!strcmp(key, "ui.anim_enable")) return "1";
    if (!strcmp(key, "i18n.profile")) return getenv("OA_CHANNELS_I18N_PROFILE");
    if (!strcmp(key, "i18n.language"))
        return getenv("OA_CHANNELS_I18N_LANG") ? getenv("OA_CHANNELS_I18N_LANG")
                                               : "dut";
    if (!strcmp(key, "ui.font_index")) return g_font_index;
    if (!strcmp(key, "ui.font_pack")) return g_font_pack;
    if (!strcmp(key, "ui.font_id")) return "7";
    if (!strcmp(key, "ui.font_num_id")) return "16";
    if (!strcmp(key, "ui.font_title_id")) return "18";
    if (!strcmp(key, "ui.channel_tab_font_id")) return "12";
    if (!strcmp(key, "ui.channel_marker_font_id")) return "1";
    if (!strcmp(key, "service_db.path")) return g_db;
    return def;
}

static void on_action(const void *ev, void *ud)
{
    (void)ud;
    const oa_action_event *a = ev;
    if (!a)
        return;
    g_actions++;
    snprintf(g_action_name, sizeof g_action_name, "%s", a->name ? a->name : "");
}

static int command(oa_host *h, const char *text, char *out, size_t cap)
{
    char line[128];
    snprintf(line, sizeof line, "%s", text);
    return oa_control_command(h, line, out, cap);
}

static void exec(sqlite3 *db, const char *sql)
{
    char *error = NULL;
    if (sqlite3_exec(db, sql, NULL, NULL, &error) != SQLITE_OK) {
        fprintf(stderr, "sql: %s\n", error ? error : "?");
        exit(1);
    }
}

/* The p0/04 channel list: 11 analog entries, numbers 1..11. */
static void make_db(const char *path)
{
    sqlite3 *db = NULL;
    assert(sqlite3_open(path, &db) == SQLITE_OK);
    exec(db,
        "CREATE TABLE DVBSerTable(m_id integer,m_handle integer,"
        "m_channel_no integer,m_lcn integer,m_type integer,m_flags integer,"
        "m_nid integer,m_onid integer,m_tsid integer,m_service_locator integer,"
        "m_video_pid integer,m_audio_pid integer,m_pmt_pid integer,"
        "m_pcr_pid integer,m_network_type integer,m_country integer,"
        "m_name_serialized blob,m_provider_serialized blob);"
        "CREATE TABLE EASISerTable(m_handle integer,m_rsn integer,"
        "m_fine_tune_offset integer,m_flags integer,m_name_serialized blob);"
        "CREATE TABLE AnalogSerTable(m_handle integer,m_channel_no integer,"
        "m_lcn integer,m_flags integer,m_type integer,m_tv_system integer,"
        "m_vps_code integer,m_aps_db_index integer,m_name_serialized blob,"
        "m_provider_serialized blob);");
    static const char *names[11] = {
        "C12", "C07", "BBC2", "C21", "CHANNEL 4", "C04", "C39", "C43",
        "BBC1", "S15", "ZDF"
    };
    /* The p0/04 list has 67 services with 11 visible rows; the extra rows are
     * below the window and only size the scrollbar. */
    for (int i = 0; i < 67; i++) {
        char name[32], sql[512];
        if (i < 11)
            snprintf(name, sizeof name, "%s", names[i]);
        else
            snprintf(name, sizeof name, "CH%02d", i + 1);
        snprintf(sql, sizeof sql,
            "INSERT INTO AnalogSerTable VALUES(%d,%d,0,0,0,0,0,0,'%s','P');",
            i + 1, i + 1, name);
        exec(db, sql);
    }
    assert(sqlite3_close(db) == SQLITE_OK);
}

static size_t build_record(unsigned char *b)
{
    const unsigned glyphs = 95;
    memcpy(b, "EF41", 4);
    b[4] = b[5] = b[6] = 0;
    b[7] = glyphs;
    for (unsigned i = 0; i < glyphs; ++i) b[8 + i] = (unsigned char)(10 + i);
    size_t at = 8 + glyphs;
    memcpy(b + at, "UTF", 3);
    b[at + 3] = b[at + 4] = 0;
    at += 5;
    memcpy(b + at, "DIM", 3);
    b[at + 3] = 0;
    b[at + 4] = glyphs;
    at += 5;
    for (unsigned i = 0; i < glyphs; ++i) {
        unsigned char *m = b + at + i * 9;
        m[0] = 0; m[1] = 0; m[2] = 1; m[3] = 1; m[4] = 3;
        m[5] = 0; m[6] = 0; m[7] = 0; m[8] = (unsigned char)i;
    }
    unsigned char *x = b + at + glyphs * 9;
    memset(x, 0, 9);
    return at + glyphs * 9 + 9;
}

static void write_bytes(const char *path, const void *data, size_t size)
{
    FILE *f = fopen(path, "wb");
    assert(f && fwrite(data, 1, size, f) == size && !fclose(f));
}

static void make_icon(const char *dir)
{
    char path[600];
    snprintf(path, sizeof path, "%s/channel_small.rgba", dir);
    unsigned char px[60 * 60 * 4];
    for (size_t i = 0; i < sizeof px; i += 4) {
        px[i] = 255; px[i + 1] = 255; px[i + 2] = 255; px[i + 3] = 255;
    }
    FILE *f = fopen(path, "wb");
    assert(f);
    const unsigned char hdr[12] = { 'O', 'A', 'I', '1', 60, 0, 0, 0, 60, 0, 0, 0 };
    assert(fwrite(hdr, 1, sizeof hdr, f) == sizeof hdr);
    assert(fwrite(px, 1, sizeof px, f) == sizeof px);
    assert(!fclose(f));
}

static void make_selector_icon(const char *dir, const char *name)
{
    char path[600];
    snprintf(path, sizeof path, "%s/%s.rgba", dir, name);
    unsigned char px[18 * 24 * 4];
    for (size_t i = 0; i < sizeof px; i += 4) {
        px[i] = px[i + 1] = px[i + 2] = px[i + 3] = 255;
    }
    FILE *f = fopen(path, "wb");
    assert(f);
    const unsigned char hdr[12] = { 'O', 'A', 'I', '1', 18, 0, 0, 0, 24, 0, 0, 0 };
    assert(fwrite(hdr, 1, sizeof hdr, f) == sizeof hdr);
    assert(fwrite(px, 1, sizeof px, f) == sizeof px);
    assert(!fclose(f));
}

static void make_font(void)
{
    unsigned char rec[4096];
    size_t rec_size = build_record(rec);
    unsigned char *pack = malloc(rec_size * FONT_RECORDS);
    assert(pack);
    for (unsigned i = 0; i < FONT_RECORDS; i++)
        memcpy(pack + i * rec_size, rec, rec_size);
    write_bytes(g_font_pack, pack, rec_size * FONT_RECORDS);
    free(pack);
    char *index = malloc(32 + FONT_RECORDS * 16);
    assert(index);
    size_t at = 0;
    at += (size_t)snprintf(index + at, 32, "%d\n", FONT_RECORDS);
    for (unsigned i = 0; i < FONT_RECORDS; i++)
        at += (size_t)snprintf(index + at, 16, "%zu\n", rec_size);
    write_bytes(g_font_index, index, at);
    free(index);
}

static int find_blit(const oa_nav_trace *trace, int x, int y, int w, int h)
{
    int n = trace->blit_count();
    for (int i = 0; i < n; ++i) {
        int bx, by, bw, bh;
        if (trace->blit_at(i, &bx, &by, &bw, &bh) == 0 &&
            bx == x && by == y && bw == w && bh == h)
            return 1;
    }
    return 0;
}

static int find_fill(const oa_nav_trace *trace, int x, int y, int w, int h,
    int r, int g, int b)
{
    int n = trace->fill_count();
    for (int i = 0; i < n; ++i) {
        int fx, fy, fw, fh, fr, fg, fb;
        if (trace->fill_at(i, &fx, &fy, &fw, &fh, &fr, &fg, &fb))
            continue;
        if (fx == x && fy == y && fw == w && fh == h &&
            fr == r && fg == g && fb == b)
            return 1;
    }
    return 0;
}

static int count_fill(const oa_nav_trace *trace, int x, int y, int w, int h,
    int r, int g, int b)
{
    int n = trace->fill_count(), hits = 0;
    for (int i = 0; i < n; ++i) {
        int fx, fy, fw, fh, fr, fg, fb;
        if (trace->fill_at(i, &fx, &fy, &fw, &fh, &fr, &fg, &fb))
            continue;
        if (fx == x && fy == y && fw == w && fh == h &&
            fr == r && fg == g && fb == b)
            hits++;
    }
    return hits;
}

static uint64_t capture_region_hash(const oa_nav_trace *trace,
    const char *path, int x, int y, int w, int h)
{
    int sw = 0, sh = 0;
    assert(!trace->counts(NULL, NULL, &sw, &sh));
    assert(x >= 0 && y >= 0 && w > 0 && h > 0 && x + w <= sw && y + h <= sh);
    assert(!trace->capture(path));
    FILE *f = fopen(path, "rb");
    assert(f);
    unsigned char row[54 * 4];
    assert((size_t)w * 4u <= sizeof row);
    uint64_t hash = 1469598103934665603ULL;
    for (int yy = 0; yy < h; yy++) {
        assert(fseek(f, (long)(((y + yy) * sw + x) * 4), SEEK_SET) == 0);
        assert(fread(row, 1, (size_t)w * 4u, f) == (size_t)w * 4u);
        for (int i = 0; i < w * 4; i++) {
            hash ^= row[i];
            hash *= 1099511628211ULL;
        }
    }
    assert(fclose(f) == 0);
    assert(unlink(path) == 0);
    return hash;
}

static int remove_entry(const char *path, const struct stat *st, int flag,
    struct FTW *ftw)
{
    (void)st; (void)flag; (void)ftw;
    return remove(path);
}

static void cleanup(void)
{
    if (g_tmp[0])
        (void)nftw(g_tmp, remove_entry, 16, FTW_DEPTH | FTW_PHYS);
}

int main(int argc, char **argv)
{
    assert(argc == 2);
    snprintf(g_modules, sizeof g_modules, "%s", argv[1]);
    snprintf(g_tmp, sizeof g_tmp, "/tmp/oa-ui-channels-stock-XXXXXX");
    assert(mkdtemp(g_tmp));
    snprintf(g_db, sizeof g_db, "%s/settings.db", g_tmp);
    const char *ui_env = getenv("OA_CHANNELS_UI_DIR");
    if (ui_env && *ui_env) {
        snprintf(g_ui_dir, sizeof g_ui_dir, "%s", ui_env);
    } else {
        snprintf(g_ui_dir, sizeof g_ui_dir, "%s/ui", g_tmp);
        assert(!mkdir(g_ui_dir, 0700));
        make_icon(g_ui_dir);
        make_selector_icon(g_ui_dir, "select_left");
        make_selector_icon(g_ui_dir, "select_right");
    }
    const char *font_index = getenv("OA_CHANNELS_FONT_INDEX");
    const char *font_pack = getenv("OA_CHANNELS_FONT_PACK");
    if (font_index && *font_index && font_pack && *font_pack) {
        snprintf(g_font_index, sizeof g_font_index, "%s", font_index);
        snprintf(g_font_pack, sizeof g_font_pack, "%s", font_pack);
    } else {
        snprintf(g_font_index, sizeof g_font_index, "%s/font.index", g_tmp);
        snprintf(g_font_pack, sizeof g_font_pack, "%s/font.pack", g_tmp);
        make_font();
    }
    make_db(g_db);

    oa_host host;
    assert(!oa_host_init(&host, g_modules, NULL));
    host.log_level = -1;
    host.api.config_get = config;
    assert(!host.api.publish(&host, OA_SVC_CLOCK, 1, &stock_raw));
    char out[512];
    assert(!command(&host, "load nav_display", out, sizeof out));
    assert(!command(&host, "start nav_display", out, sizeof out));
    assert(!command(&host, "load service_db", out, sizeof out));
    assert(!command(&host, "start service_db", out, sizeof out));
    if (getenv("OA_CHANNELS_I18N_PROFILE")) {
        assert(!command(&host, "load i18n", out, sizeof out));
        assert(!command(&host, "start i18n", out, sizeof out));
    }
    assert(!command(&host, "load ui_engine", out, sizeof out));
    assert(!command(&host, "start ui_engine", out, sizeof out));
    assert(!command(&host, "load ui_clock", out, sizeof out));
    assert(!command(&host, "start ui_clock", out, sizeof out));
    assert(!command(&host, "load ui_anim", out, sizeof out));
    assert(!command(&host, "start ui_anim", out, sizeof out));
    const oa_ui_anim_iface *test_anim =
        host.api.lookup(&host, OA_SVC_UI_ANIM, 2);
    assert(test_anim);
    assert(!command(&host, "load ui_vendor", out, sizeof out));
    assert(!command(&host, "start ui_vendor", out, sizeof out));

    const oa_nav_trace *trace = host.api.lookup(&host, OA_SVC_NAV_TRACE, 1);
    const oa_portal_iface *portal = host.api.lookup(&host, OA_SVC_PORTAL, 1);
    assert(trace && portal && portal->screen() == 6);
    uint32_t action_sub = host.api.subscribe(&host, OA_TOPIC_ACTION, on_action, NULL);
    assert(action_sub);

    /* DialogAdvancedChannelList record-80 rects and the p0/04 colours. */
    assert(find_fill(trace, 0, 0, 780, 1080, 190, 30, 45));
    assert(find_fill(trace, 0, 0, 780, 162, 178, 29, 43));
    assert(find_fill(trace, 12, 100, 250, 59, 255, 255, 255));
    assert(find_fill(trace, 261, 100, 1, 59, 253, 250, 250));
    assert(find_fill(trace, 264, 100, 250, 59, 204, 107, 116));
    assert(find_fill(trace, 265, 101, 248, 57, 193, 71, 83));
    assert(find_fill(trace, 516, 100, 250, 59, 204, 107, 116));
    assert(find_fill(trace, 517, 101, 248, 57, 193, 71, 83));
    assert(find_fill(trace, 19, 195, 748, 66, 254, 148, 25));
    assert(find_blit(trace, 30, 14, 60, 60));
    oa_channel_layout layout;
    assert(oa_channel_layout_default(&layout) == 0);
    struct oa_svg_scrollbar_state sb;
    memset(&sb, 0, sizeof sb);
    sb.total = 67;
    sb.visible = 11;
    sb.first = 0;
    sb.min_bar = layout.scroll_min_bar;
    oa_svg_scrollbar_calculate(&sb, layout.scroll.y1 - layout.scroll.y);
    assert(sb.bar_size > 0);
    /* renderBackground paints the #811924 track over the whole window before
     * renderBar draws the white grip on top. */
    assert(find_fill(trace, layout.scroll.x, layout.scroll.y,
                     layout.scroll.x1 - layout.scroll.x,
                     layout.scroll.y1 - layout.scroll.y, 129, 25, 36));
    assert(find_fill(trace, layout.scroll.x, layout.scroll.y + sb.bar_pos,
                     layout.scroll.x1 - layout.scroll.x, sb.bar_size,
                     255, 255, 255));
    assert(trace->blit_count() >= 20);

    /* AdvancedChannelListDialog: Left/Right move the tab focus. Select on the
     * edit tab opens the record-100 edit-options pane (no tune action); Exit
     * closes only the pane. */
    oa_key_event right = { .id = 22, .kind = OA_KEY_PRESS };
    host.api.emit(&host, OA_TOPIC_KEY, &right);
    oa_host_dispatch_posts(&host);
    assert(find_fill(trace, 264, 100, 250, 59, 255, 255, 255));
    assert(find_fill(trace, 13, 101, 248, 57, 193, 71, 83));
    oa_key_event sel = { .id = 53, .kind = OA_KEY_PRESS };
    host.api.emit(&host, OA_TOPIC_KEY, &sel);
    oa_host_dispatch_posts(&host);
    assert(g_actions == 0);
    assert(find_fill(trace, 0, 35, 780, 1045, 255, 255, 255));
    assert(find_fill(trace, 0, 160, 142, 920, 103, 103, 103));
    assert(find_fill(trace, 142, 160, 640, 920, 63, 11, 19));
    assert(find_fill(trace, 152, 211, 616, 66, 254, 148, 25));
    oa_key_event down2 = { .id = 19, .kind = OA_KEY_PRESS };
    host.api.emit(&host, OA_TOPIC_KEY, &down2);
    oa_host_dispatch_posts(&host);
    assert(find_fill(trace, 152, 281, 616, 66, 254, 148, 25));
    const char *ecap = getenv("OA_CHANNELS_EDIT_CAPTURE");
    if (ecap && *ecap)
        assert(!trace->capture(ecap));
    oa_key_event exit_pane = { .id = 10, .kind = OA_KEY_PRESS };
    host.api.emit(&host, OA_TOPIC_KEY, &exit_pane);
    oa_host_dispatch_posts(&host);
    assert(portal->screen() == 6);
    oa_key_event left = { .id = 21, .kind = OA_KEY_PRESS };
    host.api.emit(&host, OA_TOPIC_KEY, &left);
    oa_host_dispatch_posts(&host);
    assert(find_fill(trace, 12, 100, 250, 59, 255, 255, 255));

    /* Filter tab opens the record-636 popup; Up/Down/Left/Right drive it and
     * Exit closes only the popup. */
    host.api.emit(&host, OA_TOPIC_KEY, &right);
    host.api.emit(&host, OA_TOPIC_KEY, &right);
    oa_host_dispatch_posts(&host);
    host.api.emit(&host, OA_TOPIC_KEY, &sel);
    oa_host_dispatch_posts(&host);
    /* Live stock render (fb1 capture 2026-11-19): shared list-box panel
     * 142,160 638x920 #3F0B13, 70 px step (SettingListBoxFA475/UFA477
     * mRowL height, bound by the SettingItemsListBox constructor), 614x65
     * focus bar at 152,228. */
    assert(find_fill(trace, 142, 160, 638, 920, 63, 11, 19));
    assert(find_fill(trace, 152, 228, 614, 65, 254, 148, 25));
    /* SVGSelectionBox FA504 -> image IDs12/13, scaled row origins from
     * rowItems460; both arrows are visible for focused multi-value row0. */
    assert(find_blit(trace, 463, 249, 18, 24));
    assert(find_blit(trace, 742, 249, 18, 24));
    /* With the real font pack the filter values pin the origin-centred
     * placement (origin = centre - ceil(advance/2), crop blit at origin
     * plus the left bearing): even-advance "Alles" (82) at 568, odd-advance
     * "Numeriek" (171, bearing 4) at 527. Synthetic-font runs have no
     * vendor glyphs, so this only applies to the real-font fixture. */
    if (getenv("OA_CHANNELS_FONT_INDEX") && getenv("OA_CHANNELS_FONT_PACK")) {
        assert(find_blit(trace, 568, 451, 81, 32));
        assert(find_blit(trace, 527, 521, 167, 32));
    }
    const char *fcap = getenv("OA_CHANNELS_FILTER_CAPTURE");
    if (fcap && *fcap)
        assert(!trace->capture(fcap));
    host.api.emit(&host, OA_TOPIC_KEY, &down2);
    oa_host_dispatch_posts(&host);
    assert(find_fill(trace, 152, 298, 614, 65, 254, 148, 25));
    assert(find_blit(trace, 463, 319, 18, 24));
    assert(find_blit(trace, 742, 319, 18, 24));
    host.api.emit(&host, OA_TOPIC_KEY, &right);
    oa_host_dispatch_posts(&host);
    for (int i = 0; i < 6; i++) {
        host.api.emit(&host, OA_TOPIC_KEY, &down2);
        oa_host_dispatch_posts(&host);
    }
    /* Profielopties is disabled (operator profiles absent, case-7 gate):
     * focus bar still paints, but updateArrows suppresses both images even
     * though the row carries two values. */
    assert(find_fill(trace, 152, 718, 614, 65, 254, 148, 25));
    assert(!find_blit(trace, 463, 739, 18, 24));
    assert(!find_blit(trace, 742, 739, 18, 24));
    host.api.emit(&host, OA_TOPIC_KEY, &down2);
    oa_host_dispatch_posts(&host);
    /* Satellite list is disabled (no satellite configured, case-8 gate) and
     * carries one value: updateArrows suppresses both images either way. */
    assert(find_fill(trace, 152, 788, 614, 65, 254, 148, 25));
    assert(!find_blit(trace, 463, 809, 18, 24));
    assert(!find_blit(trace, 742, 809, 18, 24));
    host.api.emit(&host, OA_TOPIC_KEY, &exit_pane);
    oa_host_dispatch_posts(&host);
    assert(portal->screen() == 6);
    host.api.emit(&host, OA_TOPIC_KEY, &left);
    host.api.emit(&host, OA_TOPIC_KEY, &left);
    oa_host_dispatch_posts(&host);
    assert(find_fill(trace, 12, 100, 250, 59, 255, 255, 255));

    const char *capture = getenv("OA_CHANNELS_STOCK_CAPTURE");
    if (capture && *capture)
        snprintf(g_capture, sizeof g_capture, "%s", capture);
    else
        snprintf(g_capture, sizeof g_capture, "%s.channels-stock", g_tmp);
    /* Capture the initial state (row 1 focused), matching the p0/04 oracle. */
    assert(!trace->capture(g_capture));

    oa_key_event down = { .id = 19, .kind = OA_KEY_PRESS };
    host.api.emit(&host, OA_TOPIC_KEY, &down);
    oa_host_dispatch_posts(&host);
    assert(find_fill(trace, 19, 270, 748, 66, 254, 148, 25));

    oa_key_event select = { .id = 53, .kind = OA_KEY_PRESS };
    host.api.emit(&host, OA_TOPIC_KEY, &select);
    oa_host_dispatch_posts(&host);
    assert(g_actions == 1 && !strcmp(g_action_name, "C07"));

    oa_key_event exit = { .id = 10, .kind = OA_KEY_PRESS };
    host.api.emit(&host, OA_TOPIC_KEY, &exit);
    oa_host_dispatch_posts(&host);
    assert(portal->screen() == 0);

    /* Stock portal entry: the rail-3 monitor/Zenders icon opens the channel
     * list (shot-launcher.png sidebar order). */
    assert(!command(&host, "stop ui_vendor", out, sizeof out));
    g_portal = 1;
    assert(!command(&host, "start ui_vendor", out, sizeof out));
    assert(portal->screen() == 0);
    oa_key_event open = { .id = 53, .kind = OA_KEY_PRESS };
    host.api.emit(&host, OA_TOPIC_KEY, &open);
    oa_host_dispatch_posts(&host);
    assert(portal->screen() == 6);
    assert(find_fill(trace, 0, 0, 780, 1080, 190, 30, 45));
    /* chan_sel persists across the stop/start; move back to row 1. */
    oa_key_event up = { .id = 20, .kind = OA_KEY_PRESS };
    host.api.emit(&host, OA_TOPIC_KEY, &up);
    oa_host_dispatch_posts(&host);
    assert(find_fill(trace, 19, 195, 748, 66, 254, 148, 25));
    host.api.emit(&host, OA_TOPIC_KEY, &exit);
    oa_host_dispatch_posts(&host);
    assert(portal->screen() == 0);

    /* Runtime EASI order: the ingested active list replaces the stored rows
     * and the Select action reports the runtime name. The live feed itself is
     * still owner-gated; this exercises the ingest/render path offline. */
    assert(!command(&host, "stop ui_vendor", out, sizeof out));
    assert(!command(&host, "load channels", out, sizeof out));
    assert(!command(&host, "start channels", out, sizeof out));
    const oa_channel_iface *channels =
        host.api.lookup(&host, OA_SVC_CHANNELS, 1);
    assert(channels);
    const char *runtime_xml =
        "<active_list network='Cable' count='3' total_size='3'>"
        "<service rsn='7' name='Runtime A' handle='7' onid='1' tsid='2' sid='3' type='1'/>"
        "<service rsn='9' name='Runtime B' handle='9' onid='1' tsid='2' sid='4' type='1'/>"
        "<service rsn='5' name='Runtime C' handle='5' onid='1' tsid='2' sid='5' type='1'/>"
        "</active_list>";
    assert(channels->ingest_xml(runtime_xml, strlen(runtime_xml)) == 3);
    host.api.release(&host, OA_SVC_CHANNELS);
    g_portal = 0;
    assert(!command(&host, "start ui_vendor", out, sizeof out));
    assert(portal->screen() == 6);
    assert(find_fill(trace, 19, 195, 748, 66, 254, 148, 25));
    g_actions = 0;
    /* A digit opens the record-116 GotoServiceDialog; Select resolves the
     * number against the runtime RSNs (9 -> Runtime B, index 1). Our shell has
     * no digit map, so ui.goto_digit_base=100 names ids 100..109 as digits. */
    oa_key_event digit9 = { .id = 109, .kind = OA_KEY_PRESS };
    host.api.emit(&host, OA_TOPIC_KEY, &digit9);
    oa_host_dispatch_posts(&host);
    /* Live stock render: a 167x167 #481730 entry box at 41,45 (no white
     * panel; the channel list stays visible behind the dialog). */
    assert(find_fill(trace, 41, 45, 168, 167, 72, 23, 48));
    /* The vendor default-path finder selects record 18 for the entry in
     * every skin state (type 0, text height >= 95): the test "9" blits as
     * rec18 ink (24x41) at the floor-centred crop position. Real-font
     * fixture only; synthetic fonts have no vendor glyphs. */
    if (getenv("OA_CHANNELS_FONT_INDEX") && getenv("OA_CHANNELS_FONT_PACK")) {
        assert(find_blit(trace, 114, 108, 24, 41));
    }
    const char *gcap = getenv("OA_CHANNELS_GOTO_CAPTURE");
    if (gcap && *gcap)
        assert(!trace->capture(gcap));
    oa_key_event goto_select = { .id = 53, .kind = OA_KEY_PRESS };
    host.api.emit(&host, OA_TOPIC_KEY, &goto_select);
    oa_host_dispatch_posts(&host);
    assert(find_fill(trace, 19, 270, 748, 66, 254, 148, 25));
    oa_key_event up_from_b = { .id = 20, .kind = OA_KEY_PRESS };
    host.api.emit(&host, OA_TOPIC_KEY, &up_from_b);
    oa_host_dispatch_posts(&host);
    oa_key_event runtime_select = { .id = 53, .kind = OA_KEY_PRESS };
    host.api.emit(&host, OA_TOPIC_KEY, &runtime_select);
    oa_host_dispatch_posts(&host);
    assert(g_actions == 1 && !strcmp(g_action_name, "Runtime A"));

    /* GotoServiceDialog timer (onDigit 0x00d2262c): each digit restarts one
     * single-shot timer (1500 ms live; ui.goto_timeout_ms=90 here) and expiry
     * resolves the number exactly like Select. */
    oa_key_event digit5 = { .id = 105, .kind = OA_KEY_PRESS };
    host.api.emit(&host, OA_TOPIC_KEY, &digit5);
    oa_host_dispatch_posts(&host);
    assert(count_fill(trace, 41, 45, 168, 167, 72, 23, 48) == 1);
    /* The show animation is the full-screen type-5 slide/fade: SVGDialog
     * probes record 116's animation_slide_down_fade_in id (0x3d) and starts
     * a 1000 ms controller; the transform is applied above fb1. */
    usleep(30 * 1000);
    oa_host_pump_timers(&host);
    oa_host_dispatch_posts(&host);
    int a_type = -1, a_calls = 0;
    float a_progress = -1.0f;
    assert(!trace->transform(&a_type, &a_progress, &a_calls));
    assert(a_type == OA_GOTO_ANIM_SLIDE_DOWN && a_calls > 0);
    usleep(170 * 1000);
    oa_host_pump_timers(&host);
    oa_host_dispatch_posts(&host);
    /* 5 resolved to Runtime C (RSN 5, index 2): the expiry paint shows the
     * focus row 2 and no entry box (the trace is per painted scene). Closing
     * cancels the show animation and resets the scene transform. */
    assert(find_fill(trace, 19, 345, 748, 66, 254, 148, 25));
    assert(count_fill(trace, 41, 45, 168, 167, 72, 23, 48) == 0);
    assert(!trace->transform(&a_type, &a_progress, &a_calls));
    assert(a_type == 0);

    /* The re-interval check counts repaints, so stop the controller here: its
     * own 10 ms ticks present the scene independently of the goto timer. */
    assert(!test_anim->set_enabled(0));

    /* A digit before the deadline re-arms it: at t=50 the second digit arms a
     * new 90 ms timer, so a dispatch at t=110 must not close the dialog. */
    int clears1 = 0, presents1 = 0;
    oa_key_event digit1 = { .id = 101, .kind = OA_KEY_PRESS };
    host.api.emit(&host, OA_TOPIC_KEY, &digit1);
    oa_host_dispatch_posts(&host);
    usleep(50 * 1000);
    oa_key_event digit0 = { .id = 100, .kind = OA_KEY_PRESS };
    host.api.emit(&host, OA_TOPIC_KEY, &digit0);
    oa_host_dispatch_posts(&host);
    /* Multi-digit entry "10" centres by physical width (ink at 101). */
    if (getenv("OA_CHANNELS_FONT_INDEX") && getenv("OA_CHANNELS_FONT_PACK"))
        assert(find_blit(trace, 101, 108, 48, 41));
    assert(trace->counts(&clears1, &presents1, NULL, NULL) == 0);
    usleep(60 * 1000);
    oa_host_pump_timers(&host);
    oa_host_dispatch_posts(&host);
    int clears2 = 0, presents2 = 0;
    assert(trace->counts(&clears2, &presents2, NULL, NULL) == 0);
    assert(presents2 == presents1);   /* re-armed: no close repaint yet */
    usleep(80 * 1000);                /* past the re-armed deadline */
    oa_host_pump_timers(&host);
    oa_host_dispatch_posts(&host);
    int clears3 = 0, presents3 = 0;
    assert(trace->counts(&clears3, &presents3, NULL, NULL) == 0);
    assert(presents3 == presents2 + 1);  /* expiry painted the list once */

    /* Runtime ATV marker regression: ACTIVECHANNELLIST type 0xff is the
     * vendor analog ServiceType (type 1 is digital). Hash the same row-0
     * marker region before/after re-ingesting the identical names with 0xff;
     * the glyph pixels must change even though the rest of the row is equal. */
    uint64_t dtv_marker = capture_region_hash(trace,
        "/tmp/oa-channel-marker-dtv.rgba", 700, 195, 54, 66);
    char analog_xml[1024];
    size_t analog_len = 0;
    for (const char *p = runtime_xml; *p;) {
        if (!strncmp(p, "type='1'", 8)) {
            memcpy(analog_xml + analog_len, "type='255'", 10);
            analog_len += 10;
            p += 8;
        } else {
            analog_xml[analog_len++] = *p++;
        }
    }
    analog_xml[analog_len] = '\0';
    const oa_channel_iface *analog_channels =
        host.api.lookup(&host, OA_SVC_CHANNELS, 1);
    assert(analog_channels &&
           analog_channels->ingest_xml(analog_xml, analog_len) == 3);
    host.api.release(&host, OA_SVC_CHANNELS);
    oa_key_event marker_up = { .id = 20, .kind = OA_KEY_PRESS };
    oa_key_event marker_down = { .id = 19, .kind = OA_KEY_PRESS };
    host.api.emit(&host, OA_TOPIC_KEY, &marker_up);
    oa_host_dispatch_posts(&host);
    host.api.emit(&host, OA_TOPIC_KEY, &marker_down);
    oa_host_dispatch_posts(&host);
    uint64_t atv_marker = capture_region_hash(trace,
        "/tmp/oa-channel-marker-atv.rgba", 700, 195, 54, 66);
    assert(atv_marker != dtv_marker);

    host.api.emit(&host, OA_TOPIC_KEY, &exit);
    oa_host_dispatch_posts(&host);
    assert(portal->screen() == 0);
    assert(!command(&host, "stop ui_vendor", out, sizeof out));
    assert(!command(&host, "stop channels", out, sizeof out));

    host.api.unsubscribe(&host, action_sub);
    host.api.release(&host, OA_SVC_PORTAL);
    host.api.release(&host, OA_SVC_NAV_TRACE);
    assert(!command(&host, "stop ui_vendor", out, sizeof out));
    assert(!command(&host, "stop service_db", out, sizeof out));
    if (getenv("OA_CHANNELS_I18N_PROFILE"))
        assert(!command(&host, "stop i18n", out, sizeof out));
    assert(!command(&host, "stop ui_engine", out, sizeof out));
    assert(!command(&host, "stop nav_display", out, sizeof out));
    puts("ok channel list stock: record-80 fills/tabs, 75 px focus rows and text");
    cleanup();
    return 0;
}

/* Boot screen script: asserts mirrored from upstream webos/tests/
 * boot.test.js @556a9d9 (timings, order, memtest, spinner hold,
 * wordmark geometry, modes). */
#include <assert.h>
#include <stdio.h>
#include <string.h>

#include "openaurora/boot_screen.h"

static int probe_ready(void *ud, const char *key, int timed_out, int *ok,
                       char *text, size_t cap)
{
    (void)ud; (void)timed_out;
    *ok = 1;
    if (!strcmp(key, "net"))
        snprintf(text, cap, "Network online.");
    else
        snprintf(text, cap, "omarchy-link: connected to omarchy-pc.");
    return 1;
}

static int probe_never(void *ud, const char *key, int timed_out, int *ok,
                       char *text, size_t cap)
{
    (void)ud;
    if (!timed_out)
        return 0;
    *ok = 0;
    snprintf(text, cap, "%s not reachable.", key);
    return 1;
}

static int probe_throw(void *ud, const char *key, int timed_out, int *ok,
                       char *text, size_t cap)
{
    (void)ud; (void)key; (void)timed_out; (void)ok; (void)text; (void)cap;
    return 0; /* answered never; timeout path must still finish */
}

static oa_boot_opts opts(oa_boot_probe_fn probe)
{
    oa_boot_opts o;
    memset(&o, 0, sizeof o);
    o.version = "2.14.0";
    o.theme = "gruvbox";
    o.model = "LG OLED55C3";
    o.ram_mb = 2048;
    o.display = "1920x1080";
    o.apps = 12;
    o.user = "user";
    o.host = "omarchytv";
    o.probe = probe;
    return o;
}

static const oa_boot_line *find_kind(const oa_boot_script *s, int kind)
{
    for (int i = 0; i < s->n; i++)
        if (s->lines[i].kind == kind)
            return &s->lines[i];
    return NULL;
}

static const oa_boot_line *find_key(const oa_boot_script *s, const char *key)
{
    for (int i = 0; i < s->n; i++)
        if (!strcmp(s->lines[i].key, key))
            return &s->lines[i];
    return NULL;
}

static int has_text(const oa_boot_script *s, const char *needle)
{
    for (int i = 0; i < s->n; i++)
        if (strstr(s->lines[i].text, needle))
            return 1;
    return 0;
}

static int play(oa_boot_script *s, int up_to)
{
    int ms = 0;
    for (int r = 0; r <= up_to; r += 33)
        ms = oa_boot_clock(s, r);
    return ms;
}

int main(void)
{
    oa_boot_script s;
    oa_boot_opts o = opts(probe_ready);

    /* Short enough to not annoy; CRT opens before the first line. */
    oa_boot_build(&s, &o);
    assert(s.end_at < 8000);
    assert(s.lines[0].at == OA_BOOT_CRT_MS);
    {
        const oa_boot_line *vis[OA_BOOT_MAX_LINES];
        assert(oa_boot_visible(&s, OA_BOOT_CRT_MS - 1, vis, OA_BOOT_MAX_LINES) == 0);
    }

    /* Lines in order, never wider than the columns. */
    {
        int last = -1;
        for (int i = 0; i < s.n; i++) {
            assert(s.lines[i].at >= last);
            last = s.lines[i].at;
            assert(strlen(s.lines[i].text) <= OA_BOOT_COLUMNS);
        }
    }

    /* BIOS shows real values; unknown values leave lines out. */
    assert(has_text(&s, "System Model   : LG OLED55C3"));
    assert(has_text(&s, "Display Mode   : 1920x1080"));
    assert(has_text(&s, "Indexed 12 apps."));
    assert(!has_text(&s, "HDMI-CEC"));
    {
        oa_boot_opts u = o;
        oa_boot_script su;
        u.ram_mb = 0; u.display = ""; u.apps = -1;
        oa_boot_build(&su, &u);
        assert(!has_text(&su, "Memory Testing"));
        assert(!has_text(&su, "Display Mode"));
        assert(!has_text(&su, "Indexed"));
    }

    /* Memory counts up in 64 MB steps, then settles. */
    {
        const oa_boot_line *mem = find_kind(&s, OA_BOOT_MEMTEST);
        char buf[96];
        assert(mem);
        oa_boot_mem_text(mem, mem->at, buf, sizeof buf);
        assert(!strcmp(buf, "Memory Testing : 0 MB OK"));
        oa_boot_mem_text(mem, mem->at + mem->anim / 2, buf, sizeof buf);
        assert(!strcmp(buf, "Memory Testing : 1024 MB OK"));
        oa_boot_mem_text(mem, mem->at + mem->anim, buf, sizeof buf);
        assert(!strcmp(buf, "Memory Testing : 2048 MB OK"));
    }

    /* Ready answers show real network/PC text without delay. */
    play(&s, s.fade_at);
    assert(oa_boot_clock(&s, s.fade_at) == s.fade_at);
    assert(!strcmp(oa_boot_done_text(find_key(&s, "net")), "Network online."));
    assert(!strcmp(oa_boot_done_text(find_key(&s, "pc")),
                   "omarchy-link: connected to omarchy-pc."));

    /* Spinner really waits, then warns on timeout. */
    {
        oa_boot_script sw;
        oa_boot_opts ow = opts(probe_never);
        oa_boot_build(&sw, &ow);
        const oa_boot_line *net = find_key(&sw, "net");
        int end = net->at + net->anim;
        assert(play(&sw, end + 1000) == end);
        assert(oa_boot_spinning(net, end));
        int after = play(&sw, end + OA_BOOT_MAX_WAIT_MS + 200);
        assert(!oa_boot_done_ok(net));
        assert(!strcmp(oa_boot_done_text(net), "net not reachable."));
        assert(after > end && after < end + 400);
        (void)after;
    }

    /* A probe that never answers must not stop the boot screen. */
    {
        oa_boot_script sx;
        oa_boot_opts ox = opts(probe_throw);
        oa_boot_build(&sx, &ox);
        int ms = play(&sx, 15000);
        assert(!oa_boot_done_ok(find_key(&sx, "pc")));
        assert(ms >= sx.fade_at);
    }

    /* Badge window: flicker right after the clear, then settled. */
    {
        const oa_boot_line *clear = find_kind(&s, OA_BOOT_CLEAR);
        assert(clear && clear->at == s.bios_end);
        assert(oa_boot_flickering(&s, clear->at));
        assert(!oa_boot_flickering(&s, clear->at + OA_BOOT_FLICKER_MS));
    }

    /* Ends with omarchy-tv typed and the full wordmark visible. */
    {
        const oa_boot_line *prompt = find_kind(&s, OA_BOOT_PROMPT);
        const oa_boot_line *vis[OA_BOOT_MAX_LINES];
        int nvis, logos = 0;
        assert(prompt && !strcmp(prompt->detail, "omarchy-tv"));
        assert(oa_boot_typed_chars(prompt, prompt->at + prompt->anim) == 10);
        nvis = oa_boot_visible(&s, s.fade_at, vis, OA_BOOT_MAX_LINES);
        assert(nvis > 0 && vis[0]->kind == OA_BOOT_TITLE);
        for (int i = 0; i < nvis; i++)
            if (vis[i]->kind == OA_BOOT_LOGO)
                logos++;
        assert(logos == 5);
        assert(vis[nvis - 1]->kind == OA_BOOT_INFO);
    }

    /* Block font geometry (upstream asserts row width 66). Logo rows
     * in the script keep all 66 chars (no 64-col fit), so the V's
     * right column is not truncated. */
    {
        char rows[5][80];
        const oa_boot_line *logo = find_kind(&s, OA_BOOT_LOGO);
        oa_boot_block_rows("OMARCHY TV", rows);
        assert(logo && strlen(logo->text) == 66);
        assert(strlen(rows[0]) == 66);
        assert(oa_boot_split_column("OMARCHY TV") > 0);
        assert(oa_boot_split_column("OMARCHYTV") == -1);
    }

    /* Control characters cleaned; empty values fall back. */
    {
        oa_boot_script sc;
        oa_boot_opts oc;
        memset(&oc, 0, sizeof oc);
        oc.model = "Evil\033[2JTV";
        oc.theme = "";
        oc.user = " ";
        oa_boot_build(&sc, &oc);
        assert(has_text(&sc, "OmarchyBIOS vdev"));
        assert(has_text(&sc, "System Model   : Evil[2JTV"));
        assert(has_text(&sc, "omarchytv login: user"));
    }

    /* Modes: boot at start, wake also on wake, off never. */
    assert(oa_boot_should_play(0, 0));
    assert(!oa_boot_should_play(0, 1));
    assert(oa_boot_should_play(1, 1));
    assert(!oa_boot_should_play(2, 0));

    /* CRT progress clamps. */
    assert(oa_boot_crt(-5) == 0.0f);
    assert(oa_boot_crt(OA_BOOT_CRT_MS) == 1.0f);
    assert(oa_boot_crt(99999) == 1.0f);

    puts("ok boot screen: script timings, memtest, live hold/timeout, flicker, wordmark, modes");
    return 0;
}

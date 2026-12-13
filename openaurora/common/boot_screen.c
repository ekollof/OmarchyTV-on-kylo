/* Boot screen script logic; see boot_screen.h. Ported from upstream
 * webos/app/boot.js build/clock/visibleAt and helpers (same timings,
 * spinner frames and block glyphs; sound cues omitted). */
#include "openaurora/boot_screen.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static void clean(const char *s, const char *def, char *out, size_t cap)
{
    size_t n = 0;
    if (!s)
        s = "";
    while (*s && n + 1 < cap) {
        unsigned char ch = (unsigned char)*s++;
        if (ch >= 0x20 && ch != 0x7f)
            out[n++] = (char)ch;
    }
    out[n] = '\0';
    /* trim, then fall back to def when nothing survives */
    size_t a = 0, b = n;
    while (a < b && out[a] == ' ')
        a++;
    while (b > a && out[b - 1] == ' ')
        b--;
    if (a > 0)
        memmove(out, out + a, b - a);
    out[b - a] = '\0';
    if (!out[0]) {
        size_t dn = strlen(def);
        if (dn >= cap)
            dn = cap - 1;
        memcpy(out, def, dn);
        out[dn] = '\0';
    }
}

static void fit(const char *s, char *out, size_t cap)
{
    /* Upstream truncates at 64 with an ellipsis; the native mono pack
     * has no ellipsis glyph we rely on, so plain truncation. The
     * limit is OA_BOOT_TEXT_MAX even when the buffer is larger
     * (logo rows live in the same field). */
    size_t n = strlen(s);
    if (n > OA_BOOT_TEXT_MAX)
        n = OA_BOOT_TEXT_MAX;
    if (n >= cap)
        n = cap - 1;
    memcpy(out, s, n);
    out[n] = '\0';
}

/* Logo rows bypass the 64-col fit (upstream add("logo", rows[r]) is
 * not fitted); everything else is fitted like upstream post/info. */
static void fit_logo(const char *s, char *out, size_t cap)
{
    size_t n = strlen(s);
    if (n >= cap)
        n = cap - 1;
    memcpy(out, s, n);
    out[n] = '\0';
}

static const char *const GLYPHS[11][5] = {
    { " #### ", "##  ##", "##  ##", "##  ##", " #### " }, /* O */
    { "##   ##", "### ###", "## # ##", "##   ##", "##   ##" }, /* M */
    { " #### ", "##  ##", "######", "##  ##", "##  ##" }, /* A */
    { "##### ", "##  ##", "##### ", "## ## ", "##  ##" }, /* R */
    { " #####", "##    ", "##    ", "##    ", " #####" }, /* C */
    { "##  ##", "##  ##", "######", "##  ##", "##  ##" }, /* H */
    { "##  ##", "##  ##", " #### ", "  ##  ", "  ##  " }, /* Y */
    { "######", "  ##  ", "  ##  ", "  ##  ", "  ##  " }, /* T */
    { "##  ##", "##  ##", "##  ##", " #### ", "  ##  " }, /* V */
    { "  ", "  ", "  ", "  ", "  " },                      /* space */
    { "", "", "", "", "" }                                 /* unknown */
};

static int glyph_index(char ch)
{
    switch (ch) {
    case 'O': case 'o': return 0;
    case 'M': case 'm': return 1;
    case 'A': case 'a': return 2;
    case 'R': case 'r': return 3;
    case 'C': case 'c': return 4;
    case 'H': case 'h': return 5;
    case 'Y': case 'y': return 6;
    case 'T': case 't': return 7;
    case 'V': case 'v': return 8;
    case ' ': return 9;
    default: return 10;
    }
}

void oa_boot_block_rows(const char *text, char rows[5][80])
{
    int len[5] = { 0, 0, 0, 0, 0 };
    for (int r = 0; r < 5; r++)
        rows[r][0] = '\0';
    if (!text)
        return;
    for (int i = 0; text[i]; i++) {
        const char *const *g = GLYPHS[glyph_index(text[i])];
        for (int r = 0; r < 5; r++) {
            if (i > 0 && len[r] < 79)
                rows[r][len[r]++] = ' ';
            for (const char *p = g[r]; *p && len[r] < 79; p++)
                rows[r][len[r]++] = *p;
            rows[r][len[r]] = '\0';
        }
    }
}

int oa_boot_split_column(const char *text)
{
    if (!text)
        return -1;
    const char *sp = strchr(text, ' ');
    if (!sp)
        return -1;
    char prefix[80];
    size_t n = (size_t)(sp - text) + 1;
    char rows[5][80];
    if (n >= sizeof prefix)
        n = sizeof prefix - 1;
    memcpy(prefix, text, n);
    prefix[n] = '\0';
    oa_boot_block_rows(prefix, rows);
    return (int)strlen(rows[0]) + 1;
}

struct build_ctx {
    oa_boot_script *s;
    int t;
};

static void b_add(struct build_ctx *b, int kind, const char *text,
                  const char *detail, int anim, int next, const char *key)
{
    oa_boot_script *s = b->s;
    if (s->n >= OA_BOOT_MAX_LINES)
        return;
    oa_boot_line *l = &s->lines[s->n++];
    memset(l, 0, sizeof *l);
    l->kind = kind;
    if (kind == OA_BOOT_LOGO)
        fit_logo(text, l->text, sizeof l->text);
    else
        fit(text, l->text, sizeof l->text);
    if (detail)
        fit(detail, l->detail, sizeof l->detail);
    l->at = b->t;
    l->anim = anim;
    if (key) {
        strncpy(l->key, key, sizeof l->key - 1);
        l->max_wait = OA_BOOT_MAX_WAIT_MS;
    }
    b->t += next;
}

static void b_ok(struct build_ctx *b, const char *text, const char *job,
                 const char *key)
{
    int spin = job ? OA_BOOT_SPIN_MS : 0;
    b_add(b, OA_BOOT_OK, text, job, spin, spin + 110, key);
}

void oa_boot_build(oa_boot_script *s, const oa_boot_opts *o)
{
    static const oa_boot_opts DEF = { 0 };
    char version[32], theme[64], model[64], display[64], user[32], host[32];
    char line[160];
    if (!o)
        o = &DEF;
    clean(o->version, "dev", version, sizeof version);
    clean(o->theme, "tokyo-night", theme, sizeof theme);
    clean(o->model, "Smart TV", model, sizeof model);
    clean(o->display, "", display, sizeof display);
    clean(o->user, "user", user, sizeof user);
    clean(o->host, "omarchytv", host, sizeof host);

    memset(s, 0, sizeof *s);
    s->probe = o->probe;
    s->probe_ud = o->probe_ud;
    s->wait_start = -1;
    struct build_ctx b = { s, OA_BOOT_CRT_MS };

    snprintf(line, sizeof line, "OmarchyBIOS v%s  Release 2026, MIT licensed", version);
    b_add(&b, OA_BOOT_POST, line, NULL, 0, 90, NULL);
    b_add(&b, OA_BOOT_POST, "Copyright (C) Omarchy TV contributors", NULL, 0, 200, NULL);
    b_add(&b, OA_BOOT_BLANK, "", NULL, 0, 0, NULL);
    snprintf(line, sizeof line, "System Model   : %s", model);
    b_add(&b, OA_BOOT_POST, line, NULL, 0, 160, NULL);
    if (o->ram_mb > 0) {
        snprintf(line, sizeof line, "Memory Testing : %d MB OK", o->ram_mb);
        b_add(&b, OA_BOOT_MEMTEST, line, NULL, 650, 700, NULL);
    }
    if (display[0]) {
        snprintf(line, sizeof line, "Display Mode   : %s", display);
        b_add(&b, OA_BOOT_POST, line, NULL, 0, 180, NULL);
    }
    b_add(&b, OA_BOOT_POST, "Detecting ads ............... none", NULL, 0, 300, NULL);
    b_add(&b, OA_BOOT_BLANK, "", NULL, 0, 0, NULL);
    b_add(&b, OA_BOOT_POST, "Press any key to skip", NULL, 0, 380, NULL);
    s->bios_end = b.t;
    b_add(&b, OA_BOOT_CLEAR, "", NULL, 0, OA_BOOT_FLICKER_MS, NULL);

    b_add(&b, OA_BOOT_TITLE, "Welcome to Omarchy TV!", NULL, 0, 220, NULL);
    b_add(&b, OA_BOOT_BLANK, "", NULL, 0, 0, NULL);
    b_ok(&b, "Reached target Local File Systems.", NULL, NULL);
    b_ok(&b, "Started Network Manager.", "Network Manager", "net");
    snprintf(line, sizeof line, "Loaded theme %s.", theme);
    b_ok(&b, line, NULL, NULL);
    b_ok(&b, "Started omarchy-link.service.", "omarchy-link.service", "pc");
    b_ok(&b, "Started Hyprland-style workspaces 1-5.", NULL, NULL);
    if (o->apps >= 0) {
        snprintf(line, sizeof line, "Indexed %d %s", o->apps,
                 o->apps == 1 ? "app." : "apps.");
        b_ok(&b, line, NULL, NULL);
    }
    b_ok(&b, "Mounted /media/cinemarchy.", NULL, NULL);
    b_ok(&b, "Masked ads.service.", "ads.service", NULL);
    b_ok(&b, "Reached target Couch.", NULL, NULL);
    b_add(&b, OA_BOOT_BLANK, "", NULL, 0, 100, NULL);

    snprintf(line, sizeof line, "%s login: %s (automatic login)", host, user);
    b_add(&b, OA_BOOT_POST, line, NULL, 0, 200, NULL);
    {
        const char *cmd = "omarchy-tv";
        int typing = (int)strlen(cmd) * 55;
        snprintf(line, sizeof line, "%s@%s:~$ ", user, host);
        b_add(&b, OA_BOOT_PROMPT, line, cmd, typing, typing + 160, NULL);
    }
    b_add(&b, OA_BOOT_BLANK, "", NULL, 0, 0, NULL);
    {
        char rows[5][80];
        oa_boot_block_rows("OMARCHY TV", rows);
        for (int r = 0; r < 5; r++)
            b_add(&b, OA_BOOT_LOGO, rows[r], NULL, 0, 85, NULL);
    }
    b_add(&b, OA_BOOT_BLANK, "", NULL, 0, 0, NULL);
    snprintf(line, sizeof line, "theme %s  \xC2\xB7  v%s", theme, version);
    b_add(&b, OA_BOOT_INFO, line, NULL, 0, 0, NULL);

    s->logo_split = oa_boot_split_column("OMARCHY TV");
    s->fade_at = b.t + OA_BOOT_HOLD_MS;
    s->end_at = s->fade_at + OA_BOOT_FADE_MS;
}

int oa_boot_clock(oa_boot_script *s, int real_ms)
{
    if (!s)
        return 0;
    int ms = real_ms - s->held;
    for (int i = 0; i < s->n; i++) {
        oa_boot_line *l = &s->lines[i];
        if (!l->key[0] || l->result)
            continue;
        int end = l->at + l->anim;
        if (ms < end)
            break;
        if (s->wait_start < 0)
            s->wait_start = real_ms;
        int timed_out = real_ms - s->wait_start >= l->max_wait;
        int ok = 1;
        char buf[OA_BOOT_TEXT_MAX + 1];
        buf[0] = '\0';
        int ans = 0;
        if (s->probe)
            ans = s->probe(s->probe_ud, l->key, timed_out, &ok, buf, sizeof buf);
        if (!ans && !s->probe) {
            ok = 1;
            strncpy(buf, l->text, sizeof buf - 1);
            buf[sizeof buf - 1] = '\0';
            ans = 1;
        }
        if (!ans && !timed_out) {
            s->held = real_ms - end;
            return end;
        }
        if (ans) {
            char cleaned[OA_BOOT_TEXT_MAX + 1];
            clean(buf, "", cleaned, sizeof cleaned);
            if (!cleaned[0])
                strncpy(cleaned, l->text, sizeof cleaned - 1);
            fit(cleaned, l->result_text, sizeof l->result_text);
            l->result = ok ? 1 : -1;
        } else {
            fit(l->text, l->result_text, sizeof l->result_text);
            l->result = -1;
        }
        if (real_ms - s->wait_start > 0)
            s->held = real_ms - end;
        s->wait_start = -1;
        ms = real_ms - s->held;
    }
    return ms;
}

int oa_boot_visible(const oa_boot_script *s, int ms,
                    const oa_boot_line **out, int max)
{
    int n = 0;
    if (!s || !out || max < 1)
        return 0;
    for (int i = 0; i < s->n; i++) {
        const oa_boot_line *l = &s->lines[i];
        if (l->at > ms)
            break;
        if (l->kind == OA_BOOT_CLEAR)
            n = 0;
        else if (n < max)
            out[n++] = l;
    }
    return n;
}

float oa_boot_progress(const oa_boot_line *l, int ms)
{
    if (!l || l->anim <= 0)
        return 1.0f;
    float p = (float)(ms - l->at) / (float)l->anim;
    if (p < 0.0f)
        return 0.0f;
    if (p > 1.0f)
        return 1.0f;
    return p;
}

int oa_boot_typed_chars(const oa_boot_line *l, int ms)
{
    if (!l || l->kind != OA_BOOT_PROMPT || !l->detail[0])
        return 0;
    float p = oa_boot_progress(l, ms);
    return (int)(p * (float)strlen(l->detail) + 0.5f);
}

int oa_boot_spinning(const oa_boot_line *l, int ms)
{
    return l && l->kind == OA_BOOT_OK && l->detail[0] &&
           (oa_boot_progress(l, ms) < 1.0f || (l->key[0] && !l->result));
}

int oa_boot_done_ok(const oa_boot_line *l)
{
    return !l || l->result >= 0;
}

const char *oa_boot_done_text(const oa_boot_line *l)
{
    return l && l->result ? l->result_text : (l ? l->text : "");
}

static const char *const SPIN[14] = {
    "*     ", "**    ", "***   ", " ***  ", "  *** ", "   ***", "    **",
    "     *", "    **", "   ***", "  *** ", " ***  ", "***   ", "**    "
};

const char *oa_boot_spinner(int ms)
{
    int idx = (ms < 0 ? 0 : ms) / 60 % 14;
    return SPIN[idx];
}

int oa_boot_flickering(const oa_boot_script *s, int ms)
{
    if (!s)
        return 0;
    for (int i = 0; i < s->n; i++) {
        const oa_boot_line *l = &s->lines[i];
        if (l->kind == OA_BOOT_CLEAR && ms >= l->at && ms < l->at + OA_BOOT_FLICKER_MS)
            return ((ms - l->at) / 35) % 2 == 0;
    }
    return 0;
}

float oa_boot_crt(int ms)
{
    float p = (float)ms / (float)OA_BOOT_CRT_MS;
    if (p < 0.0f)
        return 0.0f;
    if (p > 1.0f)
        return 1.0f;
    return p;
}

void oa_boot_mem_text(const oa_boot_line *l, int ms, char *buf, size_t cap)
{
    if (!l || cap < 1)
        return;
    float p = oa_boot_progress(l, ms);
    if (l->kind != OA_BOOT_MEMTEST || p >= 1.0f) {
        strncpy(buf, l ? l->text : "", cap - 1);
        buf[cap - 1] = '\0';
        return;
    }
    /* "Memory Testing : N MB OK": count up in 64 MB steps. */
    const char *colon = strstr(l->text, ": ");
    if (!colon) {
        strncpy(buf, l->text, cap - 1);
        buf[cap - 1] = '\0';
        return;
    }
    int total = atoi(colon + 2);
    int shown = (int)((float)total * p);
    shown = shown / 64 * 64;
    snprintf(buf, cap, "%.*s%d MB OK", (int)(colon + 2 - l->text), l->text, shown);
}

int oa_boot_should_play(int mode, int reason)
{
    if (mode == 2)
        return 0;
    if (reason == 0)
        return 1;
    return mode == 1;
}

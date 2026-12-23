/* oa-mcpd — on-TV MCP server (Streamable HTTP, legacy protocol).
 *
 * Minimal fork-per-connection HTTP/1.1 JSON-RPC server bound to
 * port 8741 (override: argv[1]). No auth: LAN trust model, same as
 * the stock telnetd this stack replaces. Tools execute locally
 * (oa-client socket, /conf gate files, logs, vidcap, shell).
 *
 * Started by takeover-full.sh (both runtime and cold-boot paths).
 * Daemonizes itself; pidfile /buffer/oa-mcpd.pid, log via stdio
 * redirect to /buffer/oa-mcpd.log when daemonized.
 */
#ifndef _GNU_SOURCE
#define _GNU_SOURCE
#endif
#include <arpa/inet.h>
#include <ctype.h>
#include <dirent.h>
#include <errno.h>
#include <fcntl.h>
#include <netinet/in.h>
#include <poll.h>
#include <signal.h>
#include <stdarg.h>
#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/socket.h>
#include <sys/ioctl.h>
#include <sys/stat.h>
#include <linux/fb.h>
#include <sys/types.h>
#include <sys/wait.h>
#include <time.h>
#include <unistd.h>

#define MCP_PORT 8741
#define CLIENT "/buffer/openaurora/oa-client"
#define SOCK "/tmp/openaurora.sock"
#define VIDCAP "/buffer/openaurora/oa-vidcap"
#define CAP_RAW "/buffer/oa-mcpd-cap.raw"
#define SHOT_TRIGGER "/tmp/oa-shot"
#define VSHOT_RAW "/tmp/oa-vshot.raw"
#define VVID_RAW "/buffer/oa-vvid.raw"
#define OAFULL_LOG "/buffer/oa-full.log"
#define PIDFILE "/buffer/oa-mcpd.pid"

/* ---------- dynamic string buffer ---------- */
struct sbuf {
    char *p;
    size_t len, cap;
};

static void sb_putn(struct sbuf *b, const char *s, size_t n)
{
    if (b->len + n + 1 > b->cap) {
        size_t nc = (b->len + n + 1) * 2 + 64;
        b->p = realloc(b->p, nc);
        b->cap = nc;
    }
    memcpy(b->p + b->len, s, n);
    b->len += n;
    b->p[b->len] = 0;
}

static void sb_puts(struct sbuf *b, const char *s)
{
    sb_putn(b, s, strlen(s));
}

static void sb_printf(struct sbuf *b, const char *fmt, ...)
{
    va_list ap;
    va_start(ap, fmt);
    int need = vsnprintf(NULL, 0, fmt, ap);
    va_end(ap);
    if (need < 0)
        return;
    char *tmp = malloc((size_t)need + 1);
    if (!tmp)
        return;
    va_start(ap, fmt);
    vsnprintf(tmp, (size_t)need + 1, fmt, ap);
    va_end(ap);
    sb_putn(b, tmp, (size_t)need);
    free(tmp);
}

static void sb_json_escape(struct sbuf *b, const char *s)
{
    sb_puts(b, "\"");
    for (; *s; s++) {
        unsigned char c = (unsigned char)*s;
        if (c == '"' || c == '\\') {
            char t[2] = { '\\', (char)c };
            sb_putn(b, t, 2);
        } else if (c == '\n') {
            sb_puts(b, "\\n");
        } else if (c == '\r') {
            sb_puts(b, "\\r");
        } else if (c == '\t') {
            sb_puts(b, "\\t");
        } else if (c < 0x20) {
            sb_printf(b, "\\u%04x", c);
        } else {
            sb_putn(b, (const char *)s, 1);
        }
    }
    sb_puts(b, "\"");
}

/* ---------- tiny JSON extraction (predictable request shapes) ---------- */
static const char *json_find(const char *obj, const char *key)
{
    char pat[64];
    snprintf(pat, sizeof pat, "\"%s\"", key);
    const char *p = strstr(obj, pat);
    if (!p)
        return NULL;
    p += strlen(pat);
    while (*p == ' ' || *p == ':' || *p == '\t')
        p++;
    return p;
}

static int json_str(const char *obj, const char *key, char *out,
                    size_t cap)
{
    const char *p = json_find(obj, key);
    if (!p || *p != '"')
        return -1;
    p++;
    size_t n = 0;
    while (*p && *p != '"') {
        char c = *p++;
        if (c == '\\' && *p) {
            c = *p++;
            if (c == 'n') c = '\n';
            else if (c == 't') c = '\t';
            else if (c == 'r') c = '\r';
        }
        if (n + 1 < cap)
            out[n++] = c;
    }
    out[n] = 0;
    return 0;
}

static long json_int(const char *obj, const char *key, long dflt)
{
    const char *p = json_find(obj, key);
    if (!p || !(*p == '-' || isdigit((unsigned char)*p)))
        return dflt;
    return strtol(p, NULL, 10);
}

static int json_bool(const char *obj, const char *key)
{
    const char *p = json_find(obj, key);
    return p && strncmp(p, "true", 4) == 0;
}

/* Raw id token (number or string) for echoing in responses. */
static void json_id(const char *obj, char *out, size_t cap)
{
    const char *p = json_find(obj, "id");
    if (!p) {
        snprintf(out, cap, "null");
        return;
    }
    if (*p == '"') {
        size_t n = 0;
        out[n++] = '"';
        p++;
        while (*p && *p != '"' && n + 1 < cap)
            out[n++] = *p++;
        if (n + 1 < cap)
            out[n++] = '"';
        out[n] = 0;
    } else {
        size_t n = 0;
        while (*p && *p != ',' && *p != '}' && n + 1 < cap)
            out[n++] = *p++;
        out[n] = 0;
    }
}

/* Substring of the top-level "arguments" object (brace-balanced). */
static int json_arguments(const char *params, char *out, size_t cap)
{
    const char *p = json_find(params, "arguments");
    if (!p || *p != '{')
        return -1;
    int depth = 0, instr = 0, esc = 0;
    size_t n = 0;
    for (; *p; p++) {
        if (n + 1 < cap)
            out[n++] = *p;
        if (esc) { esc = 0; continue; }
        if (*p == '\\' && instr) { esc = 1; continue; }
        if (*p == '"') instr = !instr;
        else if (!instr && *p == '{') depth++;
        else if (!instr && *p == '}') {
            depth--;
            if (depth == 0) { n = n; break; }
        }
        if (n >= cap - 1)
            break;
    }
    out[n] = 0;
    return 0;
}

/* ---------- command execution ---------- */
/* Run cmd via /bin/sh -c, capture up to cap bytes, kill on timeout. */
static int run_cap(const char *cmd, char *out, size_t cap, int timeout_sec)
{
    int fds[2];
    if (pipe(fds) < 0)
        return -1;
    pid_t pid = fork();
    if (pid == 0) {
        dup2(fds[1], 1);
        dup2(fds[1], 2);
        close(fds[0]);
        close(fds[1]);
        execl("/bin/sh", "sh", "-c", cmd, (char *)NULL);
        _exit(127);
    }
    close(fds[1]);
    size_t len = 0;
    time_t deadline = time(NULL) + timeout_sec;
    int timed_out = 0;
    while (len + 1 < cap) {
        struct pollfd pfd = { .fd = fds[0], .events = POLLIN };
        int pr = poll(&pfd, 1, 250);
        if (pr < 0)
            break;
        if (pr == 0) {
            if (time(NULL) > deadline) {
                timed_out = 1;
                break;
            }
            continue;
        }
        ssize_t r = read(fds[0], out + len, cap - 1 - len);
        if (r <= 0)
            break;
        len += (size_t)r;
    }
    out[len] = 0;
    close(fds[0]);
    if (timed_out)
        kill(pid, SIGKILL);
    int st = 0;
    while (waitpid(pid, &st, 0) < 0 && errno == EINTR)
        ;
    if (timed_out)
        return -2;
    return WIFEXITED(st) ? WEXITSTATUS(st) : -1;
}

static void client_cmd(char *buf, size_t cap, const char *verb)
{
    snprintf(buf, cap, "%s %s \"%s\" 2>&1", CLIENT, SOCK, verb);
}

/* ---------- PNG (stored DEFLATE) + base64 ---------- */
static uint32_t crc_tab[256];
static int crc_tab_ready;

static uint32_t png_crc(const unsigned char *p, size_t n)
{
    if (!crc_tab_ready) {
        for (uint32_t i = 0; i < 256; i++) {
            uint32_t c = i;
            for (int k = 0; k < 8; k++)
                c = (c & 1) ? 0xedb88320u ^ (c >> 1) : c >> 1;
            crc_tab[i] = c;
        }
        crc_tab_ready = 1;
    }
    uint32_t c = 0xffffffffu;
    for (size_t i = 0; i < n; i++)
        c = crc_tab[(c ^ p[i]) & 0xff] ^ (c >> 8);
    return c ^ 0xffffffffu;
}

static uint32_t adler32_of(const unsigned char *p, size_t n)
{
    uint32_t a = 1, b = 0;
    for (size_t i = 0; i < n; i++) {
        a = (a + p[i]) % 65521;
        b = (b + a) % 65521;
    }
    return (b << 16) | a;
}

static void put_u32be(struct sbuf *b, uint32_t v)
{
    char t[4] = { (char)(v >> 24), (char)(v >> 16), (char)(v >> 8),
                  (char)v };
    sb_putn(b, t, 4);
}

static void png_chunk(struct sbuf *png, const char *type,
                      const char *data, size_t len)
{
    put_u32be(png, (uint32_t)len);
    size_t crc_start = png->len;
    sb_puts(png, type);
    sb_putn(png, data, len);
    put_u32be(png, png_crc((const unsigned char *)png->p + crc_start,
                           4 + len));
}

/* Build PNG from BGRA rows (rgba=0) or RGBA rows (rgba=1). */
static void make_png_fmt(struct sbuf *png, const unsigned char *px, int w, int h, int rgba)
{
    static const unsigned char sig[8] = { 137, 80, 78, 71, 13, 10, 26, 10 };
    sb_putn(png, (const char *)sig, 8);
    /* IHDR */
    struct sbuf chunk = { 0 };
    put_u32be(&chunk, (uint32_t)w);
    put_u32be(&chunk, (uint32_t)h);
    char ihdr_tail[5] = { 8, 2, 0, 0, 0 }; /* 8-bit RGB */
    sb_putn(&chunk, ihdr_tail, 5);
    png_chunk(png, "IHDR", chunk.p, chunk.len);
    free(chunk.p);
    /* IDAT: zlib stored blocks over filter-0 scanlines (RGB) */
    struct sbuf raw = { 0 }, z = { 0 };
    /* append RGB triplets via temp buffer to avoid per-byte sb */
    char *tmp = malloc((size_t)w * 3);
    if (!tmp) {
        png_chunk(png, "IEND", "", 0);
        return;
    }
    for (int y = 0; y < h; y++) {
        sb_putn(&raw, "\0", 1);
        const unsigned char *row = px + (size_t)y * w * 4;
        for (int x = 0; x < w; x++) {
            tmp[x * 3 + 0] = rgba ? row[x * 4 + 0] : row[x * 4 + 2]; /* R */
            tmp[x * 3 + 1] = row[x * 4 + 1]; /* G */
            tmp[x * 3 + 2] = rgba ? row[x * 4 + 2] : row[x * 4 + 0]; /* B */
        }
        sb_putn(&raw, tmp, (size_t)w * 3);
    }
    free(tmp);
    char zh[2] = { 0x78, 0x01 };
    sb_putn(&z, zh, 2);
    size_t off = 0;
    while (off < raw.len || raw.len == 0) {
        size_t n = raw.len - off;
        if (n > 65535)
            n = 65535;
        int final = (off + n >= raw.len);
        char bh[5] = { (char)(final ? 1 : 0), (char)(n & 0xff),
                       (char)((n >> 8) & 0xff),
                       (char)(~n & 0xff), (char)((~n >> 8) & 0xff) };
        sb_putn(&z, bh, 5);
        sb_putn(&z, raw.p + off, n);
        off += n;
        if (final)
            break;
    }
    put_u32be(&z, adler32_of((const unsigned char *)raw.p, raw.len));
    png_chunk(png, "IDAT", z.p, z.len);
    png_chunk(png, "IEND", "", 0);
    free(raw.p);
    free(z.p);
}

static char *b64_encode(const unsigned char *p, size_t n)
{
    static const char tbl[] =
        "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789+/";
    char *out = malloc(((n + 2) / 3) * 4 + 1);
    size_t o = 0;
    for (size_t i = 0; i < n; i += 3) {
        uint32_t v = p[i] << 16;
        if (i + 1 < n) v |= p[i + 1] << 8;
        if (i + 2 < n) v |= p[i + 2];
        out[o++] = tbl[(v >> 18) & 63];
        out[o++] = tbl[(v >> 12) & 63];
        out[o++] = (i + 1 < n) ? tbl[(v >> 6) & 63] : '=';
        out[o++] = (i + 2 < n) ? tbl[v & 63] : '=';
    }
    out[o] = 0;
    return out;
}

/* ---------- tools ---------- */
static const struct { const char *name; int code; } KEYS[] = {
    { "power", 12 }, { "exit", 10 }, { "exit2", 37 }, { "mute", 13 },
    { "volumeup", 16 }, { "volumedown", 17 }, { "info", 18 },
    { "down", 19 }, { "up", 20 }, { "left", 21 }, { "right", 22 },
    { "epg", 47 }, { "menu", 48 }, { "pause", 49 }, { "select", 53 },
    { "ok", 53 }, { "green", 54 }, { "red", 55 }, { "netflix", 39 },
};

static int valid_name(const char *s, const char *set)
{
    if (!*s)
        return 0;
    for (; *s; s++) {
        int ok = 0;
        for (const char *p = set; *p; p++)
            if (*s == *p)
                ok = 1;
        if (!ok)
            return 0;
    }
    return 1;
}

static void result_text(struct sbuf *r, const char *text, int is_err)
{
    sb_puts(r, "{\"content\":[{\"type\":\"text\",\"text\":");
    sb_json_escape(r, text);
    sb_printf(r, "}],\"isError\":%s}", is_err ? "true" : "false");
}

static char *read_file(const char *path, size_t cap)
{
    FILE *f = fopen(path, "r");
    if (!f)
        return strdup("");
    char *buf = malloc(cap);
    size_t n = fread(buf, 1, cap - 1, f);
    buf[n] = 0;
    fclose(f);
    return buf;
}

/* UI readiness: core process present with age, supervisor
 * stable marker in this boot's log (oa-full.log truncates
 * per boot), intro done marker, portal screen (ui-state),
 * omarchy module answering (omarchy-state). READY requires
 * core + omarchy answering + (stable marker or core age
 * >= 20 s, monotonic — wall clock jumps at boot sync). */
static int log_contains(const char *needle)
{
    FILE *f = fopen("/buffer/oa-full.log", "rb");
    long sz, start, n;
    char *buf;
    int found = 0;
    if (!f)
        return 0;
    if (fseek(f, 0, SEEK_END) != 0 || (sz = ftell(f)) < 0) {
        fclose(f);
        return 0;
    }
    start = sz > 1048576L ? sz - 1048576L : 0;
    if (fseek(f, start, SEEK_SET) != 0) {
        fclose(f);
        return 0;
    }
    buf = malloc((size_t)(sz - start) + 1);
    if (!buf) {
        fclose(f);
        return 0;
    }
    n = (long)fread(buf, 1, (size_t)(sz - start), f);
    buf[n] = 0;
    found = strstr(buf, needle) != NULL;
    free(buf);
    fclose(f);
    return found;
}

static int core_pid_age(int *pid_out, double *age_out)
{
    DIR *d = opendir("/proc");
    struct dirent *e;
    int found = 0;
    *pid_out = 0;
    *age_out = 0;
    if (!d)
        return 0;
    while ((e = readdir(d)) != NULL) {
        char path[64], comm[64] = "";
        FILE *f;
        size_t n;
        if (!isdigit((unsigned char)e->d_name[0]) ||
            strlen(e->d_name) > 10)
            continue;
        snprintf(path, sizeof path, "/proc/%s/comm", e->d_name);
        f = fopen(path, "r");
        if (!f)
            continue;
        n = fread(comm, 1, sizeof comm - 1, f);
        comm[n] = 0;
        fclose(f);
        if (strcmp(comm, "openaurora\n") == 0) {
            char *end;
            *pid_out = (int)strtol(e->d_name, &end, 10);
            found = 1;
            break;
        }
    }
    closedir(d);
    if (!found)
        return 0;
    {
        char path[64], buf[1024];
        FILE *f;
        double up = 0;
        long hz = sysconf(_SC_CLK_TCK);
        snprintf(path, sizeof path, "/proc/%d/stat", *pid_out);
        f = fopen(path, "r");
        if (!f || !fgets(buf, sizeof buf, f))
            return 0;
        fclose(f);
        {
            char *rp = strrchr(buf, ')');
            char *tok, *save = NULL;
            long start = 0;
            int field;
            if (!rp)
                return 0;
            tok = strtok_r(rp + 2, " ", &save);
            for (field = 3; tok && field <= 22; field++) {
                if (field == 22)
                    start = strtol(tok, NULL, 10);
                tok = strtok_r(NULL, " ", &save);
            }
            f = fopen("/proc/uptime", "r");
            if (!f || fscanf(f, "%lf", &up) != 1)
                return 0;
            fclose(f);
            if (hz <= 0)
                hz = 100;
            *age_out = up - (double)start / (double)hz;
        }
    }
    return 1;
}

static void ui_section(struct sbuf *out)
{
    char tmp[8192];
    char cmd[512];
    int pid = 0, stable, intro, omarchy_ok = 0, ready;
    double age = 0;
    int have_core = core_pid_age(&pid, &age);
    stable = log_contains("stable; failure streak cleared");
    intro = log_contains("wp_intro: player done");
    snprintf(cmd, sizeof cmd, "%s %s \"ui-state\" 2>&1; "
             "%s %s \"omarchy-state\" 2>&1", CLIENT, SOCK, CLIENT, SOCK);
    if (run_cap(cmd, tmp, sizeof tmp, 30) == 0 && *tmp) {
        omarchy_ok = strstr(tmp, "omarchy colors") != NULL;
        sb_printf(out, "UI\ncore %d age %.0fs stable %d intro_done %d\n%s",
                  pid, age, stable, intro, tmp);
    } else {
        sb_printf(out, "UI\ncore %d age %.0fs stable %d intro_done %d\n"
                 "(core control unreachable)\n", pid, age, stable, intro);
    }
    ready = have_core && omarchy_ok && (stable || age >= 20.0);
    sb_printf(out, "READY %d\n", ready);
    if (run_cap("echo MODULES_UI; " CLIENT " " SOCK
                " \"list\" 2>/dev/null | grep -i \"ui_omarchy\\|ui_engine\"",
                tmp, sizeof tmp, 30) == 0 && *tmp)
        sb_printf(out, "%s", tmp);
}

static void tool_ready(struct sbuf *r)
{
    struct sbuf out = { 0 };
    ui_section(&out);
    result_text(r, out.p ? out.p : "(no output)", 0);
    free(out.p);
}

static void tool_status(struct sbuf *r)
{
    struct sbuf out = { 0 };
    char tmp[8192];
    run_cap("cat /proc/uptime; echo OWN; pidof openaurora oa-supervise "
            "oa-wdtfeed oa-nambroker oa-dial oa-mcpd; echo STOCK; pidof aurora.elf "
            "com.nvt.appmgr privserver; echo DISK; df /buffer | tail -1; "
            "echo MODULES; grep ^oa_ /proc/modules",
            tmp, sizeof tmp, 30);
    sb_printf(&out, "UPTIME\n%s", tmp);
    {
        char cmd[512];
        snprintf(cmd, sizeof cmd, "%s %s \"source-state\" 2>&1; "
                 "%s %s \"source-signal\" 2>&1", CLIENT, SOCK, CLIENT, SOCK);
        if (run_cap(cmd, tmp, sizeof tmp, 30) == 0 && *tmp)
            sb_printf(&out, "SOURCE\n%s", tmp);
    }
    run_cap("echo NETWORK; ip -o addr 2>/dev/null | head -8; "
            "ip route 2>/dev/null | head -4; "
            "for i in /sys/class/net/*/operstate; do echo -n \"$i \"; cat $i; done; "
            "head -3 /etc/resolv.conf 2>/dev/null; "
            "echo MEM; head -3 /proc/meminfo",
            tmp, sizeof tmp, 30);
    sb_printf(&out, "%s", tmp);
    ui_section(&out);
    sb_puts(&out, "GATE\n");
    const char *files[] = { "/conf/oa_boot", "/conf/oa_safe",
                            "/conf/oa_stage", "/conf/oa_bootfail",
                            "/conf/oa_fail" };
    for (size_t i = 0; i < sizeof files / sizeof files[0]; i++) {
        if (access(files[i], F_OK) == 0) {
            char *c = read_file(files[i], 256);
            sb_printf(&out, "%s: %s", files[i], c);
            free(c);
        } else {
            sb_printf(&out, "%s: absent\n", files[i]);
        }
    }
    result_text(r, out.p ? out.p : "", 0);
    free(out.p);
}

static void tool_source(struct sbuf *r)
{
    struct sbuf out = { 0 };
    char tmp[8192];
    char cmd[512];
    snprintf(cmd, sizeof cmd, "%s %s \"source-state\" 2>&1; "
             "%s %s \"source-signal\" 2>&1", CLIENT, SOCK, CLIENT, SOCK);
    int rc = run_cap(cmd, tmp, sizeof tmp, 30);
    sb_printf(&out, "%s", tmp);
    result_text(r, out.p ? out.p : "(no output)", rc != 0);
    free(out.p);
}

static void tool_network(struct sbuf *r)
{
    char tmp[8192];
    int rc = run_cap("ip -o addr 2>/dev/null; echo ---; "
                     "ip route 2>/dev/null; echo ---; "
                     "for i in /sys/class/net/*/operstate; do echo -n \"$i \"; cat $i; done; "
                     "echo ---; cat /etc/resolv.conf 2>/dev/null",
                     tmp, sizeof tmp, 30);
    result_text(r, *tmp ? tmp : "(no output)", rc != 0);
}

static void tool_processes(struct sbuf *r)
{
    char tmp[16384];
    int rc = run_cap("ps aux 2>/dev/null | head -40; echo ---; "
                     "grep ^oa_ /proc/modules; echo ---; "
                     "head -3 /proc/meminfo; df /buffer | tail -1",
                     tmp, sizeof tmp, 30);
    result_text(r, *tmp ? tmp : "(no output)", rc != 0);
}

static void tool_modules(struct sbuf *r, const char *args)
{
    char name[64] = "";
    char cmd[512], out[16384];
    if (json_str(args, "name", name, sizeof name) == 0 && *name) {
        if (!valid_name(name, "abcdefghijklmnopqrstuvwxyz_")) {
            result_text(r, "invalid module name", 1);
            return;
        }
        snprintf(cmd, sizeof cmd, "%s %s \"status %s\" 2>&1", CLIENT,
                 SOCK, name);
    } else {
        snprintf(cmd, sizeof cmd, "%s %s list 2>&1", CLIENT, SOCK);
    }
    int rc = run_cap(cmd, out, sizeof out, 60);
    result_text(r, out, rc != 0);
}

static void tool_logs(struct sbuf *r, const char *args)
{
    char file[32] = "oa-full", pat[256] = "";
    json_str(args, "file", file, sizeof file);
    long lines = json_int(args, "lines", 60);
    if (lines < 1) lines = 1;
    if (lines > 2000) lines = 2000;
    json_str(args, "grep", pat, sizeof pat);
    const char *path = NULL;
    if (!strcmp(file, "oa-full")) path = "/buffer/oa-full.log";
    else if (!strcmp(file, "boot-history")) path = "/buffer/oa-boot-history.log";
    else if (!strcmp(file, "tvhack-boot")) path = "/buffer/tvhack-boot.log";
    else if (!strcmp(file, "app")) path = "/buffer/openaurora-app.log";
    if (!path) {
        result_text(r, "unknown log file", 1);
        return;
    }
    /* substring tail/grep in-process (no regex on device) */
    FILE *f = fopen(path, "r");
    if (!f) {
        result_text(r, "(log absent)", 1);
        return;
    }
    /* collect matching lines into ring of pointers */
    char **keep = calloc((size_t)lines, sizeof(char *));
    size_t capl = 0, head = 0;
    char *line = NULL;
    size_t lcap = 0;
    ssize_t ll;
    while ((ll = getline(&line, &lcap, f)) >= 0) {
        if (*pat && !strstr(line, pat))
            continue;
        if (keep[head])
            free(keep[head]);
        keep[head] = strdup(line);
        head = (head + 1) % (size_t)lines;
        if (capl < (size_t)lines)
            capl++;
    }
    free(line);
    fclose(f);
    struct sbuf out = { 0 };
    for (size_t i = 0; i < capl; i++) {
        char *l = keep[(head + i) % (size_t)lines];
        sb_puts(&out, l);
    }
    for (size_t i = 0; i < capl; i++)
        free(keep[i]);
    free(keep);
    result_text(r, out.p ? out.p : "(empty)", 0);
    free(out.p);
}

/** @brief Emit a PNG image content result from w*h RGBA/BGRA pixels. */
static void result_png_image(struct sbuf *r, unsigned char *px, int w, int h, int rgba)
{
    struct sbuf png = {0};
    char *b64;
    make_png_fmt(&png, px, w, h, rgba);
    b64 = b64_encode((unsigned char *)png.p, png.len);
    sb_puts(r, "{\"content\":[{\"type\":\"image\",\"data\":");
    sb_json_escape(r, b64);
    sb_puts(r, ",\"mimeType\":\"image/png\"}],\"isError\":false}");
    free(b64);
    free(png.p);
}

/**
 * @brief Capture one frame via oa-vidcap (mode screen|input|frame).
 * @return 0 with malloc'd BGRA pixels in *out, -1 on failure.
 */
static int vidcap_capture(const char *mode, unsigned char **out, int *w, int *h)
{
    char cmd[512];
    FILE *f;
    long sz, base = 0;
    unsigned char hdr[16] = {0};
    unsigned char *raw;
    int W = 1280, H = 720;
    snprintf(cmd, sizeof cmd, "%s %s %s >/dev/null 2>&1", VIDCAP, mode, CAP_RAW);
    /* vidcap exits nonzero even on success (observed); trust the file. */
    (void)system(cmd);
    f = fopen(CAP_RAW, "rb");
    if (!f)
        return -1;
    if (fseek(f, 0, SEEK_END) != 0 || (sz = ftell(f)) < 16 || fseek(f, 0, SEEK_SET) != 0 ||
        fread(hdr, 1, 16, f) != 16) {
        fclose(f);
        unlink(CAP_RAW);
        return -1;
    }
    /* vidcap writes a 160B OACAP1 header (magic, w,h LE at 8/12). */
    if (!memcmp(hdr, "OACAP1", 6)) {
        W = hdr[8] | (hdr[9] << 8) | (hdr[10] << 16) | (hdr[11] << 24);
        H = hdr[12] | (hdr[13] << 8) | (hdr[14] << 16) | (hdr[15] << 24);
        base = 160;
    }
    if (W <= 0 || H <= 0 || (long)W * H > 16777216L || sz - base != (long)W * H * 4 ||
        fseek(f, base, SEEK_SET) != 0) {
        fclose(f);
        unlink(CAP_RAW);
        return -1;
    }
    raw = malloc((size_t)(sz - base));
    if (!raw || fread(raw, 1, (size_t)(sz - base), f) != (size_t)(sz - base)) {
        free(raw);
        fclose(f);
        unlink(CAP_RAW);
        return -1;
    }
    fclose(f);
    unlink(CAP_RAW);
    *out = raw;
    *w = W;
    *h = H;
    return 0;
}

static void tool_capture(struct sbuf *r)
{
    unsigned char *raw = NULL;
    int w = 0, h = 0;
    if (vidcap_capture("screen", &raw, &w, &h) != 0) {
        result_text(r, "vidcap capture failed", 1);
        return;
    }
    result_png_image(r, raw, w, h, 0);
    free(raw);
}

/** @brief Read exactly len bytes at offset (loop on EINTR). */
static int pread_exact(int fd, unsigned char *buf, size_t len, off_t off)
{
    while (len) {
        ssize_t n = pread(fd, buf, len, off);
        if (n < 0) {
            if (errno == EINTR)
                continue;
            return -1;
        }
        if (n == 0)
            return -1;
        buf += n;
        len -= (size_t)n;
        off += n;
    }
    return 0;
}

/**
 * @brief Read the visible page of an fbdev node (/dev/fbN).
 * @return 0 with malloc'd pixels in *out (BGRA, or RGBA when
 *         to_rgba), w/h set; -1 on failure. 32bpp copied as-is,
 *         16bpp RGB565 expanded; other depths unsupported.
 */
static char g_fb_err[160] = "";

static int fb_capture(const char *dev, unsigned char **out, int *w, int *h, int to_rgba)
{
    int fd = open(dev, O_RDONLY);
    struct fb_var_screeninfo var;
    struct fb_fix_screeninfo fix;
    unsigned char *row = NULL, *buf = NULL;
    int W, H;
    size_t rowbytes;
    unsigned stride;
    off_t base;
    g_fb_err[0] = 0;
    if (fd < 0) {
        snprintf(g_fb_err, sizeof g_fb_err, "%s open: %s", dev, strerror(errno));
        return -1;
    }
    if (ioctl(fd, FBIOGET_VSCREENINFO, &var) != 0 || ioctl(fd, FBIOGET_FSCREENINFO, &fix) != 0) {
        snprintf(g_fb_err, sizeof g_fb_err, "%s info ioctls: %s", dev, strerror(errno));
        close(fd);
        return -1;
    }
    W = (int)var.xres;
    H = (int)var.yres;
    /* fb0 (video layer) reports line_length 0 in fix info on this
     * driver (sysfs stride 0, live 2026-12-19); fall back tight. */
    stride = fix.line_length ? fix.line_length : (unsigned)W * (var.bits_per_pixel / 8);
    if (W <= 0 || H <= 0 || W > 8192 || H > 8192 || (long)W * H > 16777216L ||
        (var.bits_per_pixel != 16 && var.bits_per_pixel != 32) ||
        stride < (unsigned)W * (var.bits_per_pixel / 8)) {
        snprintf(g_fb_err, sizeof g_fb_err, "%s var %dx%d@%u bpp%u fix line %u smem %u", dev, W, H,
                 var.yoffset, var.bits_per_pixel, fix.line_length, fix.smem_len);
        close(fd);
        return -1;
    }
    rowbytes = (size_t)W * 4u;
    buf = malloc(rowbytes * (size_t)H);
    row = malloc(stride);
    if (!buf || !row) {
        free(buf);
        free(row);
        close(fd);
        snprintf(g_fb_err, sizeof g_fb_err, "%s alloc failed", dev);
        return -1;
    }
    base = (off_t)var.yoffset * (off_t)stride;
    for (int y = 0; y < H; y++) {
        unsigned char *dst = buf + (size_t)y * rowbytes;
        if (pread_exact(fd, row, stride, base + (off_t)y * (off_t)stride) != 0) {
            snprintf(g_fb_err, sizeof g_fb_err, "%s pread row %d: %s", dev, y, strerror(errno));
            free(buf);
            free(row);
            close(fd);
            return -1;
        }
        if (var.bits_per_pixel == 32) {
            memcpy(dst, row, rowbytes);
            if (to_rgba)
                for (int x = 0; x < W; x++) {
                    unsigned char t = dst[x * 4 + 0];
                    dst[x * 4 + 0] = dst[x * 4 + 2];
                    dst[x * 4 + 2] = t;
                }
        } else {
            for (int x = 0; x < W; x++) {
                uint16_t v = (uint16_t)row[x * 2] | (uint16_t)row[x * 2 + 1] << 8;
                unsigned r8 = ((v >> 11) & 31) * 255 / 31;
                unsigned g8 = ((v >> 5) & 63) * 255 / 63;
                unsigned b8 = (v & 31) * 255 / 31;
                dst[x * 4 + 0] = to_rgba ? (unsigned char)r8 : (unsigned char)b8;
                dst[x * 4 + 1] = (unsigned char)g8;
                dst[x * 4 + 2] = to_rgba ? (unsigned char)b8 : (unsigned char)r8;
                dst[x * 4 + 3] = 255;
            }
        }
    }
    free(row);
    close(fd);
    *out = buf;
    *w = W;
    *h = H;
    return 0;
}

/** @brief True for fb<digit> source names (fb0..fb9). */
static int fb_source_valid(const char *s)
{
    return s[0] == 'f' && s[1] == 'b' && isdigit((unsigned char)s[2]) && s[3] == 0;
}

/** @brief Nearest-neighbour RGBA downscale. */
static void downscale_rgba(const unsigned char *in, int W, int H, unsigned char *out, int ow,
                           int oh)
{
    for (int y = 0; y < oh; y++) {
        const unsigned char *srow = in + (size_t)(y * H / oh) * (size_t)W * 4u;
        unsigned char *drow = out + (size_t)y * (size_t)ow * 4u;
        for (int x = 0; x < ow; x++)
            memcpy(drow + (size_t)x * 4u, srow + (size_t)(x * W / ow) * 4u, 4);
    }
}

/* ---------- virtual framebuffer (off-screen) capture ---------- */

/** @brief Last oa-shot log line (refusal reason), malloc'd or NULL. */
static char *last_shot_log(void)
{
    FILE *f = fopen(OAFULL_LOG, "rb");
    char *line = NULL, *keep = NULL;
    size_t cap = 0;
    ssize_t ll;
    if (!f)
        return NULL;
    while ((ll = getline(&line, &cap, f)) >= 0) {
        if (strstr(line, "oa-shot:")) {
            free(keep);
            keep = strdup(line);
        }
    }
    free(line);
    fclose(f);
    if (keep) {
        size_t n = strlen(keep);
        while (n && (keep[n - 1] == '\n' || keep[n - 1] == '\r'))
            keep[--n] = 0;
    }
    return keep;
}

/** @brief Validate a space/comma separated rc key list. */
static int shot_keys_valid(const char *keys)
{
    if (strlen(keys) >= 160)
        return 0;
    for (const char *p = keys; *p; p++)
        if (!isdigit((unsigned char)*p) && *p != ' ' && *p != ',' && *p != '\t')
            return 0;
    return 1;
}

/** @brief Write the ui_omarchy one-shot trigger file. */
static int shot_write_trigger(const char *outpath, const char *keys, int frames, int fps, int w)
{
    FILE *f = fopen(SHOT_TRIGGER, "w");
    int rc;
    if (!f)
        return -1;
    rc = fprintf(f, "%s\n%s\nframes=%d fps=%d w=%d\n", outpath, keys ? keys : "", frames, fps, w);
    if (fclose(f) != 0)
        rc = -1;
    return rc < 0 ? -1 : 0;
}

/** @brief Poll for a finished (renamed) shot file. */
static int wait_path(const char *path, int timeout_sec)
{
    for (int i = 0; i < timeout_sec * 10; i++) {
        if (access(path, F_OK) == 0)
            return 0;
        usleep(100000);
    }
    return -1;
}

/** @brief Parse the OASHOT1 header; *base = first pixel offset. */
static int shot_read_header(FILE *f, int *w, int *h, long *base)
{
    char line[64];
    if (!fgets(line, sizeof line, f))
        return -1;
    if (sscanf(line, "OASHOT1 %d %d", w, h) != 2 || *w <= 0 || *h <= 0)
        return -1;
    *base = ftell(f);
    return *base < 0 ? -1 : 0;
}

static void shot_unlink_pair(const char *path)
{
    char part[280];
    unlink(path);
    if (snprintf(part, sizeof part, "%s.part", path) < (int)sizeof part)
        unlink(part);
}

static void shot_timeout_result(struct sbuf *r)
{
    char *why = last_shot_log();
    struct sbuf msg = {0};
    sb_puts(&msg, "virtual capture timed out (ui_omarchy refused or busy); last log: ");
    sb_puts(&msg, why ? why : "(no oa-shot log line)");
    result_text(r, msg.p ? msg.p : "virtual capture timed out", 1);
    free(why);
    free(msg.p);
}

/**
 * @brief Off-screen still: trigger, wait, PNG the RGBA frame back.
 * @param r Response buffer.
 * @param args JSON arguments (optional "keys").
 */
static void tool_vcapture_virtual(struct sbuf *r, const char *args)
{
    char keys[160] = "";
    int w = 0, h = 0;
    long base = 0, sz = -1;
    FILE *f;
    unsigned char *raw;
    (void)json_str(args, "keys", keys, sizeof keys);
    if (!shot_keys_valid(keys)) {
        result_text(r, "bad keys (space-separated rc codes)", 1);
        return;
    }
    shot_unlink_pair(VSHOT_RAW);
    if (shot_write_trigger(VSHOT_RAW, keys, 1, 5, 0) != 0) {
        result_text(r, "cannot write shot trigger", 1);
        return;
    }
    if (wait_path(VSHOT_RAW, 8) != 0) {
        shot_timeout_result(r);
        return;
    }
    f = fopen(VSHOT_RAW, "rb");
    if (!f || shot_read_header(f, &w, &h, &base) != 0 || fseek(f, 0, SEEK_END) != 0 ||
        (sz = ftell(f)) < 0 || sz - base != (long)w * h * 4 || fseek(f, base, SEEK_SET) != 0) {
        if (f)
            fclose(f);
        unlink(VSHOT_RAW);
        result_text(r, "unexpected virtual capture size", 1);
        return;
    }
    raw = malloc((size_t)(sz - base));
    if (!raw || fread(raw, 1, (size_t)(sz - base), f) != (size_t)(sz - base)) {
        free(raw);
        fclose(f);
        unlink(VSHOT_RAW);
        result_text(r, "virtual capture read failed", 1);
        return;
    }
    fclose(f);
    unlink(VSHOT_RAW);
    result_png_image(r, raw, w, h, 1);
    free(raw);
}

/**
 * @brief Capture dispatcher: virtual UI scene, vidcap modes, or raw fbdev.
 * @param r Response buffer.
 * @param args JSON arguments (source=virtual|screen|input|fb0..fb4, keys).
 */
static void tool_vcapture(struct sbuf *r, const char *args)
{
    char source[32] = "virtual";
    unsigned char *raw = NULL;
    int w = 0, h = 0;
    char dev[16];
    (void)json_str(args, "source", source, sizeof source);
    if (!strcmp(source, "virtual") || !*source) {
        tool_vcapture_virtual(r, args);
        return;
    }
    if (!strcmp(source, "screen") || !strcmp(source, "input")) {
        if (vidcap_capture(source, &raw, &w, &h) != 0) {
            result_text(r, "vidcap capture failed", 1);
            return;
        }
        result_png_image(r, raw, w, h, 0);
        free(raw);
        return;
    }
    if (fb_source_valid(source)) {
        char msg[256];
        snprintf(dev, sizeof dev, "/dev/%s", source);
        if (fb_capture(dev, &raw, &w, &h, 0) != 0) {
            snprintf(msg, sizeof msg, "framebuffer capture failed: %s",
                     g_fb_err[0] ? g_fb_err : "unknown");
            result_text(r, msg, 1);
            return;
        }
        result_png_image(r, raw, w, h, 0);
        free(raw);
        return;
    }
    result_text(r, "unknown source (virtual|screen|input|fb0..fb4)", 1);
}

/**
 * @brief Multi-frame grab from an fbdev node into VVID_RAW (.part+rename).
 * @return 0 on success (file published), -1 with result_text set.
 */
static int fb_video_capture(struct sbuf *r, const char *dev, int frames, long fps, long wreq)
{
    unsigned char *raw = NULL, *out = NULL;
    int W = 0, H = 0, W0 = 0, H0 = 0, ow, oh, failed = 0;
    size_t frame_bytes;
    char part[280];
    FILE *f = NULL;
    if (fb_capture(dev, &raw, &W, &H, 1) != 0) {
        char msg[256];
        snprintf(msg, sizeof msg, "framebuffer capture failed: %s",
                 g_fb_err[0] ? g_fb_err : "unknown");
        result_text(r, msg, 1);
        return -1;
    }
    W0 = W;
    H0 = H;
    ow = W;
    oh = H;
    if (wreq > 0 && wreq < W) {
        ow = (int)wreq;
        oh = (int)((long)H * ow / W);
        if (oh < 1)
            oh = 1;
    }
    frame_bytes = (size_t)ow * (size_t)oh * 4u;
    if (frame_bytes * (size_t)frames > (40u << 20)) {
        free(raw);
        result_text(r, "video too large for 40MB storage cap (lower w/fps/seconds)", 1);
        return -1;
    }
    out = ow < W ? malloc(frame_bytes) : NULL;
    if (ow < W && !out) {
        free(raw);
        result_text(r, "framebuffer video alloc failed", 1);
        return -1;
    }
    snprintf(part, sizeof part, "%s.part", VVID_RAW);
    f = fopen(part, "wb");
    if (!f || fprintf(f, "OASHOT1 %d %d\n", ow, oh) < 0)
        failed = 1;
    for (int i = 0; i < frames && !failed; i++) {
        const unsigned char *px;
        if (i > 0) {
            free(raw);
            raw = NULL;
            if (fb_capture(dev, &raw, &W, &H, 1) != 0 || W != W0 || H != H0)
                failed = 1;
        }
        if (!failed) {
            px = raw;
            if (out) {
                downscale_rgba(raw, W, H, out, ow, oh);
                px = out;
            }
            if (fwrite(px, 1, frame_bytes, f) != frame_bytes)
                failed = 1;
        }
        if (!failed && i + 1 < frames)
            usleep((useconds_t)(1000000 / fps));
    }
    free(raw);
    free(out);
    if (f && fclose(f) != 0)
        failed = 1;
    if (failed) {
        unlink(part);
        result_text(r, "framebuffer video capture failed", 1);
        return -1;
    }
    if (rename(part, VVID_RAW) != 0) {
        unlink(part);
        result_text(r, "framebuffer video publish failed", 1);
        return -1;
    }
    return 0;
}

/**
 * @brief Multi-frame virtual grab to VVID_RAW (kept for fetch/remux).
 * @param r Response buffer.
 * @param args JSON arguments (seconds, fps, w, keys, source).
 */
static void tool_vvideo(struct sbuf *r, const char *args)
{
    char keys[160] = "";
    char source[32] = "virtual";
    long seconds = json_int(args, "seconds", 3);
    long fps = json_int(args, "fps", 5);
    long wreq = json_int(args, "w", 960);
    int frames, w = 0, h = 0;
    long base = 0, sz = -1;
    FILE *f;
    char msg[640];
    (void)json_str(args, "keys", keys, sizeof keys);
    (void)json_str(args, "source", source, sizeof source);
    if (!shot_keys_valid(keys)) {
        result_text(r, "bad keys (space-separated rc codes)", 1);
        return;
    }
    if (seconds < 1)
        seconds = 1;
    if (seconds > 30)
        seconds = 30;
    if (fps < 1)
        fps = 1;
    if (fps > 10)
        fps = 10;
    if (wreq != 0 && (wreq < 160 || wreq > 1920)) {
        result_text(r, "w must be 0 (full) or 160..1920", 1);
        return;
    }
    frames = (int)(seconds * fps);
    if (frames > 120)
        frames = 120;
    if (frames < 1)
        frames = 1;
    shot_unlink_pair(VVID_RAW);
    if (!strcmp(source, "virtual") || !*source) {
        if (shot_write_trigger(VVID_RAW, keys, frames, (int)fps, (int)wreq) != 0) {
            result_text(r, "cannot write shot trigger", 1);
            return;
        }
        if (wait_path(VVID_RAW, (int)seconds + 15) != 0) {
            shot_timeout_result(r);
            return;
        }
    } else if (fb_source_valid(source)) {
        char dev[16];
        snprintf(dev, sizeof dev, "/dev/%s", source);
        if (fb_video_capture(r, dev, frames, fps, wreq) != 0)
            return;
    } else if (!strcmp(source, "screen") || !strcmp(source, "input")) {
        result_text(r, "video source screen/input not supported (use tv_vcapture)", 1);
        return;
    } else {
        result_text(r, "unknown source (virtual|fb0..fb4)", 1);
        return;
    }
    f = fopen(VVID_RAW, "rb");
    if (!f || shot_read_header(f, &w, &h, &base) != 0 || fseek(f, 0, SEEK_END) != 0 ||
        (sz = ftell(f)) < 0 || sz - base < (long)w * h * 4 ||
        (sz - base) % ((long)w * h * 4) != 0) {
        if (f)
            fclose(f);
        result_text(r, "unexpected virtual video size", 1);
        return;
    }
    fclose(f);
    snprintf(msg, sizeof msg,
             "virtual video: %ld frames, %dx%d @%ldfps, %ld bytes at %s. "
             "Fetch it (scp or tv_exec), strip the 1-line OASHOT1 header "
             "(sed '1d' file > pixels.raw), then remux off-TV: "
             "ffmpeg -f rawvideo -pix_fmt rgba -s %dx%d -r %ld -i pixels.raw "
             "-c:v libx264 -pix_fmt yuv420p out.mp4",
             (sz - base) / ((long)w * h * 4), w, h, fps, sz, VVID_RAW, w, h, fps);
    result_text(r, msg, 0);
}

/**
 * @brief Live Lua REPL eval via the ui.lua trigger file (mode>=1 gated).
 * @param r Response buffer.
 * @param args JSON arguments (code, up to ~8KB of Lua source).
 */
static void tool_lua_eval(struct sbuf *r, const char *args)
{
    static char code[8000];
    char result[16384];
    size_t n = 0;
    FILE *f;
    int is_err;
    if (json_str(args, "code", code, sizeof code) < 0 || !code[0]) {
        result_text(r, "missing code", 1);
        return;
    }
    if (strlen(code) >= sizeof code - 16) {
        result_text(r, "code too long (max ~8000 chars)", 1);
        return;
    }
    unlink("/tmp/oa-lua-eval.out");
    unlink("/tmp/oa-lua-eval.out.part");
    f = fopen("/tmp/oa-lua-eval", "w");
    if (!f) {
        result_text(r, "cannot write eval trigger", 1);
        return;
    }
    if (fwrite(code, 1, strlen(code), f) != strlen(code) || fclose(f) != 0) {
        unlink("/tmp/oa-lua-eval");
        result_text(r, "cannot write eval trigger", 1);
        return;
    }
    for (int tries = 0; tries < 100 && n == 0; tries++) {
        usleep(100000);
        f = fopen("/tmp/oa-lua-eval.out", "r");
        if (f) {
            n = fread(result, 1, sizeof result - 1, f);
            fclose(f);
        }
    }
    if (n == 0) {
        result_text(r, "lua eval timed out (lua module busy, or ui.lua.control=0)", 1);
        return;
    }
    result[n] = 0;
    unlink("/tmp/oa-lua-eval.out");
    is_err = !strncmp(result, "ERR ", 4);
    result_text(r, result, is_err);
}

static void tool_key(struct sbuf *r, const char *args)
{
    char key[64] = "";
    if (json_str(args, "key", key, sizeof key) < 0) {
        result_text(r, "missing key", 1);
        return;
    }
    int code = -1;
    for (size_t i = 0; i < sizeof KEYS / sizeof KEYS[0]; i++)
        if (!strcmp(key, KEYS[i].name))
            code = KEYS[i].code;
    if (code < 0) {
        char *end;
        long v = strtol(key, &end, 10);
        if (*end == 0 && v >= 0 && v < 10000)
            code = (int)v;
    }
    if (code < 0) {
        result_text(r, "unknown key (use a name or numeric rc code)", 1);
        return;
    }
    char cmd[256], out[4096];
    snprintf(cmd, sizeof cmd, "%s %s \"key %d\" 2>&1", CLIENT, SOCK, code);
    int rc = run_cap(cmd, out, sizeof out, 30);
    result_text(r, *out ? out : "sent", rc != 0);
}

static void tool_client(struct sbuf *r, const char *verb)
{
    char cmd[512], out[16384];
    client_cmd(cmd, sizeof cmd, verb);
    int rc = run_cap(cmd, out, sizeof out, 120);
    result_text(r, *out ? out : "(no output)", rc != 0);
}

static void tool_goto(struct sbuf *r, const char *args)
{
    char section[64] = "";
    static const char *const sections[] = {
        "home",    "sources",         "apps",    "settings", "about", "channels",
        "trouble", "troubleshooting", "network", "picture",
    };
    if (json_str(args, "section", section, sizeof section) < 0) {
        result_text(r, "missing section", 1);
        return;
    }
    int ok = 0;
    for (size_t i = 0; i < sizeof sections / sizeof sections[0]; i++)
        if (!strcmp(section, sections[i]))
            ok = 1;
    if (!ok) {
        result_text(r,
                    "unknown section (home, sources, apps, "
                    "settings, about, channels, trouble, "
                    "network, picture)",
                    1);
        return;
    }
    char verb[128];
    snprintf(verb, sizeof verb, "ui-goto %s", section);
    tool_client(r, verb);
}

/* Network (display-off) mode: oa-mcpd itself is outside the module
 * graph and stays live in the mode; this tool is the remote
 * entry/exit path (on=true/\"on\" enters, false/\"off\" restores). */
static void tool_network_mode(struct sbuf *r, const char *args)
{
    char state[16] = "";
    int on;

    if (json_str(args, "state", state, sizeof state) >= 0) {
        if (!strcmp(state, "on") || !strcmp(state, "1"))
            on = 1;
        else if (!strcmp(state, "off") || !strcmp(state, "0"))
            on = 0;
        else {
            result_text(r, "state must be \"on\" or \"off\"", 1);
            return;
        }
    } else if (json_find(args, "on")) {
        on = json_bool(args, "on");
    } else {
        result_text(r, "missing on (boolean) or state (\"on\"/\"off\")", 1);
        return;
    }
    tool_client(r, on ? "network-mode on" : "network-mode off");
}

static void tool_reload(struct sbuf *r, const char *args)
{
    char mod[64] = "";
    if (json_str(args, "module", mod, sizeof mod) < 0 ||
        !valid_name(mod, "abcdefghijklmnopqrstuvwxyz_")) {
        result_text(r, "invalid module name", 1);
        return;
    }
    char verb[128];
    snprintf(verb, sizeof verb, "reload %s%s", mod,
             json_bool(args, "force") ? " --force" : "");
    tool_client(r, verb);
}

static void tool_service_restart(struct sbuf *r, const char *args)
{
    char svc[64] = "";
    if (json_str(args, "service", svc, sizeof svc) < 0 ||
        !valid_name(svc, "abcdefghijklmnopqrstuvwxyz0123456789_-")) {
        result_text(r, "invalid service name", 1);
        return;
    }
    char cmd[512], out[8192];
    snprintf(cmd, sizeof cmd,
             "sh /buffer/openaurora/oa-service-restart.sh %s 2>&1", svc);
    int rc = run_cap(cmd, out, sizeof out, 120);
    result_text(r, *out ? out : "(no output)", rc != 0);
}

static void tool_exec(struct sbuf *r, const char *args)
{
    char cmd[2048] = "";
    if (json_str(args, "command", cmd, sizeof cmd) < 0 || !*cmd) {
        result_text(r, "missing command", 1);
        return;
    }
    long tmo = json_int(args, "timeout", 120);
    if (tmo < 5) tmo = 5;
    if (tmo > 900) tmo = 900;
    char *out = malloc(262144);
    int rc = run_cap(cmd, out, 262144, (int)tmo);
    result_text(r, *out ? out : "(no output)", rc != 0);
    free(out);
}

/** @brief tv_reboot handler (schedule reboot). */
static void tool_reboot(struct sbuf *r, const char *args)
{
    (void)args;
    if (system("(sleep 1; reboot) >/dev/null 2>&1 &") == 0)
        result_text(r, "reboot scheduled", 0);
    else
        result_text(r, "reboot spawn failed", 1);
}

/** @brief tv_gate_arm handler (cold boot default, next reboot). */
static void tool_gate_arm(struct sbuf *r, const char *args)
{
    FILE *f;
    (void)args;
    f = fopen("/conf/oa_stage", "w");
    if (f) {
        fputs("full\n", f);
        fclose(f);
    }
    f = fopen("/conf/oa_boot", "w");
    if (f)
        fclose(f);
    f = fopen("/conf/oa_bootfail", "w");
    if (f) {
        fputs("0\n", f);
        fclose(f);
    }
    f = fopen("/conf/oa_fail", "w");
    if (f) {
        fputs("0\n", f);
        fclose(f);
    }
    unlink("/conf/oa_safe");
    sync();
    result_text(r,
                "cold gate armed (stage=full, counters 0, "
                "oa_safe removed); effective next reboot",
                0);
}

/** @brief tv_gate_restore handler (stock boot default). */
static void tool_gate_restore(struct sbuf *r, const char *args)
{
    FILE *f;
    (void)args;
    f = fopen("/conf/oa_safe", "w");
    if (f)
        fclose(f);
    unlink("/conf/oa_boot");
    sync();
    result_text(r,
                "stock restored for next boot (oa_safe "
                "latched, oa_boot removed)",
                0);
}

/** @brief tv_restart_oa handler (reload-suite via client). */
static void tool_restart_oa(struct sbuf *r, const char *args)
{
    (void)args;
    tool_client(r, "reload-suite");
}

/* Uniform handler adapters for the no-argument tools. */
#define NOARG_WRAPPER(impl)                                                                        \
    static void impl##_w(struct sbuf *r, const char *args)                                         \
    {                                                                                              \
        (void)args;                                                                                \
        impl(r);                                                                                   \
    }
NOARG_WRAPPER(tool_status)
NOARG_WRAPPER(tool_source)
NOARG_WRAPPER(tool_network)
NOARG_WRAPPER(tool_processes)
NOARG_WRAPPER(tool_ready)
NOARG_WRAPPER(tool_capture)

typedef void (*tool_fn)(struct sbuf *r, const char *args);

/**
 * @brief Dispatch a tool call by name (table-driven).
 * @param r Response buffer.
 * @param name Tool name.
 * @param args JSON arguments object.
 */
static void dispatch_tool(struct sbuf *r, const char *name,
                          const char *args)
{
    static const struct {
        const char *name;
        tool_fn fn;
    } tools[] = {
        {"tv_status", tool_status_w},
        {"tv_source", tool_source_w},
        {"tv_network", tool_network_w},
        {"tv_processes", tool_processes_w},
        {"tv_ready", tool_ready_w},
        {"tv_modules", tool_modules},
        {"tv_logs", tool_logs},
        {"tv_capture", tool_capture_w},
        {"tv_vcapture", tool_vcapture},
        {"tv_vvideo", tool_vvideo},
        {"tv_lua_eval", tool_lua_eval},
        {"tv_key", tool_key},
        {"tv_goto", tool_goto},
        {"tv_network_mode", tool_network_mode},
        {"tv_reload", tool_reload},
        {"tv_restart_oa", tool_restart_oa},
        {"tv_service_restart", tool_service_restart},
        {"tv_exec", tool_exec},
        {"tv_reboot", tool_reboot},
        {"tv_gate_arm", tool_gate_arm},
        {"tv_gate_restore", tool_gate_restore},
    };
    for (size_t i = 0; i < sizeof tools / sizeof tools[0]; i++) {
        if (!strcmp(name, tools[i].name)) {
            tools[i].fn(r, args);
            return;
        }
    }
    result_text(r, "unknown tool", 1);
}

static const char TOOLS_JSON_A[] =
    "["
    "{\"name\":\"tv_status\",\"description\":\"Stack summary: uptime, own/stock processes, active "
    "source + detected signal, network, memory, boot-gate state, /buffer disk, oa_* "
    "modules.\",\"inputSchema\":{\"type\":\"object\",\"properties\":{}}},"
    "{\"name\":\"tv_source\",\"description\":\"Current input type and detected signal (resolution, "
    "refresh, HDR) via oa-client.\",\"inputSchema\":{\"type\":\"object\",\"properties\":{}}},"
    "{\"name\":\"tv_network\",\"description\":\"IP addresses, routes, link states, DNS "
    "resolvers.\",\"inputSchema\":{\"type\":\"object\",\"properties\":{}}},"
    "{\"name\":\"tv_processes\",\"description\":\"Process list (ps), oa_* kernel modules, memory "
    "summary, /buffer disk.\",\"inputSchema\":{\"type\":\"object\",\"properties\":{}}},"
    "{\"name\":\"tv_ready\",\"description\":\"UI readiness: core pid/age, supervisor-stable and "
    "intro-done markers, portal screen (ui-state), omarchy-state answer, ui module lines, READY "
    "1/0 gate for key/capture "
    "automation.\",\"inputSchema\":{\"type\":\"object\",\"properties\":{}}},"
    "{\"name\":\"tv_modules\",\"description\":\"oa-client module list or status of one "
    "module.\",\"inputSchema\":{\"type\":\"object\",\"properties\":{\"name\":{\"type\":\"string\"}}"
    "}},"
    "{\"name\":\"tv_logs\",\"description\":\"Tail/grep TV logs (substring match): oa-full, "
    "boot-history, tvhack-boot, "
    "app.\",\"inputSchema\":{\"type\":\"object\",\"properties\":{\"file\":{\"type\":\"string\","
    "\"enum\":[\"app\",\"boot-history\",\"oa-full\",\"tvhack-boot\"]},\"lines\":{\"type\":"
    "\"integer\",\"default\":60},\"grep\":{\"type\":\"string\"}}}},"
    "{\"name\":\"tv_capture\",\"description\":\"Capture the panel (oa-vidcap screen) as PNG "
    "image.\",\"inputSchema\":{\"type\":\"object\",\"properties\":{}}},"
    "{\"name\":\"tv_vcapture\",\"description\":\"Capture any framebuffer as PNG image. "
    "source=virtual (default): UI scene rendered off-screen without presenting (panel "
    "unchanged), optional keys pressed first (refused while external source shows), full "
    "1920x1080. source=screen|input: oa-vidcap composite/scaler frame. source=fb0..fb9: "
    "raw visible page of that /dev/fbN layer at native res (not composited).\","
    "\"inputSchema\":{\"type\":\"object\",\"properties\":{\"source\":{\"type\":\"string\","
    "\"default\":\"virtual\"},\"keys\":{\"type\":\"string\"}}}},";
static const char TOOLS_JSON_B[] =
    "{\"name\":\"tv_vvideo\",\"description\":\"Multi-frame grab to /buffer/oa-vvid.raw "
    "(OASHOT1 header + RGBA frames), returns path/stats + ffmpeg remux hint; fetch via "
    "scp/tv_exec to view. source=virtual (default): UI scene off-screen without "
    "presenting. source=fb0..fb9: raw fbdev layer frames read directly. Up to 120 frames "
    "(seconds x fps), storage-capped at 40MB; defaults 3s @5fps w=960.\","
    "\"inputSchema\":{\"type\":\"object\",\"properties\":{\"source\":{\"type\":\"string\","
    "\"default\":\"virtual\"},\"seconds\":{\"type\":\"integer\",\"default\":3},\"fps\":{"
    "\"type\":\"integer\",\"default\":5},\"w\":{\"type\":\"integer\",\"default\":960},"
    "\"keys\":{\"type\":\"string\"}}}},"
    "{\"name\":\"tv_lua_eval\",\"description\":\"Run Lua source in the live ui.lua state "
    "(REPL): print output + return values returned as text; errors return ERR with the "
    "model rolled back. Requires ui.lua.control>=1; inside snippets aurora.query needs "
    "mode>=1 and aurora.request mode>=2. Mutating (oa.state/model/query side effects "
    "persist except model rollback on error).\",\"inputSchema\":{\"type\":\"object\","
    "\"required\":[\"code\"],\"properties\":{\"code\":{\"type\":\"string\"}}}},"
    "{\"name\":\"tv_key\",\"description\":\"Inject an IR key by name (power, up, down, left, "
    "right, select/ok, exit, exit2, menu, volumeup, volumedown, mute, info, pause, epg, green, "
    "red, netflix) or numeric rc "
    "code.\",\"inputSchema\":{\"type\":\"object\",\"required\":[\"key\"],\"properties\":{\"key\":{"
    "\"type\":\"string\"}}}},"
    "{\"name\":\"tv_goto\",\"description\":\"Jump the Omarchy UI directly to a section (home, "
    "sources, apps, settings, about, channels, trouble, network, picture) without key "
    "navigation.\",\"inputSchema\":{\"type\":\"object\",\"required\":[\"section\"],\"properties\":{"
    "\"section\":{\"type\":\"string\",\"enum\":[\"home\",\"sources\",\"apps\",\"settings\","
    "\"about\",\"channels\",\"trouble\",\"troubleshooting\",\"network\",\"picture\"]}}}},"
    "{\"name\":\"tv_network_mode\",\"description\":\"Network (display-off) mode: on=true suspends "
    "display/panel/inputs while network, ssh, telnet and this MCP server stay live; "
    "on=false restores. Refused unless power.network_mode=1 on the TV.\","
    "\"inputSchema\":{\"type\":\"object\",\"properties\":{\"on\":{\"type\":\"boolean\"},"
    "\"state\":{\"type\":\"string\",\"enum\":[\"on\",\"off\"]}}}},"
    "{\"name\":\"tv_reload\",\"description\":\"Hot-reload one module "
    "(mutating).\",\"inputSchema\":{\"type\":\"object\",\"required\":[\"module\"],\"properties\":{"
    "\"module\":{\"type\":\"string\"},\"force\":{\"type\":\"boolean\",\"default\":false}}}},"
    "{\"name\":\"tv_restart_oa\",\"description\":\"reload-suite core relaunch "
    "(mutating).\",\"inputSchema\":{\"type\":\"object\",\"properties\":{}}},"
    "{\"name\":\"tv_service_restart\",\"description\":\"Restart a broker/service via "
    "oa-service-restart.sh "
    "(mutating).\",\"inputSchema\":{\"type\":\"object\",\"required\":[\"service\"],\"properties\":{"
    "\"service\":{\"type\":\"string\"}}}},"
    "{\"name\":\"tv_reboot\",\"description\":\"Reboot the TV "
    "(mutating).\",\"inputSchema\":{\"type\":\"object\",\"properties\":{}}},"
    "{\"name\":\"tv_gate_arm\",\"description\":\"Arm cold boot as default (mutating, next "
    "reboot).\",\"inputSchema\":{\"type\":\"object\",\"properties\":{}}},"
    "{\"name\":\"tv_gate_restore\",\"description\":\"Restore stock boot default (mutating, next "
    "reboot).\",\"inputSchema\":{\"type\":\"object\",\"properties\":{}}},"
    "{\"name\":\"tv_exec\",\"description\":\"Run an arbitrary shell command on the TV (full "
    "access, use with "
    "care).\",\"inputSchema\":{\"type\":\"object\",\"required\":[\"command\"],\"properties\":{"
    "\"command\":{\"type\":\"string\"},\"timeout\":{\"type\":\"integer\",\"default\":120}}}}"
    "]";

/* ---------- JSON-RPC handling ---------- */
static char g_session[32];

static void handle_rpc(const char *body, struct sbuf *resp)
{
    char method[128] = "";
    json_str(body, "method", method, sizeof method);
    char idtok[128];
    json_id(body, idtok, sizeof idtok);
    int is_notif = strcmp(idtok, "null") == 0 &&
                   !strstr(body, "\"id\"");
    if (!strcmp(method, "initialize")) {
        char pv[64] = "2025-11-25";
        json_str(body, "protocolVersion", pv, sizeof pv);
        if (!g_session[0])
            snprintf(g_session, sizeof g_session, "%08x%08x",
                     (unsigned)time(NULL), (unsigned)getpid());
        sb_printf(resp,
                  "{\"jsonrpc\":\"2.0\",\"id\":%s,\"result\":{"
                  "\"protocolVersion\":\"%s\","
                  "\"capabilities\":{\"tools\":{}},"
                  "\"serverInfo\":{\"name\":\"oa-tv\",\"version\":\"1.0.0\"},"
                  "\"instructions\":\"On-TV MCP tools for the "
                  "openaurora TV stack at 192.168.178.87. Mutating "
                  "tools: tv_reload, tv_restart_oa, "
                  "tv_service_restart, tv_reboot, tv_gate_arm, "
                  "tv_gate_restore, tv_vcapture, tv_vvideo, tv_lua_eval, tv_exec.\"}}",
                  idtok, pv);
    } else if (!strcmp(method, "ping")) {
        sb_printf(resp, "{\"jsonrpc\":\"2.0\",\"id\":%s,\"result\":{}}",
                  idtok);
    } else if (!strcmp(method, "tools/list")) {
        sb_printf(resp, "{\"jsonrpc\":\"2.0\",\"id\":%s,\"result\":{\"tools\":%s%s}}", idtok,
                  TOOLS_JSON_A, TOOLS_JSON_B);
    } else if (!strcmp(method, "tools/call")) {
        char name[128] = "";
        char args[8192] = "{}";
        json_str(body, "name", name, sizeof name);
        json_arguments(body, args, sizeof args);
        struct sbuf r = { 0 };
        dispatch_tool(&r, name, args);
        sb_printf(resp, "{\"jsonrpc\":\"2.0\",\"id\":%s,\"result\":%s}",
                  idtok, r.p ? r.p : "{\"content\":[]}");
        free(r.p);
    } else if (is_notif) {
        /* notification: no response */
    } else {
        sb_printf(resp,
                  "{\"jsonrpc\":\"2.0\",\"id\":%s,\"error\":"
                  "{\"code\":-32601,\"message\":\"method not found\"}}",
                  idtok);
    }
}

/* ---------- HTTP ---------- */
static int read_request(int fd, char **out_body, char *method_out,
                        size_t mcap)
{
    struct sbuf buf = { 0 };
    char tmp[4096];
    size_t header_end = 0;
    long content_len = -1;
    for (;;) {
        ssize_t r = read(fd, tmp, sizeof tmp);
        if (r <= 0) {
            free(buf.p);
            return -1;
        }
        sb_putn(&buf, tmp, (size_t)r);
        char *he = strstr(buf.p, "\r\n\r\n");
        if (he) {
            header_end = (size_t)(he - buf.p) + 4;
            char *cl = strstr(buf.p, "Content-Length:");
            if (!cl)
                cl = strstr(buf.p, "content-length:");
            if (cl)
                content_len = strtol(cl + 15, NULL, 10);
            else
                content_len = 0;
            break;
        }
        if (buf.len > 65536) {
            free(buf.p);
            return -1;
        }
    }
    /* method from request line */
    {
        char *sp = strchr(buf.p, ' ');
        size_t ml = sp ? (size_t)(sp - buf.p) : 0;
        if (ml >= mcap)
            ml = mcap - 1;
        memcpy(method_out, buf.p, ml);
        method_out[ml] = 0;
    }
    while ((long)(buf.len - header_end) < content_len) {
        ssize_t r = read(fd, tmp, sizeof tmp);
        if (r <= 0)
            break;
        sb_putn(&buf, tmp, (size_t)r);
    }
    size_t blen = buf.len - header_end;
    if (blen > (size_t)content_len)
        blen = (size_t)content_len;
    *out_body = malloc(blen + 1);
    memcpy(*out_body, buf.p + header_end, blen);
    (*out_body)[blen] = 0;
    free(buf.p);
    return 0;
}

static void write_all(int fd, const char *p, size_t n)
{
    while (n > 0) {
        ssize_t w = write(fd, p, n);
        if (w <= 0)
            return;
        p += (size_t)w;
        n -= (size_t)w;
    }
}

static void http_reply(int fd, int code, const char *ctype,
                       const char *body, size_t blen)
{
    char hdr[512];
    int n = snprintf(hdr, sizeof hdr,
                     "HTTP/1.1 %d %s\r\nContent-Type: %s\r\n"
                     "Content-Length: %zu\r\nConnection: close\r\n",
                     code, code == 200 ? "OK" : code == 202 ? "Accepted"
                     : code == 405 ? "Method Not Allowed" : "Response",
                     ctype, blen);
    if (g_session[0] && code == 200)
        n += snprintf(hdr + n, sizeof hdr - n,
                      "Mcp-Session-Id: %s\r\n", g_session);
    n += snprintf(hdr + n, sizeof hdr - n, "\r\n");
    write_all(fd, hdr, (size_t)n);
    if (blen)
        write_all(fd, body, blen);
}

static void handle_conn(int fd)
{
    char method[16] = "";
    char *body = NULL;
    if (read_request(fd, &body, method, sizeof method) < 0)
        return;
    if (!strcmp(method, "POST")) {
        struct sbuf resp = { 0 };
        handle_rpc(body, &resp);
        if (resp.len == 0) {
            http_reply(fd, 202, "application/json", "", 0);
        } else {
            http_reply(fd, 200, "application/json", resp.p, resp.len);
        }
        free(resp.p);
    } else if (!strcmp(method, "GET") || !strcmp(method, "DELETE")) {
        http_reply(fd, 405, "application/json", "", 0);
    } else {
        http_reply(fd, 405, "application/json", "", 0);
    }
    free(body);
}

static volatile sig_atomic_t g_stop;

static void on_term(int sig)
{
    (void)sig;
    g_stop = 1;
}

int main(int argc, char **argv)
{
    int port = MCP_PORT;
    int foreground = 0;
    for (int i = 1; i < argc; i++) {
        if (!strcmp(argv[i], "--foreground"))
            foreground = 1;
        else
            port = atoi(argv[i]);
    }
    if (!foreground) {
        /* single instance via pidfile */
        char *old = read_file(PIDFILE, 64);
        if (old && *old) {
            int pid = atoi(old);
            if (pid > 0 && kill(pid, 0) == 0) {
                fprintf(stderr, "oa-mcpd already running pid=%d\n", pid);
                free(old);
                return 1;
            }
        }
        free(old);
        pid_t pid = fork();
        if (pid > 0)
            return 0;
        setsid();
        int fd = open("/buffer/oa-mcpd.log", O_WRONLY | O_CREAT | O_APPEND,
                      0644);
        if (fd >= 0) {
            dup2(fd, 0);
            dup2(fd, 1);
            dup2(fd, 2);
            if (fd > 2)
                close(fd);
        }
        FILE *pf = fopen(PIDFILE, "w");
        if (pf) {
            fprintf(pf, "%d\n", (int)getpid());
            fclose(pf);
        }
    }
    signal(SIGPIPE, SIG_IGN);
    signal(SIGTERM, on_term);
    signal(SIGINT, on_term);
    signal(SIGCHLD, SIG_IGN);
    int ls = socket(AF_INET, SOCK_STREAM, 0);
    if (ls < 0) {
        perror("socket");
        return 1;
    }
    int one = 1;
    setsockopt(ls, SOL_SOCKET, SO_REUSEADDR, &one, sizeof one);
    struct sockaddr_in addr = { 0 };
    addr.sin_family = AF_INET;
    addr.sin_addr.s_addr = INADDR_ANY;
    addr.sin_port = htons((uint16_t)port);
    if (bind(ls, (struct sockaddr *)&addr, sizeof addr) < 0) {
        perror("bind");
        return 1;
    }
    if (listen(ls, 16) < 0) {
        perror("listen");
        return 1;
    }
    /* Session id minted in the parent so forked children inherit it. */
    snprintf(g_session, sizeof g_session, "%08x%08x",
             (unsigned)time(NULL), (unsigned)getpid());
    fprintf(stderr, "oa-mcpd listening port=%d pid=%d\n", port,
            (int)getpid());
    fflush(stderr);
    while (!g_stop) {
        struct pollfd pfd = { .fd = ls, .events = POLLIN };
        if (poll(&pfd, 1, 500) <= 0)
            continue;
        int c = accept(ls, NULL, NULL);
        if (c < 0)
            continue;
        pid_t pid = fork();
        if (pid == 0) {
            close(ls);
            struct timeval tv = { 30, 0 };
            setsockopt(c, SOL_SOCKET, SO_RCVTIMEO, &tv, sizeof tv);
            setsockopt(c, SOL_SOCKET, SO_SNDTIMEO, &tv, sizeof tv);
            handle_conn(c);
            close(c);
            _exit(0);
        }
        close(c);
    }
    unlink(PIDFILE);
    return 0;
}

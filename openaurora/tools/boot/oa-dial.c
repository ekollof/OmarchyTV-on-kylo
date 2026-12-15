/* oa-dial — replacement for the vendor DIAL server
 * (vendor/com.nvt.dial/com.nvt.dialserver).
 *
 * Recovered surface (DIAL-KEYS-SCREEN-2026-10-30, firmware strings):
 *   GET  :56790/dd.xml            UPnP device description + Application-URL
 *   POST :56789/apps/<name>       <remote><key code='NNNN'/></remote>
 *                                 <command>tvstate</command>
 *                                 <browserseturl><load .../></browserseturl>
 *                                 <launch>...
 *   SSDP UDP 1900 M-SEARCH        replies with LOCATION :56790/dd.xml
 *
 * Virtual RC codes come from /vendor/vk_keymapping_db.xml (KeyString ->
 * code) joined with the chassis RC key map (IR-KEYMAP-2026-10-30). Keys
 * are injected into our own UI through the control socket "emit-key":
 * each remote key is a press followed by a release so OK activates on
 * release like the physical remote. The native shell has no vendor browser:
 * browserseturl is accepted and logged (documented deviation), and
 * KeyChannels maps to project key 0xf1 (channel list screen).
 */
#define _POSIX_C_SOURCE 200809L
#define _DEFAULT_SOURCE
#include <arpa/inet.h>
#include <errno.h>
#include <ifaddrs.h>
#include <net/if.h>
#include <netinet/in.h>
#include <poll.h>
#include <signal.h>
#include <stdarg.h>
#include <stddef.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>
#include <sys/socket.h>
#include <sys/stat.h>
#include <sys/time.h>
#include <sys/types.h>
#include <sys/un.h>
#include <time.h>
#include <ctype.h>
#include <unistd.h>

#define DEFAULT_SOCK "/tmp/openaurora.sock"
#define DEFAULT_KEYMAP "/vendor/vk_keymapping_db.xml"
#define DEFAULT_DD_PORT 56790
#define DEFAULT_APP_PORT 56789
#define DEFAULT_SSDP_PORT 1900
#define HTTP_MAX (64u * 1024u)
#define KEYMAP_MAX (512u * 1024u)
#define KEY_MAX 64

static const char *g_sock = DEFAULT_SOCK;
static const char *g_keymap_path = DEFAULT_KEYMAP;
static const char *g_ip;
static char g_ip_buf[64];
static int g_dd_port = DEFAULT_DD_PORT;
static int g_app_port = DEFAULT_APP_PORT;
static int g_ssdp_port = DEFAULT_SSDP_PORT;
static const char *g_bind = "0.0.0.0";
static volatile sig_atomic_t g_stop;

/* KeyString name -> chassis RC code. Recovered from
 * artifacts/protocol/ir-keymap-2026-10-30.csv (profile RC table joined with
 * ice_keymapping_db.xml). Keys this remote does not carry are absent. */
struct name_rc {
    const char *name;
    int rc;
};

static const struct name_rc NAME_RC[] = {
    { "KeyZero", 0 },        { "KeyOne", 1 },        { "KeyTwo", 2 },
    { "KeyThree", 3 },       { "KeyFour", 4 },       { "KeyFive", 5 },
    { "KeySix", 6 },         { "KeySeven", 7 },      { "KeyEight", 8 },
    { "KeyNine", 9 },        { "KeyExit", 10 },      { "KeyPower", 12 },
    { "KeyMute", 13 },       { "KeyLang", 15 },      { "KeyVolumeUp", 16 },
    { "KeyVolumeDown", 17 }, { "KeyInfo", 18 },      { "KeyDown", 19 },
    { "KeyUp", 20 },         { "KeyLeft", 21 },      { "KeyRight", 22 },
    { "KeyStop", 24 },       { "KeyPlay", 25 },      { "KeyMyButton2", 26 },
    { "KeyRewind", 27 },     { "KeyFforward", 28 },  { "KeyProgramUp", 32 },
    { "KeyProgramDown", 33 }, { "KeyExit2", 37 },    { "KeyNetflix", 39 },
    { "KeyEpg", 47 },        { "KeyMenu", 48 },      { "KeyPause", 49 },
    { "KeyYellow", 50 },     { "KeyRecord", 51 },    { "KeyBlue", 52 },
    { "KeySelect", 53 },     { "KeyGreen", 54 },     { "KeyRed", 55 },
    { "KeyAux", 56 },        { "KeyMyButton", 59 },  { "KeyTextPatMix", 60 },
    /* Project control key for the DIAL-only channel-list button (the RC48
     * remote has no populated RC code for KeyChannels). */
    { "KeyChannels", 0xf1 },
};

struct key_entry {
    int vk;
    int rc;
};
static struct key_entry g_keys[256];
static int g_nkeys;

static void logmsg(const char *fmt, ...)
{
    va_list ap;
    va_start(ap, fmt);
    fprintf(stderr, "oa-dial: ");
    vfprintf(stderr, fmt, ap);
    fprintf(stderr, "\n");
    fflush(stderr);
    va_end(ap);
}

static void on_signal(int sig)
{
    (void)sig;
    g_stop = 1;
}

static int rc_for_name(const char *name)
{
    for (size_t i = 0; i < sizeof NAME_RC / sizeof NAME_RC[0]; i++)
        if (!strcmp(name, NAME_RC[i].name))
            return NAME_RC[i].rc;
    return -1;
}

static void add_key(int vk, int rc)
{
    if (vk < 0 || rc < 0 || g_nkeys >= (int)(sizeof g_keys / sizeof g_keys[0]))
        return;
    for (int i = 0; i < g_nkeys; i++) {
        if (g_keys[i].vk == vk) {
            g_keys[i].rc = rc;
            return;
        }
    }
    g_keys[g_nkeys].vk = vk;
    g_keys[g_nkeys].rc = rc;
    g_nkeys++;
}

static int rc_for_vk(int vk)
{
    for (int i = 0; i < g_nkeys; i++)
        if (g_keys[i].vk == vk)
            return g_keys[i].rc;
    return -1;
}

/* Parse the shipped vk_keymapping_db.xml. Each entry is
 * <keymap KeyString="KeyMenu" KeyValue="1048" />. */
static int load_keymap(const char *path)
{
    FILE *f = fopen(path, "rb");
    if (!f) {
        logmsg("keymap %s unavailable (%s); using built-in defaults",
               path, strerror(errno));
        return -1;
    }
    fseek(f, 0, SEEK_END);
    long size = ftell(f);
    fseek(f, 0, SEEK_SET);
    if (size <= 0 || size > (long)KEYMAP_MAX) {
        fclose(f);
        logmsg("keymap %s size invalid (%ld)", path, size);
        return -1;
    }
    char *buf = malloc((size_t)size + 1);
    if (!buf) {
        fclose(f);
        return -1;
    }
    size_t got = fread(buf, 1, (size_t)size, f);
    fclose(f);
    buf[got] = '\0';
    int loaded = 0;
    const char *p = buf;
    while ((p = strstr(p, "<keymap")) != NULL) {
        const char *end = strchr(p, '>');
        if (!end)
            break;
        const char *kg = strstr(p, "KeyString=");
        const char *kv = strstr(p, "KeyValue=");
        if (kg && kv && kg < end && kv < end) {
            char name[96];
            kg += strlen("KeyString=");
            char quote = *kg++;
            if (quote != '"' && quote != '\'')
                quote = '"';
            const char *ne = strchr(kg, quote);
            if (ne && (size_t)(ne - kg) < sizeof name) {
                memcpy(name, kg, (size_t)(ne - kg));
                name[ne - kg] = '\0';
                kv += strlen("KeyValue=");
                char vq = *kv++;
                if (vq != '"' && vq != '\'')
                    vq = '"';
                char *ve = NULL;
                long value = strtol(kv, &ve, 10);
                if (ve && ve > kv && value >= 0 && value <= 65535) {
                    int rc = rc_for_name(name);
                    if (rc >= 0) {
                        add_key((int)value, rc);
                        loaded++;
                    }
                }
            }
        }
        p = end + 1;
    }
    free(buf);
    logmsg("keymap %s: %d virtual keys mapped", path, loaded);
    return loaded > 0 ? 0 : -1;
}

static void load_default_keys(void)
{
    static const struct { int vk; const char *name; } defs[] = {
        { 1000, "KeyZero" }, { 1001, "KeyOne" }, { 1002, "KeyTwo" },
        { 1003, "KeyThree" }, { 1004, "KeyFour" }, { 1005, "KeyFive" },
        { 1006, "KeySix" }, { 1007, "KeySeven" }, { 1008, "KeyEight" },
        { 1009, "KeyNine" }, { 1010, "KeyExit" }, { 1012, "KeyPower" },
        { 1013, "KeyMute" }, { 1015, "KeyLang" }, { 1016, "KeyVolumeUp" },
        { 1017, "KeyVolumeDown" }, { 1018, "KeyInfo" }, { 1019, "KeyDown" },
        { 1020, "KeyUp" }, { 1021, "KeyLeft" }, { 1022, "KeyRight" },
        { 1024, "KeyStop" }, { 1025, "KeyPlay" }, { 1027, "KeyRewind" },
        { 1028, "KeyFforward" }, { 1032, "KeyProgramUp" },
        { 1033, "KeyProgramDown" }, { 1037, "KeyExit2" },
        { 1045, "KeyChannels" }, { 1047, "KeyEpg" }, { 1048, "KeyMenu" },
        { 1049, "KeyPause" }, { 1050, "KeyYellow" }, { 1051, "KeyRecord" },
        { 1052, "KeyBlue" }, { 1053, "KeySelect" }, { 1054, "KeyGreen" },
        { 1055, "KeyRed" }, { 1056, "KeyAux" }, { 1062, "KeyMyButton" },
        { 1064, "KeyNetflix" },
    };
    for (size_t i = 0; i < sizeof defs / sizeof defs[0]; i++) {
        int rc = rc_for_name(defs[i].name);
        if (rc >= 0)
            add_key(defs[i].vk, rc);
    }
}

static int detect_ip(char *out, size_t cap)
{
    struct ifaddrs *ifa = NULL;
    if (getifaddrs(&ifa) != 0)
        return -1;
    int found = 0;
    /* Prefer eth0, then any non-loopback IPv4, then loopback. */
    for (int pass = 0; pass < 3 && !found; pass++) {
        for (struct ifaddrs *p = ifa; p; p = p->ifa_next) {
            if (!p->ifa_addr || p->ifa_addr->sa_family != AF_INET)
                continue;
            struct sockaddr_in *sin = (struct sockaddr_in *)p->ifa_addr;
            uint32_t addr = ntohl(sin->sin_addr.s_addr);
            int loop = (addr >> 24) == 127;
            if (pass == 0 && strcmp(p->ifa_name, "eth0") != 0)
                continue;
            if (pass == 1 && loop)
                continue;
            if (inet_ntop(AF_INET, &sin->sin_addr, out, (socklen_t)cap)) {
                found = 1;
                break;
            }
        }
    }
    freeifaddrs(ifa);
    if (!found) {
        snprintf(out, cap, "127.0.0.1");
        return -1;
    }
    return 0;
}

/* ---------- control socket client ---------- */

static int control_cmd(const char *text)
{
    int fd = socket(AF_UNIX, SOCK_STREAM, 0);
    if (fd < 0)
        return -1;
    struct timeval tv = { .tv_sec = 2, .tv_usec = 0 };
    setsockopt(fd, SOL_SOCKET, SO_RCVTIMEO, &tv, sizeof tv);
    setsockopt(fd, SOL_SOCKET, SO_SNDTIMEO, &tv, sizeof tv);
    struct sockaddr_un sa;
    memset(&sa, 0, sizeof sa);
    sa.sun_family = AF_UNIX;
    if (strlen(g_sock) >= sizeof sa.sun_path) {
        close(fd);
        return -1;
    }
    snprintf(sa.sun_path, sizeof sa.sun_path, "%s", g_sock);
    if (connect(fd, (struct sockaddr *)&sa, sizeof sa) != 0) {
        logmsg("control %s: %s", g_sock, strerror(errno));
        close(fd);
        return -1;
    }
    char line[256];
    int n = snprintf(line, sizeof line, "%s\n", text);
    if (n <= 0 || (size_t)n >= sizeof line) {
        close(fd);
        return -1;
    }
    ssize_t w = write(fd, line, (size_t)n);
    if (w != n) {
        close(fd);
        return -1;
    }
    char reply[256];
    size_t got = 0;
    while (got + 1 < sizeof reply) {
        ssize_t r = read(fd, reply + got, sizeof reply - 1 - got);
        if (r <= 0)
            break;
        got += (size_t)r;
        reply[got] = '\0';
        if (strchr(reply, '\n'))
            break;
    }
    reply[got] = '\0';
    close(fd);
    if (got == 0) {
        logmsg("control %s: empty reply", text);
        return -1;
    }
    if (!strncmp(reply, "failed", 6)) {
        logmsg("control %s -> %.80s", text, reply);
        return -1;
    }
    return 0;
}

static int emit_rc_key(int rc)
{
    char line[64];
    snprintf(line, sizeof line, "emit-key %d", rc);
    if (control_cmd(line) != 0)
        return -1;
    snprintf(line, sizeof line, "emit-key %d release", rc);
    return control_cmd(line);
}

/* Case-insensitive substring search (POSIX has strcasestr only as a GNU
 * extension; keep the daemon portable to the TV's glibc 2.23). */
static const char *ci_strstr(const char *hay, const char *needle)
{
    if (!hay || !needle || !*needle)
        return hay;
    size_t nlen = strlen(needle);
    for (const char *p = hay; *p; p++) {
        size_t i = 0;
        while (i < nlen && p[i] &&
               tolower((unsigned char)p[i]) ==
                   tolower((unsigned char)needle[i]))
            i++;
        if (i == nlen)
            return p;
    }
    return NULL;
}

/* ---------- HTTP helpers ---------- */

struct req {
    char method[16];
    char path[512];
    char body[HTTP_MAX];
    size_t body_len;
};

static int send_all(int fd, const void *buf, size_t n)
{
    const char *p = buf;
    while (n > 0) {
        ssize_t r = send(fd, p, n, MSG_NOSIGNAL);
        if (r < 0) {
            if (errno == EINTR)
                continue;
            return -1;
        }
        if (r == 0)
            return -1;
        p += (size_t)r;
        n -= (size_t)r;
    }
    return 0;
}

static void http_reply(int fd, int status, const char *reason,
                       const char *ctype, const char *extra, const char *body,
                       size_t body_len)
{
    char hdr[1024];
    int n = snprintf(hdr, sizeof hdr,
                     "HTTP/1.1 %d %s\r\n"
                     "Content-Type: %s\r\n"
                     "Content-Length: %zu\r\n"
                     "Connection: close\r\n"
                     "%s%s"
                     "\r\n",
                     status, reason, ctype, body_len, extra ? extra : "",
                     (extra && *extra) ? "\r\n" : "");
    if (n < 0 || (size_t)n >= sizeof hdr)
        return;
    if (send_all(fd, hdr, (size_t)n) == 0 && body_len)
        (void)send_all(fd, body, body_len);
}

static int parse_int(const char *s, int *out)
{
    if (!s || !*s)
        return -1;
    char *end = NULL;
    long v = strtol(s, &end, 10);
    if (!end || *end || v < 0 || v > 2147483647L)
        return -1;
    *out = (int)v;
    return 0;
}

static int read_request(int fd, struct req *r)
{
    memset(r, 0, sizeof *r);
    size_t max = HTTP_MAX + 8192u;
    char *buf = malloc(max + 1);
    if (!buf)
        return -1;
    size_t used = 0;
    char *hend = NULL;
    while (used < max) {
        ssize_t n = recv(fd, buf + used, max - used, 0);
        if (n < 0) {
            if (errno == EINTR)
                continue;
            free(buf);
            return -1;
        }
        if (n == 0)
            break;
        used += (size_t)n;
        buf[used] = '\0';
        hend = strstr(buf, "\r\n\r\n");
        if (hend)
            break;
    }
    if (!hend) {
        free(buf);
        return -1;
    }
    size_t hlen = (size_t)(hend - buf);
    char head[8192];
    if (hlen >= sizeof head) {
        free(buf);
        return -1;
    }
    memcpy(head, buf, hlen);
    head[hlen] = '\0';
    if (sscanf(head, "%15s %511s", r->method, r->path) != 2) {
        free(buf);
        return -1;
    }
    size_t content_length = 0;
    const char *p = head;
    while (*p) {
        const char *eol = strstr(p, "\r\n");
        size_t len = eol ? (size_t)(eol - p) : strlen(p);
        if (len > 15 && !strncasecmp(p, "Content-Length:", 15)) {
            const char *v = p + 15;
            while (*v == ' ' || *v == '\t')
                v++;
            char num[32];
            size_t cp = 0;
            while (v[cp] >= '0' && v[cp] <= '9' && cp + 1 < sizeof num) {
                num[cp] = v[cp];
                cp++;
            }
            num[cp] = '\0';
            int n = 0;
            if (cp == 0 || parse_int(num, &n) != 0 || n < 0 ||
                (size_t)n > HTTP_MAX) {
                free(buf);
                return -1;
            }
            content_length = (size_t)n;
            break;
        }
        if (!eol)
            break;
        p = eol + 2;
    }
    size_t body_off = hlen + 4;
    size_t have = used > body_off ? used - body_off : 0;
    if (have > content_length)
        have = content_length;
    if (have)
        memcpy(r->body, buf + body_off, have);
    r->body_len = have;
    while (r->body_len < content_length) {
        size_t room = content_length - r->body_len;
        if (room > sizeof r->body - r->body_len)
            room = sizeof r->body - r->body_len;
        ssize_t n = recv(fd, r->body + r->body_len, room, 0);
        if (n < 0) {
            if (errno == EINTR)
                continue;
            break;
        }
        if (n == 0)
            break;
        r->body_len += (size_t)n;
    }
    free(buf);
    r->body[r->body_len] = '\0';
    return 0;
}

static int parse_key_code(const char *tag, int *code)
{
    const char *c = ci_strstr(tag, "code");
    if (!c)
        return -1;
    const char *p = c + 4;
    while (*p == ' ' || *p == '\t')
        p++;
    if (*p != '=')
        return -1;
    p++;
    while (*p == ' ' || *p == '\t')
        p++;
    char quote = *p++;
    if (quote != '\'' && quote != '"')
        return -1;
    const char *end = strchr(p, quote);
    if (!end)
        return -1;
    char num[16];
    size_t len = (size_t)(end - p);
    if (len == 0 || len >= sizeof num)
        return -1;
    memcpy(num, p, len);
    num[len] = '\0';
    return parse_int(num, code);
}

static int handle_remote(const char *body, int *keys)
{
    int n = 0;
    const char *p = body;
    while ((p = ci_strstr(p, "<key")) != NULL) {
        const char *end = strchr(p, '>');
        if (!end)
            break;
        char tag[256];
        size_t len = (size_t)(end - p + 1);
        if (len >= sizeof tag)
            len = sizeof tag - 1;
        memcpy(tag, p, len);
        tag[len] = '\0';
        int code = 0;
        if (parse_key_code(tag, &code) == 0) {
            if (n < KEY_MAX)
                keys[n++] = code;
            else
                logmsg("remote: too many keys in one request");
        }
        p = end + 1;
    }
    return n;
}

static int is_app_path(const char *path, char *name, size_t cap)
{
    if (strncmp(path, "/apps/", 6) != 0)
        return 0;
    const char *p = path + 6;
    const char *q = strchr(p, '?');
    size_t len = q ? (size_t)(q - p) : strlen(p);
    while (len > 0 && p[len - 1] == '/')
        len--;
    if (len == 0 || len >= cap)
        return 0;
    memcpy(name, p, len);
    name[len] = '\0';
    return 1;
}

static void handle_http(int fd, int is_dd)
{
    struct timeval tv = { .tv_sec = 3, .tv_usec = 0 };
    setsockopt(fd, SOL_SOCKET, SO_RCVTIMEO, &tv, sizeof tv);
    setsockopt(fd, SOL_SOCKET, SO_SNDTIMEO, &tv, sizeof tv);
    struct req r;
    if (read_request(fd, &r) != 0) {
        http_reply(fd, 400, "Bad Request", "text/plain", NULL, "bad request\n", 12);
        return;
    }
    logmsg("%s %s%s%s (body %zu)", r.method, is_dd ? "dd" : "apps", r.path,
           "", r.body_len);
    if (is_dd) {
        if (strcmp(r.method, "GET") != 0) {
            http_reply(fd, 405, "Method Not Allowed", "text/plain", NULL,
                       "method not allowed\n", 19);
            return;
        }
        if (strcmp(r.path, "/dd.xml") != 0 &&
            strcmp(r.path, "/dd.xml?") != 0 &&
            strncmp(r.path, "/dd.xml?", 7) != 0) {
            http_reply(fd, 404, "Not Found", "text/plain", NULL, "not found\n", 10);
            return;
        }
        const char *ip = g_ip ? g_ip : g_ip_buf;
        char body[2048];
        int n = snprintf(body, sizeof body,
            "<?xml version=\"1.0\" encoding=\"utf-8\"?>\r\n"
            "<root xmlns=\"urn:schemas-upnp-org:device-1-0\" "
            "xmlns:dial=\"urn:dial-multiscreen-org:schemas:dial\">"
            "<specVersion><major>1</major><minor>0</minor></specVersion>"
            "<device><deviceType>urn:dial-multiscreen-org:device:dial:1</deviceType>"
            "<friendlyName>TELEFUNKEN D65U546A</friendlyName>"
            "<manufacturer>TELEFUNKEN</manufacturer>"
            "<modelName>D65U546A</modelName>"
            "<modelNumber>2199818</modelNumber>"
            "<UDN>uuid:6c6f6361-6c74-762d-d065-766963650001</UDN>"
            "<serviceList><service>"
            "<serviceType>urn:dial-multiscreen-org:service:dial:1</serviceType>"
            "<serviceId>urn:dial-multiscreen-org:serviceId:dial</serviceId>"
            "<controlURL>/apps</controlURL>"
            "<eventSubURL>/apps/event</eventSubURL>"
            "<SCPDURL>/dd.xml</SCPDURL>"
            "</service></serviceList></device></root>\r\n");
        if (n < 0 || (size_t)n >= sizeof body) {
            http_reply(fd, 500, "Internal Server Error", "text/plain", NULL,
                       "error\n", 6);
            return;
        }
        char extra[160];
        snprintf(extra, sizeof extra, "Application-URL: http://%s:%d/apps/",
                 ip, g_app_port);
        http_reply(fd, 200, "OK", "text/xml; charset=\"utf-8\"", extra,
                   body, (size_t)n);
        return;
    }
    char app[256];
    if (!is_app_path(r.path, app, sizeof app)) {
        http_reply(fd, 404, "Not Found", "text/plain", NULL, "not found\n", 10);
        return;
    }
    if (strcmp(r.method, "POST") != 0) {
        char body[512];
        int n = snprintf(body, sizeof body,
            "<?xml version=\"1.0\" encoding=\"utf-8\"?>\r\n"
            "<service xmlns=\"urn:dial-multiscreen-org:service:dial:1\">"
            "<name>%s</name><state>idle</state></service>\r\n", app);
        if (n < 0 || (size_t)n >= sizeof body) n = 0;
        http_reply(fd, 200, "OK", "text/xml; charset=\"utf-8\"", NULL, body,
                   (size_t)n);
        return;
    }
    if (r.body_len == 0) {
        http_reply(fd, 400, "Bad Request", "text/plain", NULL, "empty body\n", 11);
        return;
    }
    int handled = 0;
    if (ci_strstr(r.body, "<remote") || ci_strstr(r.body, "<key")) {
        int keys[KEY_MAX];
        int n = handle_remote(r.body, keys);
        if (n <= 0) {
            http_reply(fd, 400, "Bad Request", "text/plain", NULL,
                       "no key code\n", 12);
            return;
        }
        for (int i = 0; i < n; i++) {
            int rc = rc_for_vk(keys[i]);
            if (rc < 0) {
                logmsg("app=%s key=%d unsupported (ignored)", app, keys[i]);
                continue;
            }
            if (emit_rc_key(rc) != 0)
                logmsg("app=%s key=%d rc=%d control failed", app, keys[i], rc);
            else
                logmsg("app=%s key=%d -> rc=%d", app, keys[i], rc);
        }
        handled = 1;
    } else if (ci_strstr(r.body, "<command>")) {
        const char *c = ci_strstr(r.body, "<command>");
        logmsg("app=%s command%s", app, ci_strstr(c, "tvstate") ?
               " tvstate (accepted)" : " (accepted)");
        handled = 1;
    } else if (ci_strstr(r.body, "<browserseturl")) {
        logmsg("app=%s browserseturl accepted (native shell has no browser)",
               app);
        handled = 1;
    } else if (ci_strstr(r.body, "<launch")) {
        logmsg("app=%s launch accepted (no stock app manager)", app);
        handled = 1;
    }
    if (!handled) {
        http_reply(fd, 400, "Bad Request", "text/plain", NULL,
                   "unsupported DIAL payload\n", 24);
        return;
    }
    char loc[512];
    snprintf(loc, sizeof loc, "Location: http://%s:%d/apps/%s",
             g_ip ? g_ip : g_ip_buf, g_app_port, app);
    http_reply(fd, 201, "Created", "text/plain", loc, "ok\n", 3);
}

/* ---------- SSDP ---------- */

static void handle_ssdp(int fd)
{
    char buf[2048];
    struct sockaddr_in from;
    socklen_t flen = sizeof from;
    ssize_t n = recvfrom(fd, buf, sizeof buf - 1, 0,
                         (struct sockaddr *)&from, &flen);
    if (n <= 0)
        return;
    buf[n] = '\0';
    if (strncasecmp(buf, "M-SEARCH", 8) != 0)
        return;
    char st[256] = "";
    char man[128] = "";
    const char *p = buf;
    while (p < buf + n) {
        const char *eol = strstr(p, "\r\n");
        size_t len = eol ? (size_t)(eol - p) : strlen(p);
        if (len > 3 && !strncasecmp(p, "ST:", 3)) {
            const char *v = p + 3;
            while (*v == ' ' || *v == '\t')
                v++;
            size_t sl = len - (size_t)(v - p);
            if (sl >= sizeof st)
                sl = sizeof st - 1;
            memcpy(st, v, sl);
            st[sl] = '\0';
            while (sl > 0 && (st[sl - 1] == ' ' || st[sl - 1] == '\t'))
                st[--sl] = '\0';
        } else if (len > 4 && !strncasecmp(p, "MAN:", 4)) {
            const char *v = p + 4;
            while (*v == ' ' || *v == '\t')
                v++;
            size_t sl = len - (size_t)(v - p);
            if (sl >= sizeof man)
                sl = sizeof man - 1;
            memcpy(man, v, sl);
            man[sl] = '\0';
            while (sl > 0 && (man[sl - 1] == ' ' || man[sl - 1] == '\t'))
                man[--sl] = '\0';
        }
        if (!eol)
            break;
        p = eol + 2;
    }
    const char *stout = NULL;
    const char *usn = NULL;
    if (!strcmp(st, "urn:dial-multiscreen-org:service:dial:1") ||
        !strcmp(st, "urn:dial-multiscreen-org:device:dial:1")) {
        stout = st;
        usn = "uuid:6c6f6361-6c74-762d-d065-766963650001::urn:dial-multiscreen-org:service:dial:1";
    } else if (!strcmp(st, "ssdp:all") || !strcmp(st, "upnp:rootdevice")) {
        stout = st;
        usn = "uuid:6c6f6361-6c74-762d-d065-766963650001";
    } else {
        return;
    }
    char reply[768];
    int rn = snprintf(reply, sizeof reply,
        "HTTP/1.1 200 OK\r\n"
        "CACHE-CONTROL: max-age=1800\r\n"
        "EXT:\r\n"
        "LOCATION: http://%s:%d/dd.xml\r\n"
        "SERVER: Linux/4.9 UPnP/1.0 oa-dial/1\r\n"
        "ST: %s\r\n"
        "USN: %s\r\n\r\n",
        g_ip ? g_ip : g_ip_buf, g_dd_port, stout, usn);
    if (rn > 0 && (size_t)rn < sizeof reply)
        (void)sendto(fd, reply, (size_t)rn, 0,
                     (struct sockaddr *)&from, flen);
    logmsg("SSDP reply ST=%.64s", stout);
}

/* ---------- sockets ---------- */

static int bind_tcp(const char *addr, int port)
{
    int fd = socket(AF_INET, SOCK_STREAM, 0);
    if (fd < 0)
        return -1;
    int one = 1;
    setsockopt(fd, SOL_SOCKET, SO_REUSEADDR, &one, sizeof one);
    struct sockaddr_in sa;
    memset(&sa, 0, sizeof sa);
    sa.sin_family = AF_INET;
    sa.sin_port = htons((uint16_t)port);
    if (inet_pton(AF_INET, addr, &sa.sin_addr) != 1) {
        close(fd);
        return -1;
    }
    if (bind(fd, (struct sockaddr *)&sa, sizeof sa) != 0 ||
        listen(fd, 16) != 0) {
        logmsg("bind %s:%d: %s", addr, port, strerror(errno));
        close(fd);
        return -1;
    }
    return fd;
}

static int bind_ssdp(const char *addr, int port)
{
    int fd = socket(AF_INET, SOCK_DGRAM, 0);
    if (fd < 0)
        return -1;
    int one = 1;
    setsockopt(fd, SOL_SOCKET, SO_REUSEADDR, &one, sizeof one);
    struct sockaddr_in sa;
    memset(&sa, 0, sizeof sa);
    sa.sin_family = AF_INET;
    sa.sin_port = htons((uint16_t)port);
    if (inet_pton(AF_INET, addr, &sa.sin_addr) != 1) {
        close(fd);
        return -1;
    }
    if (bind(fd, (struct sockaddr *)&sa, sizeof sa) != 0) {
        logmsg("bind ssdp %s:%d: %s", addr, port, strerror(errno));
        close(fd);
        return -1;
    }
    /* Join the SSDP multicast group best effort (unicast tests still work). */
    struct ip_mreq mreq;
    memset(&mreq, 0, sizeof mreq);
    mreq.imr_multiaddr.s_addr = inet_addr("239.255.255.250");
    mreq.imr_interface.s_addr = htonl(INADDR_ANY);
    (void)setsockopt(fd, IPPROTO_IP, IP_ADD_MEMBERSHIP, &mreq, sizeof mreq);
    return fd;
}

static void usage(FILE *f)
{
    fprintf(f,
        "usage: oa-dial [--sock PATH] [--keymap PATH] [--ip ADDR]\n"
        "               [--bind ADDR] [--dd-port N] [--app-port N] [--ssdp-port N]\n"
        "defaults: sock %s, keymap %s, ports %d/%d/%d\n",
        DEFAULT_SOCK, DEFAULT_KEYMAP, DEFAULT_DD_PORT, DEFAULT_APP_PORT,
        DEFAULT_SSDP_PORT);
}

int main(int argc, char **argv)
{
    for (int i = 1; i < argc; i++) {
        const char *a = argv[i];
        if (!strcmp(a, "--help")) {
            usage(stdout);
            return 0;
        }
        if (i + 1 >= argc) {
            usage(stderr);
            return 2;
        }
        const char *v = argv[++i];
        if (!strcmp(a, "--sock")) g_sock = v;
        else if (!strcmp(a, "--keymap")) g_keymap_path = v;
        else if (!strcmp(a, "--ip")) g_ip = v;
        else if (!strcmp(a, "--bind")) g_bind = v;
        else if (!strcmp(a, "--dd-port")) {
            if (parse_int(v, &g_dd_port) < 0) return 2;
        } else if (!strcmp(a, "--app-port")) {
            if (parse_int(v, &g_app_port) < 0) return 2;
        } else if (!strcmp(a, "--ssdp-port")) {
            if (parse_int(v, &g_ssdp_port) < 0) return 2;
        } else {
            usage(stderr);
            return 2;
        }
    }
    if (!g_ip) {
        (void)detect_ip(g_ip_buf, sizeof g_ip_buf);
    } else {
        snprintf(g_ip_buf, sizeof g_ip_buf, "%s", g_ip);
    }
    load_default_keys();
    if (load_keymap(g_keymap_path) != 0) {
        logmsg("using %d built-in virtual key mappings", g_nkeys);
    }
    signal(SIGPIPE, SIG_IGN);
    struct sigaction sa;
    memset(&sa, 0, sizeof sa);
    sa.sa_handler = on_signal;
    sigaction(SIGINT, &sa, NULL);
    sigaction(SIGTERM, &sa, NULL);
    int dd = bind_tcp(g_bind, g_dd_port);
    int app = bind_tcp(g_bind, g_app_port);
    int ssdp = bind_ssdp(g_bind, g_ssdp_port);
    if (dd < 0 || app < 0 || ssdp < 0) {
        if (dd >= 0) close(dd);
        if (app >= 0) close(app);
        if (ssdp >= 0) close(ssdp);
        return 1;
    }
    logmsg("listening ip=%s dd=:%d apps=:%d ssdp=:%d control=%s keys=%d",
           g_ip ? g_ip : g_ip_buf, g_dd_port, g_app_port, g_ssdp_port,
           g_sock, g_nkeys);
    while (!g_stop) {
        struct pollfd pfd[3];
        pfd[0].fd = dd;
        pfd[1].fd = app;
        pfd[2].fd = ssdp;
        for (int i = 0; i < 3; i++) {
            pfd[i].events = POLLIN;
            pfd[i].revents = 0;
        }
        int pr = poll(pfd, 3, 1000);
        if (pr < 0) {
            if (errno == EINTR)
                continue;
            logmsg("poll: %s", strerror(errno));
            break;
        }
        if (pr == 0)
            continue;
        if (pfd[2].revents & POLLIN)
            handle_ssdp(ssdp);
        for (int i = 0; i < 2; i++) {
            if (!(pfd[i].revents & POLLIN))
                continue;
            int cfd = accept(pfd[i].fd, NULL, NULL);
            if (cfd < 0) {
                if (errno != EINTR)
                    logmsg("accept: %s", strerror(errno));
                continue;
            }
            handle_http(cfd, i == 0);
            close(cfd);
            if (g_stop)
                break;
        }
    }
    logmsg("stopping");
    close(dd);
    close(app);
    close(ssdp);
    return 0;
}

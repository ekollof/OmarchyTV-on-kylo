/* Vendor-format paired-device XML persistence; see bluetooth_db.h. */
#include "openaurora/bluetooth_db.h"

#include <ctype.h>
#include <errno.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

int oa_bt_db_matches_mode(const uint8_t cod[3], int param)
{
    if (param == 0xfc)
        return 1;
    if ((cod[2] & 0xfc) == param)
        return 1;
    if ((cod[1] & 0x1f) == param)
        return 1;
    return 0;
}

static void xml_escape(FILE *f, const char *s)
{
    for (; *s; s++) {
        switch (*s) {
        case '&': fputs("&amp;", f); break;
        case '<': fputs("&lt;", f); break;
        case '>': fputs("&gt;", f); break;
        case '"': fputs("&quot;", f); break;
        default: fputc(*s, f); break;
        }
    }
}

int oa_bt_db_save(const char *path, const oa_bt_db_entry *entries,
                  unsigned count)
{
    char tmp[512];
    FILE *f;
    unsigned i;
    int n = snprintf(tmp, sizeof tmp, "%s.tmp", path);
    if (!path || (!entries && count > 0) || n < 0 ||
        (size_t)n >= sizeof tmp)
        return -EINVAL;
    f = fopen(tmp, "w");
    if (!f)
        return -EIO;
    fputs("<?xml version=\"1.0\" encoding=\"UTF-8\" standalone=\"yes\"?>\n"
          "<bt_devices>\n", f);
    for (i = 0; i < count; i++) {
        const oa_bt_db_entry *e = &entries[i];
        fprintf(f, "  <device value=\"%u\">\n", i);
        fprintf(f, "    <bd_addr>%02X:%02X:%02X:%02X:%02X:%02X</bd_addr>\n",
                e->addr[0], e->addr[1], e->addr[2], e->addr[3], e->addr[4],
                e->addr[5]);
        fputs("    <device_name>", f);
        xml_escape(f, e->name);
        fputs("</device_name>\n", f);
        fprintf(f, "    <class_of_device>%02X:%02X:%02X</class_of_device>\n",
                e->cod[0], e->cod[1], e->cod[2]);
        fputs("    <available_services>0x00000000</available_services>\n"
              "    <trusted_services>0x00000000</trusted_services>\n"
              "    <is_default_hs>0</is_default_hs>\n"
              "    <stored>0</stored>\n"
              "    <link_key_present>0</link_key_present>\n"
              "    <link_key>00:00:00:00:00:00:00:00:00:00:00:00:00</link_key>\n"
              "    <key_type>0</key_type>\n"
              "    <io_cap>0</io_cap>\n"
              "    <pid>0x0000</pid>\n"
              "    <vid>0x0000</vid>\n"
              "    <version>0x0000</version>\n"
              "    <features>00:00:00:00:00:00:00:00</features>\n"
              "    <lmp_version>0</lmp_version>\n"
              "  </device>\n", f);
    }
    fputs("</bt_devices>\n", f);
    if (fclose(f) != 0) {
        remove(tmp);
        return -EIO;
    }
    if (rename(tmp, path) != 0) {
        remove(tmp);
        return -EIO;
    }
    return 0;
}

/* Extract text of <tag>...</tag> within [begin,end); 1 when found. */
static int tag_text(const char *begin, const char *end, const char *tag,
                    char *out, size_t len)
{
    char open[48], close[48];
    const char *s, *e;
    size_t n;
    snprintf(open, sizeof open, "<%s>", tag);
    snprintf(close, sizeof close, "</%s>", tag);
    s = strstr(begin, open);
    if (!s || s >= end)
        return 0;
    s += strlen(open);
    e = strstr(s, close);
    if (!e || e > end)
        return 0;
    n = (size_t)(e - s);
    if (n >= len)
        n = len - 1;
    memcpy(out, s, n);
    out[n] = '\0';
    return 1;
}

static void xml_unescape(char *s)
{
    char *r = s, *w = s;
    while (*r) {
        if (!strncmp(r, "&amp;", 5)) { *w++ = '&'; r += 5; }
        else if (!strncmp(r, "&lt;", 4)) { *w++ = '<'; r += 4; }
        else if (!strncmp(r, "&gt;", 4)) { *w++ = '>'; r += 4; }
        else if (!strncmp(r, "&quot;", 6)) { *w++ = '"'; r += 6; }
        else if (!strncmp(r, "&apos;", 6)) { *w++ = '\''; r += 6; }
        else *w++ = *r++;
    }
    *w = '\0';
}

static int parse_hex_bytes(char *s, uint8_t *out, unsigned want)
{
    unsigned i;
    for (i = 0; i < want; i++) {
        char *end = NULL;
        long v = strtol(s, &end, 16);
        if (end == s || v < 0 || v > 255)
            return 0;
        out[i] = (uint8_t)v;
        s = end;
        if (i + 1 < want) {
            if (*s != ':')
                return 0;
            s++;
        }
    }
    return 1;
}

int oa_bt_db_load(const char *path, oa_bt_db_entry *out, unsigned max)
{
    FILE *f;
    char *buf;
    long size;
    unsigned count = 0;
    const char *p;
    if (!path || !out)
        return -EINVAL;
    f = fopen(path, "r");
    if (!f)
        return 0; /* missing DB: no paired devices yet */
    if (fseek(f, 0, SEEK_END) != 0 || (size = ftell(f)) < 0 ||
        fseek(f, 0, SEEK_SET) != 0) {
        fclose(f);
        return -EIO;
    }
    buf = malloc((size_t)size + 1);
    if (!buf) {
        fclose(f);
        return -ENOMEM;
    }
    if (size > 0 && fread(buf, 1, (size_t)size, f) != (size_t)size) {
        free(buf);
        fclose(f);
        return -EIO;
    }
    fclose(f);
    buf[size] = '\0';

    p = buf;
    while (count < max) {
        const char *dev = strstr(p, "<device");
        const char *end;
        oa_bt_db_entry *e;
        char text[288];
        if (!dev)
            break;
        end = strstr(dev, "</device>");
        if (!end)
            break;
        end += 9;
        e = &out[count];
        memset(e, 0, sizeof *e);
        if (tag_text(dev, end, "bd_addr", text, sizeof text) &&
            parse_hex_bytes(text, e->addr, 6) &&
            tag_text(dev, end, "device_name", e->name, sizeof e->name)) {
            xml_unescape(e->name);
            if (tag_text(dev, end, "class_of_device", text, sizeof text))
                (void)parse_hex_bytes(text, e->cod, 3);
            count++;
        }
        p = end;
    }
    free(buf);
    return (int)count;
}

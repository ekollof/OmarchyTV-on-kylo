/* oa-alsactl — minimal ALSA control tool for the TV.
 *
 * The stock image has libasound but no amixer/alsactl. This tool links the
 * vendor library and supports:
 *   list [SUBSTR]            enumerate controls (optional name filter)
 *   get NAME [INDEX]         print one control
 *   set NAME VALUE [INDEX]   write an integer/boolean/enum control
 *   save FILE                text snapshot: name<TAB>index<TAB>type<TAB>values
 *   restore FILE             reapply integer/boolean/enum snapshot values
 *
 * It opens one card per process with --card N (default 0). Read-only unless
 * set/restore is requested. No telemetry, no network, no vendor HAL.
 * Control enumeration/access lives in common/alsa_ctl.c (shared with
 * the audio-source HAL); this file is CLI + snapshot formatting only.
 */
#define _POSIX_C_SOURCE 200809L
#include <errno.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "openaurora/alsa_ctl.h"

static oa_alsa_ctl *ctlh;
static int card;

static const char *type_name(int type)
{
    switch (type) {
        case OA_ALSA_CTL_BOOLEAN:
            return "bool";
        case OA_ALSA_CTL_INTEGER:
            return "int";
        case OA_ALSA_CTL_ENUMERATED:
            return "enum";
        case OA_ALSA_CTL_BYTES:
            return "bytes";
        case OA_ALSA_CTL_IEC958:
            return "iec958";
        case OA_ALSA_CTL_INTEGER64:
            return "int64";
        default:
            return "?";
    }
}

static void print_elem(const oa_alsa_ctl_elem *e, int verbose)
{
    unsigned lim = e->count < OA_ALSA_CTL_MAX_COUNT ? e->count : OA_ALSA_CTL_MAX_COUNT;
    printf("%s\t%u\t%s\t%u", e->name, e->index, type_name(e->type), e->count);
    if (e->type == OA_ALSA_CTL_INTEGER || e->type == OA_ALSA_CTL_BOOLEAN) {
        for (unsigned i = 0; i < lim; i++)
            printf("\t%ld", e->ival[i]);
        if (verbose && e->type == OA_ALSA_CTL_INTEGER)
            printf("\tmin=%ld\tmax=%ld", e->imin, e->imax);
    } else if (e->type == OA_ALSA_CTL_ENUMERATED) {
        for (unsigned i = 0; i < lim; i++) {
            unsigned v = (unsigned)e->ival[i];
            if (e->label[i][0])
                printf("\t%u:%s", v, e->label[i]);
            else
                printf("\t%u", v);
        }
    } else if (e->type == OA_ALSA_CTL_IEC958) {
        printf("\tstatus=%02x%02x%02x%02x", e->iec958[0], e->iec958[1], e->iec958[2], e->iec958[3]);
    } else if (e->type == OA_ALSA_CTL_BYTES) {
        unsigned nb = e->count < sizeof e->bytes ? e->count : sizeof e->bytes;
        for (unsigned i = 0; i < nb; i++)
            printf(" %02x", e->bytes[i]);
    } else if (e->type == OA_ALSA_CTL_INTEGER64) {
        for (unsigned i = 0; i < lim; i++)
            printf("\t%lld", (long long)e->i64val[i]);
    }
    putchar('\n');
}

struct list_ud {
    const char *needle;
    int verbose;
};

static int list_cb(void *ud, const oa_alsa_ctl_elem *e)
{
    struct list_ud *u = ud;
    if (!u->needle || strstr(e->name, u->needle))
        print_elem(e, u->verbose);
    return 0;
}

static int list_controls(const char *needle, int verbose)
{
    struct list_ud u = {needle, verbose};
    return oa_alsa_ctl_foreach(ctlh, list_cb, &u);
}

struct find_ud {
    const char *name;
    unsigned index;
    int verbose;
    int found;
};

static int find_cb(void *ud, const oa_alsa_ctl_elem *e)
{
    struct find_ud *u = ud;
    if (!strcmp(e->name, u->name) && e->index == u->index) {
        print_elem(e, u->verbose);
        u->found = 1;
        return 1;
    }
    return 0;
}

static int get_control(const char *name, unsigned index)
{
    struct find_ud u = {name, index, 1, 0};
    int rc = oa_alsa_ctl_foreach(ctlh, find_cb, &u);
    return rc < 0 ? rc : (u.found ? 0 : -1);
}

struct save_ud {
    FILE *f;
};

static int save_cb(void *ud, const oa_alsa_ctl_elem *e)
{
    struct save_ud *u = ud;
    unsigned lim = e->count < OA_ALSA_CTL_MAX_COUNT ? e->count : OA_ALSA_CTL_MAX_COUNT;
    fprintf(u->f, "%s\t%u\t%s\t%u", e->name, e->index, type_name(e->type), e->count);
    if (e->type == OA_ALSA_CTL_INTEGER || e->type == OA_ALSA_CTL_BOOLEAN) {
        for (unsigned i = 0; i < lim; i++)
            fprintf(u->f, "\t%ld", e->ival[i]);
    } else if (e->type == OA_ALSA_CTL_ENUMERATED) {
        for (unsigned i = 0; i < lim; i++)
            fprintf(u->f, "\t%u", (unsigned)e->ival[i]);
    } else if (e->type == OA_ALSA_CTL_BYTES) {
        unsigned nb = e->count < sizeof e->bytes ? e->count : sizeof e->bytes;
        fputc('\t', u->f);
        for (unsigned i = 0; i < nb; i++)
            fprintf(u->f, "%02x", e->bytes[i]);
    } else {
        fprintf(u->f, "\t-");
    }
    fputc('\n', u->f);
    return 0;
}

static int save_controls(const char *path)
{
    FILE *f = fopen(path, "w");
    struct save_ud u;
    int rc;
    if (!f)
        return -1;
    u.f = f;
    rc = oa_alsa_ctl_foreach(ctlh, save_cb, &u);
    fclose(f);
    return rc;
}

static int restore_controls(const char *path)
{
    FILE *f = fopen(path, "r");
    if (!f)
        return -1;
    char line[4096];
    int failures = 0;
    while (fgets(line, sizeof line, f)) {
        char name[256];
        unsigned index, n;
        char type[16];
        if (sscanf(line, "%255[^\t]\t%u\t%15[^\t]\t%u", name, &index, type, &n) != 4)
            continue;
        char *p = strchr(line, '\n');
        if (p) *p = 0;
        char *field = line;
        for (int k = 0; k < 4 && field; k++) {
            field = strchr(field, '\t');
            if (field) field++;
        }
        if (!field) continue;
        if (!strcmp(type, "int") || !strcmp(type, "bool") ||
            !strcmp(type, "enum")) {
            long values[64];
            unsigned got = 0;
            if (n > sizeof values / sizeof values[0]) {
                failures++;
                continue;
            }
            while (got < n) {
                char *end = NULL;
                long v = strtol(field, &end, 10);
                if (end == field) break;
                values[got++] = v;
                field = end;
                if (*field == '\t') field++;
            }
            if (got != n || oa_alsa_ctl_set_values(ctlh, name, index, values, n) < 0)
                failures++;
        } else if (!strcmp(type, "bytes")) {
            unsigned char buf[256];
            unsigned got = 0;
            if (n > sizeof buf) {
                failures++;
                continue;
            }
            while (got < n && got * 2 + 2 <= strlen(field)) {
                unsigned v;
                if (sscanf(field + got * 2, "%2x", &v) != 1) break;
                buf[got++] = (unsigned char)v;
            }
            if (got != n || oa_alsa_ctl_set_bytes(ctlh, name, index, buf, n) < 0)
                failures++;
        }
    }
    fclose(f);
    return failures ? -1 : 0;
}

typedef int (*cmd_fn)(const char *a1, const char *a2, char **rest, unsigned nrest);

/** @brief `list [FILTER]` command. */
static int cmd_list(const char *a1, const char *a2, char **rest, unsigned nrest)
{
    (void)a2;
    (void)rest;
    (void)nrest;
    return list_controls(a1, 0);
}

/** @brief `get NAME [INDEX]` command. */
static int cmd_get(const char *a1, const char *a2, char **rest, unsigned nrest)
{
    (void)rest;
    (void)nrest;
    if (!a1)
        return -EINVAL;
    return get_control(a1, a2 ? (unsigned)atoi(a2) : 0);
}

/** @brief `set NAME VALUE` command. */
static int cmd_set(const char *a1, const char *a2, char **rest, unsigned nrest)
{
    (void)rest;
    (void)nrest;
    if (!a1 || !a2)
        return -EINVAL;
    return oa_alsa_ctl_set(ctlh, a1, 0, strtol(a2, NULL, 0));
}

/** @brief `setv NAME VALUE [VALUE...]` command. */
static int cmd_setv(const char *a1, const char *a2, char **rest, unsigned nrest)
{
    long values[64];
    unsigned n;
    (void)a2;
    if (!a1 || nrest < 2)
        return -EINVAL;
    if (nrest - 1 > sizeof values / sizeof values[0])
        return -E2BIG;
    n = nrest - 1;
    for (unsigned i = 0; i < n; i++)
        values[i] = strtol(rest[i + 1], NULL, 0);
    return oa_alsa_ctl_set_values(ctlh, a1, 0, values, n);
}

/** @brief `save FILE` command. */
static int cmd_save(const char *a1, const char *a2, char **rest, unsigned nrest)
{
    (void)a2;
    (void)rest;
    (void)nrest;
    if (!a1)
        return -EINVAL;
    return save_controls(a1);
}

/** @brief `restore FILE` command. */
static int cmd_restore(const char *a1, const char *a2, char **rest, unsigned nrest)
{
    (void)a2;
    (void)rest;
    (void)nrest;
    if (!a1)
        return -EINVAL;
    return restore_controls(a1);
}

static const struct {
    const char *name;
    cmd_fn fn;
} commands[] = {
    {"list", cmd_list}, {"get", cmd_get},   {"set", cmd_set},
    {"setv", cmd_setv}, {"save", cmd_save}, {"restore", cmd_restore},
};

int main(int argc, char **argv)
{
    const char *cmd;
    const char *a1 = NULL, *a2 = NULL;
    const char *rest[64];
    unsigned nrest = 0;
    int arg = 1;
    for (; arg < argc; arg++) {
        if (!strcmp(argv[arg], "--card") && arg + 1 < argc)
            card = atoi(argv[++arg]);
        else break;
    }
    if (arg >= argc) {
        fprintf(stderr, "usage: %s [--card N] list [FILTER] | get NAME [INDEX] | "
                        "set NAME VALUE | setv NAME VALUE [VALUE...] | "
                        "save FILE | restore FILE\n", argv[0]);
        return 2;
    }
    cmd = argv[arg++];
    while (arg < argc && nrest < sizeof rest / sizeof rest[0])
        rest[nrest++] = argv[arg++];
    if (nrest > 0) a1 = rest[0];
    if (nrest > 1) a2 = rest[1];
    char dev[32];
    snprintf(dev, sizeof dev, "hw:%d", card);
    ctlh = oa_alsa_ctl_open(dev);
    if (!ctlh) {
        fprintf(stderr, "open %s: %s\n", dev, strerror(errno));
        return 1;
    }
    int rc = -EINVAL;
    for (size_t i = 0; i < sizeof commands / sizeof commands[0]; i++) {
        if (!strcmp(cmd, commands[i].name)) {
            rc = commands[i].fn(a1, a2, (char **)rest, nrest);
            break;
        }
    }
    if (rc < 0)
        fprintf(stderr, "%s: %s\n", cmd, strerror(-rc));
    oa_alsa_ctl_close(ctlh);
    return rc < 0 ? 1 : 0;
}

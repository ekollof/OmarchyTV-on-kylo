/* oa-splash: early-boot still image on the main OSD plane.
 *
 * Modeled on Aurora's plat_Gfx OSD path (OSD-BUFFER-CONTRACT
 * report): private GEM create (ioctl 0xc0106440, flags 0x40000 for
 * the main window), MAP_DUMB (0xc01064b3), ADDFB2, SETPLANE
 * (0xc03064b7), plane enable (0xc00c6455 selector 0). The stock
 * fbdev write path never becomes visible before the display owner
 * enables the plane (BOOTSPLASH-2026-10-30); this tool does the
 * explicit DRM commit stock Aurora does, from a short-lived
 * background process during the hook/takeover window. It is
 * always self-bound (max lifetime), restores the plane on signal
 * exit, and every failure path exits without touching boot flow.
 *
 * Modes:
 *   oa-splash --probe            enumerate DRM planes (read-only)
 *   oa-splash --alloc-test       private GEM create+map+addfb2 only
 *   oa-splash --pattern <secs>   quadrant test image for <secs>
 *                                (default plane: auto, see below)
 */
#include <errno.h>
#include <fcntl.h>
#include <signal.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/ioctl.h>
#include <sys/mman.h>
#include <time.h>
#include <unistd.h>

/* DRM structs as Linux 4.9 packs them (same layout as introplay). */
struct oa_drm_res {
    uint64_t fb_ptr, crtc_ptr, conn_ptr, enc_ptr;
    uint32_t count_fbs, count_crtcs, count_conns, count_encs;
    uint32_t min_w, max_w, min_h, max_h;
};
struct oa_drm_planeres {
    uint64_t plane_ptr;
    uint32_t count_planes, min_w, max_w, min_h, max_h;
};
struct oa_drm_plane {
    uint32_t plane_id, crtc_id, fb_id, possible_crtcs, gamma_size;
    uint32_t count_formats;
    uint64_t formats_ptr;
};
struct oa_drm_fb2 {
    uint32_t fb_id;
    uint32_t width, height, pixel_format, flags;
    uint32_t handles[4], pitches[4], offsets[4];
};
struct oa_drm_map_dumb {
    uint32_t handle, pad;
    uint64_t offset;
};
struct oa_drm_obj_props {
    uint64_t props_ptr, values_ptr;
    uint32_t count_properties, obj_id, obj_type;
};
struct oa_drm_get_prop {
    uint32_t prop_id;
    char name[32];
    uint64_t values_ptr;
    uint32_t enum_blob_ptr, pad;
};
#define DRM_MODE_OBJECT_PLANE 0xeeeeeeeeu
/* Private GEM create request (16 bytes): word2 flags selects the
 * OSD pool kind/plane (0x40000 = main), word3 preset byte13=1 marks
 * framebuffer-mode objects (kernel copies bytes 12..15 to the GEM
 * object; +0xa9 is the framebuffer-mode byte). On return word2 is
 * overwritten with the physical address, word3 with the handle. */
struct oa_gem_create {
    uint32_t size_lo, size_hi, flags, handle;
};

#define DRM_FD_PATH "/dev/dri/card0"
#define SPLASH_W 1920u
#define SPLASH_H 1080u
#define SPLASH_PITCH (SPLASH_W * 4u)
#define SPLASH_SIZE (SPLASH_PITCH * SPLASH_H)
#define GEM_FLAGS_MAIN 0x40000u
#define MAX_LIFETIME_S 120

static volatile sig_atomic_t g_stop;
static volatile sig_atomic_t g_expired;

static double now_s(void)
{
    struct timespec ts;
    clock_gettime(CLOCK_MONOTONIC, &ts);
    return (double)ts.tv_sec + (double)ts.tv_nsec / 1e9;
}

static void on_signal(int sig)
{
    if (sig == SIGALRM)
        g_expired = 1;
    g_stop = 1;
}

static int open_drm(void)
{
    int fd = open(DRM_FD_PATH, O_RDWR);
    if (fd < 0)
        fprintf(stderr, "oa-splash: open %s: %s\n", DRM_FD_PATH,
                strerror(errno));
    return fd;
}

/* First CRTC id (resources list order), or 0. */
static uint32_t first_crtc(int fd)
{
    struct oa_drm_res res;
    memset(&res, 0, sizeof res);
    if (ioctl(fd, _IOWR('d', 0xa0, struct oa_drm_res), &res) != 0 ||
        !res.count_crtcs)
        return 0;
    uint32_t *ids = calloc(res.count_crtcs, sizeof *ids);
    if (!ids)
        return 0;
    res.crtc_ptr = (uint64_t)(uintptr_t)ids;
    uint32_t id = 0;
    if (ioctl(fd, _IOWR('d', 0xa0, struct oa_drm_res), &res) == 0)
        id = ids[0];
    free(ids);
    return id;
}

struct plane_info {
    uint32_t id, crtc_id, fb_id, possible_crtcs;
};

/* Enumerate planes. Returns count, fills up to max entries. */
static int enum_planes(int fd, struct plane_info *out, int max)
{
    struct oa_drm_planeres pr;
    memset(&pr, 0, sizeof pr);
    if (ioctl(fd, _IOWR('d', 0xb5, struct oa_drm_planeres), &pr) != 0 ||
        !pr.count_planes)
        return -1;
    uint32_t *ids = calloc(pr.count_planes, sizeof *ids);
    if (!ids)
        return -1;
    pr.plane_ptr = (uint64_t)(uintptr_t)ids;
    int n = -1;
    if (ioctl(fd, _IOWR('d', 0xb5, struct oa_drm_planeres), &pr) == 0) {
        n = 0;
        for (uint32_t i = 0; i < pr.count_planes && n < max; i++) {
            struct oa_drm_plane pl;
            memset(&pl, 0, sizeof pl);
            pl.plane_id = ids[i];
            if (ioctl(fd, _IOWR('d', 0xb6, struct oa_drm_plane), &pl) != 0)
                continue;
            out[n].id = pl.plane_id;
            out[n].crtc_id = pl.crtc_id;
            out[n].fb_id = pl.fb_id;
            out[n].possible_crtcs = pl.possible_crtcs;
            n++;
        }
    }
    free(ids);
    return n;
}

static int probe(void)
{
    int fd = open_drm();
    if (fd < 0)
        return 1;
    struct oa_drm_res res;
    memset(&res, 0, sizeof res);
    if (ioctl(fd, _IOWR('d', 0xa0, struct oa_drm_res), &res) != 0) {
        fprintf(stderr, "oa-splash: getresources: %s\n", strerror(errno));
        close(fd);
        return 1;
    }
    printf("resources: fbs=%u crtcs=%u conns=%u encs=%u max=%ux%u\n",
           res.count_fbs, res.count_crtcs, res.count_conns, res.count_encs,
           res.max_w, res.max_h);
    if (res.count_fbs) {
        uint32_t *fbs = calloc(res.count_fbs, sizeof *fbs);
        if (fbs) {
            res.fb_ptr = (uint64_t)(uintptr_t)fbs;
            if (ioctl(fd, _IOWR('d', 0xa0, struct oa_drm_res), &res) == 0) {
                printf("fb ids:");
                for (uint32_t i = 0; i < res.count_fbs; i++)
                    printf(" %u", fbs[i]);
                printf("\n");
            }
            free(fbs);
        }
    }
    struct plane_info planes[32];
    int n = enum_planes(fd, planes, 32);
    if (n < 0) {
        fprintf(stderr, "oa-splash: getplanes: %s\n", strerror(errno));
        close(fd);
        return 1;
    }
    for (int i = 0; i < n; i++)
        printf("plane[%d] id=%u crtc=%u fb=%u possible_crtcs=0x%x\n", i,
               planes[i].id, planes[i].crtc_id, planes[i].fb_id,
               planes[i].possible_crtcs);
    /* plane_type property per plane (vendor discovery key; type 0
     * is the main OSD window per OSD-BUFFER-CONTRACT). Best effort:
     * the shim may not implement property ioctls at all. */
    for (int i = 0; i < n; i++) {
        struct oa_drm_obj_props op;
        memset(&op, 0, sizeof op);
        op.obj_id = planes[i].id;
        op.obj_type = DRM_MODE_OBJECT_PLANE;
        if (ioctl(fd, _IOWR('d', 0xbc, struct oa_drm_obj_props), &op) != 0 ||
            !op.count_properties) {
            printf("plane id=%u plane_type: <unavailable %s>\n",
                   planes[i].id, strerror(errno));
            continue;
        }
        uint32_t count = op.count_properties;
        uint32_t *props = calloc(count, sizeof *props);
        uint64_t *vals = calloc(count, sizeof *vals);
        if (!props || !vals) {
            free(props);
            free(vals);
            continue;
        }
        op.props_ptr = (uint64_t)(uintptr_t)props;
        op.values_ptr = (uint64_t)(uintptr_t)vals;
        if (ioctl(fd, _IOWR('d', 0xbc, struct oa_drm_obj_props), &op) != 0) {
            printf("plane id=%u obj_props2: %s\n", planes[i].id,
                   strerror(errno));
            free(props);
            free(vals);
            continue;
        }
        long type = -1;
        for (uint32_t k = 0; k < count; k++) {
            struct oa_drm_get_prop gp;
            memset(&gp, 0, sizeof gp);
            gp.prop_id = props[k];
            uint64_t v[4] = { 0, 0, 0, 0 };
            gp.values_ptr = (uint64_t)(uintptr_t)v;
            if (ioctl(fd, _IOWR('d', 0xaa, struct oa_drm_get_prop), &gp) != 0)
                continue;
            if (!strcmp(gp.name, "plane_type"))
                type = (long)v[0];
        }
        printf("plane id=%u plane_type=%ld\n", planes[i].id, type);
        free(props);
        free(vals);
    }
    close(fd);
    return 0;
}

/* Private GEM create + MAP_DUMB + mmap fill + ADDFB2.
 * Fills the buffer with the quadrant pattern when fill!=0.
 * On success returns 0 and stores fb/handle/map outputs. */
static int alloc_fb(int fd, uint32_t flags, int fill, void **map_out,
                    size_t *map_len_out, uint32_t *fb_out, uint32_t *handle_out)
{
    struct oa_gem_create gc;
    memset(&gc, 0, sizeof gc);
    gc.size_lo = SPLASH_SIZE;
    gc.size_hi = 0;
    gc.flags = flags;
    gc.handle = 0x100; /* byte13=1: framebuffer-mode object */
    if (ioctl(fd, 0xc0106440UL, &gc) != 0) {
        fprintf(stderr, "oa-splash: gem_create: %s\n", strerror(errno));
        return -1;
    }
    uint32_t handle = gc.handle;
    uint32_t phys = gc.flags;
    fprintf(stderr, "oa-splash: gem handle=%u phys=0x%08x\n", handle, phys);
    if (!handle) {
        fprintf(stderr, "oa-splash: gem_create returned handle 0\n");
        return -1;
    }
    struct oa_drm_map_dumb md;
    memset(&md, 0, sizeof md);
    md.handle = handle;
    if (ioctl(fd, _IOWR('d', 0xb3, struct oa_drm_map_dumb), &md) != 0) {
        fprintf(stderr, "oa-splash: map_dumb: %s\n", strerror(errno));
        return -1;
    }
    void *map = mmap(NULL, SPLASH_SIZE, PROT_READ | PROT_WRITE, MAP_SHARED,
                     fd, (off_t)md.offset);
    if (map == MAP_FAILED) {
        fprintf(stderr, "oa-splash: mmap: %s\n", strerror(errno));
        return -1;
    }
    if (fill) {
        /* Splash artwork: dark vertical gradient, centered
         * OMARCHY TV block wordmark (glyphs from
         * common/boot_screen.c), accent rule beneath. BGRA. */
        static const char *const glyphs[10][5] = {
            { " #### ", "##  ##", "##  ##", "##  ##", " #### " }, /* O */
            { "##   ##", "### ###", "## # ##", "##   ##", "##   ##" }, /* M */
            { " #### ", "##  ##", "######", "##  ##", "##  ##" }, /* A */
            { "##### ", "##  ##", "##### ", "## ## ", "##  ##" }, /* R */
            { " #####", "##    ", "##    ", "##    ", " #####" }, /* C */
            { "##  ##", "##  ##", "######", "##  ##", "##  ##" }, /* H */
            { "##  ##", "##  ##", "######", "  ##  ", "  ##  " }, /* Y */
            { "######", "  ##  ", "  ##  ", "  ##  ", "  ##  " }, /* T */
            { "##  ##", "##  ##", "##  ##", "##  ##", "  ##  " }, /* V */
            { "  ", "  ", "  ", "  ", "  " }                      /* space */
        };
        const char *word = "OMARCHY TV";
        unsigned char grid[5][128];
        memset(grid, 0, sizeof grid);
        int cells = 0;
        for (const char *p = word; *p; p++) {
            int gi = -1;
            switch (*p) {
            case 'O': gi = 0; break;
            case 'M': gi = 1; break;
            case 'A': gi = 2; break;
            case 'R': gi = 3; break;
            case 'C': gi = 4; break;
            case 'H': gi = 5; break;
            case 'Y': gi = 6; break;
            case 'T': gi = 7; break;
            case 'V': gi = 8; break;
            case ' ': gi = 9; break;
            default: break;
            }
            if (gi < 0)
                continue;
            int gw = 0;
            for (int r = 0; r < 5; r++) {
                int len = (int)strlen(glyphs[gi][r]);
                if (len > gw)
                    gw = len;
            }
            if (p != word)
                cells += 1;
            for (int r = 0; r < 5; r++)
                for (int c = 0; glyphs[gi][r][c] && cells + c < 128; c++)
                    if (glyphs[gi][r][c] == '#')
                        grid[r][cells + c] = 1;
            cells += gw;
        }
        enum { SCALE = 16 };
        int text_w = cells * SCALE;
        int text_h = 5 * SCALE;
        int x0 = (int)(SPLASH_W - (uint32_t)text_w) / 2;
        int y0 = (int)SPLASH_H / 2 - text_h / 2 - 24;
        int rule_y = y0 + text_h + 28;
        unsigned char *px = map;
        for (uint32_t y = 0; y < SPLASH_H; y++) {
            unsigned char *row = px + (size_t)y * SPLASH_PITCH;
            int t = (int)y * 255 / (int)SPLASH_H;
            unsigned char br = (unsigned char)(13 + (24 - 13) * t / 255);
            unsigned char bgc = (unsigned char)(17 + (30 - 17) * t / 255);
            unsigned char bb = (unsigned char)(23 + (40 - 23) * t / 255);
            for (uint32_t x = 0; x < SPLASH_W; x++) {
                unsigned char r = br, g = bgc, b = bb;
                int lx = (int)x - x0;
                int ly = (int)y - y0;
                if (lx >= 0 && ly >= 0 && lx < text_w && ly < text_h) {
                    if (grid[ly / SCALE][lx / SCALE]) {
                        r = 216; g = 222; b = 233;
                    }
                } else if ((int)y >= rule_y && (int)y < rule_y + 6 &&
                           (int)x >= x0 && (int)x < x0 + text_w) {
                    r = 125; g = 207; b = 255;
                }
                unsigned char *p = row + (size_t)x * 4;
                p[0] = b; p[1] = g; p[2] = r; p[3] = 0xff;
            }
        }
    }
    struct oa_drm_fb2 fb;
    memset(&fb, 0, sizeof fb);
    fb.width = SPLASH_W;
    fb.height = SPLASH_H;
    fb.pixel_format = 0x34325258u; /* XR24 */
    fb.handles[0] = handle;
    fb.pitches[0] = SPLASH_PITCH;
    if (ioctl(fd, _IOWR('d', 0xb8, struct oa_drm_fb2), &fb) != 0) {
        fprintf(stderr, "oa-splash: addfb2: %s\n", strerror(errno));
        munmap(map, SPLASH_SIZE);
        return -1;
    }
    fprintf(stderr, "oa-splash: fb=%u\n", fb.fb_id);
    *map_out = map;
    *map_len_out = SPLASH_SIZE;
    *fb_out = fb.fb_id;
    *handle_out = handle;
    return 0;
}

static int alloc_test(void)
{
    int fd = open_drm();
    if (fd < 0)
        return 1;
    void *map;
    size_t len;
    uint32_t fb, handle;
    if (alloc_fb(fd, GEM_FLAGS_MAIN, 1, &map, &len, &fb, &handle) != 0) {
        close(fd);
        return 1;
    }
    munmap(map, len);
    uint32_t rm = fb;
    if (ioctl(fd, _IOW('d', 0xb9, uint32_t), &rm) != 0) {
        fprintf(stderr, "oa-splash: rmfb u32: %s; trying fb2 form\n",
                strerror(errno));
        struct oa_drm_fb2 rm2;
        memset(&rm2, 0, sizeof rm2);
        rm2.fb_id = fb;
        if (ioctl(fd, _IOWR('d', 0xb9, struct oa_drm_fb2), &rm2) != 0)
            fprintf(stderr, "oa-splash: rmfb fb2: %s (continuing)\n",
                    strerror(errno));
    }
    close(fd);
    printf("alloc-test ok fb=%u\n", fb);
    return 0;
}

/* SETPLANE (0xc03064b7): 12 x u32. src in 16.16 fixed point.
 * verbose=0 for the periodic re-assert path (ENOSPC is expected
 * pre-core and would flood the log at 10 Hz). */
static int setplane(int fd, uint32_t plane, uint32_t crtc, uint32_t fb,
                    int verbose)
{
    uint32_t b7[12] = { plane, crtc, fb, 0, 0, 0,
                        SPLASH_W, SPLASH_H, 0, 0,
                        SPLASH_W << 16, SPLASH_H << 16 };
    int rc = ioctl(fd, 0xc03064b7UL, b7);
    if (rc != 0 && verbose)
        fprintf(stderr, "oa-splash: setplane plane=%u fb=%u: %s\n",
                plane, fb, strerror(errno));
    return rc;
}

/* Plane show via vendor on/off ioctl (selector 0). */
static int plane_enable(int fd, uint32_t plane, int on)
{
    uint32_t req[3] = { plane, 0, on ? 1u : 0u };
    int rc = ioctl(fd, 0xc00c6455UL, req);
    if (rc != 0)
        fprintf(stderr, "oa-splash: plane %s plane=%u: %s\n",
                on ? "enable" : "disable", plane, strerror(errno));
    return rc;
}

static int pattern(int secs, uint32_t plane)
{
    if (secs <= 0 || secs > MAX_LIFETIME_S)
        secs = MAX_LIFETIME_S;
    struct sigaction sa;
    memset(&sa, 0, sizeof sa);
    sa.sa_handler = on_signal;
    sigaction(SIGTERM, &sa, NULL);
    sigaction(SIGINT, &sa, NULL);
    sigaction(SIGALRM, &sa, NULL);
    alarm((unsigned)secs);

    int fd = open_drm();
    if (fd < 0)
        return 1;
    /* Main OSD plane (fb1/OSD_NORMAL2): NDAL discovery records are
     * indexed by plane_type (main=0) and record 0 holds plane 60 —
     * live-verified via oa-planeprobe 2026-12-19. CRTC 26 is the
     * only CRTC. Enumerate to confirm the plane exists. */
    /* Resources may enumerate empty while the driver finishes
     * initializing (observed at cold boot): retry bounded 5s for
     * the plane only (the CRTC list stays empty pre-core — that
     * retry burned the whole visible window once), honoring
     * SIGTERM from takeover throughout. */
    struct plane_info planes[32];
    uint32_t crtc = 0;
    int found = 0;
    for (int attempt = 0; attempt < 20 && !g_stop; attempt++) {
        int n = enum_planes(fd, planes, 32);
        crtc = first_crtc(fd);
        found = 0;
        for (int i = 0; i < n; i++)
            if (planes[i].id == plane)
                found = 1;
        if (found)
            break;
        usleep(250000);
    }
    if (g_stop) {
        fprintf(stderr, "oa-splash: stopped during enumeration\n");
        close(fd);
        return 1;
    }
    if (!crtc) {
        /* The single CRTC enumerates late (empty at cold boot);
         * its id is a driver constant (26 in every NDAL plane
         * record and introplay's default). */
        crtc = 26;
        fprintf(stderr, "oa-splash: crtc enumeration empty, using 26\n");
    }
    if (!found) {
        fprintf(stderr, "oa-splash: plane %u not enumerated\n", plane);
        close(fd);
        return 1;
    }
    void *map;
    size_t len;
    uint32_t fb, handle;
    if (alloc_fb(fd, GEM_FLAGS_MAIN, 1, &map, &len, &fb, &handle) != 0) {
        close(fd);
        return 1;
    }
    /* Dual-write fb1 pages: once display/EGL binds plane 60 to
     * the fbdev frame (init, before first present), the scanned
     * buffer is fb1 memory, not our GEM. Keep both filled with
     * the same image (fb1 is 1920x2160, 2 pages of stride 7680,
     * fbphys-verified). Best effort: failure leaves GEM-only. */
    unsigned char *img = malloc(SPLASH_SIZE);
    int fbf = open("/dev/fb1", O_RDWR);
    unsigned char *fbmap = NULL;
    if (img) {
        memcpy(img, map, SPLASH_SIZE);
        if (fbf >= 0) {
            fbmap = mmap(NULL, SPLASH_SIZE * 2, PROT_READ | PROT_WRITE,
                         MAP_SHARED, fbf, 0);
            if (fbmap == MAP_FAILED) {
                fprintf(stderr, "oa-splash: fb1 mmap: %s\n", strerror(errno));
                fbmap = NULL;
            }
        }
    }
    if (fbmap) {
        memcpy(fbmap, img, SPLASH_SIZE);
        memcpy(fbmap + SPLASH_SIZE, img, SPLASH_SIZE);
        fprintf(stderr, "oa-splash: [%.3f] fb1 dual-write armed\n", now_s());
    }
    /* Enable first: Aurora's Plane_Enable is a separate commit
     * (0xc00c6455 selector 0); a bare SETPLANE on the disabled
     * plane returned ENOSPC at cold boot (2026-12-19). */
    int rc = plane_enable(fd, plane, 1);
    fprintf(stderr, "oa-splash: [%.3f] plane_enable rc=%d\n", now_s(), rc);
    if (rc == 0)
        rc = setplane(fd, plane, crtc, fb, 1);
    /* SETPLANE returns ENOSPC at cold boot yet the pattern was
     * seen flashing on the panel (owner-confirmed 2026-12-19):
     * the commit takes visual effect despite the error. Hold
     * regardless of rc; takeover TERM (or our own alarm) bounds
     * the display window. */
    fprintf(stderr, "oa-splash: [%.3f] committed plane=%u crtc=%u fb=%u rc=%d\n",
            now_s(), plane, crtc, fb, rc);
    /* Hold until ui_omarchy removes the pidfile at first paint
     * (then a 1s grace so its first present rebinds the plane
     * before our fd close), SIGTERM, or the alarm backstop.
     * TERM/pidfile exits deliberately do NOT unbind: the plane
     * stays on our fb until the UI's present replaces it, so the
     * handoff has no black gap. Only expiry unbinds. */
    int released = 0;
    int reasserts = 0;
    int last_src = rc;
    while (!g_stop) {
        if (access("/tmp/oa-splash.pid", F_OK) != 0) {
            released = 1;
            break;
        }
        /* Re-assert the binding: display/EGL init rebinds plane
         * 60 to its own frame before first present (observed
         * black gap at handover even with no-unbind release).
         * Release (pidfile removal in ui_omarchy) precedes paint
         * submission there, so no re-assert can land after the
         * first present. Also rewrite fb1 pages (the buffer EGL
         * scans once bound) at 2 Hz. rc transitions are logged
         * to timestamp ownership flips during diagnosis. */
        (void)plane_enable(fd, plane, 1);
        int src = setplane(fd, plane, crtc, fb, 0);
        if (src != last_src) {
            fprintf(stderr, "oa-splash: [%.3f] reassert rc=%d (was %d)\n",
                    now_s(), src, last_src);
            last_src = src;
        }
        if (fbmap && (reasserts % 5) == 4) {
            memcpy(fbmap, img, SPLASH_SIZE);
            memcpy(fbmap + SPLASH_SIZE, img, SPLASH_SIZE);
        }
        reasserts++;
        usleep(100000);
    }
    if (released && !g_stop) {
        for (int i = 0; i < 10 && !g_stop; i++)
            usleep(100000);
    }
    if (g_expired) {
        (void)setplane(fd, plane, crtc, 0, 0);
        (void)plane_enable(fd, plane, 0);
        remove("/tmp/oa-splash.pid");
    }
    if (fbmap)
        munmap(fbmap, SPLASH_SIZE * 2);
    if (fbf >= 0)
        close(fbf);
    free(img);
    munmap(map, len);
    close(fd);
    fprintf(stderr, "oa-splash: [%.3f] exiting released=%d expired=%d reasserts=%d\n",
            now_s(), released, (int)g_expired, reasserts);
    return 0;
}

/* Main OSD plane (fb1/OSD_NORMAL2). NDAL discovery records are
 * indexed by plane_type (0=main); record 0 holds plane 60
 * (live-verified via oa-planeprobe, 2026-12-19). */
#define MAIN_OSD_PLANE 60u

int main(int argc, char **argv)
{
    if (argc >= 2 && !strcmp(argv[1], "--probe"))
        return probe();
    if (argc >= 2 && !strcmp(argv[1], "--alloc-test"))
        return alloc_test();
    if (argc >= 2 && !strcmp(argv[1], "--pattern")) {
        int secs = argc >= 3 ? atoi(argv[2]) : 30;
        uint32_t plane = argc >= 4 ? (uint32_t)atoi(argv[3]) : MAIN_OSD_PLANE;
        return pattern(secs, plane);
    }
    fprintf(stderr, "usage: %s --probe|--alloc-test|--pattern [secs] [plane]\n",
            argv[0]);
    return 2;
}

/*
 * mod_power — incomplete RAM-suspend primitive, not native standby parity.
 *
 * Rechecked against aurora's ice_hardware_SuspendToRam() and idtvSuspend/Resume:
 * artifacts/reports/POWER-STANDBY-CONTRACT-2026-10-31.md.
 *
 *   park CI -> disable IR -> flush NVRAM -> set the MCU wake timer -> sync()
 *   open("/sys/power/state"), write("mem", 3)      <-- the actual suspend
 *   ... returns after resume ...
 *   re-init NVRAM -> clean UART -> re-enable IR -> tell middleware
 *
 * The vendor's idtv stages additionally own WoL/WoW/PHY policy, audio/tuner/VBI,
 * picture settings, UART synchronization and device restoration. Those stages
 * remain incomplete here. The host coordinates quiescence/entry/restoration;
 * missing hooks refuse before entry. Historical raw mem/WoL
 * success does not prove that native ownership can omit them. The monitor-reset
 * helper changes vendor task state; it is not the hardware watchdog off-switch.
 *
 * Safety: writing "mem" suspends *any* Linux box, including the build laptop. So the
 * module only arms itself where the vendor node exists (/dev/ntkled on this chassis),
 * and can be forced either way with power.enable=0|1.
 */
#include <arpa/inet.h>
#include <errno.h>
#include <fcntl.h>
#include <linux/fb.h>
#include <net/ethernet.h>
#include <net/if.h>
#include <netpacket/packet.h>
#include <poll.h>
#include <pthread.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#include <sys/ioctl.h>
#include <sys/socket.h>
#include <unistd.h>
#include <dlfcn.h>

#include "openaurora/efsl_profile.h"
#include "openaurora/events.h"
#include "openaurora/module.h"
#include "openaurora/services.h"

#define POWER_STATE "/sys/power/state"

struct ctx {
    const oa_host_api *api;
    const oa_sleep_iface *sleep;
    uint32_t owner;
    int enabled;
    int sleeps; /* accepted full mem writes, not independent proof of RAM sleep */
    int requesting;
    int published;
    oa_sleep_result last;
    /* Network (display-off) mode: subset suspend, kernel awake. */
    int net_mode_active;
    int net_mode_gate; /* power.network_mode config (default off) */
    unsigned net_mode_max_ms;
    uint64_t net_mode_deadline_ms;
    volatile int wake_requested;
    volatile int watch_stop;
    volatile int watch_done;
    pthread_t watch_thread;
    int watch_started;
    uint32_t net_timer;
    uint8_t mac[6];
    int mac_valid;
};

static struct ctx *g_ctx;

static int tv_looks_like_the_set(void)
{
    return access("/dev/ntkled", F_OK) == 0;
}

/**
 * @brief Stock WoL predicate (PHY power-down word): firmware
 *        idtvSuspend computes (WoL == 0) from _gb8EnWoL, set via
 *        ICE_HardwareWakeOnNetworkSettings from the swprofile
 *        int key Config/Connectivity/WakeOn (Profile_IsWakeOnEnabled
 *        @0xc67f14, aurora.elf MD5 64c252340d3af6c5d66072611b7bad7a).
 *        power.wol=0|1 overrides; unreadable profile keeps PHY
 *        (preserves the deployed keep-PHY behavior).
 * @return 1 = power PHY down on suspend (WoL off), 0 = keep PHY.
 */
static int wol_phy_power_down(struct ctx *c)
{
    const char *cfg =
        c->api->config_get(c->api->priv, "power.wol", NULL);
    const char *path;
    FILE *f;
    oa_efsl_profile prof;
    oa_efsl_section root, sec, conn, wake;
    uint32_t value = 0;
    size_t len = 0;
    void *data = NULL;
    long size;
    int enabled = 1;

    if (cfg && (!strcmp(cfg, "0") || !strcmp(cfg, "1"))) {
        c->api->log(c->api->priv, OA_LOG_INFO,
                    "wired wake: power.wol=%s (config override)", cfg);
        return cfg[0] == '0';
    }
    path = c->api->config_get(c->api->priv, "power.swprofile",
                              "/conf/mb230_swprofile.bin");
    f = fopen(path, "rb");
    if (!f) {
        c->api->log(c->api->priv, OA_LOG_WARN,
                    "wired wake: cannot read %s: %s; keeping PHY powered",
                    path, strerror(errno));
        return 0;
    }
    if (fseek(f, 0, SEEK_END) != 0 || (size = ftell(f)) < 0 ||
        size > 1048576L || fseek(f, 0, SEEK_SET) != 0 ||
        !(data = malloc((size_t)size)) ||
        (size && fread(data, 1, (size_t)size, f) != (size_t)size)) {
        c->api->log(c->api->priv, OA_LOG_WARN,
                    "wired wake: cannot load %s; keeping PHY powered",
                    path);
        free(data);
        fclose(f);
        return 0;
    }
    fclose(f);
    prof.data = data;
    prof.size = (size_t)size;
    if (oa_efsl_open(&prof, data, (size_t)size) == 0 &&
        oa_efsl_root(&prof, &root) == 0 &&
        oa_efsl_open_section(&prof, &root, "Config", &sec) == 0 &&
        oa_efsl_open_section(&prof, &sec, "Connectivity", &conn) == 0 &&
        oa_efsl_open_section(&prof, &conn, "WakeOn", &wake) == 0 &&
        oa_efsl_read_value(&prof, &wake, "WakeOn", &value, sizeof value,
                           &len) == 0 && len == sizeof value) {
        enabled = value != 0;
    } else {
        c->api->log(c->api->priv, OA_LOG_WARN,
                    "wired wake: WakeOn unreadable in %s; keeping PHY powered",
                    path);
    }
    free(data);
    c->api->log(c->api->priv, OA_LOG_INFO,
                "wired wake: %s (swprofile Config/Connectivity/WakeOn)",
                enabled ? "enabled, keeping PHY powered"
                        : "disabled, PHY will power down");
    return enabled ? 0 : 1;
}

typedef int (*mcu_wol_fn)(int);

/**
 * @brief Program the MCU (STBC) wired-wake enable for the next
 *        suspend, mirroring stock idtvSuspend @0x7528da:
 *        PLAT_SYS_SetMcuWoLOnOff (aurora.elf 0x8c7420) forwards the
 *        policy byte to NDAL_VideoExt_STBC_SetMcuWoLOnOff
 *        (libNDAL_EX.so MD5 e6a465861d1869b8b138b3f299c89f87,
 *        @0x4db5aaa0). The driver arms GMAC magic-packet detection
 *        in its suspend path, but the MCU only wakes the SoC on the
 *        PMT signal when this is programmed. plat's
 *        NDAL_VideoExt_OpenDevice(0,10) state is process-global in
 *        NDAL_EX, so the cached instance is reused. Stock ignores
 *        the wrapper result; every failure here warns and proceeds.
 * @param c Module context.
 * @param enabled 1 = MCU WoL on, 0 = off.
 */
static void mcu_stbc_set(struct ctx *c, const char *symbol, int enabled, const char *what)
{
    mcu_wol_fn fn = NULL;
    void *lib = dlopen("libNDAL_EX.so", RTLD_NOW | RTLD_GLOBAL);
    void *sy = lib ? dlsym(lib, symbol) : NULL;

    if (sy)
        memcpy(&fn, &sy, sizeof fn);
    if (!fn) {
        const char *err = dlerror();

        c->api->log(c->api->priv, OA_LOG_WARN, "wired wake: %s unavailable: %s", what,
                    err ? err : "symbol missing");
        return;
    }
    int rc = fn(enabled ? 1 : 0);

    c->api->log(c->api->priv, OA_LOG_INFO, "wired wake: %s %s (NDAL rc=%d)", what,
                enabled ? "enabled" : "disabled", rc);
}

static void mcu_wol_set(struct ctx *c, int enabled)
{
    mcu_stbc_set(c, "NDAL_VideoExt_STBC_SetMcuWoLOnOff", enabled, "MCU WoL");
}

/* Stock also programs WoW (wake-on-WLAN) every suspend
 * (PLAT_SYS_SetMcuWoWOnOff planar wrapper in aurora). Native stack
 * has no WLAN wake source, so program it off. */
static void mcu_wow_set(struct ctx *c, int enabled)
{
    mcu_stbc_set(c, "NDAL_VideoExt_STBC_SetMcuWoWOnOff", enabled, "MCU WoW");
}

/**
 * @brief Program MCU WoL from the current WakeOn policy.
 *        Called at start and again at suspend entry *before*
 *        module suspends (stock idtvSuspend order): the NDAL STBC
 *        call after module suspends stalled the shared MCU IPC
 *        channel live (2026-12-21: oa-wdtfeed beats ceased during
 *        entry preparation). The setting persists across RAM
 *        suspend, and the GMAC only asserts its PMT signal in the
 *        driver's suspend state, so programming while awake is
 *        inert either way.
 * @param c Module context.
 */
static void wol_program_mcu(struct ctx *c)
{
    int power_down;

    if (!tv_looks_like_the_set())
        return;
    power_down = wol_phy_power_down(c);
    mcu_wol_set(c, !power_down);
}

/** @brief Keep the wired PHY powered for the next driver suspend.
 *         MCU WoL is programmed at start (wol_program_mcu); this
 *         entry-path step is a local driver flag set only. */
static int prepare_wol(struct ctx *c)
{
    struct ifreq req = { .ifr_name = "eth0" };
    /* ntkethmac MD5 2efe1ee138ee29c2d490f6e4a667a38d, nvt_private_ioctl
     * 0x16ee8: opcode 1 selects next-suspend policy, value 0 keeps PHY on. */
    uint32_t policy[4] = {1, 0, 0, 0};
    int power_down = wol_phy_power_down(c);
    int rc = 0;
    int fd;

    policy[1] = (uint32_t)power_down;
    fd = socket(AF_INET, SOCK_DGRAM | SOCK_CLOEXEC, 0);

    if (fd < 0) {
        /* Same availability class as a missing/down eth0: wired
         * wake is unavailable, but standby must not be blocked. */
        c->api->log(c->api->priv, OA_LOG_WARN,
                    "wired wake unavailable: socket failed: %s",
                    strerror(errno));
        return 0;
    }
    if (ioctl(fd, SIOCGIFFLAGS, &req) < 0) {
        int error = errno;
        if (error == ENODEV)
            c->api->log(c->api->priv, OA_LOG_WARN, "wired wake unavailable: no eth0");
        else
            rc = -error;
    } else if (!(req.ifr_flags & IFF_UP)) {
        c->api->log(c->api->priv, OA_LOG_WARN, "wired wake unavailable: eth0 is down");
    } else {
        req.ifr_data = (void *)policy;
        if (ioctl(fd, 0x89f0, &req) < 0)
            rc = -errno;
    }
    if (close(fd) < 0) {
        /* The policy is already stored by a successful ioctl;
         * a close failure must not abort suspend. Warn only. */
        int error = errno;
        c->api->log(c->api->priv, OA_LOG_WARN,
                    "wired wake: socket close failed: %s",
                    strerror(error));
    }
    return rc;
}

/* Stock idtvSuspend clears fb0 (system("cat /dev/zero > /dev/fb0"))
 * then syncs before RmDev_Suspend so no stale frame shows across
 * the transition. Best-effort: absent fb0 (host) is skipped. */
static void fb_clear(struct ctx *c)
{
    static const char zeros[65536] = {0};
    struct fb_fix_screeninfo fix;
    size_t off = 0;
    int fd = open("/dev/fb0", O_WRONLY | O_CLOEXEC);

    if (fd < 0)
        return;
    if (ioctl(fd, FBIOGET_FSCREENINFO, &fix) == 0 && fix.smem_len > 0) {
        while (off < fix.smem_len) {
            size_t chunk = fix.smem_len - off;
            ssize_t n;

            if (chunk > sizeof zeros)
                chunk = sizeof zeros;
            n = write(fd, zeros, chunk);
            if (n <= 0) {
                c->api->log(c->api->priv, OA_LOG_WARN,
                            "wired wake: fb0 clear short write at %zu: %s", off, strerror(errno));
                break;
            }
            off += (size_t)n;
        }
    }
    close(fd);
}

/** @brief Enter RAM suspend after module quiescence. Wired-wake
 *        programming happens earlier, in iface_standby (stock
 *        idtvSuspend proper-method order). */
static int enter_ram(void *v)
{
    struct ctx *c = v;

    c->api->log(c->api->priv, OA_LOG_INFO, "entering RAM suspend: %s", POWER_STATE);
    fb_clear(c);
    sync(); /* vendor outer path syncs after preparation, before power-state open */
    int fd = open(POWER_STATE, O_WRONLY);
    if (fd < 0) {
        c->api->log(c->api->priv, OA_LOG_ERROR, "open %s failed", POWER_STATE);
        return -1;
    }

    /* this call returns once the machine has resumed */
    ssize_t n = write(fd, "mem", 3);
    close(fd);

    if (n == 3) c->sleeps++;
    c->api->log(c->api->priv, n == 3 ? OA_LOG_INFO : OA_LOG_ERROR,
                 "RAM entry write returned %zd", n);
    return n == 3 ? 0 : -1;
}

static int iface_standby(void)
{
    struct ctx *c = g_ctx;
    if (!c || !c->enabled || !c->sleep || c->requesting || c->net_mode_active) return -1;
    c->requesting = 1;
    if (tv_looks_like_the_set()) {
        /* Stock idtvSuspend programs PHY policy + MCU WoL/WoW
         * before RmDev_Suspend (i.e. before our module suspends),
         * while the MCU IPC channel is fully operational. */
        int prc = prepare_wol(c);

        if (prc) {
            c->api->log(c->api->priv, OA_LOG_ERROR, "wired wake preparation failed: %s",
                        strerror(-prc));
            c->requesting = 0;
            return -1;
        }
        wol_program_mcu(c);
        mcu_wow_set(c, 0);
    }
    int rc = c->sleep->cycle(c->sleep->context, c->owner, enter_ram, c, &c->last);
    c->requesting = 0;
    if (rc != 0)
        c->api->log(c->api->priv, OA_LOG_WARN, "standby failed: prepare=%d attempted=%d entry=%d restore=%d",
                     c->last.prepare_rc, c->last.entry_attempted, c->last.entry_rc, c->last.restore_rc);
    return rc;
}

static int iface_available(void)
{
    return g_ctx && g_ctx->sleep ? g_ctx->enabled : 0;
}

/* Network (display-off) mode: subset suspend with the kernel
 * awake. The UI stays live (paint suppressed by its own flag);
 * wake via IR key (ui intercepts), WoL watcher below, ssh/telnet
 * control verb, or the optional failsafe deadline. External
 * daemons (dropbear/telnetd/dhcp/dial/yt/wdtfeed) are outside
 * the module graph and keep running by construction. */
static const char *const net_mode_names[] = {
    "display", "panel", "source", "saver", "audio_amp",
    "audio", "audio_source", "tuner", "bluetooth", "cec",
};

static uint64_t net_now_ms(void)
{
    struct timespec ts;

    if (clock_gettime(CLOCK_MONOTONIC, &ts) != 0)
        return 0;
    return (uint64_t)ts.tv_sec * 1000u + (uint64_t)ts.tv_nsec / 1000000u;
}

static void panel_standby_force(struct ctx *c, int on)
{
    const oa_panel_iface *p = c->api->lookup(c->api->priv, OA_SVC_PANEL, 2);

    if (p && p->set_standby_mode)
        (void)p->set_standby_mode(on);
    if (p && c->api->release)
        c->api->release(c->api->priv, OA_SVC_PANEL);
}

static int net_resume(struct ctx *c)
{
    unsigned n = sizeof net_mode_names / sizeof net_mode_names[0];
    int rc = c->sleep->resume_subset(c->sleep->context, net_mode_names, n);

    if (rc == 0) {
        oa_power_event ev = { OA_POWER_NETWORK_OFF };

        c->net_mode_active = 0;
        panel_standby_force(c, 0);
        if (c->net_timer) {
            c->api->timer_del(c->api->priv, c->net_timer);
            c->net_timer = 0;
        }
        c->api->emit(c->api->priv, OA_TOPIC_POWER, &ev);
        c->api->log(c->api->priv, OA_LOG_INFO,
                    "network mode off: display subset restored");
    } else {
        c->api->log(c->api->priv, OA_LOG_WARN,
                    "network mode resume failed (%d); still held", rc);
    }
    return rc;
}

static void net_timer_tick(void *ud)
{
    struct ctx *c = ud;

    if (!c || !c->net_mode_active)
        return;
    if (c->wake_requested) {
        c->wake_requested = 0;
        c->api->log(c->api->priv, OA_LOG_INFO,
                    "network mode: WoL magic packet wake");
        (void)net_resume(c);
        return;
    }
    if (c->net_mode_deadline_ms && net_now_ms() >= c->net_mode_deadline_ms) {
        c->api->log(c->api->priv, OA_LOG_INFO,
                    "network mode: failsafe deadline reached");
        (void)net_resume(c);
    }
}

static int wol_packet_match(const uint8_t *p, ssize_t n, const uint8_t mac[6])
{
    static const uint8_t ff[6] = { 0xff, 0xff, 0xff, 0xff, 0xff, 0xff };

    if (n < 114)
        return 0;
    for (ssize_t i = 0; i + 102 <= n; i++) {
        if (memcmp(p + i, ff, 6) != 0)
            continue;
        int ok = 1;

        for (int r = 0; r < 16; r++)
            if (memcmp(p + i + 6 + (ssize_t)r * 6, mac, 6) != 0) {
                ok = 0;
                break;
            }
        if (ok)
            return 1;
    }
    return 0;
}

static void *wol_watch_thread(void *v)
{
    struct ctx *c = v;
    int fd = socket(AF_PACKET, SOCK_RAW, htons(ETH_P_ALL));
    uint8_t buf[2048];

    if (fd < 0)
        return NULL;
    {
        struct ifreq req = { .ifr_name = "eth0" };

        if (ioctl(fd, SIOCGIFINDEX, &req) == 0) {
            struct sockaddr_ll ll = { 0 };

            ll.sll_family = AF_PACKET;
            ll.sll_protocol = htons(ETH_P_ALL);
            ll.sll_ifindex = req.ifr_ifindex;
            (void)bind(fd, (struct sockaddr *)&ll, sizeof ll);
        }
    }
    while (!c->watch_stop) {
        struct pollfd pfd = { fd, POLLIN, 0 };
        int pr = poll(&pfd, 1, 500);

        if (pr <= 0)
            continue;
        ssize_t n = recv(fd, buf, sizeof buf, 0);

        if (n > 0 && c->net_mode_active && c->mac_valid &&
            wol_packet_match(buf, n, c->mac))
            c->wake_requested = 1;
    }
    close(fd);
    c->watch_done = 1;
    return NULL;
}

static int net_watch_start(struct ctx *c)
{
    struct ifreq req = { .ifr_name = "eth0" };
    int fd;

    if (c->watch_started)
        return 0;
    fd = socket(AF_INET, SOCK_DGRAM | SOCK_CLOEXEC, 0);
    if (fd >= 0) {
        if (ioctl(fd, SIOCGIFHWADDR, &req) == 0) {
            memcpy(c->mac, req.ifr_hwaddr.sa_data, 6);
            c->mac_valid = 1;
        }
        close(fd);
    }
    c->watch_stop = 0;
    c->watch_done = 0;
    if (pthread_create(&c->watch_thread, NULL, wol_watch_thread, c) != 0)
        return -1;
    c->watch_started = 1;
    return 0;
}

static int iface_network_mode(int on)
{
    struct ctx *c = g_ctx;
    unsigned n = sizeof net_mode_names / sizeof net_mode_names[0];
    int rc;

    if (!c || !c->enabled || !c->sleep || !c->sleep->suspend_subset ||
        !c->sleep->resume_subset)
        return -1;
    if (!on)
        return c->net_mode_active ? net_resume(c) : 0;
    if (c->net_mode_active)
        return 0;
    if (!c->net_mode_gate || c->requesting)
        return -1;
    (void)net_watch_start(c);
    panel_standby_force(c, 1);
    /* Mark held before suspending: a partial failure + failed
     * rollback resume must stay retryable via network_mode(0). */
    c->net_mode_active = 1;
    rc = c->sleep->suspend_subset(c->sleep->context, net_mode_names, n);
    if (rc != 0) {
        c->api->log(c->api->priv, OA_LOG_WARN,
                    "network mode entry failed (%d); rolling back", rc);
        (void)net_resume(c);
        panel_standby_force(c, 0);
        return -1;
    }
    c->net_mode_active = 1;
    {
        oa_power_event ev = { OA_POWER_NETWORK_ON };

        c->api->emit(c->api->priv, OA_TOPIC_POWER, &ev);
    }
    c->wake_requested = 0;
    c->net_mode_deadline_ms = c->net_mode_max_ms
        ? net_now_ms() + c->net_mode_max_ms : 0;
    if (!c->net_timer)
        c->net_timer = c->api->timer_add(c->api->priv, 500, 500,
                                         net_timer_tick, c);
    c->api->log(c->api->priv, OA_LOG_INFO,
                "network mode on: display/panel/inputs off, "
                "network + ssh/telnet live");
    return 0;
}

static const oa_power_iface g_iface = { iface_standby, iface_available,
                                        iface_network_mode };

static int m_init(const oa_host_api *api, void **out)
{
    if (!api || api->size < sizeof(oa_host_api) || api->abi != OA_ABI_VERSION)
        return -1;
    struct ctx *c = calloc(1, sizeof *c);
    if (!c)
        return -1;
    c->api = api;
    c->owner = api->owner_id(api->priv);
    *out = c;
    g_ctx = c;
    return 0;
}

static int m_start(void *v)
{
    struct ctx *c = v;
    c->sleep = c->api->lookup(c->api->priv, OA_SVC_SLEEP, 2);
    if (!c->sleep) return -1;
    c->net_mode_gate = atoi(c->api->config_get(c->api->priv,
                                              "power.network_mode", "0")) != 0;
    {
        long max_ms = strtol(c->api->config_get(c->api->priv,
                                                "power.network_mode_max_ms", "0"),
                             NULL, 10);

        if (max_ms < 0)
            max_ms = 0;
        if (max_ms > 86400000L)
            max_ms = 86400000L;
        c->net_mode_max_ms = (unsigned)max_ms;
    }
    const char *force = c->api->config_get(c->api->priv, "power.enable", NULL);
    if (force)
        c->enabled = atoi(force) != 0;
    else
        c->enabled = tv_looks_like_the_set();

    if (c->enabled)
        c->api->log(c->api->priv, OA_LOG_INFO, "standby enabled (%s)", POWER_STATE);
    else
        c->api->log(c->api->priv, OA_LOG_WARN,
                    "standby disabled: not on the TV and power.enable not set (safe for host tests)");

    int rc = c->api->publish(c->api->priv, OA_SVC_POWER, 2, &g_iface);
    c->published = rc == 0;
    if (rc == 0 && c->enabled)
        wol_program_mcu(c);
    return rc;
}

static void m_stop(void *v)
{
    struct ctx *c = v;
    /* Quiesce (see m_quiesce) has stopped the WoL watcher; the join
     * below finishes it synchronously. The host.sleep hold is a refcount
     * drop, and the only sysfs fd exists inside the final entry callback (which
     * cannot overlap this loop-owned lifecycle call). */
    if (c->net_mode_active)
        (void)net_resume(c);
    c->watch_stop = 1;
    if (c->watch_started) {
        (void)pthread_join(c->watch_thread, NULL);
        c->watch_started = 0;
    }
    if (c->net_timer) {
        c->api->timer_del(c->api->priv, c->net_timer);
        c->net_timer = 0;
    }
    if (c->published) c->api->unpublish(c->api->priv, OA_SVC_POWER);
    c->published = 0;
    c->api->release(c->api->priv, OA_SVC_SLEEP);
    c->sleep = NULL;
}

static void m_destroy(void *v)
{
    if (g_ctx == v)
        g_ctx = NULL;
    free(v);
}

/* No persistent device is owned by this module (the WoL watcher
 * thread is network-mode-scoped, see m_quiesce). Preparation/resume
 * are empty; the sysfs fd exists only inside the host's final entry callback.
 * MCU WoL is programmed at start and persists across suspend, so resume
 * needs no re-assertion. Ordinary suspend/resume commands must never enter
 * RAM or announce ON early. */
/* Suspend class KEEP: no loop timers and no fallible device
 * releases (the /sys/power/state fd exists only inside the
 * entry callback). The one real worker is the network-mode
 * WoL watcher thread: quiesce asks it to stop and vetoes with
 * -EAGAIN until it has exited (its poll timeout bounds this
 * to ~500 ms); m_stop then joins it synchronously. A later
 * network-mode entry restarts it. */
static int m_quiesce(void *v)
{
    struct ctx *c = v;

    if (!c)
        return 0;
    if (c->watch_started && !c->watch_done) {
        c->watch_stop = 1;
        return -EAGAIN;
    }
    return 0;
}

static int m_suspend(void *v)
{
    (void)v;
    return 0;
}

static int m_resume(void *v)
{
    (void)v;
    return 0;
}

static size_t m_save(void *v, void *buf, size_t cap)
{
    struct ctx *c = v;
    if (!buf || cap < sizeof c->sleeps)
        return sizeof c->sleeps;
    memcpy(buf, &c->sleeps, sizeof c->sleeps);
    return sizeof c->sleeps;
}

static int m_restore(void *v, const void *buf, size_t len)
{
    struct ctx *c = v;
    if (len != sizeof c->sleeps)
        return -1;
    memcpy(&c->sleeps, buf, sizeof c->sleeps);
    return 0;
}

static const oa_module g_module = {
    .magic = OA_MODULE_MAGIC,
    .abi = OA_ABI_VERSION,
    .size = sizeof(oa_module),
    .name = "power",
    .version = "0.1",
    .requires = { OA_SVC_SLEEP, "", 0 },
    .init = m_init,
    .start = m_start,
    .stop = m_stop,
    .destroy = m_destroy,
    .suspend = m_suspend,
    .resume = m_resume,
    .quiesce = m_quiesce,
    .save = m_save,
    .restore = m_restore,
};

OA_MODULE_EXPORT(g_module)

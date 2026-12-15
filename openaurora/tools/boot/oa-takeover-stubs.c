/* Fake vendor processes for offline takeover tests (qemu harness).
 *
 * Modes (argv[1]):
 *   init    supervisor loop: spawn appmgr, respawn when it dies
 *           (stands in for the TV init that respawns appmgr).
 *   appmgr  binds the NAM manager socket, answers NPC transacts
 *           with bare result=0 replies (enough for libnam join),
 *           spawns omi_worker and respawns it when it dies
 *           (a SIGSTOPped appmgr cannot respawn: frozen for real).
 *   omi     idle loop (stands in for omi_worker).
 *   aurora  idle loop (stands in for aurora.elf for kill checks).
 *
 * Each writes /tmp/fake-pids/<name>.pid with its guest pid
 * (== host pid under qemu user-mode), which the pidof shim and
 * the harness use. Test scaffolding only; not shipped. */
#define _GNU_SOURCE
#include <errno.h>
#include <poll.h>
#include <signal.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/prctl.h>
#include <sys/socket.h>
#include <sys/stat.h>
#include <sys/types.h>
#include <sys/un.h>
#include <sys/wait.h>
#include <time.h>
#include <unistd.h>

#define NPC_MAGIC 0x35670889u
#define NAM_PATH "/tmp/.NPC.COM.NOVATEK.COMP.NAM"
#define PIDDIR "/tmp/fake-pids"

static void write_pidfile(const char *name)
{
    char path[128];
    snprintf(path, sizeof path, "%s/%s.pid", PIDDIR, name);
    FILE *f = fopen(path, "w");
    if (f) {
        fprintf(f, "%d\n", (int)getpid());
        fclose(f);
    }
}

static void set_comm(const char *name)
{
    /* best-effort: visible to host /proc/<pid>/comm under qemu */
    if (prctl(PR_SET_NAME, name, 0, 0, 0) != 0) {
        /* ignore */
    }
}

static int spawn_mode(const char *mode)
{
    const char *bin = getenv("OA_STUB_BIN");
    if (!bin)
        bin = "/proc/self/exe";
    pid_t pid = fork();
    if (pid == 0) {
        char *args[3];
        args[0] = (char *)bin;
        args[1] = (char *)mode;
        args[2] = NULL;
        execv(args[0], args);
        _exit(127);
    }
    return (int)pid;
}

static int mode_idle(const char *mode)
{
    set_comm(mode);
    write_pidfile(mode);
    for (;;)
        pause();
    return 0;
}

static int read_full(int fd, unsigned char *buf, size_t n)
{
    size_t got = 0;
    while (got < n) {
        ssize_t r = read(fd, buf + got, n - got);
        if (r < 0) {
            if (errno == EINTR)
                continue;
            return -1;
        }
        if (r == 0)
            return -1;
        got += (size_t)r;
    }
    return 0;
}

static int write_full(int fd, const unsigned char *buf, size_t n)
{
    size_t done = 0;
    while (done < n) {
        ssize_t r = write(fd, buf + done, n - done);
        if (r < 0) {
            if (errno == EINTR)
                continue;
            return -1;
        }
        done += (size_t)r;
    }
    return 0;
}

static void put32(unsigned char *p, uint32_t v)
{
    p[0] = (unsigned char)v;
    p[1] = (unsigned char)(v >> 8);
    p[2] = (unsigned char)(v >> 16);
    p[3] = (unsigned char)(v >> 24);
}

static uint32_t get32(const unsigned char *p)
{
    return (uint32_t)p[0] | ((uint32_t)p[1] << 8) | ((uint32_t)p[2] << 16) |
           ((uint32_t)p[3] << 24);
}

static int mode_appmgr(void)
{
    set_comm("com.nvt.appmgr");
    write_pidfile("com.nvt.appmgr");
    unlink(NAM_PATH);
    int lfd = socket(AF_UNIX, SOCK_STREAM, 0);
    if (lfd < 0)
        return 1;
    struct sockaddr_un addr;
    memset(&addr, 0, sizeof addr);
    addr.sun_family = AF_UNIX;
    snprintf(addr.sun_path, sizeof addr.sun_path, "%s", NAM_PATH);
    if (bind(lfd, (struct sockaddr *)&addr, sizeof addr) != 0)
        return 1;
    if (listen(lfd, 16) != 0)
        return 1;
    pid_t omi = -1;
    for (;;) {
        if (omi <= 0) {
            omi = (pid_t)spawn_mode("omi");
            if (omi > 0)
                fprintf(stderr, "stub appmgr: spawned omi pid=%d\n",
                        (int)omi);
        }
        int st = 0;
        pid_t w = waitpid(omi, &st, WNOHANG);
        if (w == omi) {
            fprintf(stderr, "stub appmgr: omi died, respawning\n");
            omi = -1;
        }
        struct pollfd pfd;
        pfd.fd = lfd;
        pfd.events = POLLIN;
        pfd.revents = 0;
        if (poll(&pfd, 1, 200) <= 0)
            continue;
        if (!(pfd.revents & POLLIN))
            continue;
        int cfd = accept(lfd, NULL, NULL);
        if (cfd < 0)
            continue;
        unsigned char hdr[16];
        if (read_full(cfd, hdr, sizeof hdr) == 0 &&
            get32(hdr + 4) == NPC_MAGIC) {
            uint32_t size = get32(hdr + 12);
            unsigned char sink[4096];
            uint32_t left = size;
            int ok = 1;
            while (left > 0 && ok) {
                uint32_t chunk = left > sizeof sink ? (uint32_t)sizeof sink
                                                    : left;
                if (read_full(cfd, sink, chunk) != 0)
                    ok = 0;
                left -= chunk;
            }
            if (ok) {
                unsigned char rhdr[16];
                put32(rhdr + 0, (uint32_t)getpid());
                put32(rhdr + 4, NPC_MAGIC);
                put32(rhdr + 8, 0);
                put32(rhdr + 12, 0);
                (void)write_full(cfd, rhdr, sizeof rhdr);
            }
        }
        close(cfd);
    }
}

int main(int argc, char **argv)
{
    const char *mode = argc >= 2 ? argv[1] : "";
    /* invoked as /buffer/wdtctl <cmd>: mode from argv[0] */
    const char *base = strrchr(argv[0], '/');
    base = base ? base + 1 : argv[0];
    if (strcmp(base, "wdtctl") == 0)
        return 0;
    if (argc < 2)
        return 2;
    /* ensure pid dir (guest /tmp is shared via host fallback) */
    (void)mkdir(PIDDIR, 0777);
    if (strcmp(mode, "init") == 0) {
        set_comm("init-stub");
        write_pidfile("init");
        for (;;) {
            pid_t pid = (pid_t)spawn_mode("appmgr");
            if (pid < 0)
                return 1;
            int st = 0;
            while (waitpid(pid, &st, 0) < 0 && errno == EINTR)
                continue;
            fprintf(stderr, "stub init: appmgr %d exited; waiting for "
                    "simulated reboot trigger\n", (int)pid);
            /* On the TV, killing run.sh+appmgr stops respawn until a reboot;
             * the harness simulates the post-restore reboot with this file. */
            for (;;) {
                if (access("/tmp/fake-respawn", F_OK) == 0) {
                    unlink("/tmp/fake-respawn");
                    break;
                }
                struct timespec pause = { .tv_sec = 0,
                                          .tv_nsec = 200000000L };
                nanosleep(&pause, NULL);
            }
            fprintf(stderr, "stub init: simulated reboot, respawning appmgr\n");
        }
    }
    if (strcmp(mode, "appmgr") == 0)
        return mode_appmgr();
    if (strcmp(mode, "omi") == 0) {
        set_comm("omi_worker");
        write_pidfile("omi_worker");
        for (;;)
            pause();
    }
    if (strcmp(mode, "wdtctl") == 0)
        return 0; /* offline stub: watchdog control is a no-op */
    if (strcmp(mode, "aurora") == 0) {
        set_comm("aurora.elf");
        write_pidfile("aurora.elf");
        for (;;)
            pause();
    }
    if (!strcmp(mode, "privserver") || !strcmp(mode, "com.nvt.dialserver") ||
        !strcmp(mode, "keepalive.sh") || !strcmp(mode, "bsa_server") ||
        !strcmp(mode, "cidclient") || !strcmp(mode, "cidclient.sh") ||
        !strcmp(mode, "load_ta.sh") || !strcmp(mode, "nand_tps_daemon") ||
        !strcmp(mode, "telnetd") || !strcmp(mode, "udhcpc") ||
        !strcmp(mode, "dropbear") || !strcmp(mode, "wpa_supplicant"))
        return mode_idle(mode);
    return 2;
}

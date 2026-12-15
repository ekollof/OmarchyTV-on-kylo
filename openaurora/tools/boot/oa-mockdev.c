/* oa-mockdev: LD_PRELOAD mock of the TV device nodes, implementing
 * contracts recovered from firmware (see
 * artifacts/reports/NAM-REPLACEMENT-2026-12-14.md and
 * artifacts/reports/WP-INTRO-VIDEO-2026-12-13.md):
 *
 *  /dev/video10  Novatek MFC (ntkndpcodec.ko + libomxnvtvideodec.so
 *                vdec_v4l2_* wrappers): S_FMT/G_FMT capture+output,
 *                QBUF/DQBUF with kernel-filled 420B descriptors
 *                fetched via G_EXT_CTRLS id 0xa40014
 *                (ndp_mfc_fill_v4l2_drm), buffers mmap-able on the
 *                fd at desc phys addresses, STREAMON/OFF, subscribe
 *                (0x4020565a) / DQEVENT (0x80805659), G/S_CTRL and
 *                G/S_EXT_CTRLS (class 0xa40000; special ids
 *                0xa40001 parseinfo, 0xa40003 blob, 0xa40004 blob,
 *                0xa40009 status, 0xa40015 dimension, 0xa41000,
 *                0xa41002, 0xa41011, 0x991201 input type).
 *  /dev/dri/card0 vendor DRM: 0xc1a46451 DP-source (420B desc,
 *                logged), 0xc03064b7 pfGetCRCResult1 (writeback 0),
 *                0xc00c6455 SDP_SET_ONOFF; others acked+logged.
 *  /dev/fb0/1/2  memfd-backed framebuffers (fb1 1920x2160 BGRA)
 *                with FBIOGET_(V|F)SCREENINFO + FBIOPAN_DISPLAY.
 *
 * Active only when OA_MOCKDEV is set (unset/0 = full passthrough).
 * OA_MOCKDEV_LOG=/path appends an ioctl trace. Host and ARM builds
 * are the same code; the ARM build avoids GLIBC>2.4 symbols
 * (raw syscalls for memfd/pwrite-class ops) so it runs on the
 * TV's glibc 2.23 userland under qemu.
 */
#ifndef _GNU_SOURCE
#define _GNU_SOURCE
#endif
#include <dlfcn.h>
#include <errno.h>
#include <fcntl.h>
#include <poll.h>
#include <semaphore.h>
#include <signal.h>
#include <stdarg.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/ioctl.h>
#include <sys/mman.h>
#include <sys/shm.h>
#include <sys/stat.h>
#include <sys/sysmacros.h>
#include <sys/syscall.h>
#include <sys/types.h>
#include <unistd.h>
#include <pthread.h>

#include "../../include/openaurora/oa_dummap_uapi.h"
#include "../../include/openaurora/oa_viu_uapi.h"

/* ---------- small helpers ---------- */

static uint32_t rd32(const void *p)
{
    uint32_t v;
    memcpy(&v, p, 4);
    return v;
}

static void wr32(void *p, uint32_t v)
{
    memcpy(p, &v, 4);
}

static int g_logfd = -1;
static pthread_mutex_t g_lock = PTHREAD_MUTEX_INITIALIZER;

static void mlog(const char *fmt, ...)
{
    if (g_logfd < 0)
        return;
    char buf[1024];
    va_list ap;
    va_start(ap, fmt);
    int n = vsnprintf(buf, sizeof buf, fmt, ap);
    va_end(ap);
    if (n <= 0)
        return;
    if ((size_t)n >= sizeof buf)
        n = (int)sizeof buf - 1;
    buf[n++] = '\n';
    ssize_t r = syscall(SYS_write, g_logfd, buf, (size_t)n);
    (void)r;
}

static int sys_memfd(const char *name)
{
    long fd = syscall(SYS_memfd_create, name, 0u);
    return fd < 0 ? -1 : (int)fd;
}

/* ---------- enablement ---------- */

static int g_enabled = -1; /* -1 unknown, 0 off, 1 on */

/* nvtvideosink read_drm_share_mem: shmget(0x1cd6, 440, 0666) then
 * memcpy from shmat() without checking failure — under the real
 * system the NDAL privserver creates this segment. Pre-create it
 * zeroed (fields at +20/+252/+256 are consumed by the sink). */
static void mock_create_sink_shm(void)
{
    int id = shmget(0x1cd6, 440, IPC_CREAT | 0666);
    if (id < 0)
        return;
    void *p = shmat(id, NULL, 0);
    if (p == (void *)-1)
        return;
    memset(p, 0, 440);
    /* Plane descriptor array (48B stride) as published by the
     * NDAL privserver on stock TV (read-only dump 2026-12-14):
     * {plane_id, 26, 63} per entry; entry5 plane_id=55 (0x37,
     * the video plane the sink programs). */
    static const struct {
        uint16_t off;
        uint32_t val;
    } kWords[] = {
        { 8, 60 }, { 12, 26 }, { 16, 63 },
        { 56, 59 }, { 60, 26 }, { 64, 63 },
        { 104, 56 }, { 108, 26 }, { 112, 63 },
        { 152, 61 }, { 156, 26 }, { 160, 63 },
        { 200, 62 }, { 204, 26 }, { 208, 63 },
        { 248, 55 }, { 252, 26 }, { 256, 63 },
        { 296, 54 }, { 300, 26 }, { 304, 63 },
        { 344, 40 }, { 348, 26 }, { 352, 63 },
        { 396, 26 }, { 400, 63 },
    };
    for (unsigned i = 0; i < sizeof kWords / sizeof kWords[0]; i++)
        *(uint32_t *)((unsigned char *)p + kWords[i].off) = kWords[i].val;
    shmdt(p);
}

static int mock_enabled(void);
static void mock_create_ntksys_shm(void);
static void mock_resolve_mmap(void);

#if defined(__arm__)
#include <ucontext.h>

/* Previous SIGBUS disposition (app-installed), chained after fixup. */
static struct sigaction g_prev_bus;
static int g_prev_bus_valid;

/* Misaligned LDRD/STRD fixup: the TV kernel emulates unaligned
 * doubleword accesses (alignment fixup), qemu raises SIGBUS.
 * libfusion touches its world struct at unaligned pool addresses
 * (hint+0x3b) with STRD/LDRD. Emulate those two instruction forms
 * (immediate-offset, Thumb-2 and ARM) byte-wise like the kernel
 * fixup does, then resume. Anything else chains to the default. */
static void mock_sigbus_fixup(int sig, siginfo_t *si, void *vctx)
{
    (void)sig;
    ucontext_t *uc = (ucontext_t *)vctx;
    unsigned long *regs = &uc->uc_mcontext.arm_r0; /* r0..r12,fp,ip,sp,lr,pc */
    unsigned long pc = regs[15] & ~1ul;
    unsigned long cpsr = uc->uc_mcontext.arm_cpsr;
    volatile unsigned char *addr8 = (volatile unsigned char *)si->si_addr;
    if (((unsigned long)si->si_addr & 7ul) == 0)
        goto chain;
    if (cpsr & 0x20ul) { /* Thumb */
        volatile uint16_t *hp = (volatile uint16_t *)(uintptr_t)pc;
        uint32_t hw1 = hp[0], hw2 = hp[1];
        if ((hw1 & 0xfe00u) != 0xe800u)
            goto chain;
        unsigned load = (hw1 >> 4) & 1u;
        unsigned pre = (hw1 >> 8) & 1u;
        unsigned up = (hw1 >> 7) & 1u;
        unsigned wb = (hw1 >> 5) & 1u;
        unsigned rn = hw1 & 0xfu;
        unsigned rt = (hw2 >> 12) & 0xfu;
        unsigned rt2 = (hw2 >> 8) & 0xfu;
        long imm = (long)((hw2 & 0xffu) << 2);
        if (!up)
            imm = -imm;
        unsigned long ea = pre ? regs[rn] + (unsigned long)imm : regs[rn];
        if (!pre || wb)
            regs[rn] = pre ? ea : regs[rn] + (unsigned long)imm;
        volatile unsigned char *p = (volatile unsigned char *)(uintptr_t)ea;
        if (load) {
            uint32_t lo = 0, hi = 0;
            for (int i = 0; i < 4; i++)
                lo |= (uint32_t)p[i] << (8 * i);
            for (int i = 0; i < 4; i++)
                hi |= (uint32_t)p[4 + i] << (8 * i);
            regs[rt] = lo;
            regs[rt2] = hi;
        } else {
            uint32_t lo = (uint32_t)regs[rt], hi = (uint32_t)regs[rt2];
            for (int i = 0; i < 4; i++)
                p[i] = (unsigned char)(lo >> (8 * i));
            for (int i = 0; i < 4; i++)
                p[4 + i] = (unsigned char)(hi >> (8 * i));
        }
        (void)addr8;
        regs[15] = pc + 4;
        return;
    } else { /* ARM state */
        volatile uint32_t *ip = (volatile uint32_t *)(uintptr_t)pc;
        uint32_t ins = *ip;
        if ((ins & 0x0e000000u) != 0 || ((ins >> 20) & 1u) != 0)
            goto chain;
        unsigned pre = (ins >> 24) & 1u;
        unsigned up = (ins >> 23) & 1u;
        unsigned load = (ins >> 22) & 1u;
        unsigned wb = (ins >> 21) & 1u;
        unsigned rn = (ins >> 16) & 0xfu;
        unsigned rt = (ins >> 12) & 0xfu;
        unsigned rt2 = (ins >> 8) & 0xfu;
        long imm = (long)((ins & 0xffu) << 2);
        if (!up)
            imm = -imm;
        unsigned long ea = pre ? regs[rn] + (unsigned long)imm : regs[rn];
        if (!pre || wb)
            regs[rn] = pre ? ea : regs[rn] + (unsigned long)imm;
        volatile unsigned char *p = (volatile unsigned char *)(uintptr_t)ea;
        if (load) {
            uint32_t lo = 0, hi = 0;
            for (int i = 0; i < 4; i++)
                lo |= (uint32_t)p[i] << (8 * i);
            for (int i = 0; i < 4; i++)
                hi |= (uint32_t)p[4 + i] << (8 * i);
            regs[rt] = lo;
            regs[rt2] = hi;
        } else {
            uint32_t lo = (uint32_t)regs[rt], hi = (uint32_t)regs[rt2];
            for (int i = 0; i < 4; i++)
                p[i] = (unsigned char)(lo >> (8 * i));
            for (int i = 0; i < 4; i++)
                p[4 + i] = (unsigned char)(hi >> (8 * i));
        }
        regs[15] = pc + 4;
        return;
    }
chain:
    /* terminal path (process dies): logging here is safe */
    mlog("mockdev: sigbus-fixup UNHANDLED si_addr=%p pc=%#lx cpsr=%#lx",
         si->si_addr, pc, cpsr);
    if (g_prev_bus_valid) {
        if (g_prev_bus.sa_flags & SA_SIGINFO)
            g_prev_bus.sa_sigaction(sig, si, vctx);
        else
            g_prev_bus.sa_handler(sig);
    }
    signal(SIGBUS, SIG_DFL);
    raise(SIGBUS);
}

/* Identical to the RESOLVE definition near resolve_reals below
 * (kept in sync manually; identical redefinition is legal C). */
#define RESOLVE(var, name)                                                    \
    do {                                                                      \
        void *p_ = dlsym(RTLD_NEXT, (name));                                  \
        if (p_)                                                               \
            memcpy(&(var), &p_, sizeof(var));                                 \
    } while (0)

/* SIGSEGV crash logger: records fault context + stack words, then
 * chains to the app handler (aurora prints its own backtrace). */
static struct sigaction g_prev_segv;
static int g_prev_segv_valid;

#if defined(__arm__)
static void mock_sigsegv_log(int sig, siginfo_t *si, void *vctx)
{
    ucontext_t *uc = (ucontext_t *)vctx;
    unsigned long *regs = &uc->uc_mcontext.arm_r0;
    mlog("mockdev: SIGSEGV pc=%#lx lr=%#lx sp=%#lx r0=%#lx r1=%#lx "
         "r2=%#lx r3=%#lx si_addr=%p",
         regs[15], regs[14], regs[13], regs[0], regs[1], regs[2], regs[3],
         si->si_addr);
    volatile unsigned int *spw =
        (volatile unsigned int *)(uintptr_t)regs[13];
    for (int i = 0; i < 24; i++)
        mlog("mockdev:   stack[%d]=%#x", i, spw[i]);
    if (g_prev_segv_valid) {
        if (g_prev_segv.sa_flags & SA_SIGINFO)
            g_prev_segv.sa_sigaction(sig, si, vctx);
        else
            g_prev_segv.sa_handler(sig);
    }
}
#endif

typedef int (*sigaction_fn)(int, const struct sigaction *,
                            struct sigaction *);
static sigaction_fn real_sigaction_p;

/* fn-pointer equality without pedantic-violating casts */
typedef void (*mock_fixup_t)(int, siginfo_t *, void *);
static mock_fixup_t mock_our_fixup = mock_sigbus_fixup;
static int mock_fn_eq(const void *a, const void *b)
{
    return memcmp(a, b, sizeof(void *)) == 0;
}

static mock_fixup_t mock_our_segv =
#if defined(__arm__)
    mock_sigsegv_log;
#else
    NULL;
#endif

int sigaction(int signum, const struct sigaction *act,
              struct sigaction *oldact)
{
    if (!real_sigaction_p)
        RESOLVE(real_sigaction_p, "sigaction");
#if defined(__arm__)
    if (mock_enabled() && signum == SIGSEGV && act &&
        act->sa_handler != SIG_DFL && act->sa_handler != SIG_IGN &&
        !mock_fn_eq(&act->sa_sigaction, &mock_our_segv)) {
        /* Keep crash logger in front; chain to app handler. */
        struct sigaction ours;
        struct sigaction cur;
        (void)cur;
        g_prev_segv = *act;
        g_prev_segv_valid = 1;
        memset(&ours, 0, sizeof ours);
        ours.sa_sigaction = mock_sigsegv_log;
        ours.sa_flags = SA_SIGINFO | SA_NODEFER;
        return real_sigaction_p(SIGSEGV, &ours, oldact);
    }
#endif
    if (mock_enabled() && signum == SIGBUS && act &&
        act->sa_handler != SIG_DFL && act->sa_handler != SIG_IGN &&
        !mock_fn_eq(&act->sa_sigaction, &mock_our_fixup)) {
        /* App wants SIGBUS: capture theirs, keep ours in front.
         * Our handler chains to theirs only when it cannot emulate
         * (see chain path via g_prev_bus dispatch below). */
        struct sigaction cur;
        if (real_sigaction_p(SIGBUS, NULL, &cur) == 0 &&
            !mock_fn_eq(&cur.sa_sigaction, &mock_our_fixup)) {
            g_prev_bus = *act;
            g_prev_bus_valid = 1;
        }
        {
            struct sigaction ours;
            memset(&ours, 0, sizeof ours);
            ours.sa_sigaction = mock_sigbus_fixup;
            ours.sa_flags = SA_SIGINFO | SA_NODEFER;
            return real_sigaction_p(SIGBUS, &ours, oldact);
        }
    }
    return real_sigaction_p(signum, act, oldact);
}

typedef int (*sigprocmask_fn)(int, const sigset_t *, sigset_t *);
static sigprocmask_fn real_sigprocmask_p;
static sigprocmask_fn real_pthread_sigmask_p;

static int mock_sigmask(int how, const sigset_t *set, sigset_t *oldset,
                        sigprocmask_fn realfn)
{
    if (mock_enabled() && set && how != SIG_UNBLOCK) {
        sigset_t copy = *set;
        sigdelset(&copy, SIGBUS); /* fixup handler must be deliverable */
        return realfn(how, &copy, oldset);
    }
    return realfn(how, set, oldset);
}

int sigprocmask(int how, const sigset_t *set, sigset_t *oldset)
{
    if (!real_sigprocmask_p)
        RESOLVE(real_sigprocmask_p, "sigprocmask");
    return mock_sigmask(how, set, oldset, real_sigprocmask_p);
}

int pthread_sigmask(int how, const sigset_t *set, sigset_t *oldset)
{
    if (!real_pthread_sigmask_p)
        RESOLVE(real_pthread_sigmask_p, "pthread_sigmask");
    return mock_sigmask(how, set, oldset, real_pthread_sigmask_p);
}

static void mock_install_fixup(void)
{
    struct sigaction sa;
    memset(&sa, 0, sizeof sa);
    sa.sa_sigaction = mock_sigbus_fixup;
    sa.sa_flags = SA_SIGINFO | SA_NODEFER;
    sigaction(SIGBUS, &sa, NULL);
#if defined(__arm__)
    memset(&sa, 0, sizeof sa);
    sa.sa_sigaction = mock_sigsegv_log;
    sa.sa_flags = SA_SIGINFO | SA_NODEFER;
    sigaction(SIGSEGV, &sa, NULL);
#endif
}
#else
static void mock_install_fixup(void) { }
#endif

/* Runs at preload load (before main): aurora may block on
 * sem_wait("semaphore_appmgr") before making any open/ioctl call
 * that would trigger lazy init, so create IPC objects eagerly. */
__attribute__((constructor)) static void mock_ctor(void)
{
    if (mock_enabled()) {
        mock_install_fixup();
        mock_resolve_mmap();
        /* Reserve the fake Fusion VA window (pools are MAP_FIXED
         * into it) so guest allocations (thread stacks, mmaps)
         * cannot land inside and be replaced by pool mappings. */
        (void)mmap((void *)(uintptr_t)0x60000000u, 0x08000000u, PROT_NONE,
                   MAP_PRIVATE | MAP_ANONYMOUS | MAP_NORESERVE | MAP_FIXED,
                   -1, 0);
        mock_create_sink_shm();
        mock_create_ntksys_shm();
        sem_unlink("/semaphore_appmgr"); /* stale value aborts sem_post */
        sem_t *sa = sem_open("/semaphore_appmgr", O_CREAT, 0666, 0);
        if (sa != SEM_FAILED) {
            sem_post(sa);
            sem_close(sa);
        }
        sem_t *si = sem_open("/semaphore_idtv", O_CREAT, 0666, 0);
        if (si != SEM_FAILED)
            sem_close(si);
        /* Boot-barrier files aurora polls for (created by stock
         * boot/appmgr on TV; verified present 2026-12-14). */
        static const char *const kBarriers[] = {
            "/tmp/change_permission_ready",
            "/tmp/install_mali_ready",
            "/tmp/bootlogo_displayed",
            "/tmp/ntkdriver_completed",
        };
        for (unsigned i = 0; i < sizeof kBarriers / sizeof kBarriers[0];
             i++) {
            int fd = open(kBarriers[i], O_CREAT | O_WRONLY, 0666);
            if (fd >= 0)
                close(fd);
        }
    }
}

static int mock_enabled(void)
{
    if (g_enabled >= 0)
        return g_enabled;
    const char *e = getenv("OA_MOCKDEV");
    g_enabled = (e && e[0] && strcmp(e, "0") != 0) ? 1 : 0;
    const char *lf = getenv("OA_MOCKDEV_LOG");
    if (g_enabled && lf && lf[0]) {
        long fd = syscall(SYS_openat, AT_FDCWD, lf,
                          O_WRONLY | O_CREAT | O_APPEND, 0644);
        if (fd >= 0)
            g_logfd = (int)fd;
    }
    return g_enabled;
}

/* ---------- fd registry ---------- */

enum mock_kind {
    KIND_NONE = 0,
    KIND_MFC,
    KIND_CARD0,
    KIND_FB,
    KIND_GENERIC,
    KIND_FUSION,
    KIND_DUMMAP,
    KIND_VIU
};

struct mfc_state {
    uint32_t cap_w, cap_h, cap_pixfmt;
    uint32_t out_w, out_h, out_pixfmt;
    uint32_t fps_num, fps_den;
    int streaming;
    uint32_t frame_seq;
    int next_idx[2];
    uint64_t pts_us;
    int last_dq_idx;
    uint32_t desc_seq;
    uint32_t scalar_991201;
    uint32_t dimension;
    uint8_t parseinfo[0x30];
    uint8_t blob_a41002[0x18];
    uint8_t blob_a40004[0xa8];
    uint8_t blob_extra[4096];
    uint32_t blob_extra_len;
    void *map_base[8];
    size_t map_len[8];
    int pending_events; /* DQEVENT backlog, fed by ES (type2) QBUFs */
    uint32_t event_seq;
    int pending_video_info; /* one-shot type1 event after parseinfo */
    /* ES/frame accounting mirroring vidioc_dqbuf queues:
     * es_total = ES buffers queued (bytesused>0), es_reclaimed =
     * taken back via DQBUF type2, frames_produced/dequeued. */
    uint32_t es_total;
    uint32_t es_reclaimed;
    uint32_t frames_produced;
    uint32_t frames_dequeued;
    int input_eos;
    int eof_sent;
    struct {
        uint32_t index, bytesused, flags, tsec, tusec;
    } es_fifo[32];
};

struct mockfd {
    int used;
    int kind;
    struct mfc_state *mfc;
    uint32_t fb_w, fb_h, fb_len;
    uint32_t layer_w, layer_h; /* TDGA layer info state */
    int refcount;
};

#define MAX_MOCK_FD 4096
static struct mockfd g_fds[MAX_MOCK_FD];

static struct mockfd *fd_lookup(int fd)
{
    if (fd < 0 || fd >= MAX_MOCK_FD || !g_fds[fd].used)
        return NULL;
    return &g_fds[fd];
}

static void fd_register(int fd, struct mockfd *m)
{
    if (fd < 0 || fd >= MAX_MOCK_FD)
        return;
    g_fds[fd] = *m;
    g_fds[fd].used = 1;
}

static void mfc_free(struct mfc_state *m)
{
    if (!m)
        return;
    for (int i = 0; i < 8; i++)
        if (m->map_base[i])
            munmap(m->map_base[i], m->map_len[i]);
    free(m);
}

/* ---------- MFC buffer geometry ---------- */

#define MFC_NBUF 6
#define MFC_PHYS_BASE 0x70000000u
#define MFC_PHYS_STRIDE 0x01000000u

static uint32_t mfc_stride(uint32_t w)
{
    return (w + 63u) & ~63u;
}

static uint32_t mfc_frame_size(struct mfc_state *m)
{
    uint32_t stride = mfc_stride(m->cap_w ? m->cap_w : 1920);
    uint32_t h = m->cap_h ? m->cap_h : 1080;
    return stride * h * 3 / 2;
}

static uint32_t mfc_phys_y(int idx)
{
    return MFC_PHYS_BASE + (uint32_t)idx * MFC_PHYS_STRIDE;
}

/* Ensure frame pattern for capture buffer idx exists in the memfd
 * backing (fd is the mock video10 memfd). Pattern varies with the
 * frame sequence so consumers can observe motion. */
static void mfc_fill_frame(int fd, struct mfc_state *m, int idx,
                           uint32_t seq)
{
    uint32_t w = m->cap_w ? m->cap_w : 1920;
    uint32_t h = m->cap_h ? m->cap_h : 1080;
    uint32_t stride = mfc_stride(w);
    uint32_t need = stride * h * 3 / 2;
    uint32_t phys = mfc_phys_y(idx);
    if (!m->map_base[idx]) {
        void *base = mmap(NULL, (size_t)need + 0x1000, PROT_READ | PROT_WRITE,
                          MAP_SHARED, fd, (off_t)phys);
        if (base == MAP_FAILED) {
            mlog("mockdev: mmap buf%d phys=%#x failed errno=%d", idx, phys,
                 errno);
            return;
        }
        m->map_base[idx] = base;
        m->map_len[idx] = (size_t)need + 0x1000;
    }
    unsigned char *y = m->map_base[idx];
    unsigned char *uv = y + (size_t)stride * h;
    for (uint32_t yy = 0; yy < h; yy++) {
        unsigned char *row = y + (size_t)yy * stride;
        uint32_t v = (yy + seq * 9u) & 0xffu;
        for (uint32_t xx = 0; xx < w; xx++)
            row[xx] = (unsigned char)((xx + v) & 0xffu);
    }
    memset(uv, 0x80, (size_t)stride * (h / 2));
}

/* Build the 420B descriptor exactly in the field layout written by
 * ndp_mfc_fill_v4l2_drm (codec ko): w/h at [3..6] and [0x11/0x12],
 * strides [0x13/0x14], phys [0x1c..0x1e], tail ptr cookie [0x66],
 * 3D enum [0x67], magic 0x1234abcd [0x68].
 * idx is the capture buffer index; seq is the frame counter. */
static void mfc_build_desc(struct mfc_state *m, int idx, unsigned char d[420])
{
    uint32_t w = m->cap_w ? m->cap_w : 1920;
    uint32_t h = m->cap_h ? m->cap_h : 1080;
    uint32_t stride = mfc_stride(w);
    uint32_t framesize = stride * h * 3 / 2;
    memset(d, 0, 420);
    wr32(d + 0x00, 1); /* [0] state != 1 */
    wr32(d + 0x08, 2); /* [2] format enum (switchD: I420-ish) */
    wr32(d + 0x0c, w); /* [3] */
    wr32(d + 0x10, h); /* [4] */
    wr32(d + 0x14, w); /* [5] */
    wr32(d + 0x18, h); /* [6] */
    wr32(d + 0x1c, (m->fps_den ? m->fps_den : 30000) / 10); /* [7] */
    wr32(d + 0x20, 0);                                     /* [8] */
    wr32(d + 0x24, 0x01080808u);                           /* [9] packed */
    wr32(d + 0x2c, 0);                                     /* [0xb] instance */
    wr32(d + 0x30, m->desc_seq);                           /* [0xc] counter */
    wr32(d + 0x34, framesize);                             /* [0xd] */
    wr32(d + 0x44, w);                                     /* [0x11] */
    wr32(d + 0x48, h);                                     /* [0x12] */
    wr32(d + 0x4c, stride);                                /* [0x13] */
    wr32(d + 0x50, stride);                                /* [0x14] */
    wr32(d + 0x54, stride * h);                            /* [0x15] Y size */
    wr32(d + 0x60, 4);                                     /* [0x18] */
    wr32(d + 0x64, 1);                                     /* [0x19] */
    /* [0x1a] keyflag: kernel sets 1 when bufinfo field==0 (IDR).
     * The component maps it to OMX SyncFrame flag, which clears
     * gstomx's dec+0x250 drop gate; without it every frame drops. */
    wr32(d + 0x68, (m->desc_seq % 30) == 0 ? 1 : 0);       /* [0x1a] */
    wr32(d + 0x6c, 30000);                                 /* [0x1b] framerate */
    wr32(d + 0x70, mfc_phys_y(idx));                       /* [0x1c] phys Y */
    wr32(d + 0x74, mfc_phys_y(idx) + stride * h);          /* [0x1d] phys UV */
    wr32(d + 0x78, 0);                                     /* [0x1e] */
    wr32(d + 0x198, 0xa2a10100u + (uint32_t)idx);          /* [0x66] cookie */
    wr32(d + 0x19c, 0);                                    /* [0x67] 3D mode */
    wr32(d + 0x1a0, 0x1234abcd);                           /* [0x68] tail magic */
}

/* ---------- MFC ioctl handling ---------- */

/* v4l2_buffer (32-bit, 68B): index0 type4 bytesused8 flags12
 * field16 timestamp20..27 timecode28..43 sequence44 memory48
 * offset52 length56 reserved2@60 userptr64.
 *
 * Kernel vidioc_dqbuf (ntkndpcodec.ko) semantics:
 *  - type==2 "dq-es": reclaim a consumed ES input buffer from the
 *    input queue; empty queue -> error (component sees EAGAIN).
 *  - type==1 "dq-fb" (bit3 masked out): dequeue a decoded frame;
 *    on success sequence@44 = dev frame counter, buffer recycled.
 *    Empty queue with driver EOF state -> SUCCESS with
 *    flags |= 0x80000000 and index left untouched (-1 preset),
 *    subsequent calls return -EIO. Component checks index==-1 to
 *    detect this EOF buffer and never fetches the descriptor. */
static int mfc_dqbuf(int fd, struct mfc_state *m, void *arg)
{
    unsigned char *b = arg;
    uint32_t type = rd32(b + 4);
    static uint32_t dq_count;
    if (++dq_count <= 5 || dq_count % 500 == 0)
        mlog("mockdev: DQBUF type=%u #%u es_total=%u F=%u D=%u R=%u eos=%d",
             type, dq_count, m->es_total, m->frames_produced,
             m->frames_dequeued, m->es_reclaimed, m->input_eos);

    if (type == 2) {
        /* ES reclaim: possible once the frame for it was produced */
        if (m->frames_produced <= m->es_reclaimed) {
            errno = EAGAIN;
            return -1;
        }
        uint32_t slot = m->es_reclaimed % 32;
        wr32(b + 0, m->es_fifo[slot].index);
        wr32(b + 8, m->es_fifo[slot].bytesused);
        wr32(b + 12, m->es_fifo[slot].flags);
        wr32(b + 20, m->es_fifo[slot].tsec);
        wr32(b + 24, m->es_fifo[slot].tusec);
        wr32(b + 48, 1);
        m->es_reclaimed++;
        return 0;
    }
    if ((type & ~8u) != 1) {
        errno = EINVAL;
        return -1;
    }
    /* frame dequeue: available once produced (at decode-complete
     * event time) and not yet dequeued */
    if (m->frames_dequeued >= m->frames_produced) {
        if (m->input_eos && !m->eof_sent &&
            m->frames_dequeued >= m->es_total) {
            /* EOF buffer: success, flags bit31, index untouched */
            wr32(b + 12, rd32(b + 12) | 0x80000000u);
            m->eof_sent = 1;
            mlog("mockdev: DQBUF EOF buffer delivered");
            return 0;
        }
        errno = m->eof_sent ? EIO : EAGAIN;
        return -1;
    }
    int idx = (int)(m->frames_dequeued % MFC_NBUF);
    mfc_fill_frame(fd, m, idx, m->frames_dequeued);
    m->last_dq_idx = idx;
    m->desc_seq = m->frames_dequeued;
    wr32(b + 0, (uint32_t)idx);
    wr32(b + 8, mfc_frame_size(m));
    wr32(b + 12, rd32(b + 12) & ~0x40u); /* preserve preset, clear ERROR */
    wr32(b + 16, 0);                    /* field */
    wr32(b + 20, (uint32_t)(m->pts_us / 1000000u));
    wr32(b + 24, (uint32_t)(m->pts_us % 1000000u));
    wr32(b + 44, m->frames_dequeued); /* sequence = dev counter */
    wr32(b + 48, 1);                  /* memory MMAP */
    wr32(b + 52, mfc_phys_y(idx));
    wr32(b + 56, mfc_frame_size(m));
    uint64_t step_us = 33333;
    if (m->fps_num && m->fps_den)
        step_us = 1000000ull * m->fps_num / m->fps_den;
    m->pts_us += step_us;
    m->frames_dequeued++;
    m->frame_seq = m->frames_dequeued;
    return 0;
}

static int mfc_qbuf(struct mfc_state *m, void *arg)
{
    unsigned char *b = arg;
    static uint32_t q_count;
    uint32_t type = rd32(b + 4);
    if (++q_count <= 5 || q_count % 500 == 0)
        mlog("mockdev: QBUF type=%u idx=%u bytesused=%u", type,
             rd32(b + 0), rd32(b + 8));
    if (type == 2) {
        /* ES input: record for reclaim; zero-length marks EOS */
        uint32_t slot = m->es_total % 32;
        m->es_fifo[slot].index = rd32(b + 0);
        m->es_fifo[slot].bytesused = rd32(b + 8);
        m->es_fifo[slot].flags = rd32(b + 12);
        m->es_fifo[slot].tsec = rd32(b + 20);
        m->es_fifo[slot].tusec = rd32(b + 24);
        if (rd32(b + 8) == 0) {
            m->input_eos = 1;
        } else {
            m->es_total++;
            /* frame-ready event for the polling thread */
            m->pending_events++;
        }
    }
    return 0;
}

static void mfc_fill_desc_reply(struct mfc_state *m, void *dst)
{
    int idx = m->last_dq_idx >= 0 ? m->last_dq_idx : 0;
    unsigned char d[420];
    mfc_build_desc(m, idx, d);
    memcpy(dst, d, 420);
}

/* v4l2_control {id@0, value@4}; ext controls handled separately. */
static int mfc_ctrl(struct mfc_state *m, void *arg, int is_set)
{
    unsigned char *c = arg;
    uint32_t id = rd32(c + 0);
    uint32_t val = rd32(c + 4);
    if (is_set) {
        if (id == 0x991201)
            m->scalar_991201 = val;
        else if (id == 0xa40015)
            m->dimension = val;
        mlog("mockdev: S_CTRL id=%#x val=%u", id, val);
        return 0;
    }
    uint32_t out = 0;
    if (id == 0x991201)
        out = m->scalar_991201;
    else if (id == 0xa40015)
        out = m->dimension;
    wr32(c + 4, out);
    return 0;
}

/* ext_controls (24B): which0 count4 error8 res12/16 controls20.
 * control (16B): id0 value/value64@4 ptr@12. */
static int mfc_ext_ctrls(struct mfc_state *m, void *arg, int is_set)
{
    unsigned char *ec = arg;
    uint32_t which = rd32(ec + 0);
    uint32_t count = rd32(ec + 4);
    unsigned char *ctrls = (unsigned char *)(uintptr_t)rd32(ec + 20);
    if (which != 0xa40000) {
        mlog("mockdev: EXT_CTRLS class=%#x (ack)", which);
        return 0;
    }
    if (count == 0 || count > 8 || !ctrls)
        return 0;
    for (uint32_t i = 0; i < count; i++) {
        unsigned char *c = ctrls + i * 16;
        uint32_t id = rd32(c + 0);
        uint32_t val = rd32(c + 4);
        unsigned char *ptr = (unsigned char *)(uintptr_t)rd32(c + 12);
        if (!is_set && id == 0xa40014) {
            if (ptr)
                mfc_fill_desc_reply(m, ptr);
            mlog("mockdev: G_EXT_CTRLS 0xa40014 desc idx=%d seq=%u",
                 m->last_dq_idx, m->desc_seq);
            continue;
        }
        if (is_set && id == 0xa40001) {
            uint32_t n = val && val <= 0x30 ? val : 0x30;
            if (ptr)
                memcpy(m->parseinfo, ptr, n);
            m->cap_w = rd32(m->parseinfo + 8);
            m->cap_h = rd32(m->parseinfo + 12);
            m->pending_video_info = 1;
            mlog("mockdev: S_EXT_CTRLS parseinfo w=%u h=%u", m->cap_w,
                 m->cap_h);
            continue;
        }
        if (is_set && id == 0xa40003) {
            uint32_t n = val;
            if (n > sizeof m->blob_extra)
                n = sizeof m->blob_extra;
            if (ptr && n)
                memcpy(m->blob_extra, ptr, n);
            m->blob_extra_len = n;
            continue;
        }
        if (!is_set && id == 0xa40004) {
            if (ptr)
                memcpy(ptr, m->blob_a40004, sizeof m->blob_a40004);
            continue;
        }
        if (!is_set && id == 0xa40009) {
            if (ptr) {
                memset(ptr, 0, 0x30);
                wr32(ptr + 0, m->cap_w ? m->cap_w : 1920);
                wr32(ptr + 4, m->cap_h ? m->cap_h : 1080);
                wr32(ptr + 12, 1);
                wr32(ptr + 16, 300);
            }
            continue;
        }
        if (!is_set && id == 0xa4001f) {
            /* CAPTURE_DONE queue entry (ndp_event_queue_remove):
             * [0]=4 entry type, [2]=status (byte checked 2..5 by
             * component), [7]@+28 = payload size (gstomx stores it
             * and gates port fill on nonzero), payload at +32. */
            static uint32_t st_count;
            if (++st_count <= 5 || st_count % 500 == 0)
                mlog("mockdev: G_EXT_CTRLS 0xa4001f #%u val=%u", st_count,
                     val);
            if (ptr) {
                memset(ptr, 0, 0xa8);
                wr32(ptr + 0, 4);
                wr32(ptr + 8, 2);
                wr32(ptr + 28, 0x10);
            }
            continue;
        }
        if (!is_set && id == 0xa41009) {
            if (ptr) {
                memset(ptr, 0, 0x18);
                ptr[8] = 2;
            }
            continue;
        }
        if (!is_set && id == 0xa41002) {
            if (ptr) {
                memcpy(ptr, m->blob_a41002, sizeof m->blob_a41002);
                wr32(ptr + 0, m->cap_w ? m->cap_w : 1920);
                wr32(ptr + 4, m->cap_h ? m->cap_h : 1080);
            }
            continue;
        }
        if (is_set && id == 0xa41011) {
            continue; /* blob sink, ack */
        }
        if (is_set && id == 0xa40015) {
            m->dimension = val;
            continue;
        }
        if (is_set && id == 0x991201) {
            m->scalar_991201 = val;
            continue;
        }
        if (!is_set && id == 0xa40015) {
            wr32(c + 4, m->dimension);
            continue;
        }
        if (!is_set && id == 0x991201) {
            wr32(c + 4, m->scalar_991201);
            continue;
        }
        /* generic scalar */
        if (!is_set)
            wr32(c + 4, 0);
        mlog("mockdev: %s_EXT_CTRLS id=%#x val=%u (generic)",
             is_set ? "S" : "G", id, val);
    }
    return 0;
}

static int mfc_ioctl(int fd, struct mfc_state *m, unsigned long req,
                     void *arg)
{
    unsigned nr = (unsigned)(req & 0xff);
    unsigned type = (unsigned)((req >> 8) & 0xff);
    if (type != 'V') {
        mlog("mockdev: mfc ioctl non-V cmd=%#lx (ack)", req);
        return 0;
    }
    switch (nr) {
    case 0: { /* QUERYCAP */
        if (!arg)
            return 0;
        unsigned char *cap = arg;
        memset(cap, 0, 104);
        memcpy(cap + 0, "ntkmfc", 7);
        memcpy(cap + 16, "Novatek MFC (mock)", 19);
        memcpy(cap + 48, "platform:mock", 14);
        wr32(cap + 84, 0x1u | 0x2u | 0x4000000u); /* CAP|OUT|STREAMING */
        return 0;
    }
    case 2: { /* ENUM_FMT */
        unsigned char *f = arg;
        if (!f || rd32(f + 0) != 0) {
            errno = EINVAL;
            return -1;
        }
        uint32_t t = rd32(f + 4);
        memset(f, 0, 56);
        wr32(f + 4, t);
        wr32(f + 44, t == 2 ? 0x34363248u /* H264 */ : 0x30323449u /* I420 */);
        memcpy(f + 12, t == 2 ? "H264 ES" : "I420 planar", t == 2 ? 8 : 12);
        return 0;
    }
    case 4:   /* G_FMT */
    case 5: { /* S_FMT */
        unsigned char *fmt = arg;
        if (!fmt)
            return 0;
        uint32_t t = rd32(fmt + 0);
        uint32_t *wp = t == 2 ? &m->out_w : &m->cap_w;
        uint32_t *hp = t == 2 ? &m->out_h : &m->cap_h;
        uint32_t *pp = t == 2 ? &m->out_pixfmt : &m->cap_pixfmt;
        if (nr == 5) {
            *wp = rd32(fmt + 4);
            *hp = rd32(fmt + 8);
            *pp = rd32(fmt + 12);
        }
        if (!*wp)
            *wp = 1920;
        if (!*hp)
            *hp = 1080;
        if (!*pp)
            *pp = t == 2 ? 0x34363248u : 0x30323449u;
        wr32(fmt + 4, *wp);
        wr32(fmt + 8, *hp);
        wr32(fmt + 12, *pp);
        wr32(fmt + 16, 0); /* field */
        wr32(fmt + 20, mfc_stride(*wp));
        wr32(fmt + 24, mfc_stride(*wp) * (*hp) * 3 / 2);
        return 0;
    }
    case 8: { /* REQBUFS */
        unsigned char *rb = arg;
        uint32_t want = rd32(rb + 0);
        wr32(rb + 0, want && want < MFC_NBUF ? want : MFC_NBUF);
        return 0;
    }
    case 9: { /* QUERYBUF */
        unsigned char *b = arg;
        uint32_t idx = rd32(b + 0);
        wr32(b + 52, mfc_phys_y((int)(idx % MFC_NBUF)));
        wr32(b + 56, mfc_frame_size(m));
        wr32(b + 48, 1);
        return 0;
    }
    case 15: /* QBUF */
        return mfc_qbuf(m, arg);
    case 16: { /* EXPBUF */
        unsigned char *eb = arg;
        int *outfd = (int *)(eb + 8);
        int dupfd = (int)syscall(SYS_fcntl, fd, F_DUPFD_CLOEXEC, 0);
        if (dupfd < 0)
            return -1;
        *outfd = dupfd;
        return 0;
    }
    case 17: /* DQBUF */
        return mfc_dqbuf(fd, m, arg);
    case 18: /* STREAMON */
        m->streaming = 1;
        mlog("mockdev: STREAMON type=%p", arg ? (void *)(uintptr_t)rd32(arg) : NULL);
        return 0;
    case 19: /* STREAMOFF */
        m->streaming = 0;
        mlog("mockdev: STREAMOFF");
        return 0;
    case 21: { /* G_PARM */
        unsigned char *p = arg;
        if (p) {
            wr32(p + 12, 1);  /* timeperframe.num */
            wr32(p + 16, 30); /* timeperframe.den */
        }
        return 0;
    }
    case 22: /* S_PARM */
        return 0;
    case 27: /* G_CTRL */
        return mfc_ctrl(m, arg, 0);
    case 28: /* S_CTRL */
        return mfc_ctrl(m, arg, 1);
    case 71: /* G_EXT_CTRLS */
        return mfc_ext_ctrls(m, arg, 0);
    case 72: /* S_EXT_CTRLS */
        return mfc_ext_ctrls(m, arg, 1);
    case 74: { /* ENUM_FRAMESIZES */
        unsigned char *e = arg;
        if (!e || rd32(e + 0) != 0) {
            errno = EINVAL;
            return -1;
        }
        memset(e, 0, 64);
        wr32(e + 8, 1); /* DISCRETE */
        wr32(e + 12, m->cap_w ? m->cap_w : 1920);
        wr32(e + 16, m->cap_h ? m->cap_h : 1080);
        return 0;
    }
    case 75: { /* ENUM_FRAMEINTERVALS */
        unsigned char *e = arg;
        if (!e || rd32(e + 0) != 0) {
            errno = EINVAL;
            return -1;
        }
        memset(e, 0, 64);
        wr32(e + 16, 1); /* DISCRETE at type offset in frmivalenum */
        wr32(e + 20, 1);
        wr32(e + 24, 30);
        return 0;
    }
    case 89: { /* DQEVENT: v4l2_event 128B; type@0 pending@4 seq@8 */
        static uint32_t ev_count;
        if (m->pending_video_info && arg) {
            /* VIDEO_INFO (type1): component stores w@+8 h@+24 and
             * raises BufferFlag on first receipt (port enable) */
            unsigned char *e = arg;
            memset(e, 0, 128);
            wr32(e + 0, 0x08000001u);
            wr32(e + 8, m->cap_w ? m->cap_w : 1920);
            wr32(e + 12, m->cap_h ? m->cap_h : 1080);
            m->pending_video_info = 0;
            mlog("mockdev: DQEVENT -> VIDEO_INFO %ux%u",
                 rd32(e + 8), rd32(e + 12));
            return 0;
        }
        if (m->pending_events > 0 && arg) {
            unsigned char *e = arg;
            m->pending_events--;
            /* decode of one queued ES completes with this event:
             * its frame becomes available and the ES buffer can be
             * reclaimed via DQBUF type2 (kernel dq-es path) */
            if (m->frames_produced < m->es_total)
                m->frames_produced++;
            memset(e, 0, 128);
            /* Frame-ready event: type 0x08000006 makes the component
             * fetch ctrl 0xa4001f and raise vendor event 0x7f000002
             * (type 0x08000007 instead maps seq byte 2..5 to
             * OMX_EventError codes 0x90000011..14 in gstomx). */
            wr32(e + 0, 0x08000006u);
            wr32(e + 8, 2);
            m->event_seq++;
            wr32(e + 12, (uint32_t)(m->pts_us / 1000000u));
            wr32(e + 16, (uint32_t)(m->pts_us % 1000000u));
            if (++ev_count <= 3 || ev_count % 500 == 0)
                mlog("mockdev: DQEVENT -> type 0x08000006 #%u", ev_count);
            return 0;
        }
        if (++ev_count <= 3)
            mlog("mockdev: DQEVENT -> EAGAIN");
        errno = EAGAIN;
        return -1;
    }
    case 90: /* subscribe (custom 32B) */
    case 91: /* unsubscribe */
        return 0;
    default:
        mlog("mockdev: mfc ioctl nr=%u cmd=%#lx (ack)", nr, req);
        return 0;
    }
}

/* ---------- card0 handling ---------- */

#define MOCK_CRTC_ID 0x3f
#define MOCK_CONN_ID 0x40
#define MOCK_ENC_ID 0x41
#define MOCK_FB_ID 0x50
#define MOCK_PLANE_ID 0x37

static void mock_fill_mode(unsigned char *m)
{
    /* Vendor libdrm drmModeModeInfo (68B): clock u32, then u16
     * timings, vrefresh/flags/type u32, name[32]. */
    memset(m, 0, 68);
    wr32(m + 0, 148500);                              /* clock kHz */
    *(uint16_t *)(m + 4) = 1920;                      /* hdisplay */
    *(uint16_t *)(m + 6) = 2008;                      /* hsync_start */
    *(uint16_t *)(m + 8) = 2052;                      /* hsync_end */
    *(uint16_t *)(m + 10) = 2200;                     /* htotal */
    *(uint16_t *)(m + 12) = 0;                        /* hskew */
    *(uint16_t *)(m + 14) = 1080;                     /* vdisplay */
    *(uint16_t *)(m + 16) = 1084;                     /* vsync_start */
    *(uint16_t *)(m + 18) = 1089;                     /* vsync_end */
    *(uint16_t *)(m + 20) = 1125;                     /* vtotal */
    *(uint16_t *)(m + 22) = 0;                        /* vscan */
    wr32(m + 24, 60);                                 /* vrefresh */
    wr32(m + 28, 6);                                  /* flags */
    wr32(m + 32, 0x48);                               /* type PREFERRED|DRIVER */
    memcpy(m + 36, "1920x1080", 10);
}

/* DirectFB Fusion device: ENTER ioctl 0x80100000 takes a >=16B
 * struct, world id returned at +8 (libfusion fusion_enter;
 * 0 = "Got no ID" failure). Report world 1. Others acked. */
static int fusion_ioctl(unsigned long req, void *arg)
{
    unsigned char *a = (unsigned char *)arg;
    mlog("mockdev: fusion ioctl req=%#lx", req);
    if (req == 0x80100000ul && a)
        wr32(a + 8, 1); /* world id */
    /* Fusion refcount ioctls (libfusion fusion_ref_up/down/stat):
     * arg is the ref struct itself; count at +0x40. STAT must
     * report nonzero while refs exist (get_primary_region
     * treats 0 as UNAVAILABLE). */
    if (a &&
        (req == 0x40040301ul || req == 0x40040302ul ||
         req == 0x40040303ul || req == 0x40040304ul ||
         req == 0x40040308ul)) {
        uint32_t c = rd32(a + 0x40);
        if (req == 0x40040308ul) {
            /* fusion_ref_stat returns the count AS the ioctl
             * return value (libfusion copies it to *out). */
            if (c == 0) {
                c = 1;
                wr32(a + 0x40, c);
            }
            mlog("mockdev: fusion ref STAT -> count=%u", c);
            return (int)c;
        } else if (req == 0x40040301ul || req == 0x40040302ul) {
            wr32(a + 0x40, c + 1);
        } else if (c > 0) {
            wr32(a + 0x40, c - 1);
        }
        mlog("mockdev: fusion ref ioctl req=%#lx count=%u", req,
             rd32(a + 0x40));
        return 0;
    }
    if (req == 0x80040008ul && a) {
        /* FUSION_GET_WORLD_BASE (4B out): libfusion mmaps every
         * pool at base + world*(pagesize+page_align(0x5a0)) with
         * MAP_FIXED and checks the exact address. Stock kernel
         * returns its arena VA; pick a fixed free guest window. */
        wr32(a + 0, 0x60000000u);
        return 0;
    }
    /* Pool allocation ioctls (libfusion fusion_shm_pool_create /
     * _attach): 0x400c0700 (12B: size@0 in, id@4 out),
     * 0x400c0701 (12B: id in, VA out — create view VA@0/id@4,
     * attach view id@0/VA@4; write VA at +0,+4,+8 to cover both),
     * 0x40200003 permissions (ack). VA window: 16MB stride per
     * pool above the world-root area. Called under g_lock. */
    {
        static uint32_t next_id;
        static uint32_t va_by_id[64];
        if (req == 0x400c0700ul && a) {
            uint32_t id = next_id++;
            if (id >= 64)
                id = 63;
            va_by_id[id] = 0x61000000u + id * 0x01000000u;
            wr32(a + 4, id);
            wr32(a + 8, va_by_id[id]); /* VA out (hint for init_heap) */
            mlog("mockdev: fusion poolalloc size=%u -> id=%u va=%#x",
                 rd32(a + 0), id, va_by_id[id]);
            return 0;
        }
        if (req == 0x400c0701ul && a) {
            /* id@+0 in both create and attach views; VA out at
             * +4 (attach) — create takes its hint from the
             * 0x400c0700 reply +8 instead. Preserve id at +0. */
            uint32_t id = rd32(a + 0);
            if (id >= 64)
                id = 63;
            uint32_t va = va_by_id[id];
            if (!va)
                va = va_by_id[id] = 0x61000000u + id * 0x01000000u;
            wr32(a + 4, va);
            wr32(a + 8, va);
            mlog("mockdev: fusion pooladdr id=%u -> va=%#x", id, va);
            return 0;
        }
    }
    return 0;
}

/* Generic video/i2c/gpio node: ack every ioctl (rc=0) so caller
 * init sequences proceed; log the request number for firmware
 * follow-up. VIDIOC_QUERYCAP gets a minimal filled struct. */
static int generic_ioctl(unsigned long req, void *arg)
{
    unsigned char *a = (unsigned char *)arg;
    mlog("mockdev: generic ioctl req=%#lx", req);
    if (req == 0x40108003ul && a) {
        /* Mali KBASE GET_GPUPROPERTIES (16B arg: ptr@0, pad@4,
         * size@8): two-pass; pass1 (ptr NULL) returns the size,
         * pass2 fills a TLV blob. DDK check (libmali
         * FUN_4780abc8) needs props word0=0x7000 (!=0x6956,
         * >0xfff, (mask 0xffff0000 & word0<<16)==0x70000000),
         * u16@+6==1, u16@+8==1, u16@+4<16 (status, stays 0).
         * Blob entries measured from the libmali parser:
         * hdr=(id<<2)|type; type2=u32(8B), type1=u16(6B). */
        static const unsigned char blob[] = {
            0x06, 0x00, 0x00, 0x00, 0x00, 0x70, 0x00, 0x00, /* id1 u32 0x7000 */
            0x0d, 0x00, 0x00, 0x00, 0x01, 0x00,             /* id3 u16 1 */
            0x11, 0x00, 0x00, 0x00, 0x01, 0x00,             /* id4 u16 1 */
        };
        uint64_t ptr = 0;
        memcpy(&ptr, a + 0, 8);
        wr32(a + 8, (uint32_t)sizeof blob);
        if (ptr)
            memcpy((void *)(uintptr_t)ptr, blob, sizeof blob);
        mlog("mockdev: mali GPUPROPERTIES ptr=%#llx size=%zu",
             (unsigned long long)ptr, sizeof blob);
        return (int)sizeof blob;
    }
    if (req == 0x80685600ul && a) { /* VIDIOC_QUERYCAP */
        memset(a, 0, 104);
        memcpy(a + 0, "oa-mockdev", 11);        /* driver[16] */
        memcpy(a + 16, "mock video", 11);       /* card[32] */
        memcpy(a + 48, "mock:0", 7);            /* bus_info[32] */
        wr32(a + 80, 0x00010000u);              /* version */
        wr32(a + 84, 0x05000001u);              /* capabilities */
        wr32(a + 88, 0x05000001u);              /* device_caps */
    }
    return 0;
}

static int card0_drm_ioctl(struct mockfd *mf, unsigned long req, void *arg)
{
    unsigned nr = (unsigned)(req & 0xff);
    unsigned type = (unsigned)((req >> 8) & 0xff);
    (void)mf;
    if (type != 'd' || !arg)
        return -2;
    unsigned char *a = arg;
    static uint32_t gem_next_handle = 100;
    switch (nr) {
    case 0x40: { /* NDAL GEM alloc (HAL_AllocBuffer, 16B):
                * size@0 in, phys@8 out, handle@12 out */
        uint32_t h = gem_next_handle++;
        wr32(a + 8, 0x70000000u + (h - 100) * 0x100000u);
        wr32(a + 12, h);
        mlog("mockdev: DRM GEM_ALLOC size=%u -> handle=%u phys=%#x",
             rd32(a + 0), h, rd32(a + 8));
        return 0;
    }
    case 0x09: /* NDAL GEM free (_FreeGemBuffer): handle@0 */
        mlog("mockdev: DRM GEM_FREE handle=%u", rd32(a + 0));
        return 0;
    case 0x0a: /* NDAL GEM name (HAL_Handle2IPCName): handle@0 in, name@4 out */
        wr32(a + 4, rd32(a + 0));
        return 0;
    case 0xb3: { /* NDAL GEM map offset (HAL_Handle2VirAdr, 16B):
                * handle@0 in, u64 offset@8 out */
        uint32_t h = rd32(a + 0);
        uint64_t off = (uint64_t)(h - 100) * 0x100000ull;
        memcpy(a + 8, &off, 8);
        mlog("mockdev: DRM GEM_MAP_OFF handle=%u -> off=%#llx", h,
             (unsigned long long)off);
        return 0;
    }
    case 0x0b: { /* NDAL GEM by-name (HAL_IPCName2Handle, 16B):
                * name@0 in, handle@4 out, u64 size@8 out */
        static uint32_t by_name[256];
        uint32_t name = rd32(a + 0);
        uint32_t slot = name & 0xffu;
        if (!by_name[slot])
            by_name[slot] = gem_next_handle++;
        wr32(a + 4, by_name[slot]);
        /* size: TDGA palette/layer buffers are <= 0x1000000;
         * callers re-derive exact sizes from their own allocs. */
        uint64_t sz = 0x1000000ull;
        memcpy(a + 8, &sz, 8);
        mlog("mockdev: DRM GEM_BYNAME name=%u -> handle=%u",
             name, by_name[slot]);
        return 0;
    }
    case 0x0c: /* DRM_IOCTL_GET_CAP: u64 value at +8 */
        mlog("mockdev: DRM GET_CAP cap=%llu", (unsigned long long)rd32(a));
        *(uint64_t *)(a + 8) = 1;
        return 0;
    case 0xa0: { /* MODE_GETRESOURCES (64B, vendor libdrm layout):
                  * u64 ptrs@0,8,16,24; counts@32,36,40,44; ids@48..60 */
        uint64_t p64;
        memcpy(&p64, a + 0, 8);
        mlog("mockdev: DRM GETRESOURCES fbs_ptr=%#llx",
             (unsigned long long)p64);
        if (p64 == 0) { /* pass1: counts + ids */
            wr32(a + 32, 1); /* count_fbs */
            wr32(a + 36, 1); /* count_crtcs */
            wr32(a + 40, 1); /* count_connectors */
            wr32(a + 44, 1); /* count_encoders */
            wr32(a + 48, MOCK_FB_ID);
            wr32(a + 52, MOCK_CRTC_ID);
            wr32(a + 56, MOCK_CONN_ID);
            wr32(a + 60, MOCK_PLANE_ID);
            return 0;
        }
        uint32_t *fbs = (uint32_t *)(uintptr_t)p64;
        memcpy(&p64, a + 8, 8);
        uint32_t *crtcs = (uint32_t *)(uintptr_t)p64;
        memcpy(&p64, a + 16, 8);
        uint32_t *conns = (uint32_t *)(uintptr_t)p64;
        memcpy(&p64, a + 24, 8);
        uint32_t *encs = (uint32_t *)(uintptr_t)p64;
        if (fbs)
            fbs[0] = MOCK_FB_ID;
        if (crtcs)
            crtcs[0] = MOCK_CRTC_ID;
        if (conns)
            conns[0] = MOCK_CONN_ID;
        if (encs)
            encs[0] = MOCK_ENC_ID;
        wr32(a + 48, MOCK_FB_ID);
        wr32(a + 52, MOCK_CRTC_ID);
        wr32(a + 56, MOCK_CONN_ID);
        wr32(a + 60, MOCK_PLANE_ID);
        return 0;
    }
    case 0xa1: { /* MODE_GETCRTC (104B): set@0 id@4 fb@8 x@12 y@16
                  * gamma@20 valid@24 pad@28 mode@32 (68B) */
        mlog("mockdev: DRM GETCRTC id=%u", rd32(a + 4));
        wr32(a + 8, 0); /* fb_id */
        wr32(a + 12, 0);
        wr32(a + 16, 0);
        wr32(a + 20, 0); /* gamma_size */
        wr32(a + 24, 1); /* mode_valid */
        mock_fill_mode(a + 32);
        return 0;
    }
    case 0xa6: /* MODE_GETENCODER (20B, vendor libdrm layout):
                * id@0 (in/out), crtc_id@4, possible_crtcs@8,
                * possible_clones@12, pad@16 */
        mlog("mockdev: DRM GETENCODER id=%u", rd32(a + 0));
        wr32(a + 4, MOCK_CRTC_ID);
        wr32(a + 8, 1); /* possible_crtcs bit0 */
        wr32(a + 12, 0); /* possible_clones */
        wr32(a + 16, 0);
        return 0;
    case 0xa5: /* MODE_SETGAMMA: ack */
        return 0;
    case 0xa7: { /* MODE_GETCONNECTOR (80B, vendor libdrm layout):
                  * ptrs props@0 modes@8 encs@16 vals@24 (u64);
                  * counts modes@32 encs@36 props@40; enc_id@44
                  * conn_id@48 connection@52 mm@56/60 subpix@64 type@68 */
        mlog("mockdev: DRM GETCONNECTOR id=%u", rd32(a + 48));
        uint64_t modes_ptr = 0, enc_ptr = 0;
        memcpy(&modes_ptr, a + 8, 8);
        memcpy(&enc_ptr, a + 16, 8);
        wr32(a + 32, 1); /* count_modes */
        wr32(a + 36, 1); /* count_encoders */
        wr32(a + 40, 0); /* count_props */
        wr32(a + 44, MOCK_ENC_ID);
        wr32(a + 52, 1);  /* connection: connected */
        wr32(a + 56, 0);  /* mm_width */
        wr32(a + 60, 0);  /* mm_height */
        wr32(a + 64, 0);  /* subpixel */
        wr32(a + 68, 11); /* connector_type HDMIA */
        wr32(a + 72, 0);  /* connector_type_id */
        if (enc_ptr) {
            uint32_t *encs = (uint32_t *)(uintptr_t)enc_ptr;
            encs[0] = MOCK_ENC_ID;
        }
        if (modes_ptr)
            mock_fill_mode((unsigned char *)(uintptr_t)modes_ptr);
        return 0;
    }
    case 0xb5: { /* MODE_GETPLANERESOURCES (16B, vendor libdrm):
                * ptr@0 (u64), count_planes@8 */
        uint64_t ptr = 0;
        memcpy(&ptr, a + 0, 8);
        mlog("mockdev: DRM GETPLANERESOURCES ptr=%#llx",
             (unsigned long long)ptr);
        wr32(a + 8, 1);
        if (ptr)
            ((uint32_t *)(uintptr_t)ptr)[0] = MOCK_PLANE_ID;
        return 0;
    }
    case 0xb6: { /* MODE_GETPLANE: id@0 crtc@4 fb@8 poss@12 gamma@16 count@20 formats@24 */
        uint64_t ptr = 0;
        memcpy(&ptr, a + 24, 8);
        wr32(a + 0, MOCK_PLANE_ID);
        wr32(a + 4, MOCK_CRTC_ID);
        wr32(a + 8, 0);
        wr32(a + 12, 1);
        wr32(a + 16, 0);
        wr32(a + 20, 1);
        if (ptr)
            ((uint32_t *)(uintptr_t)ptr)[0] = 0x30323449u; /* I420 */
        return 0;
    }
    case 0xb8: /* MODE_ADDFB2: fb_id out at +0 */
        wr32(a + 0, MOCK_FB_ID);
        return 0;
    case 0xaf: /* MODE_RMFB (vendor nr 0xaf) */
        return 0;
    case 0xb9: { /* MODE_OBJ_GETPROPERTIES (32B): props_ptr@0 (u64),
                * values_ptr@8 (u64), count@16, obj_id@20, obj_type@24.
                * One property: id=1 "plane_type" value 0. */
        uint64_t pprops = 0, pvals = 0;
        memcpy(&pprops, a + 0, 8);
        memcpy(&pvals, a + 8, 8);
        mlog("mockdev: DRM OBJ_GETPROPERTIES obj=%u type=%#x",
             rd32(a + 20), rd32(a + 24));
        wr32(a + 16, 1); /* count_props */
        if (pprops)
            ((uint32_t *)(uintptr_t)pprops)[0] = 1;
        if (pvals) {
            uint64_t *v = (uint64_t *)(uintptr_t)pvals;
            v[0] = 0; /* plane_type */
        }
        return 0;
    }
    case 0xaa: { /* MODE_GETPROPERTY (64B): values@0 (u64), enums@8,
                * prop_id@16, flags@20, name[32]@24, count_values@56,
                * count_enums@60 */
        uint64_t pvals = 0;
        memcpy(&pvals, a + 0, 8);
        mlog("mockdev: DRM GETPROPERTY id=%u", rd32(a + 16));
        wr32(a + 20, 0); /* flags */
        memset(a + 24, 0, 32);
        if (rd32(a + 16) == 1)
            memcpy(a + 24, "plane_type", 11);
        wr32(a + 56, 1); /* count_values */
        wr32(a + 60, 0); /* count_enums */
        if (pvals) {
            uint64_t *v = (uint64_t *)(uintptr_t)pvals;
            v[0] = 0; /* plane_type */
        }
        return 0;
    }
    default:
        return -2;
    }
}

static int card0_ioctl(struct mockfd *mf, unsigned long req, void *arg)
{
    int drc = card0_drm_ioctl(mf, req, arg);
    if (drc != -2)
        return drc;
    if (req == 0xc1a46451ul && arg) {
        const unsigned char *d = arg;
        mlog("mockdev: card0 DP_SOURCE plane=%#x type=%u fmt=%u %ux%u "
             "id=%u stride=%u phys=%#x/%#x/%#x",
             rd32(d + 4), rd32(d + 0), rd32(d + 8), rd32(d + 12),
             rd32(d + 16), rd32(d + 48), rd32(d + 76), rd32(d + 112),
             rd32(d + 116), rd32(d + 120));
        return 0;
    }
    if (req == 0xc03064b7ul && arg) {
        /* pfGetCRCResult1: kernel writes result back into word0 */
        wr32(arg, 0);
        return 0;
    }
    if (req == 0xc00c6455ul && arg) {
        mlog("mockdev: card0 SET_ONOFF plane=%#x on=%u", rd32(arg),
             rd32((unsigned char *)arg + 4));
        return 0;
    }
    mlog("mockdev: card0 ioctl cmd=%#lx (ack)", req);
    return 0;
}

/* oa-dummap / oa-viu kernel-module contract mocks (thin owner ABI). */
static int dummap_ioctl(unsigned long req, void *arg)
{
    if (req == OA_DUMMAP_IOC_PHYS && arg) {
        struct oa_dummap_phys *p = arg;
        p->phys = 0x20000000u + ((p->handle & 0x1fu) << 20);
        p->size = 4u << 20;
        mlog("mockdev: oa-dummap PHYS drm_fd=%u handle=%u -> phys=%#x",
             p->drm_fd, p->handle, p->phys);
        return 0;
    }
    mlog("mockdev: oa-dummap ioctl cmd=%#lx (ack)", req);
    return 0;
}

static int viu_ioctl(unsigned long req, void *arg)
{
    switch (req) {
    case OA_VIU_IOC_INFO:
        if (arg) {
            struct oa_viu_info *i = arg;
            memset(i, 0, sizeof *i);
            i->magic = OA_VIU_MAGIC;
            i->version = OA_VIU_VERSION;
            i->change_input_addr = 0x1000;
            i->get_connect_addr = 0x2000;
            i->get_dp_desc_addr = 0x3000;
            i->set_dp_source_addr = 0x4000;
            i->connect_info_addr = 0x5000;
        }
        mlog("mockdev: oa-viu INFO");
        return 0;
    case OA_VIU_IOC_GET_CONN:
        if (arg)
            memset(arg, 0, sizeof(struct oa_viu_conn));
        mlog("mockdev: oa-viu GET_CONN");
        return 0;
    case OA_VIU_IOC_SET_CONN:
        mlog("mockdev: oa-viu SET_CONN");
        return 0;
    case OA_VIU_IOC_GET_DESC:
        if (arg) {
            struct oa_viu_desc *d = arg;
            memset(d->desc, 0, sizeof d->desc);
            ((uint32_t *)(void *)d->desc)[0x68] = 0x1234abcd;
        }
        mlog("mockdev: oa-viu GET_DESC");
        return 0;
    case OA_VIU_IOC_SET_DP_SOURCE:
        if (arg) {
            struct oa_viu_dp_source *s = arg;
            const uint32_t *w = (const uint32_t *)(const void *)s->desc;
            mlog("mockdev: oa-viu SET_DP_SOURCE path=%u w0=%#x plane=%#x",
                 s->path, w[0], w[1]);
        }
        return 0;
    case OA_VIU_IOC_CHANGE_INPUT:
        if (arg) {
            struct oa_viu_change *c = arg;
            mlog("mockdev: oa-viu CHANGE_INPUT path=%d source=%d",
                 c->path, c->source);
            c->rc = 1;
        }
        return 0;
    default:
        return -2;
    }
}

/* ---------- fb handling ---------- */

static int fb_ioctl(struct mockfd *mf, unsigned long req, void *arg)
{
    /* FBIOGET_VSCREENINFO 0x4600, FBIOPUT_VSCREENINFO 0x4601,
     * FBIOGET_FSCREENINFO 0x4602, FBIOPAN_DISPLAY 0x4606 */
    if (req == 0x4600ul && arg) {
        unsigned char *v = arg;
        memset(v, 0, 160);
        wr32(v + 0, 1920);
        wr32(v + 4, 1080);
        wr32(v + 8, 1920);
        wr32(v + 12, mf->fb_h);
        wr32(v + 24, 32); /* bits_per_pixel */
        /* BGRA bitfields (TV framebuffers are B,G,R,A bytes):
         * TDGA nvtga_osd_convert_var_to_pixelformat returns
         * DSPF_ARGB (0x418c04) only for red.offset=16,
         * green.offset=8, blue.offset=0, transp.offset=24,
         * all lengths 8 (recovered from the converter). */
        wr32(v + 32, 16); /* red.offset */
        wr32(v + 36, 8);  /* red.length */
        wr32(v + 44, 8);  /* green.offset */
        wr32(v + 48, 8);  /* green.length */
        wr32(v + 56, 0);  /* blue.offset */
        wr32(v + 60, 8);  /* blue.length */
        wr32(v + 68, 24); /* transp.offset */
        wr32(v + 72, 8);  /* transp.length */
        mlog("mockdev: FBIOGET_VSCREENINFO fb_h=%u", mf->fb_h);
        return 0;
    }
    if (req == 0x4602ul && arg) {
        unsigned char *f = arg;
        memset(f, 0, 56);
        memcpy(f, "mockfb", 7);
        wr32(f + 16, 0x70000000u); /* smem_start phys */
        wr32(f + 20, mf->fb_len);
        wr32(f + 32, 2); /* TRUECOLOR */
        wr32(f + 48, 1920 * 4);
        mlog("mockdev: FBIOGET_FSCREENINFO smem_len=%u", mf->fb_len);
        return 0;
    }
    if (req == 0x4606ul && arg) {
        mlog("mockdev: FBIOPAN yoffset=%u", rd32((unsigned char *)arg + 20));
        return 0;
    }
    /* TDGA layer ioctls (NVTGA_OSD_SetRegion): GET 0x8020c86c
     * returns current w/h at +8/+12 of a 32B struct; SET
     * 0x4020c86b stores from +8/+12. Others acked. */
    if (req == 0x8020c86cul && arg) {
        unsigned char *a = arg;
        if (!mf->layer_w) {
            mf->layer_w = 1920;
            mf->layer_h = 1080;
        }
        wr32(a + 8, mf->layer_w);
        wr32(a + 12, mf->layer_h);
        mlog("mockdev: TDGA GET_LAYER_INFO -> %ux%u", mf->layer_w,
             mf->layer_h);
        return 0;
    }
    if (req == 0x4020c86bul && arg) {
        unsigned char *a = arg;
        mf->layer_w = rd32(a + 8);
        mf->layer_h = rd32(a + 12);
        mlog("mockdev: TDGA SET_LAYER_INFO %ux%u", mf->layer_w, mf->layer_h);
        return 0;
    }
    mlog("mockdev: fb ioctl req=%#lx (ack)", req);
    return 0;
}

/* ---------- interposers ---------- */

typedef int (*open_fn)(const char *, int, ...);
typedef int (*openat_fn)(int, const char *, int, ...);
typedef int (*ioctl_fn)(int, unsigned long, ...);
typedef int (*close_fn)(int);
typedef int (*dup_fn)(int);
typedef int (*dup2_fn)(int, int);

static open_fn real_open_p;
static openat_fn real_openat_p;
static ioctl_fn real_ioctl_p;
static close_fn real_close_p;
static dup_fn real_dup_p;
static dup2_fn real_dup2_p;

/* dlsym returns void*; converting object pointer to function
 * pointer type is what -pedantic forbids, so go through memcpy. */
#define RESOLVE(var, name)                                                    \
    do {                                                                      \
        void *p_ = dlsym(RTLD_NEXT, (name));                                  \
        if (p_)                                                               \
            memcpy(&(var), &p_, sizeof(var));                                 \
    } while (0)

static void resolve_reals(void)
{
    if (!real_open_p)
        RESOLVE(real_open_p, "open");
    if (!real_openat_p)
        RESOLVE(real_openat_p, "openat");
    if (!real_ioctl_p)
        RESOLVE(real_ioctl_p, "ioctl");
    if (!real_close_p)
        RESOLVE(real_close_p, "close");
    if (!real_dup_p)
        RESOLVE(real_dup_p, "dup");
    if (!real_dup2_p)
        RESOLVE(real_dup2_p, "dup2");
}

static int mock_generic_fd(void);

/* fd is one of ours? (locks internally) */
static int mock_fd_ours(int fd)
{
    pthread_mutex_lock(&g_lock);
    struct mockfd *mf = fd_lookup(fd);
    int ours = mf && mf->kind == KIND_GENERIC;
    pthread_mutex_unlock(&g_lock);
    return ours;
}

/* AF_NETLINK socket (NDAL Hal_IfCmd mixer channel): qemu/host may
 * lack netlink proto 2 (EPROTONOSUPPORT), which aborts mixer init
 * and leaves the send buffer NULL. Return a fake fd; bind acked;
 * sendmsg drops; recvmsg idles with EAGAIN. */
/* Local socket-type spellings: including <sys/socket.h> makes its
 * __THROW prototypes pedantically incompatible with interposer
 * definitions under -Werror -pedantic. C linkage is by name, so
 * pointer-typedef spellings are ABI-identical. */
#ifndef AF_NETLINK
#define AF_NETLINK 16
#endif
struct mock_sockaddr_nl {
    uint16_t nl_family;
    uint16_t nl_pad;
    uint32_t nl_pid;
    uint32_t nl_groups;
};
struct mock_iovec {
    void *iov_base;
    size_t iov_len;
};
struct mock_msghdr {
    void *msg_name;
    uint32_t msg_namelen;
    struct mock_iovec *msg_iov;
    size_t msg_iovlen;
    void *msg_control;
    size_t msg_controllen;
    int msg_flags;
};
typedef int (*socket_fn)(int, int, int);
typedef int (*bind_fn)(int, const void *, uint32_t);
typedef ssize_t (*sendmsg_fn)(int, const void *, int);
typedef ssize_t (*sendto_fn)(int, const void *, size_t, int,
                              const void *, uint32_t);
typedef ssize_t (*recvmsg_fn)(int, void *, int);
typedef ssize_t (*recvfrom_fn)(int, void *, size_t, int,
                                void *, uint32_t *);
typedef int (*getsockname_fn)(int, void *, uint32_t *);

static socket_fn real_socket_p;
static bind_fn real_bind_p;
static sendmsg_fn real_sendmsg_p;
static sendto_fn real_sendto_p;
static recvmsg_fn real_recvmsg_p;
static recvfrom_fn real_recvfrom_p;
static getsockname_fn real_getsockname_p;

int socket(int domain, int type, int protocol)
{
    if (!real_socket_p)
        RESOLVE(real_socket_p, "socket");
    if (mock_enabled() && domain == AF_NETLINK) {
        int fd = mock_generic_fd();
        if (fd < 0)
            return -1;
        struct mockfd mf;
        memset(&mf, 0, sizeof mf);
        pthread_mutex_lock(&g_lock);
        mf.kind = KIND_GENERIC;
        fd_register(fd, &mf);
        pthread_mutex_unlock(&g_lock);
        mlog("mockdev: socket AF_NETLINK proto=%d -> fd=%d", protocol, fd);
        return fd;
    }
    return real_socket_p(domain, type, protocol);
}

int bind(int fd, const void *addr, uint32_t len)
{
    if (!real_bind_p)
        RESOLVE(real_bind_p, "bind");
    if (mock_enabled() && mock_fd_ours(fd)) {
        mlog("mockdev: bind(netlink-mock fd=%d) ack", fd);
        (void)addr;
        (void)len;
        return 0;
    }
    return real_bind_p(fd, addr, len);
}

int getsockname(int fd, void *addr, uint32_t *len)
{
    if (!real_getsockname_p)
        RESOLVE(real_getsockname_p, "getsockname");
    if (mock_enabled() && mock_fd_ours(fd)) {
        if (addr && len && *len >= (uint32_t)sizeof(struct mock_sockaddr_nl)) {
            struct mock_sockaddr_nl *nl = (struct mock_sockaddr_nl *)addr;
            memset(nl, 0, sizeof *nl);
            nl->nl_family = AF_NETLINK;
            nl->nl_pid = (uint32_t)getpid();
            *len = (uint32_t)sizeof *nl;
        }
        return 0;
    }
    return real_getsockname_p(fd, addr, len);
}

static ssize_t mock_iov_len(const struct mock_iovec *iov, int iovcnt)
{
    ssize_t n = 0;
    for (int i = 0; i < iovcnt; i++)
        n += (ssize_t)iov[i].iov_len;
    return n;
}

ssize_t sendmsg(int fd, const void *msgv, int flags)
{
    if (!real_sendmsg_p)
        RESOLVE(real_sendmsg_p, "sendmsg");
    if (mock_enabled() && mock_fd_ours(fd)) {
        const struct mock_msghdr *msg = (const struct mock_msghdr *)msgv;
        ssize_t n = msg ? mock_iov_len(msg->msg_iov, (int)msg->msg_iovlen) : 0;
        mlog("mockdev: sendmsg(netlink-mock fd=%d) drop %zd bytes flags=%d",
             fd, n, flags);
        return n > 0 ? n : 1;
    }
    return real_sendmsg_p(fd, msgv, flags);
}

ssize_t sendto(int fd, const void *buf, size_t len, int flags,
               const void *dest, uint32_t alen)
{
    if (!real_sendto_p)
        RESOLVE(real_sendto_p, "sendto");
    if (mock_enabled() && mock_fd_ours(fd)) {
        mlog("mockdev: sendto(netlink-mock fd=%d) drop %zu bytes", fd, len);
        (void)buf;
        (void)flags;
        (void)dest;
        (void)alen;
        return (ssize_t)len;
    }
    return real_sendto_p(fd, buf, len, flags, dest, alen);
}

ssize_t recvmsg(int fd, void *msg, int flags)
{
    if (!real_recvmsg_p)
        RESOLVE(real_recvmsg_p, "recvmsg");
    if (mock_enabled() && mock_fd_ours(fd)) {
        usleep(50000);
        errno = EAGAIN;
        (void)msg;
        (void)flags;
        return -1;
    }
    return real_recvmsg_p(fd, msg, flags);
}

ssize_t recvfrom(int fd, void *buf, size_t len, int flags,
                 void *src, uint32_t *alen)
{
    if (!real_recvfrom_p)
        RESOLVE(real_recvfrom_p, "recvfrom");
    if (mock_enabled() && mock_fd_ours(fd)) {
        usleep(50000);
        errno = EAGAIN;
        (void)buf;
        (void)len;
        (void)flags;
        (void)src;
        (void)alen;
        return -1;
    }
    return real_recvfrom_p(fd, buf, len, flags, src, alen);
}

/* aurora ShareMem_Create: ftok("/dev/ntksys",100) then
 * shmget(key,352,...). /dev/ntksys is a kernel chardev on stock;
 * offline it does not exist so ftok fails and the OSD drv never
 * gets its fd/base. Return a fixed key for that path; the ctor
 * pre-creates the segment. */
#define MOCK_NTKSYS_KEY 0x6e747379 /* 'ntys' */
typedef key_t (*ftok_fn)(const char *, int);
static ftok_fn real_ftok_p;

key_t ftok(const char *path, int proj)
{
    if (!real_ftok_p)
        RESOLVE(real_ftok_p, "ftok");
    if (mock_enabled() && path && strcmp(path, "/dev/ntksys") == 0)
        return (key_t)MOCK_NTKSYS_KEY;
    return real_ftok_p(path, proj);
}

static void mock_create_ntksys_shm(void)
{
    int id = shmget((key_t)MOCK_NTKSYS_KEY, 352, IPC_CREAT | 0666);
    if (id < 0)
        return;
    void *p = shmat(id, NULL, 0);
    if (p == (void *)-1)
        return;
    memset(p, 0, 352);
    shmdt(p);
}

/* Generic device node (other /dev/videoNN, ntkiic/ntgpio, i2c-N,
 * ntkvplt): eventfd-backed so poll never reports ready; ioctls
 * are acked (see generic_ioctl). Aurora NULL-derefs when these
 * opens fail, so success matters more than semantics here. */
static int mock_generic_fd(void)
{
    return (int)syscall(SYS_eventfd2, 0u, 0u);
}

static int generic_is_mocked_path(const char *path)
{
    if (strncmp(path, "/dev/video", 10) == 0) {
        const char *p = path + 10;
        if (*p >= '1' && *p <= '9') {
            while (*p >= '0' && *p <= '9')
                p++;
            if (*p == '\0' && strcmp(path, "/dev/video10") != 0)
                return 1;
        }
        return 0;
    }
    if (strncmp(path, "/dev/i2c-", 9) == 0)
        return 1;
    if (strncmp(path, "/dev/nvt/", 9) == 0 ||
        strncmp(path, "/dev/ntktspu", 12) == 0 ||
        strncmp(path, "/dev/fusion", 11) == 0)
        return 1;
    return strcmp(path, "/dev/ntkiic0") == 0 ||
           strcmp(path, "/dev/nvt/ntkiic0") == 0 ||
           strcmp(path, "/dev/ntgpio") == 0 ||
           strcmp(path, "/dev/ntkvplt") == 0 ||
           strcmp(path, "/tmp/ntkvplt") == 0 ||
           strcmp(path, "/dev/ntkdriver") == 0 ||
           strcmp(path, "/dev/ndppq") == 0 ||
           strcmp(path, "/dev/mali0") == 0 ||
           strcmp(path, "/dev/mali") == 0 ||
           strcmp(path, "/dev/ntksys") == 0;
}

static int mock_open_common(const char *path, int flags)
{
    struct mockfd mf;
    memset(&mf, 0, sizeof mf);
    if (strcmp(path, "/dev/video10") == 0) {
        int fd = sys_memfd("oa-mockdev-video10");
        if (fd < 0)
            return -1;
        /* sparse backing covering all fake phys bases */
        off_t need = (off_t)MFC_PHYS_BASE +
                     (off_t)MFC_NBUF * MFC_PHYS_STRIDE + 0x2000000;
        if (ftruncate(fd, need) < 0)
            mlog("mockdev: video10 ftruncate: %s", strerror(errno));
        pthread_mutex_lock(&g_lock);
        struct mfc_state *m = calloc(1, sizeof *m);
        m->last_dq_idx = -1;
        mf.kind = KIND_MFC;
        mf.mfc = m;
        fd_register(fd, &mf);
        pthread_mutex_unlock(&g_lock);
        mlog("mockdev: open /dev/video10 -> fd=%d", fd);
        return fd;
    }
    if (strcmp(path, "/dev/dri/card0") == 0) {
        int fd = sys_memfd("oa-mockdev-card0");
        if (fd < 0)
            return -1;
        /* GEM buffers are mmap'd on this fd at handle offsets;
         * a 0-byte backing SIGBUSes on first touch. Sparse-extend
         * (cost-free until touched). */
        if (ftruncate(fd, (off_t)256 * 1024 * 1024) < 0)
            mlog("mockdev: card0 ftruncate: %s", strerror(errno));
        pthread_mutex_lock(&g_lock);
        mf.kind = KIND_CARD0;
        fd_register(fd, &mf);
        pthread_mutex_unlock(&g_lock);
        return fd;
    }
    if (strcmp(path, "/dev/fb0") == 0 || strcmp(path, "/dev/fb1") == 0 ||
        strcmp(path, "/dev/fb2") == 0) {
        uint32_t h = strcmp(path, "/dev/fb1") == 0 ? 2160 : 1080;
        uint32_t len = 1920u * h * 4u;
        int fd = sys_memfd("oa-mockdev-fb");
        if (fd < 0)
            return -1;
        if (ftruncate(fd, (off_t)len) < 0)
            mlog("mockdev: fb ftruncate: %s", strerror(errno));
        pthread_mutex_lock(&g_lock);
        mf.kind = KIND_FB;
        mf.fb_w = 1920;
        mf.fb_h = h;
        mf.fb_len = len;
        fd_register(fd, &mf);
        pthread_mutex_unlock(&g_lock);
        mlog("mockdev: open %s -> fd=%d len=%u", path, fd, len);
        (void)flags;
        return fd;
    }
    if (strcmp(path, "/dev/oa-viu") == 0) {
        int fd = mock_generic_fd();
        if (fd < 0)
            return -1;
        pthread_mutex_lock(&g_lock);
        mf.kind = KIND_VIU;
        fd_register(fd, &mf);
        pthread_mutex_unlock(&g_lock);
        mlog("mockdev: open /dev/oa-viu -> generic fd=%d", fd);
        (void)flags;
        return fd;
    }
    if (strcmp(path, "/dev/oa-dummap") == 0) {
        int fd = sys_memfd("oa-mockdev-dummap");
        if (fd < 0)
            return -1;
        if (ftruncate(fd, (off_t)64 * 1024 * 1024) < 0)
            mlog("mockdev: oa-dummap ftruncate: %s", strerror(errno));
        pthread_mutex_lock(&g_lock);
        mf.kind = KIND_DUMMAP;
        fd_register(fd, &mf);
        pthread_mutex_unlock(&g_lock);
        mlog("mockdev: open /dev/oa-dummap -> fd=%d", fd);
        (void)flags;
        return fd;
    }
    if (strncmp(path, "/dev/fusion", 11) == 0) {
        int fd = mock_generic_fd();
        if (fd < 0)
            return -1;
        pthread_mutex_lock(&g_lock);
        mf.kind = KIND_FUSION;
        fd_register(fd, &mf);
        pthread_mutex_unlock(&g_lock);
        mlog("mockdev: open %s -> fusion fd=%d", path, fd);
        (void)flags;
        return fd;
    }
    if (generic_is_mocked_path(path)) {
        int fd = mock_generic_fd();
        if (fd < 0)
            return -1;
        pthread_mutex_lock(&g_lock);
        mf.kind = KIND_GENERIC;
        fd_register(fd, &mf);
        pthread_mutex_unlock(&g_lock);
        mlog("mockdev: open %s -> generic fd=%d", path, fd);
        (void)flags;
        return fd;
    }
    return -2; /* not mocked */
}

int open(const char *path, int flags, ...)
{
    resolve_reals();
    mode_t mode = 0;
    if (flags & O_CREAT) {
        va_list ap;
        va_start(ap, flags);
        mode = va_arg(ap, mode_t);
        va_end(ap);
    }
    if (mock_enabled()) {
        int fd = mock_open_common(path, flags);
        if (fd != -2)
            return fd;
    }
    return real_open_p(path, flags, mode);
}

int open64(const char *path, int flags, ...)
{
    /* same body as open; glibc maps open64 here via version script */
    static open_fn real64;
    if (!real64)
        RESOLVE(real64, "open64");
    if (!real64)
        RESOLVE(real64, "open");
    mode_t mode = 0;
    if (flags & O_CREAT) {
        va_list ap;
        va_start(ap, flags);
        mode = va_arg(ap, mode_t);
        va_end(ap);
    }
    if (mock_enabled()) {
        int fd = mock_open_common(path, flags);
        if (fd != -2)
            return fd;
    }
    return real64(path, flags, mode);
}

int openat(int dirfd, const char *path, int flags, ...)
{
    resolve_reals();
    mode_t mode = 0;
    if (flags & O_CREAT) {
        va_list ap;
        va_start(ap, flags);
        mode = va_arg(ap, mode_t);
        va_end(ap);
    }
    if (mock_enabled() && path[0] == '/') {
        int fd = mock_open_common(path, flags);
        if (fd != -2)
            return fd;
    }
    return real_openat_p(dirfd, path, flags, mode);
}

typedef void *(*mmap_fn)(void *, size_t, int, int, int, off_t);
static mmap_fn real_mmap_p;

static void mock_resolve_mmap(void)
{
    if (!real_mmap_p) {
        void *p_ = dlsym(RTLD_NEXT, "mmap");
        if (p_)
            memcpy(&real_mmap_p, &p_, sizeof(real_mmap_p));
    }
}

/* libmali calls mmap64 (LFS) directly; alias to the mmap logic. */
void *mmap64(void *addr, size_t len, int prot, int flags, int fd,
             __off64_t off);

void *mmap(void *addr, size_t len, int prot, int flags, int fd, off_t off)
{
    if (!real_mmap_p)
        RESOLVE(real_mmap_p, "mmap");
    /* NB: no mlog() here — fopen inside mlog may itself call mmap,
     * recursing into this interposer. Resolved eagerly in ctor. */
    if (mock_enabled() && fd >= 0) {
        /* trylock: malloc inside a locked ioctl path may mmap;
         * blocking here would self-deadlock. */
        int anon = 0, dummap = 0;
        if (pthread_mutex_trylock(&g_lock) == 0) {
            struct mockfd *mf = fd_lookup(fd);
            anon = mf && (mf->kind == KIND_FUSION ||
                          mf->kind == KIND_GENERIC ||
                          mf->kind == KIND_VIU);
            dummap = mf && mf->kind == KIND_DUMMAP;
            pthread_mutex_unlock(&g_lock);
        }
        if (dummap)
            return real_mmap_p(addr, len, prot, flags, fd, 0);
        if (anon) {
            /* Fusion/V4L2-generic mmap on eventfd would EINVAL;
             * private anonymous memory satisfies the caller. */
            return real_mmap_p(NULL, len, prot, MAP_PRIVATE | MAP_ANONYMOUS,
                               -1, 0);
        }
        /* libfusion __shmalloc_init_heap/__shmalloc_join_heap
         * MAP_FIXED|MAP_SHARED-mmap pool files at unaligned hints
         * (reserved VA window + offset) and require the exact hint
         * back; the stock kernel rounds the address down silently,
         * modern kernels EINVAL. Emulate at the aligned base and
         * return the caller's exact address. (The SIGBUS seen with
         * this pattern under qemu turned out to be misaligned
         * LDRD/STRD in the caller, handled by mock_sigbus_fixup.) */
        if ((flags & MAP_FIXED) && !(flags & MAP_ANONYMOUS) && addr &&
            ((uintptr_t)addr & 0xffful) != 0) {
            void *base = (void *)((uintptr_t)addr & ~(uintptr_t)0xffful);
            size_t delta = (size_t)((uintptr_t)addr - (uintptr_t)base);
            struct stat st;
            if (fstat(fd, &st) == 0 && S_ISREG(st.st_mode)) {
                off_t need = off + (off_t)(len + delta);
                if (st.st_size < need) {
                    char procpath[64];
                    snprintf(procpath, sizeof procpath, "/proc/self/fd/%d",
                             fd);
                    long tfd = syscall(SYS_openat, AT_FDCWD, procpath,
                                       O_RDWR | O_LARGEFILE, 0);
                    if (tfd >= 0) {
                        (void)ftruncate((int)tfd, need);
                        syscall(SYS_close, (int)tfd);
                    } else {
                        (void)ftruncate(fd, need);
                    }
                }
            }
            void *r = real_mmap_p(base, len + delta, prot, flags, fd, off);
            {
                char linkbuf[256];
                struct stat st2;
                long sz = fstat(fd, &st2) == 0 ? (long)st2.st_size : -1;
                char fdpath[64];
                snprintf(fdpath, sizeof fdpath, "/proc/self/fd/%d", fd);
                long tl = syscall(SYS_readlinkat, AT_FDCWD, fdpath,
                                  linkbuf, sizeof linkbuf - 1);
                if (tl > 0)
                    linkbuf[tl] = '\0';
                else
                    snprintf(linkbuf, sizeof linkbuf, "?");
                mlog("mockdev: mmap-fixed-unaligned addr=%p len=%zu fd=%d "
                     "size=%ld target=%s -> %p",
                     addr, len, fd, sz, linkbuf, r);
            }
            return r == MAP_FAILED ? r : addr;
        }
    }
    return real_mmap_p(addr, len, prot, flags, fd, off);
}

/* Char-device presentation: libmali fstats /dev/mali0 and rejects
 * non-S_ISCHR fds ("Failed creating base context"). Our generic
 * fds are eventfds; patch stat results for mock fds/paths to
 * look like char devices. Scoped to GENERIC/FUSION kinds. */
typedef int (*fstat_fn)(int, struct stat *);
typedef int (*stat_fn)(const char *, struct stat *);
static fstat_fn real_fstat_p;
static int (*real_fstat64_p)(int, struct stat64 *);
static stat_fn real_stat_p;
static stat_fn real_lstat_p;

static void mock_patch_stat(struct stat *st)
{
    st->st_mode = (mode_t)(S_IFCHR | 0666);
    st->st_rdev = makedev(10, 0);
    st->st_nlink = 1;
    st->st_size = 0;
    st->st_blocks = 0;
    st->st_blksize = 4096;
}

static int mock_fd_is_generic(int fd)
{
    pthread_mutex_lock(&g_lock);
    struct mockfd *mf = fd_lookup(fd);
    int g = mf && (mf->kind == KIND_GENERIC || mf->kind == KIND_FUSION ||
                   mf->kind == KIND_VIU || mf->kind == KIND_DUMMAP);
    pthread_mutex_unlock(&g_lock);
    return g;
}

int fstat(int fd, struct stat *st)
{
    if (!real_fstat_p)
        RESOLVE(real_fstat_p, "fstat");
    int rc = real_fstat_p(fd, st);
    if (rc == 0 && mock_enabled() && mock_fd_is_generic(fd))
        mock_patch_stat(st);
    return rc;
}

int fstat64(int fd, struct stat64 *st)
{
    if (!real_fstat64_p)
        RESOLVE(real_fstat64_p, "fstat64");
    int rc = real_fstat64_p(fd, st);
    if (rc == 0 && mock_enabled() && mock_fd_is_generic(fd))
        mock_patch_stat((struct stat *)st);
    return rc;
}

static int mock_stat_common(const char *path, struct stat *st,
                            stat_fn realfn)
{
    int rc = realfn(path, st);
    if (rc != 0 && mock_enabled() && generic_is_mocked_path(path)) {
        memset(st, 0, sizeof *st);
        mock_patch_stat(st);
        return 0;
    }
    return rc;
}

int stat(const char *path, struct stat *st)
{
    if (!real_stat_p)
        RESOLVE(real_stat_p, "stat");
    return mock_stat_common(path, st, real_stat_p);
}

int lstat(const char *path, struct stat *st)
{
    if (!real_lstat_p)
        RESOLVE(real_lstat_p, "lstat");
    return mock_stat_common(path, st, real_lstat_p);
}

/* libmali calls __fxstat directly (PLT), bypassing fstat. */
typedef int (*fxstat_fn)(int, int, struct stat *);
typedef int (*xstat_fn)(int, const char *, struct stat *);
static fxstat_fn real_fxstat_p;
static xstat_fn real_xstat_p;
static xstat_fn real_lxstat_p;

int __fxstat(int ver, int fd, struct stat *st)
{
    if (!real_fxstat_p)
        RESOLVE(real_fxstat_p, "__fxstat");
    int rc = real_fxstat_p(ver, fd, st);
    if (rc == 0 && mock_enabled() && mock_fd_is_generic(fd))
        mock_patch_stat(st);
    return rc;
}

int __xstat(int ver, const char *path, struct stat *st)
{
    if (!real_xstat_p)
        RESOLVE(real_xstat_p, "__xstat");
    int rc = real_xstat_p(ver, path, st);
    if (rc != 0 && mock_enabled() && generic_is_mocked_path(path)) {
        memset(st, 0, sizeof *st);
        mock_patch_stat(st);
        return 0;
    }
    return rc;
}

int __lxstat(int ver, const char *path, struct stat *st)
{
    if (!real_lxstat_p)
        RESOLVE(real_lxstat_p, "__lxstat");
    int rc = real_lxstat_p(ver, path, st);
    if (rc != 0 && mock_enabled() && generic_is_mocked_path(path)) {
        memset(st, 0, sizeof *st);
        mock_patch_stat(st);
        return 0;
    }
    return rc;
}

void *mmap64(void *addr, size_t len, int prot, int flags, int fd,
             __off64_t off)
{
    return mmap(addr, len, prot, flags, fd, (off_t)off);
}

typedef int (*munmap_fn)(void *, size_t);
static munmap_fn real_munmap_p;

int munmap(void *addr, size_t len)
{
    if (!real_munmap_p)
        RESOLVE(real_munmap_p, "munmap");
    if (mock_enabled() && addr && ((uintptr_t)addr & 0xffful) != 0) {
        void *base = (void *)((uintptr_t)addr & ~(uintptr_t)0xffful);
        size_t delta = (size_t)((uintptr_t)addr - (uintptr_t)base);
        return real_munmap_p(base, len + delta);
    }
    return real_munmap_p(addr, len);
}

/* Capture TDGA layer-funcs registration: dump slots so slot+0x28
 * (the driver test called by dfb_layer_context_set_configuration)
 * can be identified offline by file offset. */
typedef int (*layers_register_fn)(void *, void *, void *, void *);
static layers_register_fn real_layers_register_p;

#if defined(__arm__)
/* Wrap TDGA TestRegion (slot+0x28) / SetRegion (slot+0x30) to log
 * args + return. Installed by dfb_layers_register interposer. */
typedef int (*tdga_test_fn)(void *, void *, void *, void *, void *);
typedef int (*tdga_set_fn)(void *, void *, void *, void *, void *,
                           unsigned);
static tdga_test_fn orig_testregion;
static tdga_set_fn orig_setregion;

static int mock_testregion_wrap(void *a1, void *a2, void *layer,
                                void *config, void *flagsout)
{
    uint32_t *lw = (uint32_t *)layer;
    uint32_t *cw = (uint32_t *)config;
    mlog("mockdev: TestRegion layer={%#x,%#x,%#x} cfg={%#x,%#x,%#x,%#x}",
         lw ? lw[0] : 0, lw ? lw[1] : 0, lw ? lw[2] : 0,
         cw ? cw[0] : 0, cw ? cw[1] : 0, cw ? cw[2] : 0, cw ? cw[3] : 0);
    int rc = orig_testregion(a1, a2, layer, config, flagsout);
    mlog("mockdev: TestRegion -> %#x flagsout=%#x", (unsigned)rc,
         flagsout ? *(uint32_t *)flagsout : 0);
    return rc;
}

static int mock_setregion_wrap(void *a1, void *a2, void *layer,
                               void *config, void *flagsout,
                               unsigned flags)
{
    int rc = orig_setregion(a1, a2, layer, config, flagsout, flags);
    mlog("mockdev: SetRegion flags=%#x -> %#x", flags, (unsigned)rc);
    return rc;
}
#endif

int dfb_layers_register(void *a, void *b, void *funcs, void *d)
{
    if (!real_layers_register_p)
        RESOLVE(real_layers_register_p, "dfb_layers_register");
    if (mock_enabled() && funcs) {
        Dl_info info;
        const char *base_name = "?";
        unsigned long base = 0;
        if (dladdr(funcs, &info) && info.dli_fbase) {
            base = (unsigned long)info.dli_fbase;
            base_name = info.dli_fname ? info.dli_fname : "?";
        }
        uint32_t *slots = (uint32_t *)funcs;
        mlog("mockdev: dfb_layers_register funcs=%p base=%#lx (%s) "
             "slot28=%#x off28=%#lx",
             funcs, base, base_name, slots[10],
             base ? (unsigned long)(slots[10] & ~1u) - base : 0);
        for (int i = 0; i < 16; i++)
            mlog("mockdev:   funcs[%d]=%#x off=%#lx", i, slots[i],
                 base ? (unsigned long)(slots[i] & ~1u) - base : 0);
#if defined(__arm__)
        /* Patch TestRegion/SetRegion with logging wrappers. */
        {
            void *p10 = NULL, *p12 = NULL;
            memcpy(&p10, &slots[10], sizeof p10);
            memcpy(&p12, &slots[12], sizeof p12);
            if (!orig_testregion)
                memcpy(&orig_testregion, &p10, sizeof orig_testregion);
            if (!orig_setregion)
                memcpy(&orig_setregion, &p12, sizeof orig_setregion);
            if (p10 && !orig_testregion) {
                tdga_test_fn w = mock_testregion_wrap;
                memcpy(&slots[10], &w, sizeof w);
            }
            if (p12 && !orig_setregion) {
                tdga_set_fn w = mock_setregion_wrap;
                memcpy(&slots[12], &w, sizeof w);
            }
            mlog("mockdev: wrapped TestRegion/SetRegion slots");
        }
#endif
    }
    return real_layers_register_p(a, b, funcs, d);
}

/* Capture fusion pool allocations (sawman/surface OOM hunt). */
typedef void *(*shcalloc_fn)(void *, size_t, size_t);
static shcalloc_fn real_shcalloc_p;

void *fusion_shcalloc(void *pool, size_t align, size_t size)
{
    if (!real_shcalloc_p)
        RESOLVE(real_shcalloc_p, "fusion_shcalloc");
    void *r = real_shcalloc_p(pool, align, size);
    if (mock_enabled())
        mlog("mockdev: fusion_shcalloc pool=%p align=%zu size=%zu -> %p",
             pool, align, size, r);
    return r;
}

typedef int (*reactor_attach_fn)(void *, void *, void *, void *);
static reactor_attach_fn real_reactor_attach_p;

int fusion_reactor_attach(void *a, void *b, void *c, void *d)
{
    if (!real_reactor_attach_p)
        RESOLVE(real_reactor_attach_p, "fusion_reactor_attach");
    int rc = real_reactor_attach_p(a, b, c, d);
    if (mock_enabled())
        mlog("mockdev: fusion_reactor_attach(%p,%p,%p,%p) -> %#x", a, b, c,
             d, (unsigned)rc);
    return rc;
}

typedef int (*region_getsurf_fn)(void *, void *);
static region_getsurf_fn real_region_getsurf_p;

int dfb_layer_region_get_surface(void *region, void *out)
{
    if (!real_region_getsurf_p)
        RESOLVE(real_region_getsurf_p, "dfb_layer_region_get_surface");
    int rc = real_region_getsurf_p(region, out);
    if (mock_enabled())
        mlog("mockdev: dfb_layer_region_get_surface(%p) -> %#x out=%#x",
             region, (unsigned)rc, out ? *(uint32_t *)out : 0);
    return rc;
}

/* Layer-init chain tracing: log args+returns of the exported
 * core functions in the get_primary_region failure path. */
typedef int (*layer_fn3)(void *, void *, void *);
typedef int (*layer_fn4)(void *, void *, void *, void *);
static layer_fn3 real_region_setconf_p;
static layer_fn3 real_region_create_p;
static layer_fn4 real_context_setconf_p;
static layer_fn4 real_context_allocsurf_p;

int dfb_layer_region_set_configuration(void *region, void *config,
                                       void *flags)
{
    if (!real_region_setconf_p)
        RESOLVE(real_region_setconf_p,
                "dfb_layer_region_set_configuration");
    int rc = real_region_setconf_p(region, config, flags);
    if (mock_enabled())
        mlog("mockdev: dfb_layer_region_set_configuration(%p,%p,%p) -> %#x",
             region, config, flags, (unsigned)rc);
    return rc;
}

int dfb_layer_region_create(void *ctx, void *out)
{
    if (!real_region_create_p)
        RESOLVE(real_region_create_p, "dfb_layer_region_create");
    int rc = real_region_create_p(ctx, out, NULL);
    if (mock_enabled())
        mlog("mockdev: dfb_layer_region_create(%p) -> %#x out=%#x", ctx,
             (unsigned)rc, out ? *(uint32_t *)out : 0);
    return rc;
}

int dfb_layer_context_set_configuration(void *ctx, void *config)
{
    if (!real_context_setconf_p)
        RESOLVE(real_context_setconf_p,
                "dfb_layer_context_set_configuration");
    int rc = real_context_setconf_p(ctx, config, NULL, NULL);
    if (mock_enabled())
        mlog("mockdev: dfb_layer_context_set_configuration(%p,%p) -> %#x",
             ctx, config, (unsigned)rc);
    return rc;
}

int dfb_layer_context_allocate_surface(void *a, void *b, void *c, void *d)
{
    if (!real_context_allocsurf_p)
        RESOLVE(real_context_allocsurf_p,
                "dfb_layer_context_allocate_surface");
    int rc = real_context_allocsurf_p(a, b, c, d);
    if (mock_enabled())
        mlog("mockdev: dfb_layer_context_allocate_surface -> %#x",
             (unsigned)rc);
    return rc;
}

/* Dispatcher-gate capture for CoreLayerContext_GetPrimaryRegion:
 * log tid helpers when called from the gate (libdirectfb
 * offset 0x49d4..0x4c00 file VA 0x4ce749d4..). */
static int mock_caller_in_gate(void)
{
    void *ra = __builtin_return_address(0);
    Dl_info info;
    if (!dladdr(ra, &info) || !info.dli_fname || !info.dli_fbase)
        return 0;
    if (!strstr(info.dli_fname, "libdirectfb"))
        return 0;
    unsigned long off = (unsigned long)ra - (unsigned long)info.dli_fbase;
    return off >= 0x4900ul && off < 0x4d00ul;
}

typedef int (*direct_gettid_fn)(void);
static direct_gettid_fn real_direct_gettid_p;

int direct_gettid(void)
{
    if (!real_direct_gettid_p)
        RESOLVE(real_direct_gettid_p, "direct_gettid");
    int rc = real_direct_gettid_p();
    if (mock_enabled() && mock_caller_in_gate())
        mlog("mockdev: gate direct_gettid -> %d", rc);
    return rc;
}

typedef int (*fusion_disp_fn)(void *);
static fusion_disp_fn real_fusion_disp_p;

int fusion_dispatcher_tid(void *world)
{
    if (!real_fusion_disp_p)
        RESOLVE(real_fusion_disp_p, "fusion_dispatcher_tid");
    int rc = real_fusion_disp_p(world);
    if (mock_enabled() && mock_caller_in_gate())
        mlog("mockdev: gate fusion_dispatcher_tid(%p) -> %d", world, rc);
    return rc;
}

typedef void *(*core_getcalling_fn)(void);
static core_getcalling_fn real_core_getcalling_p;

void *Core_GetCalling(void)
{
    if (!real_core_getcalling_p)
        RESOLVE(real_core_getcalling_p, "Core_GetCalling");
    void *rc = real_core_getcalling_p();
    if (mock_enabled() && mock_caller_in_gate())
        mlog("mockdev: gate Core_GetCalling -> %p", rc);
    return rc;
}

typedef void *(*direct_thread_self_fn)(void);
static direct_thread_self_fn real_thread_self_p;

void *direct_thread_self(void)
{
    if (!real_thread_self_p)
        RESOLVE(real_thread_self_p, "direct_thread_self");
    void *rc = real_thread_self_p();
    if (mock_enabled() && mock_caller_in_gate())
        mlog("mockdev: gate direct_thread_self -> %p", rc);
    return rc;
}

typedef int (*thread_gettid_fn)(void *);
static thread_gettid_fn real_thread_gettid_p;

int direct_thread_get_tid(void *thr)
{
    if (!real_thread_gettid_p)
        RESOLVE(real_thread_gettid_p, "direct_thread_get_tid");
    int rc = real_thread_gettid_p(thr);
    if (mock_enabled() && mock_caller_in_gate())
        mlog("mockdev: gate direct_thread_get_tid(%p) -> %d", thr, rc);
    return rc;
}

typedef int (*ctx_getprimreg_fn)(void *, void *, void *);
static ctx_getprimreg_fn real_ctx_getprimreg_p;

int CoreLayerContext_GetPrimaryRegion(void *ctx, void *create, void *out)
{
    if (!real_ctx_getprimreg_p)
        RESOLVE(real_ctx_getprimreg_p, "CoreLayerContext_GetPrimaryRegion");
    int rc = real_ctx_getprimreg_p(ctx, create, out);
    if (mock_enabled())
        mlog("mockdev: CoreLayerContext_GetPrimaryRegion(%p,%p) -> %#x",
             ctx, create, (unsigned)rc);
    return rc;
}

typedef int (*fusion_ref_fn)(void *, int);
static fusion_ref_fn real_ref_up_p;
static fusion_ref_fn real_ref_down_p;

int fusion_ref_up(void *ref, int param)
{
    if (!real_ref_up_p)
        RESOLVE(real_ref_up_p, "fusion_ref_up");
    int rc = real_ref_up_p(ref, param);
    if (mock_enabled())
        mlog("mockdev: fusion_ref_up(%p,%d) -> %#x", ref, param,
             (unsigned)rc);
    return rc;
}

int fusion_ref_down(void *ref, int param)
{
    if (!real_ref_down_p)
        RESOLVE(real_ref_down_p, "fusion_ref_down");
    int rc = real_ref_down_p(ref, param);
    if (mock_enabled())
        mlog("mockdev: fusion_ref_down(%p,%d) -> %#x", ref, param,
             (unsigned)rc);
    return rc;
}

/* Capture TDGA TestRegion's device_data: it calls
 * dfb_gfxcard_get_device_data() first (PLT). Dump the struct
 * when the caller is inside libdirectfb_tdga. */
typedef void *(*gfxcard_get_data_fn)(void);
static gfxcard_get_data_fn real_gfxcard_get_data_p;

void *dfb_gfxcard_get_device_data(void)
{
    if (!real_gfxcard_get_data_p)
        RESOLVE(real_gfxcard_get_data_p, "dfb_gfxcard_get_device_data");
    void *dev = real_gfxcard_get_data_p();
    if (mock_enabled() && dev) {
        void *retaddr = __builtin_return_address(0);
        Dl_info info;
        if (dladdr(retaddr, &info) && info.dli_fname &&
            strstr(info.dli_fname, "tdga")) {
            unsigned long base = (unsigned long)info.dli_fbase;
            unsigned long off = (unsigned long)retaddr - base;
            uint32_t *w = (uint32_t *)dev;
            mlog("mockdev: gfxcard data from tdga+%#lx dev=%p", off, dev);
            for (int i = 0; i < 40; i++)
                mlog("mockdev:   dev[%02d]=%#x", i, w[i]);
        }
    }
    return dev;
}

int ioctl(int fd, unsigned long request, ...)
{
    resolve_reals();
    va_list ap;
    va_start(ap, request);
    void *arg = va_arg(ap, void *);
    va_end(ap);
    if (mock_enabled()) {
        pthread_mutex_lock(&g_lock);
        struct mockfd *mf = fd_lookup(fd);
        int rc = -2;
        if (mf) {
            if (mf->kind == KIND_MFC)
                rc = mfc_ioctl(fd, mf->mfc, request, arg);
            else if (mf->kind == KIND_CARD0)
                rc = card0_ioctl(mf, request, arg);
            else if (mf->kind == KIND_FB)
                rc = fb_ioctl(mf, request, arg);
            else if (mf->kind == KIND_GENERIC)
                rc = generic_ioctl(request, arg);
            else if (mf->kind == KIND_FUSION)
                rc = fusion_ioctl(request, arg);
            else if (mf->kind == KIND_DUMMAP)
                rc = dummap_ioctl(request, arg);
            else if (mf->kind == KIND_VIU)
                rc = viu_ioctl(request, arg);
        }
        pthread_mutex_unlock(&g_lock);
        if (rc != -2)
            return rc;
    }
    return real_ioctl_p(fd, request, arg);
}

int close(int fd)
{
    resolve_reals();
    if (mock_enabled()) {
        pthread_mutex_lock(&g_lock);
        struct mockfd *mf = fd_lookup(fd);
        if (mf) {
            mf->refcount--;
            if (mf->refcount <= 0) {
                if (mf->kind == KIND_MFC)
                    mfc_free(mf->mfc);
                memset(mf, 0, sizeof *mf);
            }
            pthread_mutex_unlock(&g_lock);
            return real_close_p(fd);
        }
        pthread_mutex_unlock(&g_lock);
    }
    return real_close_p(fd);
}

int dup(int oldfd)
{
    resolve_reals();
    int nfd = real_dup_p(oldfd);
    if (nfd >= 0 && mock_enabled()) {
        pthread_mutex_lock(&g_lock);
        struct mockfd *mf = fd_lookup(oldfd);
        if (mf) {
            struct mockfd copy = *mf;
            copy.refcount++;
            fd_register(nfd, &copy);
        }
        pthread_mutex_unlock(&g_lock);
    }
    return nfd;
}

/* The MFC polling thread polls POLLIN|POLLPRI (50ms) and only
 * proceeds on POLLPRI; a memfd never raises POLLPRI. Signal mock
 * fds ready only while events are pending (else the thread would
 * reprocess a stale event buffer in a tight loop — seen as an
 * EventError message flood). With nothing pending, sleep out the
 * caller's timeout (real poll on the other fds with 0 first). */
typedef int (*poll_fn)(struct pollfd *, nfds_t, int);
typedef int (*ppoll_fn)(struct pollfd *, nfds_t, const struct timespec *,
                        const sigset_t *);

static poll_fn real_poll_p;
static ppoll_fn real_ppoll_p;

static int mock_pending_total(struct pollfd *fds, nfds_t nfds, int *found)
{
    int total = 0;
    *found = 0;
    pthread_mutex_lock(&g_lock);
    for (nfds_t i = 0; i < nfds; i++) {
        struct mockfd *mf = fd_lookup(fds[i].fd);
        if (mf && mf->kind == KIND_MFC) {
            *found = 1;
            if (mf->mfc)
                total += mf->mfc->pending_events +
                         mf->mfc->pending_video_info;
        }
    }
    pthread_mutex_unlock(&g_lock);
    return total;
}

static int mock_poll_finish(struct pollfd *fds, nfds_t nfds)
{
    int nready = 0;
    pthread_mutex_lock(&g_lock);
    for (nfds_t i = 0; i < nfds; i++) {
        struct mockfd *mf = fd_lookup(fds[i].fd);
        if (mf && mf->kind == KIND_MFC && mf->mfc &&
            (mf->mfc->pending_events > 0 || mf->mfc->pending_video_info)) {
            fds[i].revents |= (short)(fds[i].events & (POLLIN | POLLPRI));
        }
        if (fds[i].revents)
            nready++;
    }
    pthread_mutex_unlock(&g_lock);
    return nready;
}

/* Returns -2 when no mock fd is present (caller does a real poll),
 * otherwise the ready count. timeout_ms < 0 means infinite. */
static int mock_poll_common(struct pollfd *fds, nfds_t nfds, int timeout_ms)
{
    int found = 0;
    int pending = mock_pending_total(fds, nfds, &found);
    if (!found)
        return -2;
    if (!real_poll_p)
        RESOLVE(real_poll_p, "poll");
    if (real_poll_p)
        (void)real_poll_p(fds, nfds, 0); /* service non-mock fds */
    if (pending == 0) {
        if (timeout_ms > 0) {
            usleep((useconds_t)timeout_ms * 1000u);
        } else if (timeout_ms < 0) {
            while (mock_pending_total(fds, nfds, &found) == 0)
                usleep(50000);
        }
        /* timeout_ms == 0: return immediately */
    }
    return mock_poll_finish(fds, nfds);
}

int poll(struct pollfd *fds, nfds_t nfds, int timeout)
{
    if (!real_poll_p)
        RESOLVE(real_poll_p, "poll");
    if (mock_enabled()) {
        int rc = mock_poll_common(fds, nfds, timeout);
        if (rc != -2)
            return rc;
    }
    return real_poll_p(fds, nfds, timeout);
}

int ppoll(struct pollfd *fds, nfds_t nfds, const struct timespec *ts,
          const sigset_t *sigmask)
{
    if (!real_ppoll_p)
        RESOLVE(real_ppoll_p, "ppoll");
    if (mock_enabled()) {
        int timeout_ms = -1;
        if (ts)
            timeout_ms =
                (int)(ts->tv_sec * 1000 + ts->tv_nsec / 1000000);
        int rc = mock_poll_common(fds, nfds, timeout_ms);
        if (rc != -2)
            return rc;
    }
    if (real_ppoll_p)
        return real_ppoll_p(fds, nfds, ts, sigmask);
    return poll(fds, nfds, ts ? (int)(ts->tv_sec * 1000 +
                                      ts->tv_nsec / 1000000)
                              : -1);
}

int dup2(int oldfd, int newfd)
{
    resolve_reals();
    if (mock_enabled() && oldfd != newfd) {
        pthread_mutex_lock(&g_lock);
        struct mockfd *mf = fd_lookup(oldfd);
        struct mockfd copy;
        int have = mf != NULL;
        if (have)
            copy = *mf;
        pthread_mutex_unlock(&g_lock);
        int rc = real_dup2_p(oldfd, newfd);
        if (rc >= 0 && have) {
            pthread_mutex_lock(&g_lock);
            copy.refcount++;
            fd_register(newfd, &copy);
            pthread_mutex_unlock(&g_lock);
        }
        return rc;
    }
    return real_dup2_p(oldfd, newfd);
}

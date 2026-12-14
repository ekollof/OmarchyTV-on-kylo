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
#include <signal.h>
#include <stdarg.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/ioctl.h>
#include <sys/mman.h>
#include <sys/stat.h>
#include <sys/syscall.h>
#include <sys/types.h>
#include <unistd.h>
#include <pthread.h>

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

enum mock_kind { KIND_NONE = 0, KIND_MFC, KIND_CARD0, KIND_FB };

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

static int card0_ioctl(struct mockfd *mf, unsigned long req, void *arg)
{
    (void)mf;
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
        return 0;
    }
    if (req == 0x4602ul && arg) {
        unsigned char *f = arg;
        memset(f, 0, 56);
        memcpy(f, "mockfb", 7);
        wr32(f + 20, mf->fb_len);
        wr32(f + 32, 2); /* TRUECOLOR */
        wr32(f + 48, 1920 * 4);
        return 0;
    }
    if (req == 0x4606ul && arg) {
        mlog("mockdev: FBIOPAN yoffset=%u", rd32((unsigned char *)arg + 20));
        return 0;
    }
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

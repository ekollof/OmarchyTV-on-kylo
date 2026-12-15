/* oa-mockdev probe: exercises recovered MFC/card0/fb contracts
 * against oa-mockdev (LD_PRELOAD). Build host or ARM; the desc
 * fetch + phys mmap checks run on 32-bit only (pointer fields). */
#include <errno.h>
#include <fcntl.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>
#include <sys/ioctl.h>
#include <sys/mman.h>
#include <unistd.h>

#include "../../include/openaurora/oa_dummap_uapi.h"
#include "../../include/openaurora/oa_viu_uapi.h"

static int failures;
#define CHECK(cond, ...) do { \
    if (!(cond)) { failures++; printf("FAIL: "); printf(__VA_ARGS__); putchar('\n'); } \
    else { printf("ok: "); printf(__VA_ARGS__); putchar('\n'); } } while (0)

static uint32_t rd32(const void *p) { uint32_t v; memcpy(&v, p, 4); return v; }
static void wr32(void *p, uint32_t v) { memcpy(p, &v, 4); }

int main(void)
{
    /* ---- video10 / MFC ---- */
    int fd = open("/dev/video10", O_RDWR);
    CHECK(fd >= 0, "open video10 fd=%d errno=%d", fd, errno);

    unsigned char fmt[204];
    memset(fmt, 0, sizeof fmt);
    wr32(fmt + 0, 1);           /* CAPTURE */
    wr32(fmt + 4, 320);
    wr32(fmt + 8, 240);
    wr32(fmt + 12, 0x30323449u); /* I420 */
    int rc = ioctl(fd, 0xc0cc5605ul, fmt); /* S_FMT */
    CHECK(rc == 0, "S_FMT capture rc=%d", rc);
    CHECK(rd32(fmt + 20) == 320, "S_FMT bytesperline=%u", rd32(fmt + 20));

    unsigned char cap[104];
    memset(cap, 0, sizeof cap);
    rc = ioctl(fd, 0x80685600ul, cap); /* QUERYCAP */
    CHECK(rc == 0 && rd32(cap + 84) & 1, "QUERYCAP rc=%d caps=%#x driver=%s",
          rc, rd32(cap + 84), (char *)cap);

    int type1 = 1;
    rc = ioctl(fd, 0x40045612ul, &type1); /* STREAMON */
    CHECK(rc == 0, "STREAMON rc=%d", rc);

    /* Queue one ES buffer (type2); the mock "decodes" it when the
     * CAPTURE_DONE event is delivered, then DQBUF type1 yields it. */
    unsigned char buf[68];
    memset(buf, 0, sizeof buf);
    wr32(buf + 0, 0);  /* index */
    wr32(buf + 4, 2);  /* type output/ES */
    wr32(buf + 8, 100);
    wr32(buf + 48, 1); /* MMAP */
    rc = ioctl(fd, 0xc044560ful, buf); /* QBUF ES */
    CHECK(rc == 0, "QBUF ES rc=%d", rc);

    unsigned char ev[128];
    memset(ev, 0, sizeof ev);
    rc = ioctl(fd, 0x80805659ul, ev); /* DQEVENT */
    CHECK(rc == 0 && rd32(ev + 0) == 0x08000006u,
          "DQEVENT CAPTURE_DONE rc=%d type=%#x", rc, rd32(ev + 0));

    unsigned char dq[68];
    memset(dq, 0, sizeof dq);
    wr32(dq + 4, 1);
    wr32(dq + 44, 0xffffffffu); /* sequence preset -1 like component */
    rc = ioctl(fd, 0xc0445611ul, dq); /* DQBUF */
    CHECK(rc == 0, "DQBUF rc=%d errno=%d", rc, errno);
    uint32_t idx0 = rd32(dq + 0), seq0 = rd32(dq + 44);
    uint32_t used0 = rd32(dq + 8);
    CHECK(used0 == 320u * 240u * 3 / 2, "DQBUF bytesused=%u", used0);

    /* G_EXT_CTRLS 0xa40014 -> 420B desc (pointer fields are 32-bit;
     * only meaningful on 32-bit hosts) */
#if defined(__i386__) || defined(__arm__)
    unsigned char desc[420];
    unsigned char ctrl[16];
    memset(ctrl, 0, sizeof ctrl);
    wr32(ctrl + 0, 0xa40014u);
    wr32(ctrl + 12, (uint32_t)(uintptr_t)desc);
    unsigned char ec[24];
    memset(ec, 0, sizeof ec);
    wr32(ec + 0, 0xa40000u);
    wr32(ec + 4, 1);
    wr32(ec + 20, (uint32_t)(uintptr_t)ctrl);
    rc = ioctl(fd, 0xc0185647ul, ec); /* G_EXT_CTRLS */
    CHECK(rc == 0, "G_EXT_CTRLS desc rc=%d", rc);
    CHECK(rd32(desc + 12) == 320 && rd32(desc + 16) == 240,
          "desc w/h=%u/%u", rd32(desc + 12), rd32(desc + 16));
    uint32_t stride = rd32(desc + 76);
    CHECK(stride == 320, "desc stride=%u", stride);
    uint32_t phys = rd32(desc + 112);
    CHECK(phys >= 0x70000000u, "desc physY=%#x", phys);
    CHECK(rd32(desc + 416) == 0x1234abcd, "desc tail=%#x", rd32(desc + 416));

    /* mmap capture buffer at phys offset like the component does */
    unsigned char *map = mmap(NULL, (size_t)stride * 240, PROT_READ | PROT_WRITE,
                              MAP_SHARED, fd, (off_t)(phys & ~0xfffu));
    CHECK(map != MAP_FAILED, "mmap capture at phys errno=%d", errno);
    if (map != MAP_FAILED) {
        CHECK(map[7 + 5 * stride] == (unsigned char)(7 + 5),
              "pattern byte=%u", map[7 + 5 * stride]);
        munmap(map, (size_t)stride * 240);
    }
#else
    printf("skip: desc fetch + mmap pattern (64-bit host)\n");
#endif

    /* DQBUF with no frame produced: EAGAIN (kernel dq-fb empty) */
    memset(dq, 0, sizeof dq);
    wr32(dq + 4, 1);
    wr32(dq + 44, 0xffffffffu);
    rc = ioctl(fd, 0xc0445611ul, dq);
    CHECK(rc == -1 && errno == EAGAIN, "DQBUF empty rc=%d errno=%d", rc,
          errno);

    /* second ES -> event -> frame: sequence advances */
    memset(buf, 0, sizeof buf);
    wr32(buf + 4, 2);
    wr32(buf + 8, 50);
    wr32(buf + 48, 1);
    rc = ioctl(fd, 0xc044560ful, buf);
    CHECK(rc == 0, "QBUF ES#2 rc=%d", rc);
    memset(ev, 0, sizeof ev);
    rc = ioctl(fd, 0x80805659ul, ev);
    CHECK(rc == 0, "DQEVENT#2 rc=%d", rc);
    memset(dq, 0, sizeof dq);
    wr32(dq + 4, 1);
    wr32(dq + 44, 0xffffffffu);
    rc = ioctl(fd, 0xc0445611ul, dq);
    CHECK(rc == 0 && rd32(dq + 44) == seq0 + 1 && rd32(dq + 0) != idx0,
          "DQBUF2 idx=%u seq=%u", rd32(dq + 0), rd32(dq + 44));

    /* S_CTRL/G_CTRL 0x991201 */
    unsigned char c[8];
    wr32(c + 0, 0x991201u);
    wr32(c + 4, 5);
    rc = ioctl(fd, 0xc008561cul, c); /* S_CTRL */
    CHECK(rc == 0, "S_CTRL rc=%d", rc);
    wr32(c + 4, 0);
    rc = ioctl(fd, 0xc008561bul, c); /* G_CTRL */
    CHECK(rc == 0 && rd32(c + 4) == 5, "G_CTRL readback=%u", rd32(c + 4));

    /* subscribe + DQEVENT drains to EAGAIN */
    unsigned char sub[32];
    memset(sub, 0, sizeof sub);
    wr32(sub + 0, 0x08000001u);
    rc = ioctl(fd, 0x4020565aul, sub);
    CHECK(rc == 0, "subscribe rc=%d", rc);
    memset(ev, 0, sizeof ev);
    rc = ioctl(fd, 0x80805659ul, ev);
    CHECK(rc == -1 && errno == EAGAIN, "DQEVENT drained rc=%d errno=%d", rc,
          errno);
    close(fd);

    /* ---- card0 ---- */
    int cfd = open("/dev/dri/card0", O_RDWR);
    CHECK(cfd >= 0, "open card0 fd=%d", cfd);
    unsigned char desc420[420];
    memset(desc420, 0, sizeof desc420);
    wr32(desc420 + 4, 0x37);
    wr32(desc420 + 12, 1920);
    wr32(desc420 + 16, 1080);
    wr32(desc420 + 76, 2048);
    rc = ioctl(cfd, 0xc1a46451ul, desc420);
    CHECK(rc == 0, "card0 DP_SOURCE rc=%d", rc);
    uint32_t b7[12] = { 0x37, 0x1a, 0x3f, 0, 0, 0, 3840, 2160, 0, 0,
                        1080u << 16, 1920u << 16 };
    rc = ioctl(cfd, 0xc03064b7ul, b7);
    CHECK(rc == 0 && b7[0] == 0, "card0 B7 rc=%d word0=%u", rc, b7[0]);
    uint32_t onoff[3] = { 0x37, 1, 0 };
    rc = ioctl(cfd, 0xc00c6455ul, onoff);
    CHECK(rc == 0, "card0 SET_ONOFF rc=%d", rc);
    close(cfd);

    /* ---- fb1 ---- */
    int fbfd = open("/dev/fb1", O_RDWR);
    CHECK(fbfd >= 0, "open fb1 fd=%d", fbfd);
    unsigned char var[160];
    memset(var, 0, sizeof var);
    rc = ioctl(fbfd, 0x4600ul, var); /* FBIOGET_VSCREENINFO */
    CHECK(rc == 0 && rd32(var + 0) == 1920 && rd32(var + 12) == 2160 &&
              rd32(var + 24) == 32,
          "fb var xres=%u yvirt=%u bpp=%u", rd32(var + 0), rd32(var + 12),
          rd32(var + 24));
    unsigned char *fb = mmap(NULL, 1920u * 2160u * 4u, PROT_READ | PROT_WRITE,
                             MAP_SHARED, fbfd, 0);
    CHECK(fb != MAP_FAILED, "fb1 mmap errno=%d", errno);
    if (fb != MAP_FAILED) {
        fb[16] = 0xAB;
        CHECK(fb[16] == 0xAB, "fb1 write/readback");
        munmap(fb, 1920u * 2160u * 4u);
    }
    rc = ioctl(fbfd, 0x4606ul, var); /* FBIOPAN_DISPLAY */
    CHECK(rc == 0, "FBIOPAN rc=%d", rc);
    close(fbfd);

    /* ---- oa-viu kernel-module ABI mock ---- */
    int vfd = open("/dev/oa-viu", O_RDWR);
    CHECK(vfd >= 0, "open /dev/oa-viu fd=%d", vfd);
    struct oa_viu_info vi;
    memset(&vi, 0, sizeof vi);
    rc = ioctl(vfd, OA_VIU_IOC_INFO, &vi);
    CHECK(rc == 0 && vi.magic == OA_VIU_MAGIC &&
              vi.version == OA_VIU_VERSION && vi.change_input_addr,
          "oa-viu INFO rc=%d magic=%#x", rc, vi.magic);
    struct oa_viu_change ch;
    memset(&ch, 0, sizeof ch);
    ch.path = 0;
    ch.source = 17;
    rc = ioctl(vfd, OA_VIU_IOC_CHANGE_INPUT, &ch);
    CHECK(rc == 0 && ch.rc == 1, "oa-viu CHANGE_INPUT rc=%d call=%d",
          rc, ch.rc);
    struct oa_viu_desc vd;
    memset(&vd, 0, sizeof vd);
    vd.dev = 1;
    rc = ioctl(vfd, OA_VIU_IOC_GET_DESC, &vd);
    CHECK(rc == 0 && rd32(vd.desc + 0x1a0) == 0x1234abcd,
          "oa-viu GET_DESC rc=%d tail=%#x", rc, rd32(vd.desc + 0x1a0));
    close(vfd);

    /* ---- oa-dummap kernel-module ABI mock ---- */
    int dfd = open("/dev/oa-dummap", O_RDWR);
    CHECK(dfd >= 0, "open /dev/oa-dummap fd=%d", dfd);
    struct oa_dummap_phys dp;
    memset(&dp, 0, sizeof dp);
    dp.drm_fd = 0;
    dp.handle = 3;
    rc = ioctl(dfd, OA_DUMMAP_IOC_PHYS, &dp);
    CHECK(rc == 0 && dp.phys != 0,
          "oa-dummap PHYS rc=%d handle=%u phys=%#x", rc, dp.handle, dp.phys);
    if (rc == 0 && dp.phys) {
        unsigned char *dm = mmap(NULL, 4096, PROT_READ | PROT_WRITE,
                                 MAP_SHARED, dfd, (off_t)dp.phys);
        CHECK(dm != MAP_FAILED, "oa-dummap mmap errno=%d", errno);
        if (dm != MAP_FAILED) {
            dm[32] = 0x5a;
            CHECK(dm[32] == 0x5a, "oa-dummap write/readback");
            munmap(dm, 4096);
        }
    }
    close(dfd);

    printf(failures ? "PROBE FAILED (%d)\n" : "PROBE ALL OK\n", failures);
    return failures ? 1 : 0;
}

/* oa-closefd pid fd [fd...] - close fds inside a running process.
 *
 * PTRACE_ATTACH, redirect the stopped thread to a `svc #0` gadget in
 * the target's libc, run close(fd) for each fd, restore registers,
 * detach. Used at takeover to drop inherited /dev/dri/card0 fds in
 * early-boot daemons (load_ta/nand_tps_daemon/udhcpc): those fds keep
 * the boot-time DRM master file alive after privserver dies, so
 * Hal_Video_DrmInit's SET_MASTER always fails EINVAL and blocks in
 * its NIPC-client handshake. Closing the junk fds (the processes
 * never use them) lets the kernel drop the master.
 */
#ifndef _GNU_SOURCE
#define _GNU_SOURCE
#endif
#ifndef __arm__
/* struct user_regs layouts differ per arch; this tool is ARM-only. */
#include <stdio.h>
int main(void) { fprintf(stderr, "oa-closefd: ARM only\n"); return 1; }
#else
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>
#include <errno.h>
#include <sys/ptrace.h>
#include <sys/wait.h>
#include <sys/user.h>

static unsigned long find_svc_gadget(pid_t pid)
{
    char maps[64], line[512], path[256];
    unsigned long base = 0, mlen = 0, foff = 0;
    FILE *f;
    unsigned char *buf;
    long sz;
    unsigned long i;
    int found = 0;

    snprintf(maps, sizeof maps, "/proc/%d/maps", (int)pid);
    f = fopen(maps, "r");
    if (!f)
        return 0;
    while (fgets(line, sizeof line, f)) {
        unsigned long start, end, off;
        char perms[8];
        if (sscanf(line, "%lx-%lx %7s %lx", &start, &end, perms, &off) != 4)
            continue;
        if (perms[2] != 'x')
            continue;
        const char *p = strchr(line, '/');
        if (!p || !strstr(p, "libc-"))
            continue;
        snprintf(path, sizeof path, "%s", p);
        path[strcspn(path, "\n")] = 0;
        base = start;
        mlen = end > start ? end - start : 0;
        foff = off;
        found = 1;
        break;
    }
    fclose(f);
    if (!found)
        return 0;
    f = fopen(path, "rb");
    if (!f)
        return 0;
    fseek(f, 0, SEEK_END);
    sz = ftell(f);
    fseek(f, 0, SEEK_SET);
    buf = malloc((size_t)sz);
    if (!buf || fread(buf, 1, (size_t)sz, f) != (size_t)sz) {
        free(buf);
        fclose(f);
        return 0;
    }
    fclose(f);
    /* glibc ARM wrappers are Thumb-2: svc #0 is halfword 0xdf00
     * (bytes 00 df). Any occurrence in the exec segment works as a
     * one-instruction gadget (r7 = syscall nr, r0 = arg1). Bound the
     * scan to the executable mapping, not the whole file: a match in
     * a later rodata segment could compute an unmapped address. */
    for (i = foff; i + 2 <= foff + mlen && i + 2 <= (unsigned long)sz; i += 2) {
        if (buf[i] == 0x00 && buf[i + 1] == 0xdf) {
            free(buf);
            return base + (i - foff);
        }
    }
    free(buf);
    return 0;
}

int main(int argc, char **argv)
{
    pid_t pid;
    struct user_regs saved, regs;
    unsigned long gadget;
    int status, i, rc = 0, deliver = 0, alive = 1;

    if (argc < 3) {
        fprintf(stderr, "usage: oa-closefd pid fd [fd...]\n");
        return 2;
    }
    pid = (pid_t)atoi(argv[1]);
    if (ptrace(PTRACE_ATTACH, pid, 0, 0) < 0) {
        perror("attach");
        return 1;
    }
    if (waitpid(pid, &status, 0) < 0 || !WIFSTOPPED(status)) {
        fprintf(stderr, "oa-closefd: pid %d did not stop\n", (int)pid);
        ptrace(PTRACE_DETACH, pid, 0, 0);
        return 1;
    }
    gadget = find_svc_gadget(pid);
    if (!gadget) {
        fprintf(stderr, "oa-closefd: no svc gadget in pid %d libc\n", (int)pid);
        ptrace(PTRACE_DETACH, pid, 0, 0);
        return 1;
    }
    if (ptrace(PTRACE_GETREGS, pid, 0, &saved) < 0) {
        perror("getregs");
        ptrace(PTRACE_DETACH, pid, 0, 0);
        return 1;
    }
    /* PTRACE_SINGLESTEP returns EIO on this kernel for a task stopped
     * in a syscall; use a bkpt (0xbe00) at gadget+2 + CONT instead. */
    {
        unsigned long bkpt_addr = (gadget + 2) & ~3UL;
        long orig_word, patched;
        errno = 0;
        orig_word = ptrace(PTRACE_PEEKTEXT, pid, (void *)bkpt_addr, 0);
        if (errno) {
            perror("peektext");
            ptrace(PTRACE_DETACH, pid, 0, 0);
            return 1;
        }
        if (gadget & 2)
            patched = (orig_word & 0xffff0000L) | 0xbe00L; /* bkpt = low half of next word */
        else
            patched = (orig_word & 0x0000ffffL) | (0xbe00L << 16);
        if (ptrace(PTRACE_POKETEXT, pid, (void *)bkpt_addr, (void *)patched) < 0) {
            perror("poke bkpt");
            ptrace(PTRACE_DETACH, pid, 0, 0);
            return 1;
        }
        for (i = 2; i < argc; i++) {
            int fd = atoi(argv[i]);
            regs = saved;
            regs.uregs[7] = 6; /* __NR_close */
            regs.uregs[0] = (unsigned long)fd;
            regs.uregs[15] = gadget;
            regs.uregs[16] |= 0x20; /* CPSR T bit: gadget is Thumb */
            if (ptrace(PTRACE_SETREGS, pid, 0, &regs) < 0) {
                perror("setregs");
                rc = 1;
                break;
            }
            if (ptrace(PTRACE_CONT, pid, 0, 0) < 0) {
                fprintf(stderr, "oa-closefd: PTRACE_CONT: %s\n", strerror(errno));
                rc = 1;
                break;
            }
            if (waitpid(pid, &status, 0) < 0 || !WIFSTOPPED(status)) {
                fprintf(stderr, "oa-closefd: no stop after cont (status=%08x): %s\n",
                        status, strerror(errno));
                alive = 0;
                rc = 1;
                break;
            }
            if (WSTOPSIG(status) != SIGTRAP) {
                /* A real signal arrived instead of our bkpt: report,
                 * re-deliver it on detach, and do not fake success. */
                fprintf(stderr, "oa-closefd: unexpected stop signal %d\n",
                        WSTOPSIG(status));
                deliver = WSTOPSIG(status);
                rc = 1;
                break;
            }
            if (ptrace(PTRACE_GETREGS, pid, 0, &regs) < 0) {
                perror("getregs2");
                rc = 1;
                break;
            }
            printf("pid %d close(%d) -> %ld (stop sig %d)\n", (int)pid, fd,
                   (long)regs.uregs[0], WSTOPSIG(status));
            fflush(stdout);
        }
        /* restore text and registers */
        if (ptrace(PTRACE_POKETEXT, pid, (void *)bkpt_addr, (void *)orig_word) < 0)
            perror("restore text");
    }
    if (!alive) {
        /* target died/gone: nothing to restore or detach */
        return rc;
    }
    if (ptrace(PTRACE_SETREGS, pid, 0, &saved) < 0)
        perror("restore regs");
    ptrace(PTRACE_DETACH, pid, 0, (void *)(long)deliver);
    return rc;
}
#endif /* __arm__ */

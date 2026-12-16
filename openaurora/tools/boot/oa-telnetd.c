/* oa-telnetd — our replacement emergency telnet listener (:2323).
 *
 * Replaces the stock busybox telnetd the takeover previously launched
 * from oa-keepalive, so the cold-boot process list contains only our
 * binaries. Behaviour matches `telnetd -l /bin/sh -p 2323` closely
 * enough for emergency access: fork per connection, pty for the
 * shell, minimal telnet negotiation (all options refused with
 * WONT/DONT, IAC sequences stripped from client input, 0xFF escaped
 * on output). SSH (dropbear) remains the primary access path. */
#ifndef _GNU_SOURCE
#define _GNU_SOURCE
#endif
#include <errno.h>
#include <fcntl.h>
#include <pty.h>
#include <signal.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/ioctl.h>
#include <sys/select.h>
#include <sys/socket.h>
#include <sys/types.h>
#include <sys/wait.h>
#include <unistd.h>
#include <netinet/in.h>
#include <arpa/inet.h>

#define IAC 255
#define WILL 251
#define WONT 252
#define DOCT 253 /* DO (253, kept distinct from the macro-less name below) */
#define DONT 254
#define SB 250
#define SE 240

static int write_all(int fd, const unsigned char *buf, size_t n)
{
    while (n > 0) {
        ssize_t w = write(fd, buf, n);
        if (w < 0) {
            if (errno == EINTR)
                continue;
            return -1;
        }
        (void)w;
        buf += (size_t)w;
        n -= (size_t)w;
    }
    return 0;
}

/* Pump one connection: socket <-> pty master. Returns on EOF/error. */
static void serve_conn(int sock)
{
    int master = -1, slave = -1;
    if (openpty(&master, &slave, NULL, NULL, NULL) < 0)
        return;
    pid_t pid = fork();
    if (pid < 0) {
        close(master);
        close(slave);
        return;
    }
    if (pid == 0) {
        close(sock);
        close(master);
        (void)setsid();
        (void)ioctl(slave, TIOCSCTTY, 1);
        (void)dup2(slave, 0);
        (void)dup2(slave, 1);
        (void)dup2(slave, 2);
        if (slave > 2)
            close(slave);
        setenv("TERM", "vt100", 1);
        execl("/bin/sh", "/bin/sh", NULL);
        _exit(127);
    }
    close(slave);

    unsigned char buf[4096];
    int iac_state = 0; /* 0 data, 1 got IAC, 2 got IAC WILL/WONT/DO/DONT, 3 in SB */
    int pending_verb = 0;
    int sock_eof = 0;
    for (;;) {
        fd_set rfds;
        FD_ZERO(&rfds);
        if (!sock_eof)
            FD_SET(sock, &rfds);
        FD_SET(master, &rfds);
        int top = sock > master ? sock : master;
        int ready = select(top + 1, &rfds, NULL, NULL, NULL);
        if (ready < 0) {
            if (errno == EINTR)
                continue;
            break;
        }
        if (!sock_eof && FD_ISSET(sock, &rfds)) {
            ssize_t n = read(sock, buf, sizeof buf);
            if (n <= 0) {
                /* Client half-closed: deliver VEOF after any buffered
                 * input and keep draining shell output until it exits. */
                sock_eof = 1;
                unsigned char veof = 4;
                (void)write_all(master, &veof, 1);
                continue;
            }
            unsigned char out[4096];
            size_t on = 0;
            for (ssize_t i = 0; i < n; i++) {
                unsigned char c = buf[i];
                if (iac_state == 0) {
                    if (c == IAC)
                        iac_state = 1;
                    else
                        out[on++] = c;
                } else if (iac_state == 1) {
                    if (c == IAC) {
                        out[on++] = IAC;
                        iac_state = 0;
                    } else if (c == DOCT || c == WILL || c == WONT || c == DONT) {
                        pending_verb = c;
                        iac_state = 2;
                    } else if (c == SB) {
                        iac_state = 3;
                    } else {
                        iac_state = 0;
                    }
                } else if (iac_state == 2) {
                    /* Refuse the option. */
                    unsigned char reply[3];
                    unsigned char verb = (pending_verb == DOCT) ? WONT : DONT;
                    reply[0] = IAC;
                    reply[1] = verb;
                    reply[2] = c;
                    (void)write(sock, reply, sizeof reply);
                    iac_state = 0;
                } else { /* SB until SE */
                    if (c == SE)
                        iac_state = 0;
                }
            }
            if (on > 0 && write_all(master, out, on) < 0)
                break;
        }
        if (FD_ISSET(master, &rfds)) {
            ssize_t n = read(master, buf, sizeof buf);
            if (n <= 0)
                break;
            unsigned char out[8192];
            size_t on = 0;
            for (ssize_t i = 0; i < n; i++) {
                if (buf[i] == IAC)
                    out[on++] = IAC;
                out[on++] = buf[i];
            }
            if (write_all(sock, out, on) < 0)
                break;
        }
    }
    close(master);
    int status;
    (void)waitpid(pid, &status, 0);
}

int main(int argc, char **argv)
{
    int port = 2323;
    for (int i = 1; i < argc; i++) {
        if (!strcmp(argv[i], "-p") && i + 1 < argc)
            port = atoi(argv[++i]);
        else if (!strcmp(argv[i], "-l") && i + 1 < argc)
            i++; /* accepted for keepalive compatibility; shell is fixed */
        else {
            fprintf(stderr, "usage: oa-telnetd [-p port] [-l shell]\n");
            return 2;
        }
    }
    (void)signal(SIGCHLD, SIG_IGN);
    (void)signal(SIGPIPE, SIG_IGN);

    int ls = socket(AF_INET, SOCK_STREAM, 0);
    if (ls < 0) {
        perror("socket");
        return 1;
    }
    int one = 1;
    (void)setsockopt(ls, SOL_SOCKET, SO_REUSEADDR, &one, sizeof one);
    struct sockaddr_in addr;
    memset(&addr, 0, sizeof addr);
    addr.sin_family = AF_INET;
    addr.sin_addr.s_addr = htonl(INADDR_ANY);
    addr.sin_port = htons((uint16_t)port);
    if (bind(ls, (struct sockaddr *)&addr, sizeof addr) < 0) {
        perror("bind");
        return 1;
    }
    if (listen(ls, 4) < 0) {
        perror("listen");
        return 1;
    }
    for (;;) {
        int s = accept(ls, NULL, NULL);
        if (s < 0) {
            if (errno == EINTR)
                continue;
            perror("accept");
            return 1;
        }
        pid_t pid = fork();
        if (pid == 0) {
            close(ls);
            serve_conn(s);
            close(s);
            _exit(0);
        }
        close(s);
    }
}

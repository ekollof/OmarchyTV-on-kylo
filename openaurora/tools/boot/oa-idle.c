/* oa-idle — placeholder for the console getty respawn slot.
 *
 * Stock busybox init respawns `/bin/cttyhack /bin/login` on the
 * serial console forever. The takeover bind-mounts this binary over
 * /bin/cttyhack (via a populated copy of /bin, never over the busybox
 * symlink itself); when init execs it, it re-execs oa-idle from the
 * bundle under its own name and pauses forever, so the respawn slot
 * holds our process instead of a stock login. Network access
 * (dropbear/oa-telnetd) is unaffected. */
#ifndef _GNU_SOURCE
#define _GNU_SOURCE
#endif
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

extern char **environ;

int main(int argc, char **argv)
{
    (void)argc;
    if (!argv[0] || !strstr(argv[0], "oa-idle")) {
        char *args[] = { "oa-idle", NULL };
        execve("/buffer/openaurora/oa-idle", args, environ);
        /* Bundle path missing: keep the slot anyway. */
    }
    for (;;)
        pause();
    return 0;
}

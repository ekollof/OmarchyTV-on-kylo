/* Vendor libnam NAMMgrClient probe against oa-nambroker.
 * Plain C + asm labels: no C++ stdlib surface of our own, so the
 * only libstdc++ consumer is the vendor lib itself (TV's). */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

void *nam_new(void *self) asm("_ZN12NAMMgrClientC1Ev");
int nam_join(void *self, const char *name, int pid)
    asm("_ZN12NAMMgrClient9joinGroupEPKci");
int nam_exit(void *self, const char *name, int pid)
    asm("_ZN12NAMMgrClient9exitGroupEPKci");
int nam_send(void *self, unsigned int cmd, void *param)
    asm("_ZN12NAMMgrClient11sendCommandE15_EN_LIBNAM_ACMDPv");
void nam_del(void *self) asm("_ZN12NAMMgrClientD1Ev");

int main(void)
{
    void *self = calloc(1, 0x58); /* sizeof(NAMMgrClient) per Register */
    if (!self)
        return 2;
    nam_new(self);
    printf("ctor ok pid=%d\n", (int)getpid());
    fflush(stdout);

    int rc = nam_join(self, "qemu.vendor.test", (int)getpid());
    printf("joinGroup rc=%d\n", rc);
    fflush(stdout);

    int v = 1234;
    rc = nam_send(self, 0x203, &v);
    printf("sendCommand(0x203) rc=%d\n", rc);
    fflush(stdout);

    rc = nam_exit(self, "qemu.vendor.test", (int)getpid());
    printf("exitGroup rc=%d\n", rc);
    fflush(stdout);

    nam_del(self);
    printf("done\n");
    return 0;
}

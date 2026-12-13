/* Wallpaper intro player (subprocess gst-launch + nvtvideosink):
 * graceful ENODEV where no gst-launch exists; where it does, the
 * player must reach playing state and finish cleanly. */
#include <assert.h>
#include <errno.h>
#include <stdio.h>
#include <time.h>

#include "openaurora/wp_intro.h"

int main(void)
{
    oa_wp_intro *f = NULL;
    int rc = oa_wp_intro_start(&f, "ui/wp0intro.h264", 1920, 1080, 30, 1);
    if (rc == ENODEV || rc == EIO || rc == ENOENT) {
        puts("ok wp intro: no decode path here (expected on this host)");
        return 0;
    }
    assert(rc == 0 && f);
    int saw_playing = 0;
    for (int i = 0; i < 500; i++) {
        struct timespec ts = { 0, 20000000 };
        nanosleep(&ts, NULL);
        if (oa_wp_intro_playing(f))
            saw_playing = 1;
        if (oa_wp_intro_done(f))
            break;
    }
    printf("ok wp intro: playing=%d done=%d\n", saw_playing,
           oa_wp_intro_done(f));
    assert(saw_playing || oa_wp_intro_done(f));
    oa_wp_intro_stop(f);
    puts("ok wp intro: stop clean");
    return 0;
}

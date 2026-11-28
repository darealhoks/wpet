#include <poll.h>
#include <stdio.h>
#include <stdlib.h>
#include <sys/timerfd.h>
#include <unistd.h>
#include "wpet.h"

static void arm(int tfd, long ms) {
    struct itimerspec it = { .it_value = { ms / 1000, ms % 1000 * 1000000 } };
    it.it_interval = it.it_value; // 0 disarms both
    if (timerfd_settime(tfd, 0, &it, NULL) < 0) { perror("wpet: timerfd"); exit(1); }
}

int main(void) {
    sprite_load();
    pet_init();
    struct pollfd p[3] = {
        { .fd = wl_init(), .events = POLLIN },
        { .fd = kwm_connect(), .events = POLLIN },
        { .fd = timerfd_create(CLOCK_MONOTONIC, TFD_CLOEXEC | TFD_NONBLOCK), .events = POLLIN },
    };
    if (p[2].fd < 0) { perror("wpet: timerfd"); exit(1); }
    long cur = -1;
    int nout = wl_out_count();
    for (;;) {
        wl_flush();
        if (poll(p, 3, -1) < 0) continue;
        long ms = -1;
        if (p[0].revents) {
            wl_dispatch();
            if (wl_out_count() != nout) { nout = wl_out_count(); ms = pet_windows_changed(); }
        }
        if (p[1].revents) { kwm_read(); ms = pet_windows_changed(); } // focus lines matter before any window exists
        if (p[2].revents) {
            uint64_t n;
            if (read(p[2].fd, &n, sizeof n) == sizeof n) ms = pet_tick();
        }
        if (ms >= 0 && ms != cur) arm(p[2].fd, cur = ms);
    }
}

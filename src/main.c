#include <err.h>
#include <poll.h>
#include <stdio.h>
#include <stdlib.h>
#include <sys/socket.h>
#include <sys/timerfd.h>
#include <sys/un.h>
#include <unistd.h>
#include "wpet.h"

int dial(const char *fmt) {
    const char *dir = getenv("XDG_RUNTIME_DIR"), *disp = getenv("WAYLAND_DISPLAY");
    struct sockaddr_un sa = { .sun_family = AF_UNIX };
    int n = dir ? snprintf(sa.sun_path, sizeof sa.sun_path, fmt, dir, disp ? disp : "wayland-0") : -1;
    if (n < 0 || n >= (int)sizeof sa.sun_path) errx(1, "XDG_RUNTIME_DIR unset or too long");
    int s = socket(AF_UNIX, SOCK_STREAM | SOCK_CLOEXEC, 0);
    if (s < 0 || connect(s, (struct sockaddr *)&sa, sizeof sa) < 0) err(1, "connect %s", sa.sun_path);
    return s;
}

static void arm(int tfd, long ms) {
    struct itimerspec it = { .it_value = { ms / 1000, ms % 1000 * 1000000 } };
    it.it_interval = it.it_value; // 0 disarms both
    if (timerfd_settime(tfd, 0, &it, NULL) < 0) err(1, "timerfd");
}

int main(void) {
    sprite_load();
    struct pollfd p[3] = {
        { .fd = wl_init(), .events = POLLIN },
        { .fd = kwm_connect(), .events = POLLIN },
        { .fd = timerfd_create(CLOCK_MONOTONIC, TFD_CLOEXEC | TFD_NONBLOCK), .events = POLLIN },
    };
    if (p[2].fd < 0) err(1, "timerfd");
    long cur = -1;
    for (;;) {
        if (poll(p, 3, -1) < 0) continue;
        long ms = -1;
        if (p[0].revents && wl_dispatch()) ms = pet_changed();
        if (p[1].revents) { kwm_read(); ms = pet_changed(); } // focus lines matter before any window exists
        if (p[2].revents) {
            uint64_t n;
            if (read(p[2].fd, &n, sizeof n) == sizeof n) ms = pet_tick();
        }
        if (ms >= 0 && ms != cur) arm(p[2].fd, cur = ms);
    }
}

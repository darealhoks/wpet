#include <err.h>
#include <poll.h>
#include <stdio.h>
#include <stdlib.h>
#include <sys/socket.h>
#include <sys/un.h>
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

int main(int argc, char **argv) {
    pet_init(argc > 1 ? argv[1] : NULL);
    struct pollfd p[] = { { .fd = wl_init(), .events = POLLIN }, { .fd = wm_connect(), .events = POLLIN } };
    for (;;) {
        int wait = pet_tick(), changed = 0; // by the clock, not poll's return: a busy socket can't starve the pet
        wl_flush();
        if (wait < 0 || wait > 1000) wl_rest(); // 1000: past any frame time, else rest between frames
        if (poll(p, 2, wait) < 0) continue;
        if (p[0].revents) changed |= wl_dispatch();
        if (p[1].revents) changed |= wm_read();
        if (changed) pet_changed();
    }
}

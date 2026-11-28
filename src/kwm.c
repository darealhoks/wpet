#include <errno.h>
#include <fcntl.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/socket.h>
#include <sys/un.h>
#include <unistd.h>
#include "wpet.h"

#define MAXWIN 128

static int fd = -1;
static char buf[4096];
static size_t len;
static int skip; // inside an oversized line, discard to its newline
static Win wins[MAXWIN];
static int nwin;
static char focus[32];

static int dial(void) {
    const char *rt = getenv("XDG_RUNTIME_DIR"), *wd = getenv("WAYLAND_DISPLAY");
    struct sockaddr_un sa = { .sun_family = AF_UNIX };
    if (!rt || !wd || (size_t)snprintf(sa.sun_path, sizeof sa.sun_path, "%s/kwm-%s.sock", rt, wd) >= sizeof sa.sun_path)
        return -1;
    int s = socket(AF_UNIX, SOCK_STREAM | SOCK_CLOEXEC | SOCK_NONBLOCK, 0);
    if (s < 0) return -1;
    if (connect(s, (struct sockaddr *)&sa, sizeof sa) < 0) { close(s); return -1; }
    return s;
}

int kwm_connect(void) {
    if ((fd = dial()) < 0) { perror("wpet: kwm socket"); exit(1); }
    return fd;
}

static Win *find(uint64_t id) {
    for (int i = 0; i < nwin; i++) if (wins[i].id == id) return &wins[i];
    return NULL;
}

static void parse(char *l) {
    char out[32];
    unsigned long long id;
    Win w;
    if (!strncmp(l, "win ", 4)) {
        if (sscanf(l + 4, "%31s %llx %d %d %d %d %d", out, &id, &w.x, &w.y, &w.w, &w.h, &w.floating) != 7) return;
        if (w.w <= 0 || w.h <= 0 || w.w > 1 << 16 || w.h > 1 << 16 || w.x < -(1 << 16) || w.x > 1 << 16 || w.y < -(1 << 16) || w.y > 1 << 16) return;
        w.id = id;
        memcpy(w.out, out, sizeof out);
        Win *d = find(id);
        if (!d) {
            if (nwin == MAXWIN) return; // ponytail: windows past 128 are invisible to the pet
            d = &wins[nwin++];
        }
        *d = w;
    } else if (sscanf(l, "unwin %llx", &id) == 1) {
        Win *d = find(id);
        if (d) *d = wins[--nwin];
    } else if (sscanf(l, "focus %31s", out) == 1) {
        memcpy(focus, out, sizeof out);
    } else if (sscanf(l, "gone %31s", out) == 1) {
        for (int i = nwin - 1; i >= 0; i--)
            if (!strcmp(wins[i].out, out)) wins[i] = wins[--nwin];
    }
}

void kwm_read(void) {
    for (;;) {
        if (len == sizeof buf - 1) { len = 0; skip = 1; } // a full buffer would read 0 and fake eof
        ssize_t n = read(fd, buf + len, sizeof buf - 1 - len);
        if (n < 0 && errno == EINTR) continue;
        if (n < 0 && (errno == EAGAIN || errno == EWOULDBLOCK)) return;
        if (n <= 0) {
            // kwm drops clients that fall behind; reconnect once for a fresh snapshot
            nwin = 0;
            len = 0;
            skip = 0;
            int s = dial();
            if (s < 0) { fputs("wpet: kwm ipc closed\n", stderr); exit(1); }
            if (dup3(s, fd, O_CLOEXEC) < 0) exit(1); // keep the fd main.c polls
            close(s);
            return;
        }
        len += (size_t)n;
        char *nl;
        while ((nl = memchr(buf, '\n', len))) {
            *nl = 0;
            if (!skip) parse(buf);
            skip = 0;
            len -= (size_t)(nl + 1 - buf);
            memmove(buf, nl + 1, len);
        }
    }
}

int kwm_count(void) { return nwin; }
const Win *kwm_win(int i) { return &wins[i]; }
const Win *kwm_find(uint64_t id) { return find(id); }
const char *kwm_focus(void) { return focus; }

#include <err.h>
#include <fcntl.h>
#include <stdio.h>
#include <string.h>
#include <unistd.h>
#include "wpet.h"

#define MAXWIN 128

Win kwm_wins[MAXWIN];
int kwm_nwin;
char kwm_focus[32];
static int fd = -1;
static char buf[4096];
static size_t len;
static int skip;  // inside an oversized line, discard to its newline
static int alive; // this connection has sent something

int kwm_connect(void) { return fd = dial("%s/kwm-%s.sock"); }

Win *kwm_find(uint64_t id) {
    for (Win *w = kwm_wins; w < kwm_wins + kwm_nwin; w++) if (w->id == id) return w;
    return NULL;
}

static void parse(const char *l) {
    char out[32];
    unsigned long long id;
    Win w, *d;
    if (!strncmp(l, "win ", 4)) { // a trailing floating flag is not read
        if (sscanf(l + 4, "%31s %llx %d %d %d %d", w.out, &id, &w.x, &w.y, &w.w, &w.h) != 6) return;
        if (w.w <= 0 || w.h <= 0 || w.w > 1 << 16 || w.h > 1 << 16 || w.x < -(1 << 16) || w.x > 1 << 16 || w.y < -(1 << 16) || w.y > 1 << 16) return;
        w.id = id;
        if (!(d = kwm_find(id))) {
            if (kwm_nwin == MAXWIN) return; // ponytail: windows past 128 are invisible to the pet
            d = &kwm_wins[kwm_nwin++];
        }
        *d = w;
    } else if (sscanf(l, "unwin %llx", &id) == 1) {
        if ((d = kwm_find(id))) *d = kwm_wins[--kwm_nwin];
    } else if (sscanf(l, "gone %31s", out) == 1) {
        for (int i = kwm_nwin - 1; i >= 0; i--)
            if (!strcmp(kwm_wins[i].out, out)) kwm_wins[i] = kwm_wins[--kwm_nwin];
    } else {
        sscanf(l, "focus %31s", kwm_focus); // stores nothing unless it is a focus line
    }
}

void kwm_read(void) {
    if (len == sizeof buf - 1) { len = 0; skip = 1; } // a full buffer would read 0 and fake eof
    ssize_t n = read(fd, buf + len, sizeof buf - 1 - len);
    if (n <= 0) { // kwm drops clients that fall behind; reconnect for a fresh snapshot
        if (!alive) errx(1, "kwm closed the socket");
        int s = dial("%s/kwm-%s.sock");
        if (dup3(s, fd, O_CLOEXEC) < 0) err(1, "dup3"); // keep the fd main.c polls
        close(s);
        kwm_nwin = len = skip = alive = 0;
        return;
    }
    alive = 1;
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

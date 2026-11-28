#include <err.h>
#include <fcntl.h>
#include <stdio.h>
#include <string.h>
#include <unistd.h>
#include "wpet.h"

#define MAXWIN 128
#define LIM (1 << 16) // geometry past this is refused: pet.c adds rects without overflow checks
#define SOCK "%s/kwm-%s.sock"

Win wm_wins[MAXWIN];
int wm_nwin;
char wm_focus[32];
static int fd = -1;
static char buf[4096];
static size_t len;
static int skip;  // inside an oversized line, discard to its newline
static int alive; // this connection has sent something

int wm_connect(void) { return fd = dial(SOCK); }

static Win *find(uint64_t id) {
    for (Win *w = wm_wins; w < wm_wins + wm_nwin; w++) if (w->id == id) return w;
    return NULL;
}

const Win *wm_find(uint64_t id) { return find(id); }

// 1 if the line changed wins or focus; tags and title lines are wisp's
static int parse(const char *l) {
    char name[32], more[2];
    unsigned long long id;
    Win w = { 0 }, *d;
    if (!strncmp(l, "win ", 4)) {
        // %*1[ ] fails a name over 31 chars; the trailing floating flag is not read
        if (sscanf(l + 4, "%31s%*1[ ]%llx %d %d %d %d", w.out, &id, &w.x, &w.y, &w.w, &w.h) != 6) return 0;
        if (!id || w.w <= 0 || w.h <= 0 || w.w > LIM || w.h > LIM) return 0;
        if (w.x < -LIM || w.x > LIM || w.y < -LIM || w.y > LIM) return 0;
        w.id = id;
        if (!(d = find(id))) {
            if (wm_nwin == MAXWIN) return 0; // ponytail: windows past 128 are invisible to the pet
            d = &wm_wins[wm_nwin++];
        }
        *d = w;
    } else if (sscanf(l, "unwin %llx", &id) == 1) {
        if ((d = find(id))) *d = wm_wins[--wm_nwin];
    } else if (sscanf(l, "gone %31s", name) == 1) {
        for (int i = wm_nwin - 1; i >= 0; i--)
            if (!strcmp(wm_wins[i].out, name)) wm_wins[i] = wm_wins[--wm_nwin];
    } else if (sscanf(l, "focus %31s%1[^ ]", name, more) == 1) { // a name over 31 chars is refused, as in win
        strcpy(wm_focus, name);
    } else {
        return 0;
    }
    return 1;
}

int wm_read(void) {
    int changed = 0;
    if (len == sizeof buf - 1) { len = 0; skip = 1; } // a full buffer would read 0 and fake eof
    ssize_t n = read(fd, buf + len, sizeof buf - 1 - len);
    if (n <= 0) { // kwm drops clients that fall behind; reconnect for a fresh snapshot
        if (!alive) errx(1, "kwm closed the socket");
        int s = dial(SOCK);
        if (dup3(s, fd, O_CLOEXEC) < 0) err(1, "dup3"); // keep the fd main.c polls
        close(s);
        wm_nwin = len = skip = alive = 0;
        return 1;
    }
    alive = 1;
    len += (size_t)n;
    char *nl;
    while ((nl = memchr(buf, '\n', len))) {
        *nl = 0;
        if (!skip) changed |= parse(buf);
        skip = 0;
        len -= (size_t)(nl + 1 - buf);
        memmove(buf, nl + 1, len);
    }
    return changed;
}

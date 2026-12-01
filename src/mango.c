#include <err.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/epoll.h>
#include <sys/socket.h>
#include <sys/un.h>
#include <unistd.h>
#include "wpet.h"

#define MAXWIN 128
#define MAXMON 8

typedef struct { char name[32]; int x, y, active; } Mon;
typedef struct { // one watch socket: a JSON snapshot per line, its array's elements cut out one by one
    int fd, depth, str, esc, slen, olen, mid, done; // done: 1 root closed, 2 bytes after it
    char obj[2048];
    void (*elem)(const char *o);
} Sock;

Win wm_wins[MAXWIN];
int wm_nwin;
char wm_focus[32];
static Win cli[MAXWIN]; // layout coords
static Mon mon[MAXMON];
static int ncli, nmon, ep = -1, alive;

Win *wm_find(uint64_t id) {
    for (Win *w = wm_wins; w < wm_wins + wm_nwin; w++)
        if (w->id == id) return w;
    return NULL;
}

static int num(const char *o, const char *k, int *v) { // within ±LIM
    const char *p = strstr(o, k);
    if (!p) return 0;
    char *e;
    long l = strtol(p += strlen(k), &e, 10);
    *v = (int)l;
    return e != p && l >= -LIM && l <= LIM;
}

static int name(const char *o, const char *k, char *dst) { // a value over 31 chars is refused
    const char *p = strstr(o, k);
    size_t l = p ? strcspn(p += strlen(k), "\"") : 0;
    if (!l || l > 31 || !p[l]) return 0;
    memcpy(dst, p, l);
    dst[l] = 0;
    return 1;
}

static void client(const char *o) {
    Win w = { 0 };
    const char *p = strstr(o, "\"id\":");
    long long id = p ? strtoll(p + 5, NULL, 10) : 0;
    if (ncli >= MAXWIN || id <= 0 || id > UINT32_MAX || !strstr(o, "\"is_visible\":true") || strstr(o, "\"is_minimized\":true")) return;
    if (!name(o, "\"monitor\":\"", w.out) || !num(o, "\"x\":", &w.x) || !num(o, "\"y\":", &w.y)) return;
    if (!num(o, "\"width\":", &w.w) || !num(o, "\"height\":", &w.h) || w.w < 1 || w.h < 1) return;
    w.id = (uint64_t)id;
    cli[ncli++] = w;
}

static void monitor(const char *o) {
    Mon m = { .active = !!strstr(o, "\"active\":true") };
    if (nmon < MAXMON && name(o, "\"name\":\"", m.name) && num(o, "\"x\":", &m.x) && num(o, "\"y\":", &m.y)) mon[nmon++] = m;
}

static Sock cs = { .elem = client }, ms = { .elem = monitor };

static int rebuild(void) { // 1 if wm_wins or wm_focus changed
    int n = 0, changed = 0;
    for (const Mon *m = mon; m < mon + nmon; m++)
        if (m->active && strcmp(wm_focus, m->name)) strcpy(wm_focus, m->name), changed = 1;
    for (const Win *c = cli; c < cli + ncli; c++)
        for (const Mon *m = mon; m < mon + nmon; m++) {
            Win w = *c;
            if (strcmp(w.out, m->name) || (w.x -= m->x) < -LIM || w.x > LIM || (w.y -= m->y) < -LIM || w.y > LIM) continue;
            if (n >= wm_nwin || memcmp(&wm_wins[n], &w, sizeof w)) changed = 1;
            wm_wins[n++] = w;
            break;
        }
    changed |= n != wm_nwin;
    wm_nwin = n;
    return changed;
}

// unformatted cJSON, so a newline only ends a snapshot. strings past 32 bytes are cut (titles are
// unbounded) and nesting below an element is dropped, so a key pattern found in obj is a real key
// a snapshot counts only once its line ends clean: mango ignores a short send, so a line can be cut
static int feed(Sock *s, const char *b, ssize_t len) { // -1: a cut or junk line, reconnect
    int changed = 0;
    for (const char *c = b; c < b + len; c++) {
        if (*c == '\n') {
            if (s->mid && s->done != 1) return -1;
            if (s->mid) alive = 1, changed |= !(s == &cs ? ms : cs).mid && rebuild(); // else the other's end rebuilds
            s->depth = s->str = s->mid = s->done = 0;
            continue;
        }
        s->mid = 1;
        if (s->done) { s->done = 2; continue; }
        if (s->str) {
            if (s->esc) s->esc = 0;
            else if (*c == '\\') s->esc = 1;
            else if (*c == '"') s->str = 0;
            if (s->str && ++s->slen > 32) continue;
        } else if (*c == '"') {
            s->str = 1, s->slen = 0, s->esc = 0;
        } else if (*c == '{' || *c == '[') {
            if (s->depth == 0) *(s == &cs ? &ncli : &nmon) = 0;
            if (s->depth == 2) s->olen = 0;
            s->depth += s->depth < 99;
        } else if (*c == '}' || *c == ']') {
            if (s->depth == 3 && s->olen < (int)sizeof s->obj - 1) {
                s->obj[s->olen++] = *c;
                s->obj[s->olen] = 0;
                s->elem(s->obj);
            }
            if (s->depth > 0 && --s->depth == 0) s->done = 1;
            continue;
        }
        if (s->depth == 3 && s->olen < (int)sizeof s->obj - 1) s->obj[s->olen++] = *c; // an overlong element is dropped at its end
        else if (s->depth == 3) s->olen = sizeof s->obj;
    }
    return changed;
}

static void watch(Sock *s, const char *cmd) {
    const char *path = getenv("MANGO_INSTANCE_SIGNATURE");
    struct sockaddr_un sa = { .sun_family = AF_UNIX };
    if (!path || strlen(path) >= sizeof sa.sun_path) errx(1, "MANGO_INSTANCE_SIGNATURE unset or too long");
    strcpy(sa.sun_path, path);
    s->fd = socket(AF_UNIX, SOCK_STREAM | SOCK_CLOEXEC, 0);
    if (s->fd < 0 || connect(s->fd, (struct sockaddr *)&sa, sizeof sa) < 0) err(1, "connect %s", path);
    if (write(s->fd, cmd, strlen(cmd)) < 0) err(1, "mango ipc");
    if (epoll_ctl(ep, EPOLL_CTL_ADD, s->fd, &(struct epoll_event){ .events = EPOLLIN, .data.ptr = s }) < 0) err(1, "epoll_ctl");
    s->depth = s->str = s->mid = s->done = 0;
}

// one fd for main to poll: an epoll set over both watches, one connection each
int wm_connect(void) {
    if (ep < 0 && (ep = epoll_create1(EPOLL_CLOEXEC)) < 0) err(1, "epoll");
    watch(&cs, "watch all-clients\n");
    watch(&ms, "watch all-monitors\n");
    return ep;
}

int wm_read(void) {
    static char buf[4096];
    struct epoll_event ev[2];
    int changed = 0, n = epoll_wait(ep, ev, 2, 0);
    for (int i = 0; i < n; i++) {
        Sock *s = ev[i].data.ptr;
        ssize_t len = read(s->fd, buf, sizeof buf);
        int f = len > 0 ? feed(s, buf, len) : -1;
        if (f < 0) { // mango drops a watcher whose send fails; reconnect for a fresh snapshot
            if (!alive) errx(1, "mango closed the socket");
            close(cs.fd), close(ms.fd);
            ncli = nmon = alive = 0;
            wm_connect();
            return rebuild();
        }
        changed |= f;
    }
    return changed;
}

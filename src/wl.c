#include "wpet.h"

#include <errno.h>
#include <fcntl.h>
#include <poll.h>
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>
#include <sys/mman.h>
#include <sys/socket.h>
#include <sys/un.h>

enum {
    ID_DISPLAY = 1, ID_REGISTRY = 2,
    DISPLAY_SYNC = 0, DISPLAY_GET_REGISTRY = 1, DISPLAY_EV_ERROR = 0,
    REGISTRY_BIND = 0, REGISTRY_EV_GLOBAL = 0, REGISTRY_EV_REMOVE = 1,
    COMPOSITOR_CREATE_SURFACE = 0,
    SHM_CREATE_POOL = 0, POOL_CREATE_BUFFER = 0, SHM_ARGB8888 = 0,
    SURFACE_DESTROY = 0, SURFACE_ATTACH = 1,
    SURFACE_COMMIT = 6, SURFACE_SET_BUFFER_SCALE = 8, SURFACE_DAMAGE_BUFFER = 9,
    OUTPUT_EV_GEOMETRY = 0, OUTPUT_EV_MODE = 1, OUTPUT_EV_SCALE = 3, OUTPUT_EV_NAME = 4,
    LSHELL_GET_LAYER_SURFACE = 0, LAYER_TOP = 2,
    LS_SET_SIZE = 0, LS_SET_ANCHOR = 1, LS_SET_EXCLUSIVE_ZONE = 2, LS_SET_MARGIN = 3,
    LS_SET_KEYBOARD = 4, LS_ACK_CONFIGURE = 6, LS_DESTROY = 7,
    LS_EV_CONFIGURE = 0, LS_EV_CLOSED = 1, ANCHOR_TOP = 1, ANCHOR_LEFT = 4,
    SEAT_GET_POINTER = 0, SEAT_EV_CAPS = 0, SEAT_CAP_POINTER = 1,
    PTR_EV_ENTER = 0, PTR_EV_LEAVE = 1, PTR_EV_BUTTON = 3,
    RELMGR_GET_RELATIVE_POINTER = 1, REL_EV_MOTION = 0,
    XDGMGR_GET_OUTPUT = 1, XDGOUT_DESTROY = 0, XDGOUT_EV_POS = 0,
    BTN_LEFT = 0x110, BTN_RIGHT = 0x111, BTN_MIDDLE = 0x112,
};

#define MAX_OUT 8
#define BUF_BYTES (SPR_BUF * SPR_BUF * 4)

typedef struct { uint32_t id, gname; char name[32]; int mw, mh, scale, transform, lx, ly; uint32_t xid; } Out;

static int fd = -1;
static uint32_t next_id = ID_REGISTRY;
static uint32_t rbuf[2048];
static int rlen;
static uint32_t compositor, shm, lshell, sync_cb, seat, pointer, relmgr, relptr, xdgmgr;
static int ptr_on, held, ptr_dirty, rel_x, rel_y; // rel_x/y: sub-pixel motion remainder, wl_fixed
static int sync_done;
static Out outs[MAX_OUT];

static uint32_t bufs[2], clear_buf; // clear_buf: 2x2 transparent, worn by hold_surf
static int busy[2];
static uint32_t *pix;

static struct {
    uint32_t surf, ls;
    int out, configured;
    const uint32_t *shown, *want;
    int x, y;                // margin
} pet = { .out = -1 };
static uint32_t hold_surf, hold_ls; // surface a drag began on: keeps the grab while she is shown on another output

static _Noreturn void die(const char *fmt, ...) {
    va_list ap;
    va_start(ap, fmt);
    fputs("wpet: ", stderr);
    vfprintf(stderr, fmt, ap);
    fputc('\n', stderr);
    va_end(ap);
    exit(1);
}

static uint32_t new_id(void) { return ++next_id; }

static void send_msg(const uint32_t *b, unsigned len, int sfd) {
    unsigned off = 0;
    union { char b[CMSG_SPACE(sizeof(int))]; struct cmsghdr a; } c;
    memset(&c, 0, sizeof c);
    while (off < len) {
        struct iovec iov = { (char *)b + off, len - off };
        struct msghdr m = { .msg_iov = &iov, .msg_iovlen = 1 };
        if (sfd >= 0 && off == 0) {   // the fd rides only the first byte
            m.msg_control = c.b;
            m.msg_controllen = CMSG_LEN(sizeof(int));
            struct cmsghdr *h = CMSG_FIRSTHDR(&m);
            h->cmsg_level = SOL_SOCKET;
            h->cmsg_type = SCM_RIGHTS;
            h->cmsg_len = CMSG_LEN(sizeof(int));
            memcpy(CMSG_DATA(h), &sfd, sizeof(int));
        }
        ssize_t n = sendmsg(fd, &m, MSG_NOSIGNAL);
        if (n < 0) {
            if (errno == EINTR) continue;
            if (errno == EAGAIN) {
                struct pollfd p = { fd, POLLOUT, 0 };
                poll(&p, 1, -1);
                continue;
            }
            die("wayland send: %s", strerror(errno));
        }
        off += (unsigned)n;
    }
}

static void req(uint32_t obj, uint16_t op, const uint32_t *a, int n, int sfd) {
    uint32_t b[16];
    b[0] = obj;
    b[1] = (uint32_t)(8 + n * 4) << 16 | op;
    memcpy(b + 2, a, (size_t)n * 4);
    send_msg(b, 8 + n * 4, sfd);
}

#define REQ(obj, op, ...) do { uint32_t a_[] = { __VA_ARGS__ }; \
    req(obj, op, a_, sizeof a_ / 4, -1); } while (0)
#define REQ0(obj, op) req(obj, op, NULL, 0, -1)

// string arg sits between pre[] and post[]; s is compositor-supplied (iface names)
static void req_str(uint32_t obj, uint16_t op, const uint32_t *pre, int npre,
                    const char *s, const uint32_t *post, int npost) {
    uint32_t b[32] = { 0 };
    int sl = (int)strlen(s) + 1, words = (sl + 3) / 4, p = 2;
    if (2 + npre + 1 + words + npost > 32) die("string arg too long");
    b[0] = obj;
    for (int i = 0; i < npre; i++) b[p++] = pre[i];
    b[p++] = (uint32_t)sl;
    memcpy(b + p, s, (size_t)sl);
    p += words;
    for (int i = 0; i < npost; i++) b[p++] = post[i];
    b[1] = (uint32_t)(p * 4) << 16 | op;
    send_msg(b, (unsigned)p * 4, -1);
}

static uint32_t gbind(uint32_t gname, const char *iface, uint32_t ver) {
    uint32_t id = new_id(), pre[] = { gname }, post[] = { ver, id };
    req_str(ID_REGISTRY, REGISTRY_BIND, pre, 1, iface, post, 2);
    return id;
}

// returns byte length of the wire string at body+off incl. padding, or 0 if malformed
static uint32_t wire_str(const uint8_t *body, uint32_t len, uint32_t off, const char **s) {
    if (off + 4 > len) return 0;
    uint32_t sl;
    memcpy(&sl, body + off, 4);
    if (sl == 0 || sl > len - off - 4 || body[off + 4 + sl - 1]) return 0;
    *s = (const char *)body + off + 4;
    return 4 + ((sl + 3) & ~3u);
}

static int out_by_id(uint32_t id) {
    for (int i = 0; i < MAX_OUT; i++) if (id && outs[i].id == id) return i;
    return -1;
}

// logical position only arrives through xdg-output; wl_output.geometry x/y is always 0 on wlroots
static void xdg_bind(void) {
    for (int i = 0; xdgmgr && i < MAX_OUT; i++)
        if (outs[i].id && !outs[i].xid) REQ(xdgmgr, XDGMGR_GET_OUTPUT, outs[i].xid = new_id(), outs[i].id);
}

static void hold_drop(void) {
    if (hold_ls) REQ0(hold_ls, LS_DESTROY);
    if (hold_surf) REQ0(hold_surf, SURFACE_DESTROY);
    hold_ls = hold_surf = 0;
}

static void surf_drop(void) {
    if (pet.ls) REQ0(pet.ls, LS_DESTROY);
    if (pet.surf) REQ0(pet.surf, SURFACE_DESTROY);
    pet.ls = pet.surf = 0;
    pet.out = -1;
    pet.configured = 0;
    pet.shown = NULL;
    busy[0] = busy[1] = 0;   // surface gone, the compositor drops its hold on them
}

static void pet_destroy(void) {
    if (ptr_on) pet_input(IN_DROP, 0, 0); // the release would go to a dead surface
    ptr_on = held = 0;
    hold_drop();
    surf_drop();
}

static void pet_commit(void) {
    REQ(pet.ls, LS_SET_MARGIN, (uint32_t)pet.y, 0, 0, (uint32_t)pet.x);
    if (pet.want != pet.shown) {
        int b = !busy[0] ? 0 : !busy[1] ? 1 : -1;
        if (b >= 0) {
            memcpy(pix + b * SPR_BUF * SPR_BUF, pet.want, BUF_BYTES);
            REQ(pet.surf, SURFACE_ATTACH, bufs[b], 0, 0);
            REQ(pet.surf, SURFACE_DAMAGE_BUFFER, 0, 0, SPR_BUF, SPR_BUF);
            busy[b] = 1;
            pet.shown = pet.want;
        }
    }
    REQ0(pet.surf, SURFACE_COMMIT);
}

static void handle(uint32_t obj, uint16_t op, const uint8_t *body, uint32_t len) {
    uint32_t a[4] = { 0 };
    memcpy(a, body, len < 16 ? len : 16);
    if (obj == ID_DISPLAY) {
        if (op != DISPLAY_EV_ERROR) return;   // delete_id: ids are never reused
        const char *s = "?";
        if (len < 8 || !wire_str(body, len, 8, &s)) s = "?";
        die("wayland error obj=%u code=%u: %s", a[0], a[1], s);
    }
    if (obj == ID_REGISTRY && op == REGISTRY_EV_GLOBAL) {
        const char *iface;
        uint32_t n = wire_str(body, len, 4, &iface), ver;
        if (!n || 4 + n + 4 > len) return;
        memcpy(&ver, body + 4 + n, 4);
        if (!compositor && !strcmp(iface, "wl_compositor") && ver >= 4)
            compositor = gbind(a[0], iface, 4);
        else if (!shm && !strcmp(iface, "wl_shm"))
            shm = gbind(a[0], iface, 1);
        else if (!lshell && !strcmp(iface, "zwlr_layer_shell_v1"))
            lshell = gbind(a[0], iface, 1);
        else if (!seat && !strcmp(iface, "wl_seat"))
            seat = gbind(a[0], iface, 1); // v1: no frame/axis_source events to skip
        else if (!relmgr && !strcmp(iface, "zwp_relative_pointer_manager_v1"))
            relmgr = gbind(a[0], iface, 1);
        else if (!xdgmgr && !strcmp(iface, "zxdg_output_manager_v1"))
            { xdgmgr = gbind(a[0], iface, 1); xdg_bind(); }
        else if (!strcmp(iface, "wl_output") && ver >= 4) {
            int i = 0;
            for (; i < MAX_OUT && outs[i].id; i++) {}
            if (i == MAX_OUT) { fputs("wpet: too many outputs, ignoring one\n", stderr); return; }
            outs[i] = (Out){ .id = gbind(a[0], iface, 4), .gname = a[0], .scale = 1 };
            xdg_bind();
        }
        return;
    }
    if (obj == ID_REGISTRY && op == REGISTRY_EV_REMOVE && len >= 4) {
        for (int i = 0; i < MAX_OUT; i++)
            if (outs[i].id && outs[i].gname == a[0]) {
                if (pet.out == i) pet_destroy();
                if (outs[i].xid) REQ0(outs[i].xid, XDGOUT_DESTROY);
                outs[i] = (Out){ 0 };   // wl_output v4 has release, but the global is gone anyway
            }
        return;
    }
    if (obj == sync_cb) { sync_cb = 0; sync_done = 1; return; }
    if (seat && obj == seat) {
        if (op == SEAT_EV_CAPS && len >= 4 && a[0] & SEAT_CAP_POINTER && !pointer) {
            pointer = new_id();
            REQ(seat, SEAT_GET_POINTER, pointer);
            if (relmgr) REQ(relmgr, RELMGR_GET_RELATIVE_POINTER, relptr = new_id(), pointer);
        }
        return;
    }
    if (pointer && obj == pointer) {
        // a held button keeps focus here (implicit grab), so relative motion and the release still arrive
        if (op == PTR_EV_ENTER) ptr_on = len >= 16 && pet.surf && a[1] == pet.surf;
        else if (op == PTR_EV_LEAVE) { if (ptr_on) ptr_dirty |= pet_input(IN_DROP, 0, 0); ptr_on = held = 0; hold_drop(); }
        if (!ptr_on) return;
        if (op != PTR_EV_BUTTON || len < 16) return;
        int ev = a[2] == BTN_LEFT ? (a[3] ? IN_GRAB : IN_DROP)
               : !a[3] ? -1 : a[2] == BTN_RIGHT ? IN_PET : a[2] == BTN_MIDDLE ? IN_NAP : -1;
        if (ev == IN_GRAB) { rel_x = rel_y = 0; held = 1; }
        if (ev >= 0) ptr_dirty |= pet_input(ev, 0, 0);
        if (ev == IN_DROP) { held = 0; if (hold_surf) { hold_drop(); ptr_on = 0; } } // focus was the holder
        return;
    }
    // deltas, not surface-local coords: those are against a margin the compositor may not have applied yet
    if (relptr && obj == relptr) {
        if (op != REL_EV_MOTION || len < 16 || !ptr_on) return;
        rel_x += (int32_t)a[2];
        rel_y += (int32_t)a[3];
        int dx = rel_x / 256, dy = rel_y / 256;
        rel_x -= dx * 256;
        rel_y -= dy * 256;
        if (dx || dy) ptr_dirty |= pet_input(IN_MOVE, dx, dy);
        return;
    }
    if (obj == bufs[0] || obj == bufs[1]) {
        busy[obj == bufs[1]] = 0;
        if (pet.surf && pet.configured && pet.want != pet.shown) pet_commit(); // a frame skipped while both were busy
        return;
    }
    if (hold_ls && obj == hold_ls) { if (op == LS_EV_CLOSED) pet_destroy(); return; }
    if (pet.ls && obj == pet.ls) {
        if (op == LS_EV_CLOSED) { pet_destroy(); return; }
        if (op != LS_EV_CONFIGURE || len < 12) return;
        REQ(pet.ls, LS_ACK_CONFIGURE, a[0]);
        pet.configured = 1;
        pet_commit();
        return;
    }
    for (int i = 0; i < MAX_OUT; i++)
        if (outs[i].xid && obj == outs[i].xid) {
            if (op == XDGOUT_EV_POS && len >= 8) { outs[i].lx = (int32_t)a[0]; outs[i].ly = (int32_t)a[1]; }
            return;
        }
    int o = out_by_id(obj);
    if (o < 0) return;
    Out *out = &outs[o];
    if (op == OUTPUT_EV_GEOMETRY) {
        const char *s;
        uint32_t off = 20, n;
        for (int k = 0; k < 2; k++, off += n)
            if (!(n = wire_str(body, len, off, &s))) return;
        if (off + 4 <= len) memcpy(&out->transform, body + off, 4);
    } else if (op == OUTPUT_EV_MODE && len >= 16 && (a[0] & 1)) {   // flag 1 = current
        out->mw = (int)a[1];
        out->mh = (int)a[2];
    } else if (op == OUTPUT_EV_SCALE && len >= 4) {
        out->scale = (int)a[0] < 1 ? 1 : (int)a[0];
    } else if (op == OUTPUT_EV_NAME) {
        const char *s;
        if (wire_str(body, len, 0, &s)) snprintf(out->name, sizeof out->name, "%s", s);
    }
}

// 0 on EAGAIN, -1 on eof/error
static int recv_some(void) {
    union { char b[CMSG_SPACE(8 * sizeof(int))]; struct cmsghdr a; } c;
    struct iovec iov = { (char *)rbuf + rlen, sizeof rbuf - (size_t)rlen };
    struct msghdr m = { .msg_iov = &iov, .msg_iovlen = 1,
                        .msg_control = c.b, .msg_controllen = sizeof c.b };
    ssize_t n = recvmsg(fd, &m, MSG_DONTWAIT | MSG_CMSG_CLOEXEC);
    if (n < 0) return errno == EAGAIN || errno == EINTR ? 0 : -1;
    if (n == 0) return -1;
    for (struct cmsghdr *h = CMSG_FIRSTHDR(&m); h; h = CMSG_NXTHDR(&m, h))
        if (h->cmsg_level == SOL_SOCKET && h->cmsg_type == SCM_RIGHTS) {
            int nf = (int)((h->cmsg_len - CMSG_LEN(0)) / sizeof(int));
            for (int i = 0; i < nf; i++) {
                int f;
                memcpy(&f, CMSG_DATA(h) + i * sizeof(int), sizeof f);
                close(f);   // no event wpet handles carries an fd
            }
        }
    rlen += (int)n;
    return 1;
}

static void parse(void) {
    int pos = 0;
    while (rlen - pos >= 8) {
        uint32_t *h = (uint32_t *)((uint8_t *)rbuf + pos);
        uint32_t size = h[1] >> 16;
        if (size < 8 || size & 3 || size > sizeof rbuf) die("bad wayland message size %u", size);
        if ((uint32_t)(rlen - pos) < size) break;
        handle(h[0], (uint16_t)h[1], (uint8_t *)(h + 2), size - 8);
        pos += (int)size;
    }
    memmove(rbuf, (uint8_t *)rbuf + pos, (size_t)(rlen - pos));
    rlen -= pos;
}

int wl_dispatch(void) {
    int r;
    ptr_dirty = 0;
    while ((r = recv_some()) > 0) parse();
    if (r < 0) die("wayland connection lost");
    return ptr_dirty;
}

void wl_flush(void) {}   // requests are written synchronously by send_msg

static void roundtrip(void) {
    sync_cb = new_id();
    sync_done = 0;
    REQ(ID_DISPLAY, DISPLAY_SYNC, sync_cb);
    while (!sync_done) {
        struct pollfd p = { fd, POLLIN, 0 };
        if (poll(&p, 1, -1) < 0 && errno != EINTR) die("poll: %s", strerror(errno));
        wl_dispatch();
    }
}

int wl_init(void) {
    const char *dir = getenv("XDG_RUNTIME_DIR"), *disp = getenv("WAYLAND_DISPLAY");
    if (!disp) disp = "wayland-0";
    struct sockaddr_un sa = { .sun_family = AF_UNIX };
    int n = disp[0] == '/' ? snprintf(sa.sun_path, sizeof sa.sun_path, "%s", disp)
                           : snprintf(sa.sun_path, sizeof sa.sun_path, "%s/%s", dir ? dir : "", disp);
    if (!dir && disp[0] != '/') die("XDG_RUNTIME_DIR not set");
    if (n <= 0 || n >= (int)sizeof sa.sun_path) die("wayland socket path too long");
    fd = socket(AF_UNIX, SOCK_STREAM | SOCK_CLOEXEC, 0);
    if (fd < 0 || connect(fd, (struct sockaddr *)&sa, sizeof sa) < 0)
        die("connect %s: %s", sa.sun_path, strerror(errno));

    REQ(ID_DISPLAY, DISPLAY_GET_REGISTRY, ID_REGISTRY);
    roundtrip();
    if (!compositor) die("no wl_compositor v4");
    if (!shm) die("no wl_shm");
    if (!lshell) die("no zwlr_layer_shell_v1");
    if (!relmgr) fputs("wpet: no zwp_relative_pointer_manager_v1, dragging disabled\n", stderr);
    for (int tries = 0, unnamed = 1; unnamed; tries++) {
        roundtrip();
        unnamed = 0;
        for (int i = 0; i < MAX_OUT; i++) unnamed |= outs[i].id && !outs[i].name[0];
        if (unnamed && tries > 3) die("outputs never sent a name");
    }

    int mfd = memfd_create("wpet", MFD_CLOEXEC);
    if (mfd < 0 || ftruncate(mfd, 2 * BUF_BYTES + 16) < 0) die("memfd: %s", strerror(errno));
    pix = mmap(NULL, 2 * BUF_BYTES, PROT_READ | PROT_WRITE, MAP_SHARED, mfd, 0);
    if (pix == MAP_FAILED) die("mmap: %s", strerror(errno));
    uint32_t pool = new_id();
    req(shm, SHM_CREATE_POOL, (uint32_t[]){ pool, 2 * BUF_BYTES + 16 }, 2, mfd);   // fd arg travels out of band
    close(mfd);
    for (int i = 0; i < 2; i++) {
        bufs[i] = new_id();
        REQ(pool, POOL_CREATE_BUFFER, bufs[i], (uint32_t)(i * BUF_BYTES), SPR_BUF, SPR_BUF,
            SPR_BUF * 4, SHM_ARGB8888);
    }
    REQ(pool, POOL_CREATE_BUFFER, clear_buf = new_id(), 2 * BUF_BYTES, 2, 2, 8, SHM_ARGB8888);
    return fd;
}

int wl_out_count(void) {
    int n = 0;
    for (int i = 0; i < MAX_OUT; i++) if (outs[i].id) n = i + 1;
    return n;
}

int wl_out_find(const char *name) {
    for (int i = 0; i < MAX_OUT; i++)
        if (outs[i].id && outs[i].name[0] && !strcmp(outs[i].name, name)) return i;
    return -1;
}

const char *wl_out_name(int o) {
    return o >= 0 && o < MAX_OUT && outs[o].id && outs[o].name[0] ? outs[o].name : NULL;
}

void wl_out_size(int o, int *w, int *h) {
    *w = *h = 0;
    if (o < 0 || o >= MAX_OUT || !outs[o].id) return;
    Out *out = &outs[o];
    int lw = out->mw / out->scale, lh = out->mh / out->scale;
    if (out->transform & 1) { int t = lw; lw = lh; lh = t; }   // 90/270, flipped or not
    *w = lw;
    *h = lh;
}

int wl_out_at(int o, int *x, int *y) {
    if (!xdgmgr || o < 0 || o >= MAX_OUT || !outs[o].id) return -1;
    int gx = outs[o].lx + *x, gy = outs[o].ly + *y, w, h;
    for (int i = 0; i < MAX_OUT; i++) {
        wl_out_size(i, &w, &h);
        if (i == o || !wl_out_name(i) || gx < outs[i].lx || gx >= outs[i].lx + w || gy < outs[i].ly || gy >= outs[i].ly + h) continue;
        *x = gx - outs[i].lx;
        *y = gy - outs[i].ly;
        return i;
    }
    return -1;
}

void wl_pet_show(int o, const uint32_t *argb, int x, int y) {
    if (o < 0 || o >= MAX_OUT || !outs[o].id) return;
    pet.want = argb;
    pet.x = x;
    pet.y = y;
    if (pet.surf && pet.out == o) {
        if (pet.configured) pet_commit();
        return;
    }
    if (held && !hold_surf) { // crossing mid-drag: the grab stays with this surface, she moves to a new one
        hold_surf = pet.surf;
        hold_ls = pet.ls;
        REQ(hold_surf, SURFACE_ATTACH, clear_buf, 0, 0);
        REQ(hold_surf, SURFACE_DAMAGE_BUFFER, 0, 0, SPR_BUF, SPR_BUF);
        REQ0(hold_surf, SURFACE_COMMIT);
        pet.ls = pet.surf = 0;
        pet.configured = 0;
        pet.shown = NULL;
    } else if (held) surf_drop();
    else pet_destroy();
    pet.out = o;
    pet.surf = new_id();
    REQ(compositor, COMPOSITOR_CREATE_SURFACE, pet.surf);
    REQ(pet.surf, SURFACE_SET_BUFFER_SCALE, 2);
    pet.ls = new_id();
    uint32_t pre[] = { pet.ls, pet.surf, outs[o].id, LAYER_TOP };
    req_str(lshell, LSHELL_GET_LAYER_SURFACE, pre, 4, "wpet", NULL, 0);
    REQ(pet.ls, LS_SET_SIZE, SPR, SPR);
    REQ(pet.ls, LS_SET_ANCHOR, ANCHOR_TOP | ANCHOR_LEFT);
    REQ(pet.ls, LS_SET_EXCLUSIVE_ZONE, (uint32_t)-1);
    REQ(pet.ls, LS_SET_KEYBOARD, 0);
    REQ(pet.ls, LS_SET_MARGIN, (uint32_t)y, 0, 0, (uint32_t)x);
    REQ0(pet.surf, SURFACE_COMMIT);
}

void wl_pet_hide(void) { pet_destroy(); }

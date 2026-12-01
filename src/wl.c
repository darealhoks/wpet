#include <err.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>
#include <sys/mman.h>
#include <sys/socket.h>
#include "wpet.h"

enum {
    ID_DISPLAY = 1, ID_REGISTRY = 2, DISPLAY_SYNC = 0, DISPLAY_GET_REGISTRY = 1, DISPLAY_EV_ERROR = 0,
    REGISTRY_BIND = 0, REGISTRY_EV_GLOBAL = 0, REGISTRY_EV_REMOVE = 1,
    COMPOSITOR_CREATE_SURFACE = 0, COMPOSITOR_CREATE_REGION = 1, REGION_DESTROY = 0,
    SHM_CREATE_POOL = 0, POOL_CREATE_BUFFER = 0, POOL_DESTROY = 1, BUFFER_DESTROY = 0, SHM_ARGB8888 = 0,
    SURFACE_DESTROY = 0, SURFACE_ATTACH = 1, SURFACE_SET_INPUT_REGION = 5,
    SURFACE_COMMIT = 6, SURFACE_SET_BUFFER_SCALE = 8, SURFACE_DAMAGE_BUFFER = 9,
    SUBCOMP_GET_SUBSURFACE = 1, SUB_DESTROY = 0, SUB_SET_POSITION = 1, SUB_SET_DESYNC = 5,
    OUTPUT_EV_SCALE = 3, OUTPUT_EV_NAME = 4, LSHELL_GET_LAYER_SURFACE = 0, LAYER_TOP = 2,
    LS_SET_SIZE = 0, LS_SET_ANCHOR = 1, LS_SET_EXCLUSIVE_ZONE = 2, LS_SET_MARGIN = 3, LS_ACK_CONFIGURE = 6,
    LS_DESTROY = 7, LS_EV_CONFIGURE = 0, LS_EV_CLOSED = 1, ANCHOR_TOP = 1, ANCHOR_LEFT = 4,
    SEAT_GET_POINTER = 0, SEAT_EV_CAPS = 0, SEAT_CAP_POINTER = 1,
    PTR_EV_ENTER = 0, PTR_EV_LEAVE = 1, PTR_EV_BUTTON = 3,
    RELMGR_GET_RELATIVE_POINTER = 1, REL_EV_MOTION = 0,
    XDGMGR_GET_OUTPUT = 1, XDGOUT_DESTROY = 0, XDGOUT_EV_POS = 0, XDGOUT_EV_SIZE = 1,
    VPORTER_GET_VIEWPORT = 1, VP_DESTROY = 0, VP_SET_DESTINATION = 2,
    FRACMGR_GET_FRACTIONAL_SCALE = 1, FS_DESTROY = 0, FS_EV_PREFERRED_SCALE = 0,
    BTN_LEFT = 0x110, BTN_RIGHT = 0x111, BTN_MIDDLE = 0x112,
};

#define MAX_OUT 8
#define MAX_SCALE 960 // x120; 8 x MAXPX in sprite.c keeps both buffers under 2^31 bytes

// base: clear 1x1 layer surface at the output origin. surf: the sprite, a subsurface, moved by set_position
// as a layer surface margin move makes river re-arrange the output and cycle the wm. over: pointer on surf
// vp, fs: surf's viewport and fractional scale, 0 without both globals
typedef struct { uint32_t base, ls, surf, sub, vp, fs; const Out *out; int configured, over; } Surf;

static int fd, rlen, dirty;
static uint32_t next_id = ID_REGISTRY, rbuf[2048], wbuf[256];
static int wlen, wfd = -1;          // words queued in wbuf; wfd rides the next flush as SCM_RIGHTS
static uint32_t compositor, subcomp, shm, lshell, seat, relmgr, xdgmgr, sync_cb, pointer, relptr, vporter, fracmgr;
static const struct { const char *iface; uint32_t ver, *id; } globals[] = { // each one required
    { "wl_compositor", 4, &compositor },
    { "wl_subcompositor", 1, &subcomp },
    { "wl_shm", 1, &shm },
    { "zwlr_layer_shell_v1", 1, &lshell },
    { "wl_seat", 1, &seat }, // v1: no frame/axis_source events to skip
    { "zwp_relative_pointer_manager_v1", 1, &relmgr },
    { "zxdg_output_manager_v1", 1, &xdgmgr },
};
static Out outs[MAX_OUT];
static long long rel_x, rel_y;      // pointer motion not yet handed on, wl_fixed

typedef struct { // one pet's surfaces and buffers
    Surf s;
    const Sprite *spr;
    uint32_t bufs[3], *pix;      // bufs[2]: one clear px, on every base and on a grabbed sprite left behind
    int busy[2], inked;          // inked: a buffer was drawn since the pool last gave its pages back
    int scale, bw, bh, bytes;    // scale x120 both buffers were made for, device px size of one
    int col, row, redraw;        // sheet cell; redraw: not drawn yet
    int mx, my, moved;           // subsurface position; moved: not sent yet
} View;

static View *views, *gv, *hover; // gv: owner of grab; hover: view whose sprite has the pointer
static int nview;
static Surf grab;                // surface a left press landed on, current or since replaced

static uint32_t new_id(void) { return ++next_id; }

static int lim(uint32_t v, int lo) { return (int32_t)v >= lo && (int32_t)v <= LIM; }

void wl_flush(void) {
    union { char b[CMSG_SPACE(sizeof(int))]; struct cmsghdr h; } c = { .h = {
        .cmsg_len = CMSG_LEN(sizeof(int)), .cmsg_level = SOL_SOCKET, .cmsg_type = SCM_RIGHTS } };
    struct iovec iov = { wbuf, (size_t)wlen * 4 };
    struct msghdr h = { .msg_iov = &iov, .msg_iovlen = 1, .msg_control = c.b,
                        .msg_controllen = wfd < 0 ? 0 : sizeof c.b };
    memcpy(CMSG_DATA(&c.h), &wfd, sizeof wfd);
    // blocking socket: all or nothing
    if (wlen && sendmsg(fd, &h, MSG_NOSIGNAL) != (ssize_t)iov.iov_len) err(1, "wayland send");
    wlen = 0;
    wfd = -1;
}

static void req(const uint32_t *m, int n, int sfd) { // m: object, opcode, args; sfd >= 0 rides the flush
    if (wlen + n > (int)(sizeof wbuf / 4)) wl_flush();
    memcpy(wbuf + wlen, m, (size_t)n * 4);
    wbuf[wlen + 1] |= (uint32_t)n * 4 << 16;
    wlen += n;
    if (sfd >= 0) wfd = sfd;
}

#define REQ(...) do { uint32_t m_[] = { __VA_ARGS__ }; req(m_, sizeof m_ / 4, -1); } while (0)

static uint32_t gbind(uint32_t gname, const char *iface, uint32_t ver) {
    uint32_t m[16] = { ID_REGISTRY, REGISTRY_BIND, gname, (uint32_t)strlen(iface) + 1 };
    uint32_t n = 4 + (m[3] + 3) / 4;
    memcpy(m + 4, iface, m[3]); // only ever one of our own literals, 32 bytes at most
    m[n] = ver;
    m[n + 1] = new_id();
    req(m, (int)n + 2, -1);
    return next_id;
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

static void drop(Surf *s) {
    if (s->ls) {
        if (s->fs) REQ(s->fs, FS_DESTROY);
        if (s->vp) REQ(s->vp, VP_DESTROY);
        REQ(s->sub, SUB_DESTROY);
        REQ(s->surf, SURFACE_DESTROY);
        REQ(s->ls, LS_DESTROY);
        REQ(s->base, SURFACE_DESTROY);
    }
    *s = (Surf){ 0 };
}

static void ungrab(void) {
    if (gv && grab.surf != gv->s.surf) drop(&grab);
    grab = (Surf){ 0 };
    gv = NULL;
}

static void pet_destroy(View *v) {
    dirty |= pet_input((int)(v - views), IN_DROP, 0, 0); // the release would go to a dead surface
    if (gv == v) ungrab();
    if (hover == v) hover = NULL;
    drop(&v->s);
    dirty = 1;
}

static void pet_commit(View *v) { // sends only what differs from what the compositor has
    int b = !v->redraw ? -1 : !v->busy[0] ? 0 : !v->busy[1] ? 1 : -1; // both busy: the frame waits for a release
    if (v->moved) {
        static uint32_t flip;
        REQ(v->s.sub, SUB_SET_POSITION, (uint32_t)v->mx, (uint32_t)v->my);
        // river re-picks pointer focus only on motion or a wm cycle: under a resting pointer flip a margin
        if (v->s.over && !grab.surf) REQ(v->s.ls, LS_SET_MARGIN, 0, flip ^= 1, 0, 0);
        REQ(v->s.base, SURFACE_COMMIT); // a subsurface position applies on its parent's commit
        v->moved = 0;
    }
    if (b >= 0) {
        sprite_blit(v->spr, v->col, v->row, v->pix + b * v->bw * v->bh, v->bw, v->bh);
        REQ(v->s.surf, SURFACE_ATTACH, v->bufs[b], 0, 0);
        REQ(v->s.surf, SURFACE_DAMAGE_BUFFER, 0, 0, v->bw, v->bh);
        REQ(v->s.surf, SURFACE_COMMIT);
        v->busy[b] = v->inked = 1;
        v->redraw = 0;
    }
}

static void shm_make(View *v, int f);

static void handle(uint32_t obj, uint16_t op, const uint8_t *body, uint32_t len) {
    uint32_t a[4] = { 0 };
    const char *s = "?";
    memcpy(a, body, len < 16 ? len : 16);
    if (!obj) return; // would match every id not yet allocated
    if (obj == ID_DISPLAY) {
        if (op != DISPLAY_EV_ERROR) return;   // delete_id: ids are never reused
        if (len >= 8) wire_str(body, len, 8, &s);
        errx(1, "wayland error obj=%u code=%u: %s", a[0], a[1], s);
    }
    if (obj == ID_REGISTRY && op == REGISTRY_EV_GLOBAL) {
        uint32_t n = wire_str(body, len, 4, &s), ver;
        if (!n || 4 + n + 4 > len) return;
        memcpy(&ver, body + 4 + n, 4);
        for (int i = 0; i < LEN(globals); i++)
            if (!*globals[i].id && ver >= globals[i].ver && !strcmp(s, globals[i].iface))
                *globals[i].id = gbind(a[0], s, globals[i].ver);
        if (!vporter && !strcmp(s, "wp_viewporter")) vporter = gbind(a[0], s, 1);
        if (!fracmgr && !strcmp(s, "wp_fractional_scale_manager_v1")) fracmgr = gbind(a[0], s, 1);
        if (!strcmp(s, "wl_output") && ver >= 4) {
            Out *o = outs;
            while (o < outs + MAX_OUT && o->id) o++;
            if (o == outs + MAX_OUT) warnx("too many outputs, ignoring one");
            else *o = (Out){ .id = gbind(a[0], s, 4), .gname = a[0], .scale = 1 };
        }
        for (Out *o = outs; xdgmgr && o < outs + MAX_OUT; o++) // whichever of the two globals came last
            if (o->id && !o->xid) REQ(xdgmgr, XDGMGR_GET_OUTPUT, o->xid = new_id(), o->id);
        return;
    }
    if (obj == ID_REGISTRY && op == REGISTRY_EV_REMOVE && len >= 4) {
        for (Out *o = outs; o < outs + MAX_OUT; o++)
            if (o->id && o->gname == a[0]) {
                for (View *v = views; v < views + nview; v++)
                    if (v->s.out == o || (gv == v && grab.out == o)) pet_destroy(v);
                if (o->xid) REQ(o->xid, XDGOUT_DESTROY);
                *o = (Out){ 0 };   // wl_output v4 has release, but the global is gone anyway
                dirty = 1;
            }
        return;
    }
    if (obj == sync_cb) { sync_cb = 0; return; }
    if (obj == seat) {
        if (op == SEAT_EV_CAPS && len >= 4 && a[0] & SEAT_CAP_POINTER && !pointer) {
            REQ(seat, SEAT_GET_POINTER, pointer = new_id());
            REQ(relmgr, RELMGR_GET_RELATIVE_POINTER, relptr = new_id(), pointer);
        }
        return;
    }
    if (obj == pointer) {
        // only sprite surfaces take input; a held button keeps events coming wherever the pointer goes
        int ev = op == PTR_EV_LEAVE ? IN_DROP : -1;
        View *t = grab.surf ? gv : hover;
        if (op == PTR_EV_ENTER && len >= 8)
            for (View *v = views; v < views + nview; v++)
                if (a[1] == v->s.surf) (hover = v)->s.over = 1;
        if (op == PTR_EV_LEAVE && hover) hover = (hover->s.over = 0, NULL);
        if (op == PTR_EV_BUTTON && len >= 16)
            ev = a[2] == BTN_LEFT ? (a[3] ? IN_GRAB : IN_DROP)
               : !a[3] ? -1 : a[2] == BTN_RIGHT ? IN_PET : a[2] == BTN_MIDDLE ? IN_NAP : -1;
        if (ev == IN_GRAB && !grab.surf && t) grab = (gv = t)->s;
        if (ev >= 0 && t) dirty |= pet_input((int)(t - views), ev, 0, 0);
        if (ev == IN_DROP && grab.surf) ungrab();
        return;
    }
    if (obj == relptr) { // deltas: surface-local coords are against a position that may not be applied yet
        if (op != REL_EV_MOTION || len < 16) return;
        rel_x = rel_x % 256 + (int32_t)a[2]; // the sub-pixel remainder carries over
        rel_y = rel_y % 256 + (int32_t)a[3];
        if (gv && (rel_x / 256 || rel_y / 256)) dirty |= pet_input((int)(gv - views), IN_MOVE, rel_x / 256, rel_y / 256);
        return;
    }
    for (View *v = views; v < views + nview; v++) {
        if (obj == v->s.fs) {
            if (op != FS_EV_PREFERRED_SCALE || len < 4 || a[0] < 120 || a[0] > MAX_SCALE) return;
            outs[v->s.out - outs].f = (int)a[0]; // the next pet spawned there starts at it
            if (v->scale == (int)a[0]) return;
            shm_make(v, (int)a[0]); // same surface: a new one would start at the guess again
            v->redraw = 1;
            if (v->s.configured) pet_commit(v);
            return;
        }
        if (obj == v->bufs[0] || obj == v->bufs[1]) {
            v->busy[obj == v->bufs[1]] = 0;
            if (v->s.configured) pet_commit(v); // a frame skipped while both were busy
            return;
        }
        if (obj == v->s.ls || (gv == v && obj == grab.ls)) {
            if (op == LS_EV_CLOSED) pet_destroy(v);
            if (op != LS_EV_CONFIGURE || obj != v->s.ls || len < 12) return;
            REQ(v->s.ls, LS_ACK_CONFIGURE, a[0]); // river re-configures every layer surface when any one changes
            if (v->s.configured) return;
            v->s.configured = v->moved = 1;
            REQ(v->s.base, SURFACE_ATTACH, v->bufs[2], 0, 0); // committed with the sprite position
            pet_commit(v);
            return;
        }
    }
    for (Out *o = outs; o < outs + MAX_OUT; o++) {
        if (obj == o->id && op == OUTPUT_EV_NAME && wire_str(body, len, 0, &s)) {
            snprintf(o->name, sizeof o->name, "%s", s);
        } else if (obj == o->id && op == OUTPUT_EV_SCALE && len >= 4 && a[0] >= 1 && a[0] <= MAX_SCALE / 120) {
            o->scale = (int)a[0];
        } else if (obj == o->xid && op == XDGOUT_EV_POS && len >= 8 && lim(a[0], -LIM) && lim(a[1], -LIM)) {
            o->x = (int32_t)a[0];
            o->y = (int32_t)a[1];
        } else if (obj == o->xid && op == XDGOUT_EV_SIZE && len >= 8 && lim(a[0], 1) && lim(a[1], 1)) {
            o->w = (int32_t)a[0];
            o->h = (int32_t)a[1];
        } else continue;
        dirty = 1;
    }
}

static void parse(void) {
    int pos = 0;
    while (rlen - pos >= 8) {
        uint32_t *h = (uint32_t *)((uint8_t *)rbuf + pos);
        uint32_t size = h[1] >> 16;
        if (size < 8 || size & 3 || size > sizeof rbuf) errx(1, "bad wayland message size %u", size);
        if ((uint32_t)(rlen - pos) < size) break;
        handle(h[0], (uint16_t)h[1], (uint8_t *)(h + 2), size - 8);
        pos += (int)size;
    }
    memmove(rbuf, (uint8_t *)rbuf + pos, (size_t)(rlen - pos));
    rlen -= pos;
}

int wl_dispatch(void) {
    ssize_t n = recv(fd, (char *)rbuf + rlen, sizeof rbuf - (size_t)rlen, 0); // an fd sent along is dropped
    if (n <= 0) errx(1, "wayland connection lost");
    rlen += (int)n;
    dirty = 0;
    parse();
    return dirty;
}

int wl_init(int n) {
    if (!(views = calloc((size_t)n, sizeof *views))) err(1, "calloc");
    nview = n;
    fd = dial("%s/%s");
    REQ(ID_DISPLAY, DISPLAY_GET_REGISTRY, ID_REGISTRY);
    REQ(ID_DISPLAY, DISPLAY_SYNC, sync_cb = new_id());
    wl_flush();
    while (sync_cb) wl_dispatch(); // every global is announced before the callback
    for (int i = 0; i < LEN(globals); i++)
        if (!*globals[i].id) errx(1, "no %s v%u", globals[i].iface, globals[i].ver);
    return fd;
}

void wl_rest(int i) {
    View *v = &views[i];
    if (!v->inked || v->busy[0] || v->busy[1]) return; // a held buffer is still the compositor's to read
    madvise(v->pix, (size_t)v->bytes * 2, MADV_REMOVE);
    v->inked = 0;
}

const Out *wl_out_find(const char *name) {
    for (const Out *o = outs; o < outs + MAX_OUT; o++)
        if (o->w && o->name[0] && !strcmp(o->name, name)) return o;
    return NULL;
}

const Out *wl_out_at(const Out *o, int *x, int *y) {
    int gx = o->x + *x, gy = o->y + *y;
    for (const Out *i = outs; i < outs + MAX_OUT; i++) {
        if (i == o || !i->name[0] || gx < i->x || gx >= i->x + i->w || gy < i->y || gy >= i->y + i->h) continue;
        *x = gx - i->x;
        *y = gy - i->y;
        return i;
    }
    return NULL;
}

static void shm_make(View *v, int f) { // a fresh pool for scale f x120: two sprite-sized buffers, then the clear px
    for (int i = 0; v->pix && i < 3; i++) REQ(v->bufs[i], BUFFER_DESTROY);
    if (v->pix) munmap(v->pix, (size_t)v->bytes * 2);
    v->scale = f;
    v->bw = (v->spr->w * f + 60) / 120; // rounded as wp_fractional_scale_v1 asks
    v->bh = (v->spr->h * f + 60) / 120;
    v->bytes = v->bw * v->bh * 4;
    int mfd = memfd_create("wpet", MFD_CLOEXEC);
    if (mfd < 0 || ftruncate(mfd, v->bytes * 2 + 4) < 0) err(1, "memfd");
    v->pix = mmap(NULL, (size_t)v->bytes * 2, PROT_READ | PROT_WRITE, MAP_SHARED, mfd, 0);
    if (v->pix == MAP_FAILED) err(1, "mmap");
    uint32_t pool = new_id();
    req((uint32_t[]){ shm, SHM_CREATE_POOL, pool, (uint32_t)v->bytes * 2 + 4 }, 4, mfd); // fd out of band
    wl_flush();
    close(mfd);
    for (int i = 0; i < 2; i++)
        REQ(pool, POOL_CREATE_BUFFER, v->bufs[i] = new_id(), (uint32_t)(i * v->bytes), v->bw, v->bh, v->bw * 4, SHM_ARGB8888);
    REQ(pool, POOL_CREATE_BUFFER, v->bufs[2] = new_id(), (uint32_t)v->bytes * 2, 1, 1, 4, SHM_ARGB8888);
    REQ(pool, POOL_DESTROY); // the memory lives until its buffers go
    v->busy[0] = v->busy[1] = v->inked = 0;
}

void wl_pet_show(int i, const Sprite *spr, const Out *o, int c, int r, int x, int y) {
    View *v = &views[i];
    v->spr = spr;
    v->redraw |= c != v->col || r != v->row;
    v->col = c;
    v->row = r;
    v->moved |= x != v->mx || y != v->my;
    v->mx = x;
    v->my = y;
    int f = vporter && fracmgr && o->f ? o->f : o->scale * 120; // wl_output rounds a fractional scale up
    if (v->s.out == o && v->scale == f) {
        if (v->s.configured) pet_commit(v);
        return;
    }
    if (grab.surf && grab.surf == v->s.surf) { // crossing mid-drag: old surface keeps the grab, pet gets a new one
        REQ(v->s.surf, SURFACE_SET_BUFFER_SCALE, 1); // the clear px is a whole buffer only at scale 1
        if (v->s.vp) REQ(v->s.vp, VP_SET_DESTINATION, (uint32_t)-1, (uint32_t)-1);
        REQ(v->s.surf, SURFACE_ATTACH, v->bufs[2], 0, 0);
        REQ(v->s.surf, SURFACE_DAMAGE_BUFFER, 0, 0, 1, 1);
        REQ(v->s.surf, SURFACE_COMMIT);
    } else {
        if (hover == v) hover = NULL;
        drop(&v->s);
        v->busy[0] = v->busy[1] = 0;   // surface gone, the compositor drops its hold on them
    }
    if (v->scale != f) shm_make(v, f);
    Surf *s = &v->s;
    *s = (Surf){ .out = o };
    v->redraw = 1;
    REQ(compositor, COMPOSITOR_CREATE_SURFACE, s->base = new_id());
    uint32_t rg = new_id();
    REQ(compositor, COMPOSITOR_CREATE_REGION, rg);
    REQ(s->base, SURFACE_SET_INPUT_REGION, rg); // empty: the base pixel must not eat clicks in the corner
    REQ(rg, REGION_DESTROY);
    s->ls = new_id();
    uint32_t m[] = { lshell, LSHELL_GET_LAYER_SURFACE, s->ls, s->base, o->id, LAYER_TOP, 5, 0, 0 };
    memcpy(m + 7, "wpet", 5); // namespace: a 5 byte string padded to 8
    req(m, sizeof m / 4, -1);
    REQ(s->ls, LS_SET_SIZE, 1, 1);
    REQ(s->ls, LS_SET_ANCHOR, ANCHOR_TOP | ANCHOR_LEFT);
    REQ(s->ls, LS_SET_EXCLUSIVE_ZONE, (uint32_t)-1);
    REQ(compositor, COMPOSITOR_CREATE_SURFACE, s->surf = new_id());
    if (vporter && fracmgr) {
        REQ(vporter, VPORTER_GET_VIEWPORT, s->vp = new_id(), s->surf);
        REQ(s->vp, VP_SET_DESTINATION, (uint32_t)spr->w, (uint32_t)spr->h);
        REQ(fracmgr, FRACMGR_GET_FRACTIONAL_SCALE, s->fs = new_id(), s->surf);
    } else REQ(s->surf, SURFACE_SET_BUFFER_SCALE, o->scale);
    REQ(subcomp, SUBCOMP_GET_SUBSURFACE, s->sub = new_id(), s->surf, s->base);
    REQ(s->sub, SUB_SET_DESYNC); // frames commit without the base
    REQ(s->base, SURFACE_COMMIT);
}

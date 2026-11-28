#include <stdlib.h>
#include <string.h>
#include <time.h>
#include "wpet.h"
#include "config.h"

#define TICK     100      // ms per walk/fall step
#define WALK_PX  5
#define FALL_PX  30

enum { FALL, WALK, STAND, SLEEP };

static int out = -1, x, y, dir = 1, state = SLEEP, frame;
static uint64_t ground;   // window id stood on, 0 = output bottom
static int ground_x;      // ground window x at last sync, to carry the pet along
static long long until;   // monotonic ms when STAND or WALK ends

static long long now(void) {
    struct timespec t;
    clock_gettime(CLOCK_MONOTONIC, &t);
    return t.tv_sec * 1000LL + t.tv_nsec / 1000000;
}

static int rnd(int lo, int hi) { return lo + rand() % (hi - lo + 1); }

static const BarHoles *bar(void) {
    const char *n = wl_out_name(out);
    for (size_t i = 0; n && i < sizeof bar_holes / sizeof *bar_holes; i++)
        if (!strcmp(bar_holes[i].output, n)) return &bar_holes[i];
    return NULL;
}

// the part of the pet inside the bar's height must sit in one hole
static int bar_ok(int px, int py) {
    const BarHoles *b = bar();
    if (!b || py >= b->bar_h) return 1;
    for (int i = 0; i < 16 && b->holes[i].x1; i++)
        if (px >= b->holes[i].x0 && px + SPR <= b->holes[i].x1) return 1;
    return 0;
}

// slide into the nearest hole when carried or climbed into the bar band
static void nudge(void) {
    const BarHoles *b = bar();
    if (bar_ok(x, y)) return;
    int best = x, bd = 1 << 30;
    for (int i = 0; i < 16 && b->holes[i].x1; i++) {
        if (b->holes[i].x1 - b->holes[i].x0 < SPR) continue;
        int c = x < b->holes[i].x0 ? b->holes[i].x0 : x > b->holes[i].x1 - SPR ? b->holes[i].x1 - SPR : x;
        if (abs(c - x) < bd) { bd = abs(c - x); best = c; }
    }
    x = best;
}

static const Win *mine(uint64_t id) {
    const Win *w = id ? kwm_find(id) : NULL;
    const char *n = wl_out_name(out);
    return w && n && !strcmp(w->out, n) ? w : NULL;
}

static int under(const Win *w, int px) { return px + SPR / 2 >= w->x && px + SPR / 2 < w->x + w->w; }

// highest window top at or below the pet's feet; any overlap catches it, so it never drops into a tile gap
static const Win *below(int px, int feet) {
    const Win *best = NULL;
    for (int i = 0; i < kwm_count(); i++) {
        const Win *w = mine(kwm_win(i)->id);
        if (w && px < w->x + w->w && px + SPR > w->x && w->y >= feet && (!best || w->y < best->y)) best = w;
    }
    return best;
}

// topmost window whose body the pet stands inside, so it climbs out instead of floating over content
static const Win *inside(int px, int feet) {
    const Win *best = NULL;
    for (int i = 0; i < kwm_count(); i++) {
        const Win *w = mine(kwm_win(i)->id);
        if (w && under(w, px) && w->y < feet && feet <= w->y + w->h && (!best || w->y < best->y)) best = w;
    }
    return best;
}

static void stand_on(const Win *w) {
    int ow, oh;
    wl_out_size(out, &ow, &oh);
    ground = w ? w->id : 0;
    ground_x = w ? w->x : 0;
    y = (w ? w->y : oh) - SPR;
    if (w && x + SPR / 2 < w->x) x = w->x - SPR / 2; // keep the centre over it so walk() can step
    if (w && x + SPR / 2 >= w->x + w->w) x = w->x + w->w - SPR / 2 - 1;
}

static void draw(void) {
    static const int walk[2][2] = { { SPR_WEST0, SPR_WEST1 }, { SPR_EAST0, SPR_EAST1 } };
    int id = state == FALL ? SPR_FALL0 + frame : state == WALK ? walk[dir > 0][frame]
           : state == SLEEP ? SPR_SLEEP : SPR_IDLE;
    wl_pet_show(out, sprite(id), x, y);
}

static void set(int s) {
    state = s;
    frame = 0;
    if (s == STAND) until = now() + rnd(16000, 32000);
    if (s == SLEEP) until = now() + rnd(60000, 180000);
    if (s == WALK) { until = now() + rnd(2000, 8000); dir = rand() & 1 ? 1 : -1; }
}

static long next(void) {
    if (state == FALL || state == WALK) return TICK;
    if (state == STAND || state == SLEEP) { long long d = until - now(); return d > 0 ? (long)d : 1; }
    return 0;
}

static void spawn(void) {
    out = wl_out_find(kwm_focus());
    if (out < 0) out = wl_out_count() ? 0 : -1;
    if (out < 0 || !wl_out_name(out)) { out = -1; return; }
    int ow, oh;
    wl_out_size(out, &ow, &oh);
    x = rnd(0, ow > SPR ? ow - SPR : 0);
    const BarHoles *b = bar();
    if (b) { // drop through the widest hole
        int bi = 0;
        for (int i = 1; i < 16 && b->holes[i].x1; i++)
            if (b->holes[i].x1 - b->holes[i].x0 > b->holes[bi].x1 - b->holes[bi].x0) bi = i;
        x = (b->holes[bi].x0 + b->holes[bi].x1 - SPR) / 2;
    }
    y = -SPR;
    ground = 0;
    set(FALL);
}

void pet_init(void) { srand((unsigned)now()); }

long pet_windows_changed(void) {
    if (out < 0 || out >= wl_out_count() || !wl_out_name(out)) spawn();
    if (out < 0) return 0;
    if (state != FALL) {
        const Win *w = mine(ground);
        if (ground && !w) set(FALL);
        else {
            if (w) { x += w->x - ground_x; stand_on(w); }
            const Win *in = inside(x, y + SPR);
            if (in) stand_on(in);
            nudge();
        }
    }
    draw();
    return next();
}

static void walk(void) {
    int ow, oh, nx = x + dir * WALK_PX;
    wl_out_size(out, &ow, &oh);
    const Win *g = mine(ground);
    if (g && !under(g, nx)) { // step onto a neighbour with the same top, else turn
        const Win *n = NULL;
        for (int i = 0; i < kwm_count() && !n; i++) {
            const Win *c = mine(kwm_win(i)->id);
            if (c && c != g && c->y == g->y && under(c, nx)) n = c;
        }
        if (!n) { dir = -dir; return; }
        ground = n->id;
        ground_x = n->x;
    }
    if (nx < 0 || nx > ow - SPR || !bar_ok(nx, y)) { dir = -dir; return; }
    x = nx;
}

long pet_tick(void) {
    if (out < 0) return 0;
    frame ^= 1;
    if (state == FALL) {
        int ow, oh;
        wl_out_size(out, &ow, &oh);
        const Win *w = below(x, y + SPR);
        int gy = (w ? w->y : oh) - SPR;
        y = y + FALL_PX < gy ? y + FALL_PX : gy;
        if (y == gy) { stand_on(w); set(STAND); }
    } else if (state == WALK) {
        walk();
        if (now() >= until) set(STAND);
    } else if (state == STAND && now() >= until) {
        set(rand() & 1 ? WALK : SLEEP);
    } else if (state == SLEEP && now() >= until) {
        set(STAND);
    }
    draw();
    return next();
}

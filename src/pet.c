#include <stdlib.h>
#include <string.h>
#include <time.h>
#include "wpet.h"

#define TICK     100      // ms per walk/fall step
#define WALK_PX  5
#define FALL_PX  30
#define CLIMB_PX 4
#define EDGE_OUT 4        // column centre this far past a window edge, inside the tile gap
#define ANIM_MS  200      // idle/sleep frame step
#define ZZZ_MS   6000     // sleep loops this long, then holds so idle stays at 0 wakeups

enum { FALL, WALK, STAND, SLEEP, CLIMB, DRAG, HAPPY };

static int out = -1, x, y, dir = 1, vy, state = SLEEP, frame;
static long long anim_end; // idle/sleep frames advance until then
static uint64_t ground;   // window id stood on, 0 = output bottom
static int ground_x, ground_w; // ground window at last sync, to carry the pet along
static long long until;   // monotonic ms when STAND or WALK ends

static long long now(void) {
    struct timespec t;
    clock_gettime(CLOCK_MONOTONIC, &t);
    return t.tv_sec * 1000LL + t.tv_nsec / 1000000;
}

static int rnd(int lo, int hi) { return lo + rand() % (hi - lo + 1); }

static const Win *mine(uint64_t id) {
    const Win *w = id ? kwm_find(id) : NULL;
    const char *n = wl_out_name(out);
    return w && n && !strcmp(w->out, n) ? w : NULL;
}

// highest window top at or below the pet's feet; any overlap catches it, so it never drops into a tile gap
static const Win *below(int px, int feet) {
    const Win *best = NULL;
    for (int i = 0; i < kwm_count(); i++) {
        const Win *w = mine(kwm_win(i)->id);
        if (w && px < w->x + w->w && px + SPR > w->x && w->y >= feet && (!best || w->y < best->y)) best = w;
    }
    return best;
}

static void stand_on(const Win *w) {
    int ow, oh;
    wl_out_size(out, &ow, &oh);
    ground = w ? w->id : 0;
    ground_x = w ? w->x : 0;
    ground_w = w ? w->w : 0;
    y = (w ? w->y : oh) - SPR;
    if (w && x > w->x + w->w - SPR) x = w->x + w->w - SPR; // whole body on it
    if (w && x < w->x) x = w->x;
}

static void draw(void) {
    static const int walk[2][2] = { { SPR_WEST0, SPR_WEST1 }, { SPR_EAST0, SPR_EAST1 } };
    int id = state == FALL ? SPR_FALL0 + frame : state == WALK ? walk[dir > 0][frame]
           : state == CLIMB ? (vy < 0 ? SPR_NORTH0 : SPR_FALL0) + frame
           : state == DRAG ? SPR_DRAG + frame : state == HAPPY ? SPR_HAPPY + frame
           : state == SLEEP ? SPR_SLEEP + frame : SPR_IDLE + frame;
    wl_pet_show(out, sprite(id), x, y);
}

static void set(int s) {
    state = s;
    frame = 0;
    if (s == STAND) { until = now() + rnd(16000, 32000); anim_end = now() + 6 * ANIM_MS; }
    if (s == SLEEP) { until = now() + rnd(60000, 180000); anim_end = now() + ZZZ_MS; }
    if (s == HAPPY) until = now() + 3000;
    if (s == WALK) { until = now() + rnd(2000, 8000); dir = rand() & 1 ? 1 : -1; }
}

static long next(void) {
    if (state == FALL || state == WALK || state == CLIMB) return TICK;
    if (state == DRAG || state == HAPPY) return ANIM_MS;
    if (state == STAND || state == SLEEP) {
        if (now() < anim_end) return ANIM_MS;
        long long d = until - now();
        return d > 0 ? (long)d : 1;
    }
    return 0;
}

static void spawn(void) {
    out = wl_out_find(kwm_focus());
    if (out < 0) out = wl_out_count() ? 0 : -1;
    if (out < 0 || !wl_out_name(out)) { out = -1; return; }
    int ow, oh;
    wl_out_size(out, &ow, &oh);
    x = rnd(0, ow > SPR ? ow - SPR : 0);
    y = -SPR;
    ground = 0;
    set(FALL);
}

void pet_init(void) { srand((unsigned)now()); }

// clamp her inside the output, m px of her allowed past each edge
static void keep(int m) {
    int ow, oh;
    wl_out_size(out, &ow, &oh);
    x = x < -m ? -m : x > ow - SPR + m ? ow - SPR + m : x;
    y = y < -m ? -m : y > oh - SPR + m ? oh - SPR + m : y;
}

int pet_input(int ev, int dx, int dy) {
    if (out < 0) return 0;
    if (ev == IN_GRAB) { set(DRAG); ground = 0; return 1; }
    if (state == DRAG) {
        if (ev == IN_DROP) { keep(0); set(FALL); return 1; } // through the body she's over, onto the next top below
        if (ev != IN_MOVE) return 0;
        int ow, oh;
        wl_out_size(out, &ow, &oh);
        x += dx; y += dy;
        int cx = x + SPR / 2, cy = y + SPR / 2, o = cx < 0 || cx >= ow || cy < 0 || cy >= oh ? wl_out_at(out, &cx, &cy) : -1;
        if (o >= 0) { out = o; x = cx - SPR / 2; y = cy - SPR / 2; }
        else keep(SPR / 2); // centre stays on an output, so the next push past the edge crosses
        return 1;
    }
    if (state == FALL || state == CLIMB) return 0;
    if (ev == IN_PET) { set(HAPPY); return 1; }
    if (ev == IN_NAP) { set(state == SLEEP ? STAND : SLEEP); return 1; }
    return 0;
}

long pet_changed(void) {
    if (out < 0 || out >= wl_out_count() || !wl_out_name(out)) spawn();
    if (out < 0) return 0;
    if (state != FALL && state != CLIMB && state != DRAG) { // climber and dragged hang in screen coords
        const Win *w = mine(ground), *g = ground && !w ? kwm_find(ground) : NULL;
        int o = g ? wl_out_find(g->out) : -1;
        if (o >= 0) { out = o; w = g; } // her window moved to another output, she rides along
        if (ground && !w) set(FALL);
        else if (w) { x = w->x + (x + SPR / 2 - ground_x) * w->w / ground_w - SPR / 2; stand_on(w); } // same spot along a resized top
    }
    draw();
    return next();
}

// window w reachable sideways from a climbing column centred at c
static int reach(const Win *w, int c) { return c >= w->x - SPR / 2 && c <= w->x + w->w + SPR / 2; }

// hang on a column centred at c and move vertically; 0 if it would leave the screen or enter a pill
static int start_climb(int c, int v) {
    int ow, oh;
    wl_out_size(out, &ow, &oh);
    if (c < SPR / 2 || c > ow - SPR / 2) return 0;
    set(CLIMB);
    x = c - SPR / 2;
    vy = v;
    ground = 0;
    return 1;
}

static void climb(void) {
    int ow, oh, c = x + SPR / 2, f0 = y + SPR, f1 = f0 + vy * CLIMB_PX;
    wl_out_size(out, &ow, &oh);
    const Win *land = NULL;
    for (int i = 0; i < kwm_count() && !land; i++) { // a top crossed this step, on either side
        const Win *w = mine(kwm_win(i)->id);
        if (w && reach(w, c) && (vy < 0 ? f1 <= w->y && w->y < f0 : f0 < w->y && w->y <= f1)) land = w;
    }
    int ny = f1 - SPR, blocked = vy < 0 ? ny < 0 : f1 >= oh;
    if (land && (vy < 0 || blocked || rand() & 1)) { // going up she takes the first top: nothing beside her above it
        set(WALK);
        stand_on(land);
        dir = land->x + land->w / 2 > c ? 1 : -1;
    } else if (blocked && vy > 0) {
        set(WALK);
        stand_on(NULL);
    } else if (blocked) {
        vy = 1;
    } else {
        y = ny;
    }
}

static void walk(void) {
    int ow, oh, nx = x + dir * WALK_PX;
    wl_out_size(out, &ow, &oh);
    const Win *g = mine(ground);
    if (g && (nx < g->x || nx + SPR > g->x + g->w)) { // at an edge: cross to a same-top neighbour, or go down/up the gap beside it
        const Win *n = NULL;
        int c = (dir > 0 ? g->x + g->w : g->x) + dir * EDGE_OUT, taller = 0;
        for (int i = 0; i < kwm_count(); i++) {
            const Win *w = mine(kwm_win(i)->id);
            if (!w || w == g) continue;
            if (w->y == g->y && reach(w, c)) n = w;
            if (reach(w, c) && w->y < g->y && w->y + w->h > g->y) taller = 1;
        }
        if (n && rand() % 3) { x = dir > 0 ? n->x : n->x + n->w - SPR; ground = n->id; ground_x = n->x; ground_w = n->w; return; } // hop the gap
        else if (!start_climb(c, taller && rand() & 1 ? -1 : 1)) { dir = -dir; return; }
        else return;
    }
    if (!g) { // on the floor: climb the first window edge she passes
        int c0 = x + SPR / 2, c1 = nx + SPR / 2;
        for (int i = 0; i < kwm_count(); i++) {
            const Win *w = mine(kwm_win(i)->id);
            if (!w) continue;
            int e = dir > 0 ? w->x : w->x + w->w;
            if ((dir > 0 ? c0 < e && e <= c1 : c1 <= e && e < c0) && start_climb(e - dir * EDGE_OUT, -1)) return;
        }
    }
    if (nx < 0 || nx > ow - SPR) { dir = -dir; return; }
    x = nx;
}

long pet_tick(void) {
    if (out < 0) return 0;
    if (state == STAND) frame = now() < anim_end && frame < 5 ? frame + 1 : 0;
    else if (state == SLEEP) frame = now() < anim_end ? (frame + 1) % 6 : 0;
    else if (state == DRAG || state == HAPPY) frame = (frame + 1) % 6;
    else frame ^= 1;
    if (state == FALL) {
        int ow, oh;
        wl_out_size(out, &ow, &oh);
        const Win *w = below(x, y + SPR);
        int gy = (w ? w->y : oh) - SPR;
        y = y + FALL_PX < gy ? y + FALL_PX : gy;
        if (y == gy) { stand_on(w); set(STAND); }
    } else if (state == HAPPY) {
        if (now() >= until) set(STAND);
    } else if (state == CLIMB) {
        climb();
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

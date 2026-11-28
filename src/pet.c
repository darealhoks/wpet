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
#define EACH(w)  for (const Win *w = wm_wins; w < wm_wins + wm_nwin; w++) \
                     if (!strcmp(w->out, out->name)) // windows on her output

enum { FALL, WALK, STAND, SLEEP, CLIMB, DRAG, HAPPY };

// first sprite, frames, ms per frame, ms they run before frame 0 is held (0 = forever),
// state lasts lo..hi ms (0 = until an event)
static const struct { int spr, n, ms, run, lo, hi; } anim[] = {
    [FALL]  = { SPR_FALL0,  2, TICK,    0,           0,     0 },
    [WALK]  = { SPR_EAST0,  2, TICK,    0,           2000,  8000 },
    [STAND] = { SPR_IDLE,   6, ANIM_MS, 6 * ANIM_MS, 16000, 32000 },
    [SLEEP] = { SPR_SLEEP,  6, ANIM_MS, ZZZ_MS,      60000, 180000 },
    [CLIMB] = { SPR_NORTH0, 2, TICK,    0,           0,     0 },
    [DRAG]  = { SPR_DRAG,   6, ANIM_MS, 0,           0,     0 },
    [HAPPY] = { SPR_HAPPY,  6, ANIM_MS, 0,           3000,  3000 },
};

static const Out *out;
static int x, y, dir, vy, state, frame;
static Win ground;                // window stood on as the wm last described it, id 0 = output bottom
static long long anim_end, until; // monotonic ms when the frames stop and when the state ends
static long long due;             // monotonic ms of her next tick
static int period;                // ms between ticks, as last set

static long long now(void) {
    struct timespec t;
    clock_gettime(CLOCK_MONOTONIC, &t);
    return t.tv_sec * 1000LL + t.tv_nsec / 1000000;
}

static int rnd(int lo, int hi) { return lo + rand() % (hi - lo + 1); }

static void stand_on(const Win *w) {
    ground = w ? *w : (Win){ 0 };
    y = (w ? w->y : out->h) - SPR;
    if (w && x > w->x + w->w - SPR) x = w->x + w->w - SPR; // whole body on it
    if (w && x < w->x) x = w->x;
}

// show her and set the next tick: a frame step, or the rest of a state held on a still frame
static void show(long long t) {
    int spr = state == WALK && dir < 0 ? SPR_WEST0 : state == CLIMB && vy > 0 ? SPR_FALL0 : anim[state].spr;
    int ms = !anim[state].run || t < anim_end ? anim[state].ms : until > t ? (int)(until - t) : 1;
    wl_pet_show(out, spr + frame, x, y);
    if (ms != period || due < t) { // an unchanged period keeps its phase
        period = ms;
        due = t + ms;
    }
}

static void set(int s) {
    state = s;
    frame = 0;
    anim_end = now() + anim[s].run;
    until = now() + rnd(anim[s].lo, anim[s].hi);
    if (s == WALK) dir = rand() & 1 ? 1 : -1;
}

static void spawn(void) {
    out = wl_out_find(wm_focus);
    if (!out) return;
    srand((unsigned)now());
    x = rnd(0, out->w > SPR ? out->w - SPR : 0);
    y = -SPR;
    set(FALL);
}

// clamp her inside the output, m px of her allowed past each edge
static void keep(int m) {
    x = x < -m ? -m : x > out->w - SPR + m ? out->w - SPR + m : x;
    y = y < -m ? -m : y > out->h - SPR + m ? out->h - SPR + m : y;
}

int pet_input(int ev, int dx, int dy) {
    if (!out) return 0;
    if (ev == IN_GRAB) { set(DRAG); return 1; }
    if (state == DRAG) {
        if (ev == IN_DROP) { keep(0); set(FALL); return 1; } // through a body she's over, onto the next top
        if (ev != IN_MOVE) return 0;
        x += dx; y += dy;
        int cx = x + SPR / 2, cy = y + SPR / 2;
        const Out *o = cx < 0 || cx >= out->w || cy < 0 || cy >= out->h ? wl_out_at(out, &cx, &cy) : NULL;
        if (o) { out = o; x = cx - SPR / 2; y = cy - SPR / 2; }
        else keep(SPR / 2); // centre stays on an output, so the next push past the edge crosses
        return 1;
    }
    if (state == FALL || state == CLIMB) return 0;
    if (ev == IN_PET) { set(HAPPY); return 1; }
    if (ev == IN_NAP) { set(state == SLEEP ? STAND : SLEEP); return 1; }
    return 0;
}

void pet_changed(void) {
    if (!out || !out->w) spawn();
    if (!out) return;
    if (ground.id && state != FALL && state != CLIMB && state != DRAG) { // those hang in screen coords
        const Win *w = wm_find(ground.id);
        const Out *o = w ? wl_out_find(w->out) : NULL;
        if (!o) set(FALL);
        else { // she rides her window, to another output too, at the same spot along a resized top
            out = o;
            x = w->x + (x + SPR / 2 - ground.x) * (long long)w->w / ground.w - SPR / 2;
            stand_on(w);
        }
    }
    show(now());
}

// window w reachable sideways from a climbing column centred at c
static int reach(const Win *w, int c) { return c >= w->x - SPR / 2 && c <= w->x + w->w + SPR / 2; }

// hang on a column centred at c and move vertically; 0 if it would leave the screen
static int start_climb(int c, int v) {
    if (c < SPR / 2 || c > out->w - SPR / 2) return 0;
    set(CLIMB);
    x = c - SPR / 2;
    vy = v;
    return 1;
}

static void climb(void) {
    int c = x + SPR / 2, f0 = y + SPR, f1 = f0 + vy * CLIMB_PX;
    const Win *land = NULL;
    EACH(w) // a top crossed this step, on either side
        if (!land && reach(w, c) && (vy < 0 ? f1 <= w->y && w->y < f0 : f0 < w->y && w->y <= f1)) land = w;
    int ny = f1 - SPR, blocked = vy < 0 ? ny < 0 : f1 >= out->h;
    if (land && (vy < 0 || blocked || rand() & 1)) { // going up, always: nothing is beside her above it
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
    int nx = x + dir * WALK_PX;
    const Win *g = &ground;
    if (g->id && (nx < g->x || nx + SPR > g->x + g->w)) { // edge: on to a same-top neighbour or into the gap
        const Win *n = NULL;
        int c = (dir > 0 ? g->x + g->w : g->x) + dir * EDGE_OUT, taller = 0;
        EACH(w) {
            if (w->id == g->id) continue;
            if (w->y == g->y && reach(w, c)) n = w;
            if (reach(w, c) && w->y < g->y && w->y + w->h > g->y) taller = 1;
        }
        if (n && rand() % 3) stand_on(n); // hop the gap
        else if (!start_climb(c, taller && rand() & 1 ? -1 : 1)) dir = -dir;
        return;
    }
    if (!g->id) { // on the floor: climb the first window edge she passes
        int c0 = x + SPR / 2, c1 = nx + SPR / 2;
        EACH(w) {
            int e = dir > 0 ? w->x : w->x + w->w;
            if ((dir > 0 ? c0 < e && e <= c1 : c1 <= e && e < c0) && start_climb(e - dir * EDGE_OUT, -1)) return;
        }
    }
    if (nx < 0 || nx > out->w - SPR) dir = -dir;
    else x = nx;
}

static void step(long long t) {
    frame = anim[state].run && t >= anim_end ? 0 : (frame + 1) % anim[state].n;
    if (state == FALL) { // the highest top under her: any overlap catches her, so never into a tile gap
        const Win *w = NULL;
        EACH(v) {
            if (x >= v->x + v->w || x + SPR <= v->x || v->y < y + SPR || v->y > out->h) continue;
            if (!w || v->y < w->y) w = v;
        }
        int gy = (w ? w->y : out->h) - SPR;
        y = y + FALL_PX < gy ? y + FALL_PX : gy;
        if (y == gy) { stand_on(w); set(STAND); }
    } else if (state == CLIMB) {
        climb();
    } else if (state == WALK) {
        walk();
    }
    if (anim[state].hi && t >= until) set(state == STAND ? rand() & 1 ? WALK : SLEEP : STAND);
}

int pet_tick(void) {
    if (!out) return -1;
    long long t = now();
    if (t >= due) {
        step(t);
        due += period;
        show(t);
    }
    return (int)(due - t);
}

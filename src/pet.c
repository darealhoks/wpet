#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#include "wpet.h"
#include "../config.h"

#define EACH(w) for (const Win *w = wm_wins; w < wm_wins + wm_nwin; w++) if (!strcmp(w->out, out->name))

// animation loops before frame 0 is held (0 = never held), state lasts lo..hi ms (0 = until an event)
static const struct { int loops, lo, hi; } hold[NANIM] = {
    [STAND] = { STAND_LOOPS, STAND_MS },
    [SLEEP] = { SLEEP_LOOPS, SLEEP_MS },
    [WALK]  = { 0, WALK_MS },
    [HAPPY] = { 0, HAPPY_MS },
};

static const Pet *pet;
static const Out *out;
static int x, y, dir, vy, state, frame;
static int period, sub;      // ms between ticks as last set; 1/1000 px she has yet to move
static long long until, due; // monotonic ms: her state ends, her next tick
static Win ground;           // window stood on as the wm last described it, id 0 = output bottom

static long long now(void) {
    struct timespec t;
    clock_gettime(CLOCK_MONOTONIC, &t);
    return t.tv_sec * 1000LL + t.tv_nsec / 1000000;
}

static int rnd(int lo, int hi) { return lo + rand() % (hi - lo + 1); }

static const Anim *anim(void) {
    return &pet->anim[state == WALK && dir < 0 ? WEST : state == CLIMB && vy > 0 ? FALL : state];
}

static int px(int pps) { // whole px to move this tick at pps sprite px per second
    sub += pps * SCALE * anim()->ms;
    int d = sub / 1000;
    sub %= 1000;
    return d;
}

static void stand_on(const Win *w) {
    ground = w ? *w : (Win){ 0 };
    y = (w ? w->y : out->h) - spr_h;
}

static int over(void) { return ground.id && (x < ground.x || x + spr_w > ground.x + ground.w); } // part of her off her top

static void show(long long t) { // and set the next tick: a frame step, or the rest of a state held still
    const Anim *a = anim();
    int still = hold[state].loops && frame >= hold[state].loops * a->n;
    int ms = !still ? a->ms : !hold[state].hi ? 1 << 30 : until > t ? (int)(until - t) : 1; // 1 << 30: never
    wl_pet_show(out, still ? 0 : frame % a->n, a->row, x, y);
    if (ms != period || due < t) { // an unchanged period keeps its phase
        period = ms;
        due = t + ms;
    }
}

static void set(int s) {
    state = s;
    frame = 0;
    until = now() + rnd(hold[s].lo, hold[s].hi);
    if (s == WALK) dir = rand() & 1 ? 1 : -1;
}

static void spawn(void) {
    out = wl_out_find(wm_focus);
    if (!out) return;
    srand((unsigned)now());
    x = rnd(0, out->w > spr_w ? out->w - spr_w : 0);
    y = -spr_h;
    set(FALL);
}

static void keep(int mx, int my) { // clamp her to the output, mx and my px of her allowed past its edges
    x = x < -mx ? -mx : x > out->w - spr_w + mx ? out->w - spr_w + mx : x;
    y = y < -my ? -my : y > out->h - spr_h + my ? out->h - spr_h + my : y;
}

int pet_input(int ev, int dx, int dy) {
    if (!out) return 0;
    if (ev == IN_GRAB) { set(DRAG); return 1; }
    if (state == DRAG) {
        if (ev == IN_DROP) { keep(0, 0); set(FALL); return 1; } // through a body she's over, to the next top
        if (ev != IN_MOVE) return 0;
        x += dx;
        y += dy;
        int cx = x + spr_w / 2, cy = y + spr_h / 2;
        const Out *o = cx < 0 || cx >= out->w || cy < 0 || cy >= out->h ? wl_out_at(out, &cx, &cy) : NULL;
        if (o) { out = o; x = cx - spr_w / 2; y = cy - spr_h / 2; }
        else keep(spr_w / 2, spr_h / 2); // centre stays on an output, so the next push past the edge crosses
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
            x = w->x + (x + spr_w / 2 - ground.x) * (long long)w->w / ground.w - spr_w / 2;
            stand_on(w);
            if (state != WALK && x > w->x + w->w - spr_w) x = w->x + w->w - spr_w; // a walker gets on by walking
            if (state != WALK && x < w->x) x = w->x;
        }
    }
    show(now());
}

// window w reachable sideways from a climbing column centred at c
static int reach(const Win *w, int c) { return c >= w->x - spr_w / 2 && c <= w->x + w->w + spr_w / 2; }

static int start_climb(int c, int v) { // hang on a column centred at c; 0 if that is off the screen
    if (c < spr_w / 2 || c > out->w - spr_w / 2) return 0;
    set(CLIMB);
    x = c - spr_w / 2;
    vy = v;
    return 1;
}

static void climb(void) {
    int c = x + spr_w / 2, f0 = y + spr_h, f1 = f0 + vy * px(CLIMB_PPS);
    const Win *land = NULL;
    EACH(w) // a top crossed this step, on either side
        if (!land && reach(w, c) && (vy < 0 ? f1 <= w->y && w->y < f0 : f0 < w->y && w->y <= f1)) land = w;
    int ny = f1 - spr_h, blocked = vy < 0 ? ny < 0 : f1 >= out->h;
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
    int nx = x + dir * px(WALK_PPS);
    const Win *g = &ground;
    if (g->id && (dir > 0 ? nx + spr_w > g->x + g->w : nx < g->x)) { // leading side only: an overhang behind walks on // edge: on to a same-top neighbour or the gap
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
        int c0 = x + spr_w / 2, c1 = nx + spr_w / 2;
        EACH(w) {
            int e = dir > 0 ? w->x : w->x + w->w;
            if ((dir > 0 ? c0 < e && e <= c1 : c1 <= e && e < c0) && start_climb(e - dir * EDGE_OUT, -1)) return;
        }
    }
    if (nx < 0 || nx > out->w - spr_w) dir = -dir;
    else x = nx;
}

static void step(long long t) {
    frame++;
    if (state == FALL) { // the highest top under her: any overlap catches her, so never into a tile gap
        const Win *w = NULL;
        EACH(v) {
            if (x >= v->x + v->w || x + spr_w <= v->x || v->y < y + spr_h || v->y > out->h) continue;
            if (!w || v->y < w->y) w = v;
        }
        int gy = (w ? w->y : out->h) - spr_h, ny = y + px(FALL_PPS);
        y = ny < gy ? ny : gy;
        if (y == gy) {
            stand_on(w);
            set(over() ? WALK : STAND);
            if (state == WALK) dir = w->x + w->w / 2 > x + spr_w / 2 ? 1 : -1;
        }
    } else if (state == CLIMB) {
        climb();
    } else if (state == WALK) {
        walk();
    }
    if (hold[state].hi && t >= until && !(state == WALK && over())) set(state == STAND ? rand() & 1 ? WALK : SLEEP : STAND);
}

void pet_init(const char *name) {
    for (pet = pets; name && pet < pets + LEN(pets) && strcmp(pet->name, name); pet++);
    if (pet == pets + LEN(pets)) {
        fprintf(stderr, "wpet: no pet '%s'; the pets are:\n", name);
        for (pet = pets; pet < pets + LEN(pets); pet++) fprintf(stderr, "  %s\n", pet->name);
        exit(1);
    }
    sprite_init(pet, SCALE);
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

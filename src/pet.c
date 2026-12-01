#include <err.h>
#include <limits.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#include "wpet.h"
#pragma GCC diagnostic push
#pragma GCC diagnostic ignored "-Wunused-const-variable" // a sheet whose pets line is commented out
#include "../config.h"
#pragma GCC diagnostic pop

#define EACH(w) for (const Win *w = wm_wins; w < wm_wins + wm_nwin; w++) if (!strcmp(w->out, p->out->name))

// animation loops before frame 0 is held (0 = never held), state lasts lo..hi ms (0 = until an event)
static const struct { int loops, lo, hi; } hold[NANIM] = {
    [STAND] = { STAND_LOOPS, STAND_MS },
    [SLEEP] = { SLEEP_LOOPS, SLEEP_MS },
    [WALK]  = { 0, WALK_MS },
    [HAPPY] = { 0, HAPPY_MS },
};

typedef struct {
    const Sprite *spr;
    const Out *out;
    int x, y, dir, vy, state, frame;
    int period, sub;      // ms between ticks as last set; 1/1000 px not yet moved
    long long until, due; // monotonic ms: state end, next tick
    Win ground;           // window stood on as the wm last described it, id 0 = output bottom
} P;

static Sprite sprs[LEN(pets)];
static P *ps, *p; // p: the pet being stepped
static int np;

static long long now(void) {
    struct timespec t;
    clock_gettime(CLOCK_MONOTONIC, &t);
    return t.tv_sec * 1000LL + t.tv_nsec / 1000000;
}

static int rnd(int lo, int hi) { return lo + rand() % (hi - lo + 1); }

static const Anim *anim(void) {
    return &p->spr->pet->anim[p->state == WALK && p->dir < 0 ? WEST : p->state == CLIMB && p->vy > 0 ? FALL : p->state];
}

static int px(int pps) { // whole px to move this tick at pps sprite px per second
    p->sub += (int)(pps * SCALE * anim()->ms + .5);
    int d = p->sub / 1000;
    p->sub %= 1000;
    return d;
}

static void stand_on(const Win *w) {
    p->ground = w ? *w : (Win){ 0 };
    p->y = (w ? w->y : p->out->h) - p->spr->h;
}

static int over(void) { return p->ground.id && (p->x < p->ground.x || p->x + p->spr->w > p->ground.x + p->ground.w); } // partly off the top it stands on

static void show(long long t) { // and set the next tick: a frame step, or the rest of a state held still
    const Anim *a = anim();
    int still = hold[p->state].loops && p->frame >= hold[p->state].loops * a->n;
    int ms = !still ? a->ms : !hold[p->state].hi ? 1 << 30 : p->until > t ? (int)(p->until - t) : 1; // 1 << 30: never
    wl_pet_show((int)(p - ps), p->spr, p->out, still ? 0 : p->frame % a->n, a->row, p->x, p->y);
    if (ms != p->period || p->due < t) { // an unchanged period keeps its phase
        p->period = ms;
        p->due = t + ms;
    }
}

static void set(int s) {
    p->state = s;
    p->frame = 0;
    p->until = now() + rnd(hold[s].lo, hold[s].hi);
    if (s == WALK) p->dir = rand() & 1 ? 1 : -1;
}

static void spawn(void) {
    p->out = wl_out_find(wm_focus);
    if (!p->out) return;
    p->x = rnd(0, p->out->w > p->spr->w ? p->out->w - p->spr->w : 0);
    p->y = -p->spr->h;
    set(FALL);
}

static void keep(int mx, int my) { // clamp to the output, mx and my px allowed past its edges
    p->x = p->x < -mx ? -mx : p->x > p->out->w - p->spr->w + mx ? p->out->w - p->spr->w + mx : p->x;
    p->y = p->y < -my ? -my : p->y > p->out->h - p->spr->h + my ? p->out->h - p->spr->h + my : p->y;
}

int pet_input(int i, int ev, int dx, int dy) {
    p = &ps[i];
    if (!p->out) return 0;
    if (ev == IN_GRAB) { set(DRAG); return 1; }
    if (p->state == DRAG) {
        if (ev == IN_DROP) { keep(0, 0); set(FALL); return 1; } // through a window under the pet, to the next top
        if (ev != IN_MOVE) return 0;
        p->x += dx;
        p->y += dy;
        int cx = p->x + p->spr->w / 2, cy = p->y + p->spr->h / 2;
        const Out *o = cx < 0 || cx >= p->out->w || cy < 0 || cy >= p->out->h ? wl_out_at(p->out, &cx, &cy) : NULL;
        if (o) { p->out = o; p->x = cx - p->spr->w / 2; p->y = cy - p->spr->h / 2; }
        else keep(p->spr->w / 2, p->spr->h / 2); // centre stays on an output, so the next push past the edge crosses
        return 1;
    }
    if (p->state == FALL || p->state == CLIMB) return 0;
    if (ev == IN_PET) { set(HAPPY); return 1; }
    if (ev == IN_NAP) { set(p->state == SLEEP ? STAND : SLEEP); return 1; }
    return 0;
}

static void changed(void) {
    if (!p->out || !p->out->w) spawn();
    if (!p->out) return;
    if (p->ground.id && p->state != FALL && p->state != CLIMB && p->state != DRAG) { // those hang in screen coords
        const Win *w = wm_find(p->ground.id);
        if (!w) // a top right under its feet takes over, as a workspace switch swaps windows in one cycle
            EACH(v) if (!w && v->y == p->ground.y && p->x < v->x + v->w && p->x + p->spr->w > v->x) p->ground = *(w = v);
        const Out *o = w ? wl_out_find(w->out) : NULL;
        if (!o) set(FALL);
        else { // ride the window, across outputs too, same spot on a resized top
            p->out = o;
            p->x = w->x + (p->x + p->spr->w / 2 - p->ground.x) * (long long)w->w / p->ground.w - p->spr->w / 2;
            stand_on(w);
            if (p->state != WALK && p->x > w->x + w->w - p->spr->w) p->x = w->x + w->w - p->spr->w; // a walker gets on by walking
            if (p->state != WALK && p->x < w->x) p->x = w->x;
        }
    }
    show(now());
}

// window w reachable sideways from a climbing column centred at c
static int reach(const Win *w, int c) { return c >= w->x - p->spr->w / 2 && c <= w->x + w->w + p->spr->w / 2; }

static int start_climb(int c, int v) { // hang on a column centred at c; 0 if that is off the screen
    if (c < p->spr->w / 2 || c > p->out->w - p->spr->w / 2) return 0;
    set(CLIMB);
    p->x = c - p->spr->w / 2;
    p->vy = v;
    return 1;
}

static void climb(void) {
    int c = p->x + p->spr->w / 2, f0 = p->y + p->spr->h, f1 = f0 + p->vy * px(CLIMB_PPS);
    const Win *land = NULL;
    EACH(w) // a top crossed this step, on either side
        if (!land && reach(w, c) && (p->vy < 0 ? f1 <= w->y && w->y < f0 : f0 < w->y && w->y <= f1)) land = w;
    int ny = f1 - p->spr->h, blocked = p->vy < 0 ? ny < 0 : f1 >= p->out->h;
    if (land && (p->vy < 0 || blocked || rand() & 1)) { // always when going up: nothing beside above it
        set(WALK);
        stand_on(land);
        p->dir = land->x + land->w / 2 > c ? 1 : -1;
    } else if (blocked && p->vy > 0) {
        set(WALK);
        stand_on(NULL);
    } else if (blocked) {
        p->vy = 1;
    } else {
        p->y = ny;
    }
}

static void walk(void) {
    int nx = p->x + p->dir * px(WALK_PPS);
    const Win *g = &p->ground;
    if (g->id && (p->dir > 0 ? nx + p->spr->w > g->x + g->w : nx < g->x)) { // leading side only: an overhang behind walks on // edge: on to a same-top neighbour or the gap
        const Win *n = NULL;
        int c = (p->dir > 0 ? g->x + g->w : g->x) + p->dir * EDGE_OUT, taller = 0;
        EACH(w) {
            if (w->id == g->id) continue;
            if (w->y == g->y && reach(w, c)) n = w;
            if (reach(w, c) && w->y < g->y && w->y + w->h > g->y) taller = 1;
        }
        if (n && rand() % 3) stand_on(n); // hop the gap
        else if (!start_climb(c, taller && rand() & 1 ? -1 : 1)) p->dir = -p->dir;
        return;
    }
    if (!g->id) { // on the floor: climb the first window edge passed
        int c0 = p->x + p->spr->w / 2, c1 = nx + p->spr->w / 2;
        EACH(w) {
            int e = p->dir > 0 ? w->x : w->x + w->w;
            if ((p->dir > 0 ? c0 < e && e <= c1 : c1 <= e && e < c0) && start_climb(e - p->dir * EDGE_OUT, -1)) return;
        }
    }
    if (nx < 0 || nx > p->out->w - p->spr->w) p->dir = -p->dir;
    else p->x = nx;
}

static void step(long long t) {
    p->frame++;
    if (p->state == FALL) { // highest top below its head, so dropped across a top it lands on it; any overlap catches, never a tile gap
        const Win *w = NULL;
        EACH(v) {
            if (p->x >= v->x + v->w || p->x + p->spr->w <= v->x || v->y < p->y || v->y > p->out->h) continue;
            if (!w || v->y < w->y) w = v;
        }
        int gy = (w ? w->y : p->out->h) - p->spr->h, ny = p->y + px(FALL_PPS);
        p->y = ny < gy ? ny : gy;
        if (p->y == gy) {
            stand_on(w);
            set(over() ? WALK : STAND);
            if (p->state == WALK) p->dir = w->x + w->w / 2 > p->x + p->spr->w / 2 ? 1 : -1;
        }
    } else if (p->state == CLIMB) {
        climb();
    } else if (p->state == WALK) {
        walk();
    }
    if (hold[p->state].hi && t >= p->until && !(p->state == WALK && over())) set(p->state == STAND ? rand() & 1 ? WALK : SLEEP : STAND);
}

void pet_changed(void) {
    for (p = ps; p < ps + np; p++) changed();
}

static void add(int k, long n) {
    if (n < 1 || n > INT_MAX - np) errx(1, "count must be 1 to %d", INT_MAX - np);
    if (!(ps = realloc(ps, sizeof *ps * (size_t)(np + n)))) err(1, "realloc");
    if (!sprs[k].pet) sprite_init(&sprs[k], &pets[k], SCALE); // a sheet not asked for is never paged in
    while (n--) ps[np++] = (P){ .spr = &sprs[k] };
}

int pet_init(int argc, char **argv) {
    for (int a = 1; a < argc; a++) {
        int k = 0;
        while (k < LEN(pets) && strcmp(argv[a], pets[k].name)) k++;
        if (k == LEN(pets)) errx(1, "usage: wpet [<pet> [count]]...; %s is not in config.h's pets", argv[a]);
        char *e;
        long n = a + 1 < argc ? strtol(argv[a + 1], &e, 10) : 1;
        if (a + 1 < argc && (*e || e == argv[a + 1])) n = 1; // next is a name
        else if (a + 1 < argc) a++;
        add(k, n);
    }
    if (!np) add(0, 1);
    srand((unsigned)now());
    return np;
}

int pet_tick(void) {
    long long t = now();
    int min = -1;
    for (p = ps; p < ps + np; p++) {
        if (!p->out) continue;
        if (t >= p->due) {
            step(t);
            p->due += p->period;
            show(t);
        }
        int w = (int)(p->due - t);
        if (w > 1000) wl_rest((int)(p - ps)); // 1000: past any frame time, else rest between frames
        if (min < 0 || w < min) min = w;
    }
    return min;
}

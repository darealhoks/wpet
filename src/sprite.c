#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "wpet.h"

#include "../assets/neko/idle/0.xpm"
#include "../assets/neko/idle/1.xpm"
#include "../assets/neko/idle/2.xpm"
#include "../assets/neko/idle/3.xpm"
#include "../assets/neko/idle/4.xpm"
#include "../assets/neko/idle/5.xpm"
#include "../assets/neko/sleeping/0.xpm"
#include "../assets/neko/sleeping/1.xpm"
#include "../assets/neko/sleeping/2.xpm"
#include "../assets/neko/sleeping/3.xpm"
#include "../assets/neko/sleeping/4.xpm"
#include "../assets/neko/sleeping/5.xpm"
#include "../assets/neko/walk_east/0.xpm"
#include "../assets/neko/walk_east/1.xpm"
#include "../assets/neko/walk_west/0.xpm"
#include "../assets/neko/walk_west/1.xpm"
#include "../assets/neko/walk_south/0.xpm"
#include "../assets/neko/walk_south/1.xpm"
#include "../assets/neko/walk_north/0.xpm"
#include "../assets/neko/walk_north/1.xpm"
#include "../assets/neko/dragged/0.xpm"
#include "../assets/neko/dragged/1.xpm"
#include "../assets/neko/dragged/2.xpm"
#include "../assets/neko/dragged/3.xpm"
#include "../assets/neko/dragged/4.xpm"
#include "../assets/neko/dragged/5.xpm"
#include "../assets/neko/happy/0.xpm"
#include "../assets/neko/happy/1.xpm"
#include "../assets/neko/happy/2.xpm"
#include "../assets/neko/happy/3.xpm"
#include "../assets/neko/happy/4.xpm"
#include "../assets/neko/happy/5.xpm"

static const char *const *src[SPR_N] = { // order matches the SPR_ enum in wpet.h
    neko_idle_0, neko_idle_1, neko_idle_2, neko_idle_3, neko_idle_4, neko_idle_5,
    neko_sleeping_0, neko_sleeping_1, neko_sleeping_2, neko_sleeping_3, neko_sleeping_4, neko_sleeping_5,
    neko_walk_east_0, neko_walk_east_1, neko_walk_west_0, neko_walk_west_1,
    neko_walk_south_0, neko_walk_south_1, neko_walk_north_0, neko_walk_north_1,
    neko_dragged_0, neko_dragged_1, neko_dragged_2, neko_dragged_3, neko_dragged_4, neko_dragged_5,
    neko_happy_0, neko_happy_1, neko_happy_2, neko_happy_3, neko_happy_4, neko_happy_5,
};
static uint32_t px[SPR_N][SPR_BUF * SPR_BUF];

static void die(int id, const char *why) {
    fprintf(stderr, "wpet: sprite %d: %s\n", id, why);
    exit(1);
}

static void load(int id) {
    const char *const *x = src[id];
    int w, h, nc, cpp;
    if (sscanf(x[0], "%d %d %d %d", &w, &h, &nc, &cpp) != 4) die(id, "bad header");
    if (w != SPR || h != SPR || cpp != 1 || nc < 1 || nc > 16) die(id, "want 32x32, 1 char/px, <=16 colors");
    char key[16];
    uint32_t col[16];
    for (int i = 0; i < nc; i++) {
        const char *l = x[1 + i], *c = strstr(l + 1, " c ");
        if (!c) die(id, "bad color line");
        key[i] = l[0];
        c += 3;
        if (*c == '#') col[i] = 0xff000000u | (uint32_t)strtoul(c + 1, NULL, 16);
        else col[i] = 0; // None
    }
    for (int y = 0; y < SPR; y++) {
        const char *row = x[1 + nc + y];
        if (strlen(row) < SPR) die(id, "short row");
        for (int xx = 0; xx < SPR; xx++) {
            int i = 0;
            while (i < nc && key[i] != row[xx]) i++;
            if (i == nc) die(id, "unknown color key");
            uint32_t *d = &px[id][(2 * y) * SPR_BUF + 2 * xx];
            d[0] = d[1] = d[SPR_BUF] = d[SPR_BUF + 1] = col[i];
        }
    }
}

void sprite_load(void) {
    for (int i = 0; i < SPR_N; i++) load(i);
}

const uint32_t *sprite(int id) { return px[id]; }

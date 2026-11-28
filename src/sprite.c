#include <err.h>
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

#define X(a) { a, sizeof a / sizeof *a, #a }
// order matches the SPR_ enum in wpet.h
static const struct { const char *const *x; int n; const char *name; } src[SPR_N] = {
    X(neko_idle_0), X(neko_idle_1), X(neko_idle_2), X(neko_idle_3), X(neko_idle_4), X(neko_idle_5),
    X(neko_sleeping_0), X(neko_sleeping_1), X(neko_sleeping_2),
    X(neko_sleeping_3), X(neko_sleeping_4), X(neko_sleeping_5),
    X(neko_walk_east_0), X(neko_walk_east_1), X(neko_walk_west_0), X(neko_walk_west_1),
    X(neko_walk_south_0), X(neko_walk_south_1), X(neko_walk_north_0), X(neko_walk_north_1),
    X(neko_dragged_0), X(neko_dragged_1), X(neko_dragged_2),
    X(neko_dragged_3), X(neko_dragged_4), X(neko_dragged_5),
    X(neko_happy_0), X(neko_happy_1), X(neko_happy_2), X(neko_happy_3), X(neko_happy_4), X(neko_happy_5),
};
static uint32_t lut[256]; // argb by pixel char, one palette across her frames; 1 = no frame defines it

// every xpm is checked here so that a blit reads only lut and the pixel rows
void sprite_check(void) {
    for (int i = 0; i < 256; i++) lut[i] = 1;
    for (int id = 0; id < SPR_N; id++) {
        const char *const *x = src[id].x, *name = src[id].name;
        char own[256] = { 0 };
        int w, h, nc, cpp;
        if (sscanf(x[0], "%d %d %d %d", &w, &h, &nc, &cpp) != 4) errx(1, "%s: bad header", name);
        if (w != SPR || h != SPR || cpp != 1 || nc < 1 || nc > 255) errx(1, "%s: want 32x32, 1 char/px", name);
        if (src[id].n != 1 + nc + h) errx(1, "%s: color and row lines do not add up to the header", name);
        for (int i = 1; i <= nc; i++) {
            const char *l = x[i];
            if (!l[0] || strncmp(l + 1, " c ", 3)) errx(1, "%s: bad color line", name);
            const char *c = l + 4;
            uint32_t v = 0;
            if (*c == '#' && strspn(c + 1, "0123456789abcdefABCDEF") == 6 && !c[7])
                v = 0xff000000u | (uint32_t)strtoul(c + 1, NULL, 16);
            else if (strcmp(c, "None")) errx(1, "%s: color is neither #rrggbb nor None", name);
            uint32_t *slot = &lut[(unsigned char)l[0]];
            if (*slot != 1 && *slot != v) errx(1, "%s: '%c' is another color in an earlier frame", name, l[0]);
            *slot = v;
            own[(unsigned char)l[0]] = 1;
        }
        for (int y = 1 + nc; y < src[id].n; y++) {
            if (strlen(x[y]) != SPR) errx(1, "%s: row is not 32 chars", name);
            for (int i = 0; i < SPR; i++)
                if (!own[(unsigned char)x[y][i]]) errx(1, "%s: pixel char not in its palette", name);
        }
    }
}

// cell (col,row) of cw x ch px in pixel rows px, each px k x k, into dst (cw*k wide, no padding)
static void blit(const char *const *px, int col, int row, int cw, int ch, uint32_t *dst, int k) {
    for (int y = row * ch; y < (row + 1) * ch; y++) {
        const unsigned char *s = (const unsigned char *)px[y] + col * cw;
        uint32_t *line = dst;
        for (int i = 0; i < cw; i++) for (int j = 0; j < k; j++) *dst++ = lut[s[i]];
        for (int j = 1; j < k; j++, dst += cw * k) memcpy(dst, line, (size_t)(cw * k) * 4);
    }
}

// each frame is a 1x1 sheet whose pixel rows are its last SPR lines
void sprite_blit(int id, uint32_t *dst, int k) { blit(src[id].x + src[id].n - SPR, 0, 0, SPR, SPR, dst, k); }

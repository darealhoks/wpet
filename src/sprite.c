#include <err.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "wpet.h"

#define MAXPX 512 // her side in logical px at most: wl.c and pet.c compute with it without overflow checks

int spr_w, spr_h;
static const Pet *sheet;
static const char *const *rows; // the sheet's pixel rows
static uint32_t lut[256];       // argb by pixel char; 1 = not in the palette

void sprite_init(const Pet *p, int k) { // checks the whole sheet, so a blit reads only lut and the pixel rows
    const char *const *x = p->xpm, *name = p->name;
    int w, h, nc, cpp;
    if (sscanf(x[0], "%d %d %d %d", &w, &h, &nc, &cpp) != 4) errx(1, "%s: bad xpm header", name);
    if (cpp != 1 || nc < 1 || nc > 255) errx(1, "%s: want 1 char per pixel and 1 to 255 colours", name);
    if (p->lines != 1 + nc + h) errx(1, "%s: colour and pixel lines do not add up to the header", name);
    if (k < 1 || p->w < 1 || p->h < 1 || p->w > MAXPX / k || p->h > MAXPX / k)
        errx(1, "%s: cell x SCALE must be 1 to %d px", name, MAXPX);
    if (w < 1 || h < 1 || w % p->w || h % p->h)
        errx(1, "%s: a %dx%d sheet is not whole %dx%d cells", name, w, h, p->w, p->h);
    for (int i = 0; i < 256; i++) lut[i] = 1;
    for (int i = 1; i <= nc; i++) {
        const char *l = x[i];
        if (!l[0] || strncmp(l + 1, " c ", 3)) errx(1, "%s: colour %d is not '<char> c <colour>'", name, i);
        const char *c = l + 4;
        uint32_t v = 0, *slot = &lut[(unsigned char)l[0]];
        if (*c == '#' && strspn(c + 1, "0123456789abcdefABCDEF") == 6 && !c[7])
            v = 0xff000000u | (uint32_t)strtoul(c + 1, NULL, 16);
        else if (strcmp(c, "None")) errx(1, "%s: colour %d is neither #rrggbb nor None", name, i);
        if (*slot != 1) errx(1, "%s: colour %d reuses the char '%c'", name, i, l[0]);
        *slot = v;
    }
    for (int y = 1 + nc; y < p->lines; y++) {
        if (strlen(x[y]) != (size_t)w) errx(1, "%s: row %d is not %d chars", name, y - nc, w);
        for (int i = 0; i < w; i++)
            if (lut[(unsigned char)x[y][i]] == 1) errx(1, "%s: row %d has a char with no colour", name, y - nc);
    }
    for (int a = 0; a < NANIM; a++) {
        const Anim *m = &p->anim[a];
        if (m->row < 0 || m->row >= h / p->h || m->n < 1 || m->n > w / p->w || m->ms < 1)
            errx(1, "%s: animation %d is off the sheet or has no frames or ms", name, a);
    }
    sheet = p;
    rows = x + 1 + nc;
    spr_w = p->w * k;
    spr_h = p->h * k;
}

void sprite_blit(int col, int row, uint32_t *dst, int k) {
    int cw = sheet->w, ch = sheet->h;
    k *= spr_w / cw; // SCALE
    for (int y = row * ch; y < (row + 1) * ch; y++) {
        const unsigned char *s = (const unsigned char *)rows[y] + col * cw;
        uint32_t *line = dst;
        for (int i = 0; i < cw; i++)
            for (int j = 0; j < k; j++) *dst++ = lut[s[i]];
        for (int j = 1; j < k; j++, dst += cw * k) memcpy(dst, line, (size_t)(cw * k) * 4);
    }
}

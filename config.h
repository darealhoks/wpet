#define SCALE       1    // logical px per sprite px, a whole number; an output's own scale multiplies it
#define WALK_PPS    50   // speeds in sprite px per second
#define FALL_PPS    300
#define CLIMB_PPS   40
#define EDGE_OUT    4    // logical px from a window edge to the middle of the column she climbs: half a gap

// how long she stays in a state, ms: shortest, longest
#define STAND_MS    16000, 32000    // then she walks or sleeps
#define WALK_MS     2000, 8000
#define SLEEP_MS    60000, 180000
#define HAPPY_MS    3000, 3000      // after a pet
// loops of the animation before she holds its first frame; at 0 it never stops and wpet never idles
#define STAND_LOOPS 1
#define SLEEP_LOOPS 5

#include "pets/neko.xpm"

// the first pet is the default, `wpet <name>` picks another. a sheet is one animation per row, frames left to
// right, all cells one size: name, sheet, its lines, cell width, cell height, then row, frames, ms per frame
static const Pet pets[] = {
    { "neko", neko, LEN(neko), 32, 32, {
        [STAND] = { 0, 6, 200 },
        [SLEEP] = { 1, 6, 200 },
        [WALK]  = { 2, 2, 100 },    // heading east
        [WEST]  = { 3, 2, 100 },
        [FALL]  = { 4, 2, 100 },    // and climbing down
        [CLIMB] = { 5, 2, 100 },    // up
        [DRAG]  = { 6, 6, 200 },
        [HAPPY] = { 7, 6, 200 },
    } },
};

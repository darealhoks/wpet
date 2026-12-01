#define SCALE       2    // logical px per sprite px, integer; output scale multiplies it
#define WALK_PPS    50   // sprite px per second
#define FALL_PPS    300
#define CLIMB_PPS   40
#define EDGE_OUT    4    // logical px from window edge to climb column, half a gap

// state duration in ms: min, max
#define STAND_MS    16000, 32000    // then walk or sleep
#define WALK_MS     2000, 8000
#define SLEEP_MS    60000, 180000
#define HAPPY_MS    3000, 3000      // after a pet
// loops before frame 0 is held; 0 loops forever and never idles
#define STAND_LOOPS 1
#define SLEEP_LOOPS 5

// per anim: sheet row, frames, ms per frame. two may share a row
#define XPET { /* xpet's sheet layout */ \
    [STAND] = { 0, 6, 200 }, [SLEEP] = { 1, 6, 200 }, \
    [WALK]  = { 2, 2, 100 }, [WEST]  = { 3, 2, 100 }, \
    [FALL]  = { 4, 2, 100 }, [CLIMB] = { 5, 2, 100 }, /* fall: also climbing down */ \
    [DRAG]  = { 6, 6, 200 }, [HAPPY] = { 7, 6, 200 } }
#define TRIANG { \
    [STAND] = { 0, 3, 200 }, [SLEEP] = { 1, 3, 200 }, \
    [WALK]  = { 2, 3, 100 }, [WEST]  = { 3, 3, 100 }, \
    [FALL]  = { 4, 3, 100 }, [CLIMB] = { 5, 3, 100 }, \
    [DRAG]  = { 6, 3, 200 }, [HAPPY] = { 7, 3, 200 } }

#include "pets/neko.xpm"
#include "pets/triang.xpm"
#include "pets/bsd.xpm"
#include "pets/dog.xpm"

// compiled in: comment a line out to leave that pet out. `wpet <name> [count]...`; bare `wpet` is the first, once
static const Pet pets[] = { // name, sheet, lines, cell w, cell h, anims
    { "neko",   neko,   LEN(neko),   32, 32, XPET },
    { "triang", triang, LEN(triang), 13, 13, TRIANG },
    { "bsd",    bsd,    LEN(bsd),    32, 32, XPET },
    { "dog",    dog,    LEN(dog),    32, 32, XPET },
};

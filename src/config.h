// regenerate rows with tools/bar-holes.py <output>; x-ranges in logical px
typedef struct { int x0, x1; } Hole;
typedef struct { const char *output; int bar_h; Hole holes[16]; } BarHoles;

static const BarHoles bar_holes[] = {
    { "eDP-1", 41, { {0, 10}, {42, 52}, {200, 210}, {328, 338}, {366, 372}, {398, 1530}, {1912, 1920} } },
    { "DP-8", 40, { {0, 10}, {42, 52}, {200, 210}, {328, 338}, {366, 3052}, {3297, 3309}, {3430, 3440} } },
};

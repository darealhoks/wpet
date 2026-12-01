# wpet

A desktop pet for Wayland. She walks along the tops of your windows, climbs the gaps
between them, naps, and can be carried around. A port of
[xpet](https://github.com/uint23/xpet) in under 900 lines of C: raw Wayland wire, libc
only, no wakeups while she rests. GPL-3.

Needs river 0.4 with kwm, or mango 0.18.6 or later, which tells her where the windows are.

    make            # kwm; `make WM=mango` for mango
    make install    # ~/.local/bin/wpet
    wpet            # the first pet in config.h
    wpet <name>     # another one

| mouse on her | |
|---|---|
| left drag | carry her, across outputs too; she falls where you let go |
| right click | pet her |
| middle click | nap, or wake up |

## config.h

Edit it and run `make`. It holds `SCALE` (whole sprite px to logical px; the output's own
scale is applied on top, so pixels stay square blocks), her speeds in sprite px per
second, how long each state lasts, and the table of pets.

## A pet of your own

1. Draw one png: a grid of equal cells, one animation per row, frames left to right.
   Transparent background, 57 colours at most, no soft alpha.
2. `./png2xpm cat.png cat > pets/cat.xpm` (needs imagemagick)
3. In `config.h` add `#include "pets/cat.xpm"` and a line to `pets[]`:

        { "cat", cat, LEN(cat), 32, 32, {     // cell width, height
            [STAND] = { 0, 6, 200 },          // sheet row, frames, ms per frame
            ...
        } },

   Every animation needs an entry; two may share a row. They are `STAND`, `SLEEP`,
   `WALK` (heading east), `WEST`, `FALL` (also climbing down), `CLIMB` (up), `DRAG`,
   `HAPPY`.
4. `make && ./wpet cat`. A sheet that does not fit its table is refused with the reason.

`pets/neko.xpm` is the example, xpet's cat.

## Another window manager

`src/kwm.c` and `src/mango.c` are the only files that know their window manager. A backend is one `src/<name>.c` that
provides what `src/wpet.h` lists under "the window manager backend": the window
rectangles per output, the output she should appear on, and a file descriptor to poll.
Build it with `make WM=<name>`.

The compositor has to offer `zwlr_layer_shell_v1`, `zxdg_output_manager_v1` and
`zwp_relative_pointer_manager_v1`.

## Open

- fractional output scale: buffers are whole multiples only
- she does not notice a cursor she walks under until it moves

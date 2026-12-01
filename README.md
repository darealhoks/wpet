wpet
====
Desktop pet for Wayland. Walks on window tops, climbs the gaps between them,
sleeps. A port of [xpet](https://github.com/uint23/xpet).


Requirements
------------
river 0.4 with kwm, or mango >= 0.18.6. The compositor must offer
`zwlr_layer_shell_v1`, `zxdg_output_manager_v1` and `zwp_relative_pointer_manager_v1`.


Installation
------------
    make            # kwm, neko
    make WM=mango   # mango
    make PET=dog    # neko, triang, bsd or dog; one pet per binary
    make install    # ~/.local/bin/wpet

mango does not report floating windows moved or resized with the mouse, so the
pet is left standing where they were. mango/fixmango.sh rebuilds the installed
mango version with mango/drag.patch and, once asked, installs it over the old one.
Run it in an empty folder, in a mango clone or beside one:

    sh /path/to/wpet/mango/fixmango.sh


Running wpet
------------
    wpet

Left drag carries the pet, right click pets it, middle click toggles sleep.


Configuration
-------------
Edit config.h (copied from config.def.h on the first make) and recompile. `SCALE` is logical px per sprite px; the output
scale multiplies it.


Adding a pet
------------
Draw a png sheet: equal cells, one animation per row, frames left to right,
transparent background, at most 57 colours, no partial alpha. Then:

    ./png2xpm cat.png cat > pets/cat.xpm   # needs imagemagick

and in config.h, then `make PET=cat`:

    #elif PET_cat
    #include "pets/cat.xpm"
    static const Pet pet = { "cat", cat, LEN(cat), 32, 32, {   // cell width, height
        [STAND] = { 0, 6, 200 },                               // row, frames, ms per frame
        ...
    } };

Every animation needs an entry, two may share a row: `STAND`, `SLEEP`, `WALK`
(east), `WEST`, `FALL` (also climbing down), `CLIMB`, `DRAG`, `HAPPY`.
A sheet that does not match its table is refused. See `pets/neko.xpm`.


Other window managers
---------------------
A backend is one `src/<name>.c` implementing the wm section of `src/wpet.h`.
Build with `make WM=<name>`.


Bugs
----
- fractional output scale is not supported
- a resting cursor the pet walks under is not noticed until it moves

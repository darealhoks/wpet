wpet - wayland desktop pet
==========================
wpet walks on window tops, climbs the gaps between them and sleeps.
It is a port of xpet (https://github.com/uint23/xpet).


Requirements
------------
river 0.4 with kwm, or mango >= 0.18.6. The compositor must offer
zwlr_layer_shell_v1, zxdg_output_manager_v1 and
zwp_relative_pointer_manager_v1.


Installation
------------
Enter the following command to build and install wpet into ~/.local/bin:

    make install

For mango, build with:

    make WM=mango

mango does not report floating windows moved or resized with the mouse, so
the pet is left standing where they were. mango/fixmango.sh rebuilds the
installed mango with mango/drag.patch and, once asked, installs it over the
old one. Run it in an empty directory, in a mango clone or beside one:

    sh /path/to/wpet/mango/fixmango.sh


Running wpet
------------
    wpet                        # first pet of config.h, once
    wpet neko 3 dog triang 2    # any mix; a name without a count is one

Left drag carries the pet, right click pets it, middle click toggles sleep.


Configuration
-------------
The configuration of wpet is done by editing config.h (copied from
config.def.h on the first make) and recompiling. SCALE is logical px per
sprite px and may be fractional; the output scale multiplies it. The sprite
stays sharp but its px are even only where SCALE times the output scale and
the cell size times SCALE are whole: SCALE 2 at 1.5 or 2.5, SCALE 2.5 at 2
for an even cell. A pet not listed in pets[] is not compiled in.


Adding a pet
------------
Draw a png sheet: equal cells, one animation per row, frames left to right,
transparent background, at most 57 colours, no partial alpha. Then:

    ./png2xpm cat.png cat > pets/cat.xpm    # needs imagemagick

add it to config.h:

    #include "pets/cat.xpm"
    ...
    { "cat", cat, LEN(cat), 32, 32, XPET },

and run make and wpet cat. 32, 32 is the cell size; XPET is xpet's row
layout, or write a table like TRIANG. Every animation needs an entry and two
may share a row: STAND, SLEEP, WALK (east), WEST, FALL (also climbing down),
CLIMB, DRAG, HAPPY. A sheet that does not match its table is refused.


Other window managers
---------------------
A backend is one src/<name>.c implementing the wm section of src/wpet.h.
Build it with make WM=<name>.


Bugs
----
- at a fractional output scale the compositor may smooth the sprite where its
  position falls between device px
- a resting cursor the pet walks under is not noticed until it moves

#pragma once
#include <stdint.h>

#define SPR      32           // sprite side in logical px
#define SPR_BUF  (SPR * 2)    // buffer side: 2x nearest, always buffer_scale 2

// main.c
int  dial(const char *fmt);                           // socket at fmt % (XDG_RUNTIME_DIR, WAYLAND_DISPLAY) or exits

// wl.c
typedef struct { char name[32]; int x, y, w, h; uint32_t id, gname, xid; } Out; // logical px; all zero once unplugged
int  wl_init(void);                                   // returns display fd; exits on failure
int  wl_dispatch(void);                               // one blocking read; 1 if a redraw is due; exits on disconnect
void wl_flush(void);                                  // requests are only queued until this
void wl_rest(void);                                   // no frame due soon: give released buffer pages back
const Out *wl_out_find(const char *name);             // NULL until it is both named and sized
const Out *wl_out_at(const Out *o, int *x, int *y);   // other output holding o-local x,y; rewrites them local to it
void wl_pet_show(const Out *o, int spr, int x, int y); // spr: SPR_ id, x/y output-local logical

// sprite.c
enum { SPR_IDLE, SPR_SLEEP = SPR_IDLE + 6, SPR_EAST0 = SPR_SLEEP + 6, SPR_EAST1, SPR_WEST0, SPR_WEST1,
       SPR_FALL0, SPR_FALL1, SPR_NORTH0, SPR_NORTH1, SPR_DRAG, SPR_HAPPY = SPR_DRAG + 6,
       SPR_N = SPR_HAPPY + 6 }; // idle, sleep, drag, happy have 6 frames each
void sprite_check(void);                              // exits on a malformed xpm
void sprite_blit(int id, uint32_t *dst, int k);       // dst: (SPR*k)^2 premultiplied argb, fully overwritten

// the window manager backend, one src/$(WM).c: rects are output-local logical px, out is the
// wl_output name, ids are stable and never 0
typedef struct { uint64_t id; char out[32]; int x, y, w, h; } Win;
extern Win wm_wins[];
extern int wm_nwin;
extern char wm_focus[32];                             // output she spawns on, "" until known
int  wm_connect(void);                                // returns the fd main polls; exits on failure
int  wm_read(void);                                   // fd readable; 1 if wins or focus changed; reconnects or exits
const Win *wm_find(uint64_t id);

// pet.c
enum { IN_MOVE, IN_GRAB, IN_DROP, IN_PET, IN_NAP };
int  pet_input(int ev, int dx, int dy);               // pointer on her, IN_MOVE carries a logical px delta; 1 if a redraw is due
void pet_changed(void);                               // windows, outputs or input changed
int  pet_tick(void);                                  // steps her if her tick is due; ms until the next, -1 = none

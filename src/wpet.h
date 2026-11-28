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
const Out *wl_out_find(const char *name);             // NULL until it is both named and sized
const Out *wl_out_at(const Out *o, int *x, int *y);   // other output holding o-local x,y; rewrites them local to it
void wl_pet_show(const Out *o, const uint32_t *argb, int x, int y); // argb: SPR_BUF^2 premultiplied, x/y output-local logical

// sprite.c
enum { SPR_IDLE, SPR_SLEEP = SPR_IDLE + 6, SPR_EAST0 = SPR_SLEEP + 6, SPR_EAST1, SPR_WEST0, SPR_WEST1,
       SPR_FALL0, SPR_FALL1, SPR_NORTH0, SPR_NORTH1, SPR_DRAG, SPR_HAPPY = SPR_DRAG + 6,
       SPR_N = SPR_HAPPY + 6 }; // idle, sleep, drag, happy have 6 frames each
void sprite_load(void);
const uint32_t *sprite(int id);

// kwm.c
typedef struct { uint64_t id; char out[32]; int x, y, w, h; } Win; // output-local logical px
extern Win kwm_wins[];
extern int kwm_nwin;
extern char kwm_focus[32];                            // last focused output name or ""
int  kwm_connect(void);                               // returns socket fd; exits on failure
void kwm_read(void);                                  // one blocking read; reconnects on eof or exits
Win *kwm_find(uint64_t id);

// pet.c
enum { IN_MOVE, IN_GRAB, IN_DROP, IN_PET, IN_NAP };
int  pet_input(int ev, int dx, int dy);               // pointer on her, IN_MOVE carries a logical px delta; 1 if a redraw is due
long pet_changed(void);                               // windows, outputs or input changed; both return ms until next tick, 0 = disarm
long pet_tick(void);

#pragma once
#include <stdint.h>

#define SPR      32           // sprite side in logical px
#define SPR_BUF  (SPR * 2)    // buffer side: 2x nearest, always buffer_scale 2

// wl.c
int  wl_init(void);                                   // returns display fd; exits on failure
int  wl_dispatch(void);                               // read + handle pending events, 1 if pet_input changed her; exits on disconnect
void wl_flush(void);
int  wl_out_find(const char *name);                   // output index or -1
int  wl_out_count(void);
const char *wl_out_name(int o);                       // NULL until the name event arrived
void wl_out_size(int o, int *w, int *h);              // logical px
int  wl_out_at(int o, int *x, int *y);                // other output holding o-local x,y; rewrites them local to it, -1 if none
void wl_pet_show(int o, const uint32_t *argb, int x, int y); // argb: SPR_BUF^2 premultiplied, x/y output-local logical
void wl_pet_hide(void);

// sprite.c
enum { SPR_IDLE, SPR_SLEEP = SPR_IDLE + 6, SPR_EAST0 = SPR_SLEEP + 6, SPR_EAST1, SPR_WEST0, SPR_WEST1,
       SPR_FALL0, SPR_FALL1, SPR_NORTH0, SPR_NORTH1, SPR_DRAG, SPR_HAPPY = SPR_DRAG + 6,
       SPR_N = SPR_HAPPY + 6 }; // idle, sleep, drag, happy have 6 frames each
void sprite_load(void);
const uint32_t *sprite(int id);

// kwm.c
typedef struct { uint64_t id; char out[32]; int x, y, w, h, floating; } Win;
int  kwm_connect(void);                               // returns socket fd; exits on failure
void kwm_read(void);                                  // reconnects on eof, exits if kwm isn't listening
int  kwm_count(void);
const Win *kwm_win(int i);
const Win *kwm_find(uint64_t id);
const char *kwm_focus(void);                          // last focused output name or ""

// pet.c
void pet_init(void);
enum { IN_MOVE, IN_GRAB, IN_DROP, IN_PET, IN_NAP };
int  pet_input(int ev, int dx, int dy);               // pointer on her, IN_MOVE carries a logical px delta; 1 if a redraw is due
long pet_changed(void);                               // windows, outputs or input changed; both return ms until next tick, 0 = disarm
long pet_tick(void);

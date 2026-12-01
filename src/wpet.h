#pragma once
#include <stdint.h>

#define LEN(a) (int)(sizeof (a) / sizeof *(a))
#define LIM (1 << 16) // geometry off a socket is refused past this: pet.c adds it without overflow checks

int  dial(const char *fmt);                         // main.c: fmt % (XDG_RUNTIME_DIR, WAYLAND_DISPLAY), or exits

typedef struct { char name[32]; int x, y, w, h, scale; uint32_t id, gname, xid; } Out; // logical px; 0 if unplugged
int  wl_init(void);                                 // returns display fd; exits on failure
int  wl_dispatch(void);                             // one blocking read; 1 if a redraw is due; exits on eof
void wl_flush(void);                                // requests are only queued until this
void wl_rest(void);                                 // no frame due soon: give released buffer pages back
const Out *wl_out_find(const char *name);           // NULL until it is both named and sized
const Out *wl_out_at(const Out *o, int *x, int *y); // other output holding o-local x,y, made local to it
void wl_pet_show(const Out *o, int col, int row, int x, int y); // sheet cell; x,y output-local logical px

// states; each is also the animation it shows, but WALK heading left shows WEST and climbing down FALL
enum { STAND, SLEEP, WALK, WEST, FALL, CLIMB, DRAG, HAPPY, NANIM };
typedef struct { int row, n, ms; } Anim;            // sheet row, frames, ms per frame
typedef struct { const char *name; const char *const *xpm; int lines, w, h; Anim anim[NANIM]; } Pet; // cell w, h

extern int spr_w, spr_h;                            // sprite size in logical px: cell x SCALE
void sprite_init(const Pet *p, int scale);          // exits on a malformed sheet
void sprite_blit(int col, int row, uint32_t *dst, int k); // k: output scale; dst: (spr_w*k)x(spr_h*k), all written

// the window manager backend, one src/$(WM).c: rects are output-local logical px within LIM, w and h
// at least 1; out is the wl_output name, ids are stable and never 0
typedef struct { uint64_t id; char out[32]; int x, y, w, h; } Win;
extern Win wm_wins[];
extern int wm_nwin;
extern char wm_focus[32];                           // output to spawn on, "" until known
int  wm_connect(void);                              // returns the fd main polls; exits on failure
int  wm_read(void);                                 // fd readable; 1 if wins or focus changed; may reconnect
Win *wm_find(uint64_t id);

enum { IN_MOVE, IN_GRAB, IN_DROP, IN_PET, IN_NAP };
void pet_init(const char *name);                    // NULL: the first in config.h; exits on an unknown name
int  pet_input(int ev, int dx, int dy);             // pointer on the pet; IN_MOVE has a logical px delta; 1 = redraw
void pet_changed(void);                             // windows, outputs or input changed
int  pet_tick(void);                                // steps the pet if its tick is due; ms to the next, -1 = none

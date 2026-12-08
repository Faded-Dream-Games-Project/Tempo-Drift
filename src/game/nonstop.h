// game/nonstop.h — Non-Stop Mode: endless procedural run
#ifndef TD_NONSTOP_H
#define TD_NONSTOP_H

#include "audio/audio.h"
#include "core/td.h"
#include "game/world.h"
#include "levels/level.h"
#include "render/world_render.h"

typedef enum {
    TD_NS_RUN,
    TD_NS_DEAD,
} td_ns_state;

typedef struct td_nonstop {
    td_world world;
    td_level *base;       // tiny synthetic level the world started from
    td_track track;       // optional music (may be .valid == false)
    td_ns_state state;
    float death_timer;
    double score;         // tiles travelled
    double speed_time;    // seconds of ramp time
    float gen_x;          // tiles generated so far
    float next_speed_mult;
    unsigned rng;
    td_render_world rw;
    unsigned step_events;
} td_nonstop;

// Starts a fresh run. `track` ownership moves into the run (may be NULL).
void td_nonstop_start(td_nonstop *ns, td_track *track);
void td_nonstop_free(td_nonstop *ns);

// Per-frame update (input + clock + generation). Returns world events.
unsigned td_nonstop_update(td_nonstop *ns, bool jump_held, double dt);

// Current difficulty multiplier 1.0 -> 2.0 over ~90 seconds.
float td_nonstop_speed_mult(double speed_time);

#endif // TD_NONSTOP_H

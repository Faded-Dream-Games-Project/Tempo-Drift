// game/world.h — runtime level simulation (pure logic, no rendering)
//
// The world owns the player, object copies (sorted + bucket-indexed by tile),
// derived speed/background zones, and the event stream produced by stepping.
// One td_world_step() advances the simulation by exactly one fixed timestep
// (TD_DT = 1/240 s); the caller decides how many steps to run per frame,
// typically driven by the audio playback clock (see game/play.c).
#ifndef TD_WORLD_H
#define TD_WORLD_H

#include "core/td.h"
#include "game/player.h"
#include "levels/level.h"

typedef enum {
    TD_EV_NONE = 0,
    TD_EV_JUMP = 1 << 0,
    TD_EV_PAD = 1 << 1,
    TD_EV_DEATH = 1 << 2,
    TD_EV_CHECKPOINT = 1 << 3,
    TD_EV_FINISH = 1 << 4,
    TD_EV_SPEED = 1 << 5,
    TD_EV_LAND = 1 << 6,
} td_event;

typedef enum {
    TD_DEATH_NONE = 0,
    TD_DEATH_SPIKE,
    TD_DEATH_CRASH, // hit a block wall
    TD_DEATH_FALL,  // fell into a pit
} td_death_kind;

typedef struct {
    td_obj *objs;          // runtime copy, sorted by x (tiles)
    int n_objs, cap_objs;
    int *bucket_start;     // per-tile start index into bucket_items (+ sentinel)
    int *bucket_items;     // object indices, grouped by covered tile
    int n_items;
    int n_buckets;
    uint8_t *pad_used;     // per-object: pad already triggered this run
    int pad_used_valid;    // number of valid entries in pad_used

    // Derived speed zones (from speed portal objects), ascending by x (px).
    float *zone_x;
    float *zone_mult;
    int n_zones;
    // Derived background color zones, ascending by x (px).
    float *bg_x;
    unsigned *bg_color;
    int n_bg;
    unsigned bg_now;

    td_player player;
    float speed_mult;      // current horizontal speed multiplier
    double time;           // simulated seconds since run start
    int active_checkpoint; // index into objs, -1 = level start
    float spawn_x, spawn_y; // respawn position (world units, px)
    double spawn_time;      // world time at the respawn point
    int finish_index;       // index into objs, -1 if none
    float end_x;            // px
    unsigned events;        // events from the last step
    td_death_kind death_kind;
    bool dead, finished;
} td_world;

// Builds a runtime world from a level. Returns false only on out-of-memory.
bool td_world_init(td_world *w, const td_level *lvl);
void td_world_free(td_world *w);

// Advances exactly one fixed step (dt seconds). Call at TD_DT cadence.
// jump_held: current input state. Returns the events raised this step.
unsigned td_world_step(td_world *w, double dt, bool jump_held);

// Input edge (call when the jump button is pressed).
static inline void td_world_press_jump(td_world *w) { td_player_press(&w->player); }

// Resets to the active checkpoint (or the level start), clearing death.
void td_world_respawn(td_world *w);

// Teleports the run to an arbitrary point (tiles) for editor play-testing.
// y_tiles selects the spawn surface (pass 0 for ground level; -1 = auto).
// Simulated time is set to the analytic time needed to travel there.
void td_world_start_at(td_world *w, float x_tiles, float y_tiles);

// Analytic travel time (seconds) from the start to x (tiles), given the
// speed zones; used to seek the music to the right spot.
double td_world_time_at_x(const td_world *w, float x_tiles);

// Inverse of td_world_time_at_x: the position (px) reached at time t.
double td_world_x_at_time(const td_world *w, double t);

// Appends objects beyond the current end (Non-Stop mode generator).
// Objects must start after the last existing object's x. Returns false on OOM.
bool td_world_append(td_world *w, const td_obj *objs, int n);

// Current horizontal speed in world units/s.
static inline float td_world_vx(const td_world *w) {
    return TD_BASE_SPEED * w->speed_mult;
}

// Feet height (px) of the safest standing surface at world x (0 = floor).
float td_world_surface_at(const td_world *w, float x_px);

// Distance to the finish (tiles, for the HUD progress bar).
float td_world_progress(const td_world *w);

#endif // TD_WORLD_H

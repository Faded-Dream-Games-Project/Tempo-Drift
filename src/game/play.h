// game/play.h — Platform Mode run orchestration (input, clock, restarts)
#ifndef TD_PLAY_H
#define TD_PLAY_H

#include "audio/audio.h"
#include "core/td.h"
#include "game/world.h"
#include "levels/level.h"
#include "render/world_render.h"

typedef enum {
    TD_PLAY_RUN,        // normal running
    TD_PLAY_DEAD,       // brief pause, then auto-restart
    TD_PLAY_FINISHED,   // level complete screen
} td_play_state;

typedef struct td_play {
    td_world world;
    td_level *level;      // owned by td_play
    td_track track;       // music (may be .valid == false)
    char level_path[512];
    // clock: music time when a track is playing, wall time otherwise
    double fallback_time;
    double pause_time;   // accumulated paused time (fallback clock)
    // stats
    int attempts;
    int best_run_pct;
    // state
    td_play_state state;
    float death_timer;
    float finish_timer;
    bool from_editor;    // ESC returns to the editor instead of the menu
    // music matching
    bool needs_music;    // level wants a track we could not find
    // rendering
    td_render_world rw;
    // effects of the last step batch
    unsigned step_events;
} td_play;

// Loads a level from a file. Returns false with a message in err.
bool td_play_load(td_play *p, const char *path, char *err, size_t errsz);
// Loads a level by struct (takes ownership of lvl; used for internal runs).
void td_play_load_level(td_play *p, td_level *lvl);
// Finds and loads the level's referenced music: bundled assets/music/<file>,
// then the settings' recent files. Returns:
//  1 loaded, hash matches
//  0 loaded, but the file differs from the level's reference (hash mismatch)
// -1 not found (game asks the player to locate it)
int td_play_find_music(td_play *p, const char *music_dir);
// Loads a specific audio file as the level track.
bool td_play_set_music_file(td_play *p, const char *path, bool *hash_matches);

void td_play_start(td_play *p); // begin / full restart from the start
// Begins the run at an arbitrary x (tiles) for editor play-testing.
void td_play_start_at(td_play *p, float x_tiles);
void td_play_free(td_play *p);

// Per-frame update: steps the world to the current audio clock, handles
// death restarts and completion. Returns the events raised this frame.
unsigned td_play_update(td_play *p, bool jump_held, double dt);

// True while the world sim should hold (pause, death pause, complete).
static inline bool td_play_sim_paused(const td_play *p) {
    return p->state != TD_PLAY_RUN;
}

#endif // TD_PLAY_H

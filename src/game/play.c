// game/play.c — Platform Mode: fixed-timestep sim driven by the audio clock
#include "game/play.h"
#include "core/log.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

// How far the sim may lag behind the music clock before it snaps forward
// (music stalls/buffering); keeps gameplay locked to playback time.
#define CLOCK_CATCHUP_MAX 0.25
#define DEATH_RESTART_DELAY 0.55f

bool td_play_load(td_play *p, const char *path, char *err, size_t errsz) {
    memset(p, 0, sizeof *p);
    td_level *lvl = td_level_load_file(path, err, errsz);
    if (!lvl) return false;
    p->level = lvl;
    snprintf(p->level_path, sizeof p->level_path, "%s", path);
    td_world_init(&p->world, lvl);
    p->state = TD_PLAY_RUN;
    p->attempts = 1;
    p->needs_music = lvl->has_music;
    td_rw_init(&p->rw);
    return true;
}

void td_play_load_level(td_play *p, td_level *lvl) {
    memset(p, 0, sizeof *p);
    p->level = lvl;
    td_world_init(&p->world, lvl);
    p->state = TD_PLAY_RUN;
    p->attempts = 1;
    p->needs_music = lvl->has_music;
    td_rw_init(&p->rw);
}

int td_play_find_music(td_play *p, const char *music_dir) {
    if (!p->level || !p->level->has_music) return -1;
    const char *file = p->level->music_file;

    char path[1024];
    if (file[0] && music_dir[0]) {
        snprintf(path, sizeof path, "%s/%s", music_dir, file);
        bool hash_matches = false;
        if (td_play_set_music_file(p, path, &hash_matches))
            return hash_matches ? 1 : 0;
    }
    return -1;
}

bool td_play_set_music_file(td_play *p, const char *path, bool *hash_matches) {
    char err[256];
    if (!td_track_load(&p->track, path, err, sizeof err)) {
        TD_WARN("music load failed: %s", err);
        return false;
    }
    *hash_matches = strcmp(p->track.sha256, p->level->music_sha256) == 0;
    p->needs_music = false;
    return true;
}

void td_play_start(td_play *p) {
    td_world_respawn(&p->world);
    // force respawn from the very start
    p->world.active_checkpoint = -1;
    p->world.spawn_x = 0;
    p->world.spawn_y = 0;
    p->world.spawn_time = 0;
    td_world_respawn(&p->world);
    p->state = TD_PLAY_RUN;
    p->fallback_time = 0;
    p->rw.cam_y = 0;
    td_rw_reset(&p->rw);
    if (p->track.valid && p->track.playable)
        td_track_play(&p->track, 0.0);
}

void td_play_start_at(td_play *p, float x_tiles) {
    td_world_start_at(&p->world, x_tiles, 0);
    p->state = TD_PLAY_RUN;
    p->fallback_time = p->world.time;
    td_rw_reset(&p->rw);
    p->rw.cam_y = 0;
    if (p->track.valid && p->track.playable)
        td_track_play(&p->track, p->world.time);
}

void td_play_free(td_play *p) {
    if (!p) return;
    if (p->track.valid) td_track_stop(&p->track);
    td_track_unload(&p->track);
    td_world_free(&p->world);
    td_level_free(p->level);
    p->level = NULL;
}

// Restarts from the last checkpoint: seeks the music back with the sim.
static void restart_run(td_play *p) {
    td_world_respawn(&p->world);
    p->state = TD_PLAY_RUN;
    p->fallback_time = p->world.time;
    td_rw_reset(&p->rw);
    p->rw.cam_y = 0;
    p->attempts++;
    if (p->track.valid && p->track.playable)
        td_track_play(&p->track, p->world.time);
}

unsigned td_play_update(td_play *p, bool jump_held, double dt) {
    unsigned events = 0;
    if (p->track.valid) td_track_update(&p->track);

    switch (p->state) {
    case TD_PLAY_DEAD:
        p->death_timer += (float)dt;
        if (p->death_timer > DEATH_RESTART_DELAY) restart_run(p);
        td_rw_update(&p->rw, &p->world, dt, 0, p->track.analysis);
        return 0;
    case TD_PLAY_FINISHED:
        p->finish_timer += (float)dt;
        td_rw_update(&p->rw, &p->world, dt, 0, p->track.analysis);
        return 0;
    default:
        break;
    }

    // --- clock target: derived from audio playback time, not frame counting
    double target;
    if (p->track.valid && p->track.playable) {
        target = td_track_time(&p->track);
    } else {
        target = p->fallback_time += dt;
    }

    // --- fixed-timestep catch-up (music may have seeked; handle both ways)
    if (target + 0.001 < p->world.time) {
        // music jumped backwards (a seek we did not cause): treat as respawn
        TD_DEBUG("music clock jumped back: %.3f < %.3f", target, p->world.time);
        p->world.time = target;
    }
    double deadline = target - CLOCK_CATCHUP_MAX;
    if (p->world.time < deadline) {
        // music jumped forward beyond the catch-up budget: snap and continue
        TD_DEBUG("music clock jumped forward; snapping from %.3f to %.3f",
                 p->world.time, deadline);
        p->world.time = deadline;
    }

    int guard = 0;
    while (p->world.time + TD_DT <= target && guard++ < 120) {
        unsigned ev = td_world_step(&p->world, TD_DT, jump_held);
        events |= ev;
        p->step_events = ev;
        if (ev & (TD_EV_DEATH | TD_EV_FINISH)) break;
    }

    td_rw_update(&p->rw, &p->world, dt, p->step_events, p->track.analysis);
    p->step_events = 0;

    if (events & TD_EV_DEATH) {
        p->state = TD_PLAY_DEAD;
        p->death_timer = 0;
        if (p->track.valid && p->track.playable) td_track_pause(&p->track, true);
    } else if (events & TD_EV_FINISH) {
        p->state = TD_PLAY_FINISHED;
        p->finish_timer = 0;
        if (p->track.valid && p->track.playable) td_track_pause(&p->track, true);
    }

    float prog = td_world_progress(&p->world);
    if (prog > p->best_run_pct) p->best_run_pct = prog;
    return events;
}

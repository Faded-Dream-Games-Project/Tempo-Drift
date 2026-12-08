// game/nonstop.c — endless procedural generation + run loop
//
// Generation rules (documented so contributors can extend safely):
//   - The player runs at TD_BASE_SPEED * mult; mult ramps 1.0 -> 2.0 over
//     90 s using speed portal objects, so physics stays deterministic.
//   - Patterns are chosen from a library; every hazard is followed by a
//     safety gap of at least 2.2 * mult tiles (enough time to land and jump
//     again), pits are at most 3.0 * mult wide (a jump covers 4.19 * mult).
//   - With a track loaded, gaps between patterns breathe with the music:
//     the next pattern starts on the next detected beat when that beat is
//     within the comfortable window, otherwise a fixed gap is used, scaled
//     by the local energy (louder = denser).
#include "game/nonstop.h"
#include "audio/analysis.h"
#include "core/log.h"

#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define AHEAD_TILES 140.0f
#define START_RUNWAY 30.0f

static unsigned ns_rand(td_nonstop *ns) {
    ns->rng = ns->rng * 1664525u + 1013904223u;
    return ns->rng >> 8;
}

float td_nonstop_speed_mult(double speed_time) {
    if (speed_time < 0) speed_time = 0;
    if (speed_time > 90.0) speed_time = 90.0;
    return 1.0f + (float)(speed_time / 90.0); // 1.0 -> 2.0
}

static td_obj obj(td_obj_type t, float x, float y) {
    td_obj o = {0};
    o.type = t;
    o.x = x;
    o.y = y;
    return o;
}

// Appends a batch of objects (x-ascending, beyond everything placed so far).
static bool append(td_nonstop *ns, const td_obj *objs, int n) {
    return td_world_append(&ns->world, objs, n);
}

static float clampf(float v, float lo, float hi) {
    return v < lo ? lo : (v > hi ? hi : v);
}

// Generates one pattern starting at tile x; returns its width in tiles.
// `d` is difficulty 0..1 (time ramp), `m` the current speed multiplier.
static float gen_pattern(td_nonstop *ns, float x, float d, float m) {
    int pick = (int)(ns_rand(ns) % 100);
    // difficulty gating: early runs only see the easy pool
    int pool = d < 0.25f ? 1 : (d < 0.6f ? 2 : 3);
    if (pool == 1) pick %= 40;
    else if (pool == 2) pick %= 75;

    td_obj batch[10];
    int n = 0;

    // --- easy pool (0..39) ---
    if (pick < 14) {
        batch[n++] = obj(TD_OBJ_SPIKE, x, 0);
        append(ns, batch, n);
        return 1;
    }
    if (pick < 24) {
        td_obj o = obj(TD_OBJ_PIT, x, 0);
        o.w = (int)clampf(2.0f * m + (float)(ns_rand(ns) % 2), 1, 8);
        batch[n++] = o;
        append(ns, batch, n);
        return (float)o.w;
    }
    if (pick < 40) {
        batch[n++] = obj(TD_OBJ_SPIKE, x, 0);
        batch[n++] = obj(TD_OBJ_SPIKE, x + 1.0f, 0);
        append(ns, batch, n);
        return 2;
    }

    // --- medium/hard pool (40..74) ---
    if (pick < 50) {
        // triple staggered spikes: each one jumpable, rapid fire
        batch[n++] = obj(TD_OBJ_SPIKE, x, 0);
        batch[n++] = obj(TD_OBJ_SPIKE, x + 3.0f, 0);
        batch[n++] = obj(TD_OBJ_SPIKE, x + 6.0f, 0);
        append(ns, batch, n);
        return 7;
    }
    if (pick < 58) {
        // spike on a low step: jump the whole thing
        td_obj b = obj(TD_OBJ_BLOCK, x, 0);
        b.w = 2;
        b.h = 1;
        batch[n++] = b;
        batch[n++] = obj(TD_OBJ_SPIKE, x + 1.0f, 1.0f);
        append(ns, batch, n);
        return 2;
    }
    if (pick < 66) {
        // pad launch onto an elevated platform
        td_obj pad = obj(TD_OBJ_PAD, x, 0);
        pad.power = 1.35f;
        batch[n++] = pad;
        td_obj b = obj(TD_OBJ_BLOCK, x + 2.0f, 0);
        b.w = 5;
        b.h = 3;
        batch[n++] = b;
        append(ns, batch, n);
        return 7;
    }
    // hop chain: pit with a raised landing platform inside it
    {
        td_obj o = obj(TD_OBJ_PIT, x, 0);
        o.w = (int)clampf(3.0f * m, 1, 8);
        batch[n++] = o;
        td_obj b1 = obj(TD_OBJ_BLOCK, x + 1.0f, 0);
        b1.w = 2;
        b1.h = 1;
        batch[n++] = b1;
        append(ns, batch, n);
        return (float)o.w > 3 ? (float)o.w : 3;
    }
}

// Keeps the world generated AHEAD_TILES in front of the player.
static void generate_ahead(td_nonstop *ns) {
    float player_x = ns->world.player.x / TD_TILE;
    while (ns->gen_x < player_x + AHEAD_TILES) {
        // speed ramp 1.0 -> 2.0 placed as portals at the generation frontier
        double ramp_time =
            (double)(ns->gen_x - START_RUNWAY) * TD_TILE / TD_BASE_SPEED;
        float want = td_nonstop_speed_mult(ramp_time);
        want = floorf(want * 4.0f + 0.5f) / 4.0f; // quarter steps
        if (want > ns->next_speed_mult + 0.001f) {
            td_obj p = obj(TD_OBJ_PORTAL_SPEED, ns->gen_x, 0);
            p.speed = ns->next_speed_mult = want;
            append(ns, &p, 1);
        }

        float d = clampf((float)(ramp_time / 150.0), 0, 1);
        float m = ns->next_speed_mult;

        // gap to the previous pattern; with a track, patterns land on beats
        float gap = 2.2f * m + 4.0f;
        if (ns->track.analysis) {
            double t_here = td_world_time_at_x(&ns->world, ns->gen_x);
            double beat_t = 0;
            if (td_analysis_beat_after(ns->track.analysis, t_here + 0.05, &beat_t) >= 0) {
                double bx = td_world_x_at_time(&ns->world, beat_t);
                float candidate = (float)(bx / TD_TILE) - ns->gen_x;
                float max_gap = (2.2f + 10.0f) * m;
                if (candidate > 0 && candidate < max_gap) {
                    ns->gen_x += candidate; // wait for the beat
                    gap = 0;
                }
            }
            float energy = td_analysis_energy_at(
                ns->track.analysis,
                td_world_time_at_x(&ns->world, ns->gen_x));
            gap *= 1.35f - 0.6f * energy; // louder music = tighter
        }

        ns->gen_x += gap;
        float width = gen_pattern(ns, ns->gen_x, d, m);
        ns->gen_x += width + 2.2f * m; // safety gap after the hazard
    }
}

void td_nonstop_start(td_nonstop *ns, td_track *track) {
    memset(ns, 0, sizeof *ns);
    td_level *lvl = calloc(1, sizeof *lvl);
    if (lvl) {
        snprintf(lvl->name, sizeof lvl->name, "Non-Stop");
        snprintf(lvl->author, sizeof lvl->author, "Endless");
        lvl->difficulty = 3;
    }
    ns->base = lvl;
    td_world_init(&ns->world, lvl);
    if (track) {
        ns->track = *track; // move
        memset(track, 0, sizeof *track);
    }
    ns->rng = 0x5eed1234u;
    ns->gen_x = START_RUNWAY;
    ns->next_speed_mult = 1.0f;
    ns->state = TD_NS_RUN;
    td_rw_init(&ns->rw);
    generate_ahead(ns);
    if (ns->track.valid && ns->track.playable)
        td_track_play(&ns->track, 0.0);
}

void td_nonstop_free(td_nonstop *ns) {
    if (!ns) return;
    if (ns->track.valid) td_track_stop(&ns->track);
    td_track_unload(&ns->track);
    td_world_free(&ns->world);
    td_level_free(ns->base);
    ns->base = NULL;
}

unsigned td_nonstop_update(td_nonstop *ns, bool jump_held, double dt) {
    if (ns->track.valid) td_track_update(&ns->track);

    if (ns->state == TD_NS_DEAD) {
        ns->death_timer += (float)dt;
        td_rw_update(&ns->rw, &ns->world, dt, 0, ns->track.analysis);
        return 0;
    }

    double target;
    if (ns->track.valid && ns->track.playable)
        target = td_track_time(&ns->track);
    else
        target = ns->world.time + dt;

    unsigned events = 0;
    int guard = 0;
    while (ns->world.time + TD_DT <= target && guard++ < 120) {
        unsigned ev = td_world_step(&ns->world, TD_DT, jump_held);
        ns->step_events = ev;
        events |= ev;
        if (ev & TD_EV_DEATH) break;
    }
    ns->speed_time = ns->world.time;
    ns->score = ns->world.player.x / TD_TILE - START_RUNWAY;
    if (ns->score < 0) ns->score = 0;

    generate_ahead(ns);
    td_rw_update(&ns->rw, &ns->world, dt, ns->step_events, ns->track.analysis);
    ns->step_events = 0;

    if (events & TD_EV_DEATH) {
        ns->state = TD_NS_DEAD;
        ns->death_timer = 0;
        if (ns->track.valid && ns->track.playable) td_track_pause(&ns->track, true);
    }
    return events;
}

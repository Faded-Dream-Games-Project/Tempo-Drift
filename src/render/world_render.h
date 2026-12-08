// render/world_render.h — procedural rendering of the game world
#ifndef TD_WORLD_RENDER_H
#define TD_WORLD_RENDER_H

#include "audio/analysis.h"
#include "game/world.h"
#include "raylib.h"

typedef struct {
    float x, y, vx, vy, life, max_life, size;
    Color color;
    bool gravity;
} td_particle;

typedef struct {
    // camera (world units; center of the view)
    float cam_x, cam_y;
    float zoom;
    // player trail history (positions only)
    Vector2 trail[40];
    int trail_len;
    // particles
    td_particle parts[220];
    int n_parts;
    float shake;
    float flash; // speed portal flash
    float squash; // landing squash animation 0..1
} td_render_world;

void td_rw_init(td_render_world *rw);
void td_rw_reset(td_render_world *rw); // start of a run / respawn

// Steps visual-only state; events spawn effects.
void td_rw_update(td_render_world *rw, const td_world *w, double dt,
                 unsigned events, const td_analysis *analysis);

// Draws background + objects + player into the current render target.
void td_rw_draw(const td_render_world *rw, const td_world *w, int screen_w,
                int screen_h, double wall_time);

// Individual object drawers (also used by the editor canvas).
void td_draw_obj(const td_obj *o, float cam_left, float cam_top, float zoom,
                 double wall_time, const td_world *w);
void td_draw_ground(const td_world *w, float cam_left, float cam_right,
                    float cam_top, float cam_bot, float zoom);
void td_draw_player(const td_player *p, float cam_left, float cam_top, float zoom,
                    float squash);

// World<->screen helpers used by both renderer and editor.
static inline float td_world_to_screen_x(float wx, float cam_left, float zoom) {
    return (wx - cam_left) * zoom;
}
static inline float td_world_to_screen_y(float wy, float cam_top, float zoom) {
    return (wy - cam_top) * zoom;
}

#endif // TD_WORLD_RENDER_H

// render/world_render.c — all world drawing, procedural, no image assets
#include "render/world_render.h"
#include "render/theme.h"

#include <math.h>
#include <stdio.h>
#include <string.h>

#define PART_CAP 220

static unsigned rng_state = 0x13579bdfu;

static float rnd_range(float lo, float hi) {
    rng_state = rng_state * 1664525u + 1013904223u;
    return lo + (hi - lo) * ((rng_state >> 8) / 16777216.0f);
}

void td_rw_init(td_render_world *rw) { memset(rw, 0, sizeof *rw); }

void td_rw_reset(td_render_world *rw) {
    rw->trail_len = 0;
    rw->n_parts = 0;
    rw->shake = 0;
    rw->flash = 0;
    rw->squash = 0;
}

static void spawn(td_render_world *rw, float x, float y, int count, Color c,
                  float speed, float life, bool gravity) {
    for (int i = 0; i < count; i++) {
        if (rw->n_parts >= PART_CAP) return;
        td_particle *p = &rw->parts[rw->n_parts++];
        float a = rnd_range(0, (float)(2 * 3.14159265));
        float sp = rnd_range(speed * 0.4f, speed);
        p->x = x;
        p->y = y;
        p->vx = cosf(a) * sp;
        p->vy = sinf(a) * sp;
        p->life = p->max_life = rnd_range(life * 0.6f, life);
        p->size = rnd_range(3, 8);
        p->color = c;
        p->gravity = gravity;
    }
}

void td_rw_update(td_render_world *rw, const td_world *w, double dt,
                  unsigned events, const td_analysis *analysis) {
    (void)analysis;
    // trail history (world coordinates)
    if (rw->trail_len == 0 ||
        fabsf(w->player.x - rw->trail[rw->trail_len - 1].x) > 4.0f) {
        if (rw->trail_len < 40) {
            rw->trail[rw->trail_len++] = (Vector2){w->player.x, w->player.y};
        } else {
            memmove(rw->trail, rw->trail + 1, sizeof(Vector2) * 39);
            rw->trail[39] = (Vector2){w->player.x, w->player.y};
        }
    }

    if (events & TD_EV_JUMP) spawn(rw, w->player.x, w->player.y, 4, td_fade(TD_PLAYER, 1), 90, 0.3f, true);
    if (events & TD_EV_LAND) {
        spawn(rw, w->player.x, w->player.y, 6, TD_GROUND_HI, 70, 0.25f, true);
        rw->squash = 1;
    }
    if (events & TD_EV_PAD) spawn(rw, w->player.x, w->player.y, 10, TD_PAD, 160, 0.45f, false);
    if (events & TD_EV_CHECKPOINT)
        spawn(rw, w->player.x, w->player.y - 30, 12, TD_CHECK, 120, 0.6f, false);
    if (events & TD_EV_SPEED) rw->flash = 1;
    if (events & TD_EV_FINISH)
        spawn(rw, w->player.x, w->player.y - 20, 26, TD_FINISH, 220, 0.9f, true);
    if (events & TD_EV_DEATH) {
        spawn(rw, w->player.x, w->player.y - 17, 26, TD_SPIKE, 300, 0.8f, true);
        spawn(rw, w->player.x, w->player.y - 17, 10, TD_PLAYER, 200, 0.6f, true);
        rw->shake = 1;
    }

    // particles
    for (int i = 0; i < rw->n_parts; i++) {
        td_particle *p = &rw->parts[i];
        p->life -= (float)dt;
        if (p->gravity) p->vy += 900.0f * (float)dt;
        p->x += p->vx * (float)dt;
        p->y += p->vy * (float)dt;
        if (p->life <= 0) {
            memmove(rw->parts + i, rw->parts + i + 1,
                    (size_t)(rw->n_parts - i - 1) * sizeof(td_particle));
            rw->n_parts--;
            i--;
        }
    }
    if (rw->shake > 0) rw->shake -= (float)dt * 2.2f;
    if (rw->flash > 0) rw->flash -= (float)dt * 3.0f;
    if (rw->squash > 0) rw->squash -= (float)dt * 5.0f;

    // camera follows the player with look-ahead; rises on big launches
    float view_h = 720.0f;
    float target_y = -130.0f;
    if (w->player.y + 250.0f < target_y) target_y = w->player.y + 250.0f;
    (void)view_h;
    rw->cam_x = w->player.x + 240.0f; // focus point (center of view)
    float k = rw->cam_y == 0 ? 1.0f : (float)(1 - exp(-8 * dt));
    rw->cam_y += (target_y - rw->cam_y) * k;
}

// --- object drawers -----------------------------------------------------------

void td_draw_ground(const td_world *w, float cam_left, float cam_right,
                    float cam_top, float cam_bot, float zoom) {
    // ground fill below y = 0 with gaps at pits
    struct seg { float x0, x1; } segs[64];
    int n = 0;
    float x0 = cam_left;
    for (int i = 0; i < w->n_objs; i++) {
        if (w->objs[i].type != TD_OBJ_PIT) continue;
        float p0 = w->objs[i].x * TD_TILE;
        float p1 = p0 + w->objs[i].w * TD_TILE;
        if (p1 < cam_left || p0 > cam_right) continue;
        if (p0 > x0 && n < 64) {
            segs[n].x0 = x0;
            segs[n].x1 = p0;
            n++;
        }
        x0 = p1 > x0 ? p1 : x0;
    }
    if (x0 < cam_right && n < 64) {
        segs[n].x0 = x0;
        segs[n].x1 = cam_right;
        n++;
    }
    for (int i = 0; i < n; i++) {
        float sx = td_world_to_screen_x(segs[i].x0, cam_left, zoom);
        float sw = (segs[i].x1 - segs[i].x0) * zoom;
        float sy = td_world_to_screen_y(0, cam_top, zoom);
        float sh = (cam_bot - 0) * zoom;
        DrawRectangle((int)sx, (int)sy, (int)sw + 1, (int)sh, TD_GROUND);
        DrawRectangle((int)sx, (int)sy, (int)sw + 1, (int)(4 * zoom), TD_GROUND_HI);
        DrawRectangle((int)sx, (int)sy + (int)(4 * zoom), (int)sw + 1,
                      (int)(2 * zoom), td_fade(TD_GROUND_HI, 0.25f));
    }
}

void td_draw_obj(const td_obj *o, float cam_left, float cam_top, float zoom,
                 double wall_time, const td_world *w) {
    float x = o->x * TD_TILE;
    float y = -o->y * TD_TILE;
    float px = td_world_to_screen_x(x, cam_left, zoom);
    float py = td_world_to_screen_y(y, cam_top, zoom);
    float t = TD_TILE * zoom;

    switch (o->type) {
    case TD_OBJ_BLOCK: {
        float bw = o->w * t;
        float bh = o->h * t;
        Rectangle r = {px, py - bh, bw, bh};
        DrawRectangleRounded(r, 0.08f, 2, TD_BLOCK);
        DrawRectangleRec((Rectangle){r.x + 2 * zoom, r.y + 2 * zoom, r.width - 4 * zoom,
                                     3 * zoom},
                         TD_BLOCK_HI);
        DrawRectangleRoundedLines(r, 0.08f, 2.0f, TD_BLOCK_LO);
        break;
    }
    case TD_OBJ_SPIKE: {
        // triangle pointing 'rot' direction; rot 0 = up
        float h = o->small ? t * 0.45f : t * 0.92f;
        DrawRectangleRounded((Rectangle){px, py - 3 * zoom, t, 4 * zoom}, 0.5f, 2,
                             TD_SPIKE_D);
        Vector2 a, b, c;
        switch (o->rot) {
        case 90:  // pointing right
            a = (Vector2){px, py};
            b = (Vector2){px, py - t};
            c = (Vector2){px + h, py - t / 2};
            break;
        case 180: // pointing down
            a = (Vector2){px, py - t};
            b = (Vector2){px + t, py - t};
            c = (Vector2){px + t / 2, py - t + h};
            break;
        case 270: // pointing left
            a = (Vector2){px + t, py};
            b = (Vector2){px + t, py - t};
            c = (Vector2){px + t - h, py - t / 2};
            break;
        default:  // up
            a = (Vector2){px + 2 * zoom, py};
            b = (Vector2){px + t - 2 * zoom, py};
            c = (Vector2){px + t / 2, py - h};
            break;
        }
        // soft glow behind
        DrawTriangle(b, a, c, td_fade(TD_SPIKE, 0.22f));
        DrawTriangle(a, b, c, TD_SPIKE);
        DrawTriangle((Vector2){a.x + 2 * zoom, a.y + (o->rot == 180 ? -2 : 2) * zoom},
                     (Vector2){b.x + 2 * zoom, b.y + (o->rot == 180 ? -2 : 2) * zoom},
                     c, TD_SPIKE_D);
        break;
    }
    case TD_OBJ_PAD: {
        float bob = sinf((float)wall_time * 6.0f) * 2 * zoom;
        // rot 0: sits on the surface at y, chevrons point up
        // rot 180: hangs below the surface at y+1, chevrons point down
        float dir = (o->rot == 0) ? -1.0f : 1.0f;
        float base_y = (o->rot == 0) ? py : py - TD_TILE * zoom;
        for (int i = 0; i < 3; i++) {
            float yy = base_y + dir * (4 * zoom + i * 6 * zoom + (i == 0 ? bob : 0));
            Vector2 l = {px + 6 * zoom, yy};
            Vector2 m = {px + t / 2, yy + dir * -9 * zoom};
            Vector2 r = {px + t - 6 * zoom, yy};
            float a = (float)(i + 1) / 4.0f;
            DrawLineEx(l, m, 3 * zoom, td_fade(TD_PAD, a));
            DrawLineEx(m, r, 3 * zoom, td_fade(TD_PAD, a));
        }
        DrawRectangleRounded((Rectangle){px + 8 * zoom,
                                         base_y + dir * 4 * zoom, t - 16 * zoom, 3 * zoom},
                             0.5f, 2, TD_PAD);
        break;
    }
    case TD_OBJ_PORTAL_SPEED: {
        float pulse = 0.5f + 0.5f * sinf((float)wall_time * 4.0f);
        Color c = td_fade(TD_PORTAL, 0.6f + 0.4f * pulse);
        Rectangle r = {px + t * 0.2f, py - 2.4f * t, t * 0.6f, 2.4f * t};
        DrawRectangleRounded(r, 0.35f, 4, td_fade(c, 0.25f));
        DrawRectangleRoundedLines(r, 0.35f, 3.0f, c);
        char label[16];
        snprintf(label, sizeof label, "%.2gx", o->speed);
        int fs = (int)(14 * zoom);
        DrawText(label, (int)(px - MeasureText(label, fs) / 2 + t / 2),
                 (int)(py - 2.7f * t), fs, c);
        break;
    }
    case TD_OBJ_CHECKPOINT: {
        bool active = false;
        if (w) {
            for (int i = 0; i < w->n_objs; i++)
                if (&w->objs[i] == o) { active = (i <= w->active_checkpoint && w->active_checkpoint >= 0); break; }
        }
        float pole_h = 1.5f * t;
        Color c = active ? TD_CHECK : td_fade(TD_CHECK, 0.35f);
        DrawRectangleRounded((Rectangle){px + t * 0.45f, py - pole_h, 4 * zoom, pole_h},
                              0.5f, 2, c);
        Vector2 d0 = {px + t * 0.45f + 4 * zoom, py - pole_h};
        Vector2 d1 = {d0.x + t * 0.45f, d0.y + t * 0.2f};
        Vector2 d2 = {d0.x, d0.y + t * 0.4f};
        DrawTriangle(d0, d1, d2, c);
        if (active) {
            float pu = 0.5f + 0.5f * sinf((float)wall_time * 5.0f);
            DrawCircle((int)(d0.x), (int)(py - pole_h - 4 * zoom), (6 + pu * 4) * zoom,
                      td_fade(TD_CHECK, 0.4f + 0.3f * pu));
        }
        break;
    }
    case TD_OBJ_FINISH: {
        float fh = 2.6f * t;
        // pillars
        DrawRectangleRounded((Rectangle){px, py - fh, t * 0.18f, fh}, 0.3f, 2, TD_FINISH);
        DrawRectangleRounded((Rectangle){px + t * 0.82f, py - fh, t * 0.18f, fh},
                              0.3f, 2, TD_FINISH);
        // checkered banner scrolling
        for (int i = 0; i < 12; i++) {
            float bx = px + t * 0.18f + i * (t * 0.64f / 12);
            float off = fmodf((float)wall_time * 40 * zoom + i * 10 * zoom, t * 0.64f);
            Color c = ((i / 3) % 2) ? TD_FINISH : td_fade(TD_TEXT, 0.85f);
            DrawRectangle((int)bx, (int)(py - fh), (int)(t * 0.64f / 12),
                          (int)(t * 0.16f), td_fade(c, 0.9f));
            (void)off;
        }
        DrawRectangle((int)px, (int)(py - fh - 3 * zoom), (int)t, (int)(3 * zoom),
                      td_fade(TD_FINISH, 0.8f));
        break;
    }
    case TD_OBJ_BG_COLOR:
        break; // invisible outside the editor
    default:
        break;
    }
}

void td_draw_player(const td_player *p, float cam_left, float cam_top, float zoom,
                    float squash) {
    float px = td_world_to_screen_x(p->x, cam_left, zoom);
    float py = td_world_to_screen_y(p->y, cam_top, zoom);
    float w = TD_PLAYER_W * zoom;
    float h = TD_PLAYER_H * zoom;
    // squash & stretch
    float sy = 1 + squash * 0.28f - (p->grounded ? 0 : fabsf(p->vy) / 4200.0f);
    float sx = 1 - squash * 0.22f + (p->grounded ? 0 : fabsf(p->vy) / 4600.0f);
    Rectangle r = {px - w / 2 * sx, py - h * sy, w * sx, h * sy};
    // glow
    DrawRectangleRounded((Rectangle){r.x - 5 * zoom, r.y - 5 * zoom,
                                     r.width + 10 * zoom, r.height + 10 * zoom},
                         0.28f, 4, td_fade(TD_PLAYER, 0.16f));
    DrawRectangleRounded(r, 0.24f, 4, TD_PLAYER);
    DrawRectangleRounded((Rectangle){r.x + w * 0.16f, r.y + h * 0.16f,
                                      w * 0.28f, h * 0.3f},
                         0.5f, 2, Fade(WHITE, 0.85f));
    // eye dot looks forward
    DrawCircle((int)(px + w * 0.16f), (int)(py - h * 0.62f), 3.4f * zoom, TD_PLAYER_D);
}

// --- main world draw -----------------------------------------------------------

void td_rw_draw(const td_render_world *rw, const td_world *w, int screen_w,
                int screen_h, double wall_time) {
    float zoom = (float)screen_h / 720.0f;
    if (zoom < 0.1f) zoom = 0.1f;
    float shake_x = 0, shake_y = 0;
    if (rw->shake > 0) {
        shake_x = rnd_range(-8, 8) * rw->shake;
        shake_y = rnd_range(-8, 8) * rw->shake;
    }
    float view_w = screen_w / zoom;
    float view_h = screen_h / zoom;
    float cam_left = rw->cam_x - view_w / 2 + shake_x;
    float cam_top = rw->cam_y - view_h / 2 + shake_y;
    float cam_right = cam_left + view_w;
    float cam_bot = cam_top + view_h;

    // background
    Color bg = w->bg_now ? GetColor((w->bg_now << 8) | 0xff) : TD_BG;
    if (w->bg_now == 0) bg = TD_BG;
    DrawRectangle(0, 0, screen_w, screen_h, bg);

    // drifting beat bars (parallax 0.25), pulsing with wall time
    float energy = 0.5f + 0.5f * sinf((float)wall_time * 1.7f);
    for (int i = 0; i < 16; i++) {
        float wx = i * 520.0f + 130.0f;
        float sx = (wx - cam_left * 0.25f);
        sx = fmodf(sx, view_w * 1.5f);
        if (sx < -260) sx += view_w * 1.5f;
        float base_h = 140 + 130 * ((i * 37) % 100) / 100.0f;
        float bh = base_h * (0.75f + 0.45f * energy);
        float sy0 = td_world_to_screen_y(-bh, cam_top, zoom);
        Rectangle r = {sx, sy0, 46 * zoom, bh * zoom};
        DrawRectangleRounded(r, 0.3f, 4, td_fade(TD_GRID, 0.9f));
    }
    // sparse floating dots (parallax 0.55)
    for (int i = 0; i < 24; i++) {
        float wx = i * 340.0f + 90.0f;
        float sx = fmodf(wx - cam_left * 0.55f, view_w + 200) - 100;
        float wy = -140 - ((i * 173) % 420);
        float sy = td_world_to_screen_y(wy, cam_top, zoom);
        DrawCircle((int)sx, (int)sy, 2.5f * zoom, td_fade(TD_GRID_HI, 0.8f));
    }

    // world grid (world-locked)
    int tx0 = (int)floorf(cam_left / TD_TILE);
    int tx1 = (int)ceilf(cam_right / TD_TILE);
    for (int tx = tx0; tx <= tx1; tx++) {
        float sx = td_world_to_screen_x(tx * TD_TILE, cam_left, zoom);
        Color gc = (tx % 8 == 0) ? TD_GRID : TD_GRID_DIM;
        DrawLine((int)sx, 0, (int)sx, screen_h, td_fade(gc, 0.8f));
    }
    for (int ty = 0; ty >= -12; ty--) {
        float sy = td_world_to_screen_y(ty * TD_TILE, cam_top, zoom);
        if (sy < -TD_TILE || sy > screen_h + TD_TILE) continue;
        DrawLine(0, (int)sy, screen_w, (int)sy, td_fade(TD_GRID_DIM, 0.6f));
    }

    // ground
    td_draw_ground(w, cam_left, cam_right, cam_top, cam_bot, zoom);

    // objects
    for (int i = 0; i < w->n_objs; i++) {
        const td_obj *o = &w->objs[i];
        float ox = o->x * TD_TILE;
        if (ox > cam_right + 2 * TD_TILE) break; // sorted by x
        if (ox + (o->type == TD_OBJ_BLOCK ? o->w : (o->type == TD_OBJ_PIT ? o->w : 1)) *
                    TD_TILE < cam_left - 2 * TD_TILE)
            continue;
        td_draw_obj(o, cam_left, cam_top, zoom, wall_time, w);
    }

    // trail behind the player
    const td_render_world *rr = rw;
    for (int i = 0; i < rr->trail_len; i++) {
        float a = (float)(i + 1) / (rr->trail_len + 1);
        float sx = td_world_to_screen_x(rr->trail[i].x, cam_left, zoom);
        float sy = td_world_to_screen_y(rr->trail[i].y - 17, cam_top, zoom);
        DrawRectangleRounded((Rectangle){sx - 14 * zoom * a, sy - 14 * zoom * a,
                                         28 * zoom * a, 28 * zoom * a},
                             0.3f, 3, td_fade(TD_PLAYER, 0.25f * a));
    }

    td_draw_player(&w->player, cam_left, cam_top, zoom, rr->squash);

    // particles
    for (int i = 0; i < rw->n_parts; i++) {
        const td_particle *p = &rw->parts[i];
        float a = p->life / p->max_life;
        float sx = td_world_to_screen_x(p->x, cam_left, zoom);
        float sy = td_world_to_screen_y(p->y, cam_top, zoom);
        DrawRectangle((int)sx, (int)sy, (int)(p->size * zoom * a),
                      (int)(p->size * zoom * a), td_fade(p->color, a));
    }

    // speed flash
    if (rw->flash > 0)
        DrawRectangle(0, 0, screen_w, screen_h, td_fade(TD_PORTAL, 0.18f * rw->flash));
}

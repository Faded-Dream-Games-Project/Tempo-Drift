// game/world.c — runtime level simulation
#include "game/world.h"

#include "core/log.h"

#include <math.h>
#include <stdlib.h>
#include <string.h>

// --- geometry helpers -------------------------------------------------
// +y is DOWN; the floor surface is y = 0; heights above the floor are negative.

typedef struct {
    float x0, y0, x1, y1; // y0 = top (more negative = higher), y1 = bottom
} td_rect;

static td_rect block_rect(const td_obj *o) {
    td_rect r;
    r.x0 = o->x * TD_TILE;
    r.x1 = (o->x + (float)o->w) * TD_TILE;
    r.y0 = -(o->y + (float)o->h) * TD_TILE; // top
    r.y1 = -o->y * TD_TILE;                 // bottom
    return r;
}

// Player hitbox: center-x p->x, feet p->y.
static td_rect player_rect(const td_player *p) {
    td_rect r;
    r.x0 = p->x - TD_PLAYER_W * 0.5f;
    r.x1 = p->x + TD_PLAYER_W * 0.5f;
    r.y0 = p->y - TD_PLAYER_H;
    r.y1 = p->y;
    return r;
}

static td_rect spike_hitbox(const td_obj *o) {
    td_rect r;
    float top = -(o->y + 1.0f) * TD_TILE;
    float bottom = -o->y * TD_TILE;
    if (o->small) top = bottom - 0.45f * TD_TILE;
    // forgiving box around the triangle's core
    r.x0 = o->x * TD_TILE + 0.32f * TD_TILE;
    r.x1 = (o->x + 1.0f) * TD_TILE - 0.32f * TD_TILE;
    r.y0 = top + 0.12f * TD_TILE;
    r.y1 = bottom - 0.08f * TD_TILE;
    return r;
}

static td_rect pad_hitbox(const td_obj *o) {
    td_rect r;
    r.x0 = o->x * TD_TILE + 0.10f * TD_TILE;
    r.x1 = (o->x + 1.0f) * TD_TILE - 0.10f * TD_TILE;
    r.y0 = -o->y * TD_TILE - 0.38f * TD_TILE; // thin layer above the surface
    r.y1 = -o->y * TD_TILE + 0.04f * TD_TILE;
    return r;
}

static td_rect checkpoint_box(const td_obj *o) {
    td_rect r;
    r.x0 = o->x * TD_TILE;
    r.x1 = (o->x + 1.0f) * TD_TILE;
    r.y0 = -(o->y + 1.6f) * TD_TILE;
    r.y1 = -o->y * TD_TILE + 0.05f * TD_TILE;
    return r;
}

static bool overlap(const td_rect *a, const td_rect *b) {
    return a->x0 < b->x1 && a->x1 > b->x0 && a->y0 < b->y1 && a->y1 > b->y0;
}

static int obj_span_tiles(const td_obj *o) {
    switch (o->type) {
    case TD_OBJ_BLOCK: return o->w;
    case TD_OBJ_PIT: return o->w;
    default: return 1;
    }
}

// --- internal indexes ----------------------------------------------------

static int obj_cmp(const void *a, const void *b) {
    const td_obj *oa = a, *ob = b;
    if (oa->x < ob->x) return -1;
    if (oa->x > ob->x) return 1;
    if (oa->type != ob->type) return (int)oa->type - (int)ob->type;
    if (oa->y < ob->y) return -1;
    if (oa->y > ob->y) return 1;
    return 0;
}

static bool rebuild_indexes(td_world *w) {
    free(w->bucket_start);
    free(w->bucket_items);
    w->bucket_items = NULL;
    w->n_items = 0;
    w->n_buckets = 2;
    for (int i = 0; i < w->n_objs; i++) {
        int last = (int)floorf(w->objs[i].x) + obj_span_tiles(&w->objs[i]);
        if (last + 2 > w->n_buckets) w->n_buckets = last + 2;
    }
    if (w->n_objs == 0) w->n_buckets = 2;
    w->bucket_start = calloc((size_t)w->n_buckets + 2, sizeof *w->bucket_start);
    if (!w->bucket_start) return false;

    // per-object pad one-shot flags (grow, preserving old state)
    if (w->n_objs > w->pad_used_valid) {
        uint8_t *pu = realloc(w->pad_used, (size_t)w->n_objs);
        if (!pu) return false;
        w->pad_used = pu;
        memset(w->pad_used + w->pad_used_valid, 0,
               (size_t)(w->n_objs - w->pad_used_valid));
        w->pad_used_valid = w->n_objs;
    }

    // counting sort spans into buckets: bucket_items holds object indices,
    // grouped per tile (an object covering several tiles appears once per
    // tile; duplicate visits are harmless for the idempotent checks)
    size_t placements = 0;
    for (int i = 0; i < w->n_objs; i++) {
        int t0 = (int)floorf(w->objs[i].x);
        int t1 = t0 + obj_span_tiles(&w->objs[i]) - 1;
        for (int t = t0; t <= t1; t++) {
            int idx = t < 0 ? 0 : (t > w->n_buckets ? w->n_buckets : t);
            w->bucket_start[idx + 1]++; // count into the sentinel slot
            placements++;
        }
    }
    for (int t = 0; t < w->n_buckets; t++)
        w->bucket_start[t + 1] += w->bucket_start[t];
    int *items = calloc(placements ? placements : 1, sizeof *items);
    if (!items) return false;
    int *cursor = calloc((size_t)w->n_buckets + 2, sizeof *cursor);
    if (!cursor) {
        free(items);
        return false;
    }
    // cursor[t] = start of tile t's slice; fill placements
    for (int t = 0; t <= w->n_buckets; t++) cursor[t] = w->bucket_start[t];
    for (int i = 0; i < w->n_objs; i++) {
        int t0 = (int)floorf(w->objs[i].x);
        int t1 = t0 + obj_span_tiles(&w->objs[i]) - 1;
        for (int t = t0; t <= t1; t++) {
            int idx = t < 0 ? 0 : (t > w->n_buckets ? w->n_buckets : t);
            items[cursor[idx]++] = i;
        }
    }
    free(cursor);
    w->bucket_items = items;
    w->n_items = (int)placements;

    // zones + finish
    free(w->zone_x);
    free(w->zone_mult);
    free(w->bg_x);
    free(w->bg_color);
    w->n_zones = 0;
    w->n_bg = 0;
    w->finish_index = -1;
    for (int i = 0; i < w->n_objs; i++) {
        if (w->objs[i].type == TD_OBJ_PORTAL_SPEED) w->n_zones++;
        else if (w->objs[i].type == TD_OBJ_BG_COLOR) w->n_bg++;
        else if (w->objs[i].type == TD_OBJ_FINISH) w->finish_index = i;
    }
    w->zone_x = w->n_zones ? calloc((size_t)w->n_zones, sizeof *w->zone_x) : NULL;
    w->zone_mult = w->n_zones ? calloc((size_t)w->n_zones, sizeof *w->zone_mult) : NULL;
    w->bg_x = w->n_bg ? calloc((size_t)w->n_bg, sizeof *w->bg_x) : NULL;
    w->bg_color = w->n_bg ? calloc((size_t)w->n_bg, sizeof *w->bg_color) : NULL;
    if ((w->n_zones && (!w->zone_x || !w->zone_mult)) ||
        (w->n_bg && (!w->bg_x || !w->bg_color))) {
        return false;
    }
    int zi = 0, bi = 0;
    for (int i = 0; i < w->n_objs; i++) {
        if (w->objs[i].type == TD_OBJ_PORTAL_SPEED) {
            w->zone_x[zi] = w->objs[i].x * TD_TILE;
            w->zone_mult[zi] = w->objs[i].speed;
            zi++;
        } else if (w->objs[i].type == TD_OBJ_BG_COLOR) {
            w->bg_x[bi] = w->objs[i].x * TD_TILE;
            w->bg_color[bi] = w->objs[i].color;
            bi++;
        }
    }
    return true;
}

static float zone_mult_at(const td_world *w, float x_px) {
    float m = 1.0f;
    for (int i = 0; i < w->n_zones; i++) {
        if (w->zone_x[i] <= x_px) m = w->zone_mult[i];
        else break;
    }
    return m;
}

static unsigned bg_at(const td_world *w, float x_px) {
    unsigned c = TD_DEFAULT_BG;
    for (int i = 0; i < w->n_bg; i++) {
        if (w->bg_x[i] <= x_px) c = w->bg_color[i];
        else break;
    }
    return c;
}

// Iterates objects near world-x (span buckets tx-1 .. tx+1).
// bucket_items holds object indices grouped per tile; an object covering
// several tiles appears once per tile (harmless for idempotent checks).
#define FOREACH_NEARBY(w, x_px, body)                                            \
    do {                                                                         \
        int tx = (int)floorf((x_px) / TD_TILE);                                  \
        int t0 = tx - 1 < 0 ? 0 : tx - 1;                                        \
        int t1 = tx + 1 > (w)->n_buckets - 1 ? (w)->n_buckets - 1 : tx + 1;      \
        for (int t = t0; t <= t1; t++) {                                         \
            for (int i = (w)->bucket_start[t]; i < (w)->bucket_start[t + 1]; i++) { \
                td_obj *o = &(w)->objs[(w)->bucket_items[i]];                   \
                (void)o;                                                          \
                body                                                              \
            }                                                                    \
        }                                                                        \
    } while (0)

static bool over_pit(const td_world *w, float x_px) {
    FOREACH_NEARBY(w, x_px, {
        if (o->type == TD_OBJ_PIT &&
            x_px >= o->x * TD_TILE && x_px < (o->x + (float)o->w) * TD_TILE)
            return true;
    });
    return false;
}

// Standing surface for a spawn at world x with reference tile row y_ref.
static float spawn_surface(const td_world *w, float x_px, float y_ref_tiles) {
    float ref_top = -y_ref_tiles * TD_TILE;
    float best = -1e30f; // highest candidate top (max y = closest to floor)
    bool found = false;
    FOREACH_NEARBY(w, x_px, {
        if (o->type == TD_OBJ_BLOCK) {
            td_rect r = block_rect(o);
            if (x_px >= r.x0 && x_px < r.x1 &&
                r.y0 <= ref_top + 0.75f * TD_TILE && r.y0 >= ref_top - 1.75f * TD_TILE) {
                if (!found || r.y0 > best) { best = r.y0; found = true; }
            }
        }
    });
    if (found) return best;
    if (!over_pit(w, x_px)) return 0.0f;
    return ref_top; // level design placed a checkpoint over a pit: float
}

// --- public API -----------------------------------------------------------

bool td_world_init(td_world *w, const td_level *lvl) {
    memset(w, 0, sizeof *w);
    w->cap_objs = lvl->n_objs > 256 ? lvl->n_objs : 256;
    w->objs = calloc((size_t)w->cap_objs, sizeof *w->objs);
    if (!w->objs) return false;
    w->n_objs = lvl->n_objs;
    memcpy(w->objs, lvl->objs, (size_t)lvl->n_objs * sizeof *lvl->objs);
    qsort(w->objs, (size_t)w->n_objs, sizeof *w->objs, obj_cmp);
    if (!rebuild_indexes(w)) return false;

    w->active_checkpoint = -1;
    w->spawn_x = 0;
    w->spawn_y = 0;
    w->spawn_time = 0;
    w->bg_now = bg_at(w, 0);
    w->speed_mult = zone_mult_at(w, 0);

    // end x: finish gate or a fallback beyond the last object
    float max_x = 0;
    for (int i = 0; i < w->n_objs; i++)
        if (w->objs[i].x + (float)obj_span_tiles(&w->objs[i]) > max_x)
            max_x = w->objs[i].x + (float)obj_span_tiles(&w->objs[i]);
    if (w->finish_index >= 0) w->end_x = (w->objs[w->finish_index].x + 1.0f) * TD_TILE;
    else w->end_x = (max_x + 20.0f) * TD_TILE;

    td_player_reset(&w->player, 0, 0);
    return true;
}

void td_world_free(td_world *w) {
    free(w->objs);
    free(w->bucket_start);
    free(w->bucket_items);
    free(w->pad_used);
    free(w->zone_x);
    free(w->zone_mult);
    free(w->bg_x);
    free(w->bg_color);
    memset(w, 0, sizeof *w);
}

static void die(td_world *w, td_death_kind kind, unsigned *ev) {
    w->dead = true;
    w->death_kind = kind;
    *ev |= TD_EV_DEATH;
}

unsigned td_world_step(td_world *w, double dt, bool jump_held) {
    unsigned ev = 0;
    if (w->dead || w->finished) {
        w->events = 0;
        return 0;
    }
    td_player *p = &w->player;
    p->holding = jump_held;

    // 1. jump decision (hold = auto-rejump, tap = buffered)
    if (td_player_wants_jump(p) && (p->grounded || p->coyote > 0)) {
        td_player_do_jump(p);
        ev |= TD_EV_JUMP;
    }

    // 2. horizontal movement (auto-run), speed zone from portals
    float prev_y = p->y;
    w->speed_mult = zone_mult_at(w, p->x);
    p->x += TD_BASE_SPEED * w->speed_mult * (float)dt;
    float new_mult = zone_mult_at(w, p->x);
    if (new_mult != w->speed_mult) {
        w->speed_mult = new_mult;
        ev |= TD_EV_SPEED;
    }

    // 3. vertical movement
    td_player_vertical(p, dt);
    bool was_grounded = p->grounded;
    p->grounded = false;

    // 4. infinite floor (unless over a pit; only land when coming from above
    // so that a player already inside a pit is not teleported onto the floor)
    if (p->y >= 0.0f && prev_y <= 0.001f && !over_pit(w, p->x)) {
        p->y = 0;
        if (p->vy > 0) p->vy = 0;
        p->grounded = true;
    }

    // 5. blocks
    FOREACH_NEARBY(w, p->x, {
        if (w->dead) break;
        if (o->type != TD_OBJ_BLOCK) continue;
        td_rect r = block_rect(o);
        td_rect pb = player_rect(p);
        if (!overlap(&pb, &r)) continue;
        if (prev_y <= r.y0 + 0.5f && p->vy >= 0) {
            // landed on top (prev feet were above the block top)
            p->y = r.y0;
            p->vy = 0;
            p->grounded = true;
        } else if (prev_y - TD_PLAYER_H >= r.y1 - 0.5f && p->vy <= 0) {
            // head bumped the block bottom from below
            p->y = r.y1 + TD_PLAYER_H;
            p->vy = 0;
        } else {
            die(w, TD_DEATH_CRASH, &ev);
            break;
        }
    });

    if (!w->dead) {
        // 6. landing / leaving edges
        if (!was_grounded && p->grounded) ev |= TD_EV_LAND;
        if (was_grounded && !p->grounded) p->coyote = TD_COYOTE;

        // 7. spikes
        FOREACH_NEARBY(w, p->x, {
            if (o->type != TD_OBJ_SPIKE) continue;
            td_rect hs = spike_hitbox(o);
            td_rect pb = player_rect(p);
            if (overlap(&pb, &hs)) {
                die(w, TD_DEATH_SPIKE, &ev);
                break;
            }
        });
    }

    if (!w->dead) {
        // 8. pads (one-shot per run; reset on respawn)
        FOREACH_NEARBY(w, p->x, {
            if (o->type != TD_OBJ_PAD) continue;
            td_rect hp = pad_hitbox(o);
            td_rect pb = player_rect(p);
            if (!overlap(&pb, &hp)) continue;
            int idx = (int)(o - w->objs);
            if (w->pad_used[idx]) continue;
            if (o->rot == 0) {
                p->vy = -TD_JUMP_V * o->power;
                p->grounded = false;
                ev |= TD_EV_PAD;
            } else { // rot 180: downward pad
                p->vy = TD_JUMP_V * o->power;
                p->grounded = false;
                ev |= TD_EV_PAD;
            }
            w->pad_used[idx] = 1;
        });

        // 9. checkpoints
        FOREACH_NEARBY(w, p->x, {
            if (o->type != TD_OBJ_CHECKPOINT) continue;
            td_rect hc = checkpoint_box(o);
            td_rect pb = player_rect(p);
            if (!overlap(&pb, &hc)) continue;
            int idx = (int)(o - w->objs);
            if (idx > w->active_checkpoint) {
                w->active_checkpoint = idx;
                w->spawn_x = o->x * TD_TILE + TD_TILE * 0.5f;
                w->spawn_y = spawn_surface(w, w->spawn_x, o->y);
                w->spawn_time = w->time;
                ev |= TD_EV_CHECKPOINT;
            }
        });

        // 10. finish
        if (w->finish_index >= 0 &&
            p->x >= (w->objs[w->finish_index].x + 1.0f) * TD_TILE) {
            w->finished = true;
            ev |= TD_EV_FINISH;
        }

        // 11. fell into a pit
        if (p->y > 2.5f * TD_TILE) die(w, TD_DEATH_FALL, &ev);
    }

    w->time += dt;
    w->bg_now = bg_at(w, p->x);
    w->events |= ev;
    return ev;
}

void td_world_respawn(td_world *w) {
    td_player_reset(&w->player, w->spawn_x, w->spawn_y);
    w->time = w->spawn_time;
    w->dead = false;
    w->death_kind = TD_DEATH_NONE;
    w->speed_mult = zone_mult_at(w, w->spawn_x);
    w->bg_now = bg_at(w, w->spawn_x);
    if (w->pad_used && w->pad_used_valid > 0)
        memset(w->pad_used, 0, (size_t)w->pad_used_valid);
}

double td_world_time_at_x(const td_world *w, float x_tiles) {
    float target = x_tiles * TD_TILE;
    double t = 0, x = 0;
    float mult = zone_mult_at(w, 0);
    for (int i = 0; i < w->n_zones; i++) {
        float zx = w->zone_x[i];
        if (zx <= x) continue;
        if (zx >= target) break;
        t += (double)((zx - (float)x) / (TD_BASE_SPEED * mult));
        x = zx;
        mult = w->zone_mult[i];
    }
    t += (double)((target - (float)x) / (TD_BASE_SPEED * mult));
    return t;
}

double td_world_x_at_time(const td_world *w, double t) {
    if (t <= 0) return 0;
    double x = 0, tt = 0;
    float mult = zone_mult_at(w, 0);
    for (int i = 0; i < w->n_zones && tt < t; i++) {
        float zx = w->zone_x[i];
        if (zx <= (float)x) continue;
        double seg = (double)(((float)zx - (float)x) / (TD_BASE_SPEED * mult));
        if (tt + seg >= t) break;
        tt += seg;
        x = zx;
        mult = w->zone_mult[i];
    }
    x += (t - tt) * (double)(TD_BASE_SPEED * mult);
    return x;
}

void td_world_start_at(td_world *w, float x_tiles, float y_tiles) {
    float x = x_tiles * TD_TILE;
    if (x < 0) x = 0;
    float y = spawn_surface(w, x, y_tiles < 0 ? 0 : y_tiles);
    td_player_reset(&w->player, x, y);
    w->time = td_world_time_at_x(w, x_tiles);
    w->active_checkpoint = -1;
    w->spawn_x = x;
    w->spawn_y = y;
    w->spawn_time = w->time;
    w->dead = false;
    w->finished = false;
    w->speed_mult = zone_mult_at(w, x);
    w->bg_now = bg_at(w, x);
}

bool td_world_append(td_world *w, const td_obj *objs, int n) {
    if (n <= 0) return true;
    if (w->n_objs + n > w->cap_objs) {
        int cap = w->cap_objs;
        while (w->n_objs + n > cap) cap *= 2;
        td_obj *re = realloc(w->objs, (size_t)cap * sizeof *w->objs);
        if (!re) return false;
        w->objs = re;
        w->cap_objs = cap;
    }
    memcpy(w->objs + w->n_objs, objs, (size_t)n * sizeof *objs);
    w->n_objs += n;
    // Generators emit ascending x; sort defensively anyway.
    qsort(w->objs, (size_t)w->n_objs, sizeof *w->objs, obj_cmp);
    if (!rebuild_indexes(w)) return false;
    if (w->finish_index < 0) {
        // no finish in an endless world: keep the end past the last object
        float max_x = w->end_x;
        for (int i = w->n_objs - n; i < w->n_objs; i++) {
            float e = (w->objs[i].x + (float)obj_span_tiles(&w->objs[i])) * TD_TILE;
            if (e > max_x) max_x = e;
        }
        w->end_x = max_x;
    }
    return true;
}

float td_world_surface_at(const td_world *w, float x_px) {
    return spawn_surface(w, x_px, 0);
}

float td_world_progress(const td_world *w) {
    float x = w->player.x / TD_TILE;
    float end = w->end_x / TD_TILE;
    if (end <= 0) return 1.0f;
    if (w->finished) return 1.0f;
    float p = x / end;
    return p < 0 ? 0 : (p > 1 ? 1 : p);
}

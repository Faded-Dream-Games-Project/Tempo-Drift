// editor/editor.c — grid placement, undo/redo, playtest, waveform
//
// Layout: the editor keeps lvl->objs in *insertion order* (stable indices for
// undo/redo); the world sorts its own copy at play time. The left panel is
// built with raygui, the canvas with our own theme.
#include "editor/editor.h"
#include "core/log.h"
#include "raygui.h"
#include "render/theme.h"
#include "render/world_render.h"
#include "ui/app.h"

#include <math.h>
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define WAVE_H 96.0f

// >0 while a metadata text box is being edited (disables shortcuts/camera)
static int ed_text_focus = 0;

static void set_status(td_editor *ed, const char *fmt, ...) {
    va_list ap;
    va_start(ap, fmt);
    vsnprintf(ed->status, sizeof ed->status, fmt, ap);
    va_end(ap);
    ed->status_time = 4.0f;
}

// --- level lifecycle -------------------------------------------------------

void td_editor_new(td_editor *ed) {
    td_editor_free(ed);
    memset(ed, 0, sizeof *ed);
    ed->lvl = calloc(1, sizeof(td_level));
    if (!ed->lvl) return;
    snprintf(ed->lvl->name, sizeof ed->lvl->name, "My Level");
    snprintf(ed->lvl->author, sizeof ed->lvl->author, "You");
    ed->lvl->difficulty = 2;
    ed->tool = TD_OBJ_BLOCK;
    ed->tool_w = 1;
    ed->tool_h = 1;
    ed->tool_power = 1.35f;
    ed->tool_speed = 1.0f;
    ed->tool_color = 0x221133;
    ed->sel = -1;
    ed->zoom = 1.0f;
    ed->cam_x = 640;
    ed->cam_y = -200;
    ed->map_valid = false;
}

void td_editor_free(td_editor *ed) {
    if (!ed) return;
    if (ed->track.valid) td_track_stop(&ed->track);
    td_track_unload(&ed->track);
    if (ed->map_valid) td_world_free(&ed->map);
    ed->map_valid = false;
    td_level_free(ed->lvl);
    ed->lvl = NULL;
    memset(ed, 0, sizeof *ed);
}

// Rebuilds the x<->time map world (only zones matter).
static void map_rebuild(td_editor *ed) {
    if (ed->map_valid) td_world_free(&ed->map);
    ed->map_valid = td_world_init(&ed->map, ed->lvl);
}

static void mark_dirty(td_editor *ed) {
    ed->dirty = true;
    map_rebuild(ed);
}

bool td_editor_load_file(td_editor *ed, const char *path) {
    char err[256];
    td_level *lvl = td_level_load_file(path, err, sizeof err);
    if (!lvl) {
        set_status(ed, "load failed: %s", err);
        return false;
    }
    bool had_music = lvl->has_music;
    char music_file[129];
    snprintf(music_file, sizeof music_file, "%s", lvl->music_file);
    td_editor_free(ed);
    memset(ed, 0, sizeof *ed);
    ed->lvl = lvl;
    snprintf(ed->path, sizeof ed->path, "%s", path);
    ed->tool = TD_OBJ_BLOCK;
    ed->tool_w = 1;
    ed->tool_h = 1;
    ed->tool_power = 1.35f;
    ed->tool_speed = 1.0f;
    ed->sel = -1;
    ed->zoom = 1.0f;
    ed->cam_x = 640;
    ed->cam_y = -200;
    map_rebuild(ed);
    // try to attach the referenced track from the bundled music folder
    if (had_music && music_file[0]) {
        char mp[1024];
        snprintf(mp, sizeof mp, "assets/music/%s", music_file);
        FILE *probe = fopen(mp, "rb");
        if (probe) {
            fclose(probe);
            td_editor_attach_music(ed, mp);
        }
    }
    set_status(ed, "loaded %s (%d objects)", lvl->name, lvl->n_objs);
    return true;
}

bool td_editor_save_file(td_editor *ed, const char *path) {
    if (!ed->lvl) return false;
    // validate through a round-trip so bad states never reach disk
    char *json = td_level_to_json(ed->lvl);
    char err[256];
    td_level *check = json ? td_level_parse(json, err, sizeof err) : NULL;
    free(json);
    if (!check) {
        set_status(ed, "cannot save: %s", err);
        return false;
    }
    td_level_free(check);
    if (td_level_save_file(ed->lvl, path) != 0) {
        set_status(ed, "cannot write '%s'", path);
        return false;
    }
    snprintf(ed->path, sizeof ed->path, "%s", path);
    ed->dirty = false;
    set_status(ed, "saved %s", path);
    return true;
}

bool td_editor_attach_music(td_editor *ed, const char *path) {
    char err[256];
    td_track t;
    if (!td_track_load(&t, path, err, sizeof err)) {
        set_status(ed, "music failed: %s", err);
        return false;
    }
    if (ed->track.valid) td_track_unload(&ed->track);
    ed->track = t;
    ed->music_ok = true;
    ed->lvl->has_music = true;
    snprintf(ed->lvl->music_title, sizeof ed->lvl->music_title, "%s", t.title);
    snprintf(ed->lvl->music_artist, sizeof ed->lvl->music_artist, "Unknown");
    snprintf(ed->lvl->music_file, sizeof ed->lvl->music_file, "%s", path);
    // store just the file name for the bundle + the hash for matching
    const char *base = strrchr(path, '/');
    base = base ? base + 1 : path;
    snprintf(ed->lvl->music_file, sizeof ed->lvl->music_file, "%s", base);
    memcpy(ed->lvl->music_sha256, t.sha256, 65);
    ed->lvl->music_duration = t.duration;
    ed->dirty = true;
    set_status(ed, "music: %s (%.1fs)", t.title, t.duration);
    return true;
}

// --- undo/redo ---------------------------------------------------------------

static void push_undo(td_editor *ed, ed_cmd cmd) {
    if (ed->undo_n == ED_UNDO_MAX) {
        memmove(ed->undo_stack, ed->undo_stack + 1, sizeof(ed_cmd) * (ED_UNDO_MAX - 1));
        ed->undo_n--;
    }
    ed->undo_stack[ed->undo_n++] = cmd;
    ed->redo_n = 0;
}

static int insert_obj(td_editor *ed, td_obj o) {
    if (ed->lvl->n_objs >= TD_LEVEL_MAX_OBJECTS) return -1;
    td_obj *grow = realloc(ed->lvl->objs,
                           sizeof(td_obj) * (size_t)(ed->lvl->n_objs + 1));
    if (!grow) return -1;
    ed->lvl->objs = grow;
    ed->lvl->objs[ed->lvl->n_objs] = o;
    return ed->lvl->n_objs++;
}

static void remove_obj(td_editor *ed, int idx) {
    if (idx < 0 || idx >= ed->lvl->n_objs) return;
    memmove(ed->lvl->objs + idx, ed->lvl->objs + idx + 1,
            sizeof(td_obj) * (size_t)(ed->lvl->n_objs - idx - 1));
    ed->lvl->n_objs--;
}

// Inserts o so that it lands at index idx (undo of delete restores position).
static void insert_obj_at(td_editor *ed, int idx, td_obj o) {
    if (ed->lvl->n_objs >= TD_LEVEL_MAX_OBJECTS) return;
    td_obj *grow = realloc(ed->lvl->objs,
                           sizeof(td_obj) * (size_t)(ed->lvl->n_objs + 1));
    if (!grow) return;
    ed->lvl->objs = grow;
    if (idx < 0 || idx > ed->lvl->n_objs) idx = ed->lvl->n_objs;
    memmove(ed->lvl->objs + idx + 1, ed->lvl->objs + idx,
            sizeof(td_obj) * (size_t)(ed->lvl->n_objs - idx));
    ed->lvl->objs[idx] = o;
    ed->lvl->n_objs++;
}

static void cmd_apply(td_editor *ed, ed_cmd *c, bool forward) {
    switch (c->type) {
    case ED_CMD_PLACE:
        if (forward) {
            int at = insert_obj(ed, c->after);
            (void)at;
        } else {
            // remove the last-placed object (index stable: it is appended)
            remove_obj(ed, ed->lvl->n_objs - 1);
        }
        break;
    case ED_CMD_DELETE:
        if (forward) {
            remove_obj(ed, c->index);
        } else {
            insert_obj_at(ed, c->index, c->before);
        }
        break;
    case ED_CMD_MOVE:
    case ED_CMD_MODIFY:
        if (forward) ed->lvl->objs[c->index] = c->after;
        else ed->lvl->objs[c->index] = c->before;
        break;
    }
    mark_dirty(ed);
}

void ed_undo(td_editor *ed) {
    if (ed->undo_n == 0) {
        set_status(ed, "nothing to undo");
        return;
    }
    ed_cmd c = ed->undo_stack[--ed->undo_n];
    // delete-undo re-appends at the end, so indices for MOVE/MODIFY stay
    // valid only if no later command touched them; the insertion-order
    // design keeps this consistent for normal editing.
    cmd_apply(ed, &c, false);
    ed->redo_stack[ed->redo_n++] = c;
    set_status(ed, "undo");
}

void ed_redo(td_editor *ed) {
    if (ed->redo_n == 0) {
        set_status(ed, "nothing to redo");
        return;
    }
    ed_cmd c = ed->redo_stack[--ed->redo_n];
    cmd_apply(ed, &c, true);
    ed->undo_stack[ed->undo_n++] = c;
    set_status(ed, "redo");
}

// --- placement helpers ---------------------------------------------------------

static td_obj tool_obj(td_editor *ed, float gx, float gy) {
    td_obj o = {0};
    o.type = ed->tool;
    o.x = gx;
    o.y = gy;
    o.w = ed->tool_w;
    o.h = ed->tool_h;
    o.power = ed->tool_power;
    o.speed = ed->tool_speed;
    o.small = ed->tool_small;
    o.color = ed->tool_color;
    return o;
}

// Snaps tile x to the nearest beat (requires music + map).
static float snap_beat(td_editor *ed, float gx) {
    if (!ed->wave_snap || !ed->track.analysis || !ed->map_valid)
        return gx;
    double t = td_world_time_at_x(&ed->map, gx);
    const td_analysis *a = ed->track.analysis;
    if (a->n_beats == 0) return gx;
    // nearest beat by scan (fine for interactive use)
    double best_t = a->beats[0];
    double best_d = fabs(a->beats[0] - t);
    for (int i = 1; i < a->n_beats; i++) {
        double d = fabs(a->beats[i] - t);
        if (d < best_d) {
            best_d = d;
            best_t = a->beats[i];
        }
    }
    if (best_d > 0.75) return gx; // too far from any beat: keep the grid position
    double px = td_world_x_at_time(&ed->map, best_t);
    return (float)(px / TD_TILE);
}

static void place(td_editor *ed, float gx, float gy) {
    if (ed->tool == TD_OBJ_PIT) gy = 0;
    if (ed->tool == TD_OBJ_FINISH) {
        // only one finish gate: replace the previous one
        for (int i = 0; i < ed->lvl->n_objs; i++) {
            if (ed->lvl->objs[i].type == TD_OBJ_FINISH) {
                ed_cmd c = {ED_CMD_DELETE, i, ed->lvl->objs[i], {0}};
                cmd_apply(ed, &c, true);
                push_undo(ed, c);
                break;
            }
        }
    }
    gx = snap_beat(ed, gx);
    td_obj o = tool_obj(ed, gx, gy);
    int at = insert_obj(ed, o);
    if (at < 0) {
        set_status(ed, "object limit reached");
        return;
    }
    ed_cmd c = {ED_CMD_PLACE, at, {0}, o};
    push_undo(ed, c);
    mark_dirty(ed);
}

// hit-test: returns the index of the topmost object under the mouse
static int hit_test(td_editor *ed, float wx, float wy) {
    // iterate back to front (later objects on top)
    for (int i = ed->lvl->n_objs - 1; i >= 0; i--) {
        td_obj *o = &ed->lvl->objs[i];
        float x0 = o->x * TD_TILE, x1 = x0 + TD_TILE;
        float y0 = -(o->y + 1) * TD_TILE, y1 = -o->y * TD_TILE;
        switch (o->type) {
        case TD_OBJ_BLOCK:
        case TD_OBJ_PIT:
            x1 = (o->x + (float)o->w) * TD_TILE;
            break;
        default:
            break;
        }
        if (o->type == TD_OBJ_PIT) {
            y0 = -TD_TILE;
            y1 = TD_TILE;
        }
        if (wx >= x0 && wx <= x1 && wy >= y0 && wy <= y1) return i;
    }
    return -1;
}

static void delete_selected(td_editor *ed) {
    if (ed->sel < 0) return;
    ed_cmd c = {ED_CMD_DELETE, ed->sel, ed->lvl->objs[ed->sel], {0}};
    cmd_apply(ed, &c, true);
    push_undo(ed, c);
    ed->sel = -1;
}

static void rotate_selected(td_editor *ed) {
    if (ed->sel < 0) return;
    td_obj *o = &ed->lvl->objs[ed->sel];
    if (o->type != TD_OBJ_SPIKE && o->type != TD_OBJ_PAD) return;
    td_obj before = *o;
    if (o->type == TD_OBJ_SPIKE) o->rot = (o->rot + 90) % 360;
    else o->rot = o->rot == 0 ? 180 : 0;
    ed_cmd c = {ED_CMD_MODIFY, ed->sel, before, *o};
    push_undo(ed, c);
    mark_dirty(ed);
}

// --- update ------------------------------------------------------------------

void td_editor_update(td_editor *ed, td_app *app, double dt) {
    (void)app;
    if (!ed->lvl) return;
    if (ed->status_time > 0) ed->status_time -= (float)dt;
    if (ed->track.valid) td_track_update(&ed->track);

    int w = GetScreenWidth();
    int h = GetScreenHeight();
    float zoom = ed->zoom * (float)h / 720.0f;

    // --- camera panning: keys + middle/right drag (disabled while typing)
    if (!ed_text_focus) {
        float pan_speed = 600.0f / zoom * (float)dt;
        if (IsKeyDown(KEY_A) || IsKeyDown(KEY_LEFT)) ed->cam_x -= pan_speed * 60;
        if (IsKeyDown(KEY_D) || IsKeyDown(KEY_RIGHT)) ed->cam_x += pan_speed * 60;
        if (IsKeyDown(KEY_Q) || IsKeyDown(KEY_PAGE_UP)) ed->cam_y -= pan_speed * 60;
        if (IsKeyDown(KEY_E) || IsKeyDown(KEY_PAGE_DOWN)) ed->cam_y += pan_speed * 60;
    }
    if (IsMouseButtonPressed(MOUSE_BUTTON_MIDDLE) ||
        IsMouseButtonPressed(MOUSE_BUTTON_RIGHT)) {
        ed->panning = true;
        ed->pan_anchor = GetMousePosition();
        ed->pan_cam_anchor_x = ed->cam_x;
        ed->pan_cam_anchor_y = ed->cam_y;
    }
    if (ed->panning) {
        if (IsMouseButtonDown(MOUSE_BUTTON_MIDDLE) ||
            IsMouseButtonDown(MOUSE_BUTTON_RIGHT)) {
            Vector2 m = GetMousePosition();
            ed->cam_x = ed->pan_cam_anchor_x - (m.x - ed->pan_anchor.x) / zoom;
            ed->cam_y = ed->pan_cam_anchor_y - (m.y - ed->pan_anchor.y) / zoom;
        } else {
            ed->panning = false;
        }
    }
    float wheel = GetMouseWheelMove();
    if (wheel != 0) {
        ed->zoom *= wheel > 0 ? 1.15f : (1.0f / 1.15f);
        if (ed->zoom < 0.25f) ed->zoom = 0.25f;
        if (ed->zoom > 3.0f) ed->zoom = 3.0f;
    }

    // --- shortcuts (ignored while editing text)
    if (!ed_text_focus) {
        if (IsKeyDown(KEY_LEFT_CONTROL) && IsKeyPressed(KEY_Z)) {
            if (IsKeyDown(KEY_LEFT_SHIFT)) ed_redo(ed);
            else ed_undo(ed);
        }
        if (IsKeyDown(KEY_LEFT_CONTROL) && IsKeyPressed(KEY_Y)) ed_redo(ed);
        if (IsKeyDown(KEY_LEFT_CONTROL) && IsKeyPressed(KEY_S)) {
            if (IsKeyDown(KEY_LEFT_SHIFT) || !ed->path[0]) {
                ed->request = TD_ED_REQ_BROWSER_SAVE;
            } else {
                td_editor_save_file(ed, ed->path);
            }
        }
        if (IsKeyPressed(KEY_DELETE)) delete_selected(ed);
        if (IsKeyPressed(KEY_R)) rotate_selected(ed);
        if (IsKeyPressed(KEY_P)) {
            ed->playtest_x = ed->cam_x / TD_TILE;
            ed->request = TD_ED_REQ_PLAYTEST;
            if (ed->track.valid && ed->track.playable) td_track_stop(&ed->track);
        }
        if (IsKeyPressed(KEY_ESCAPE)) ed->quit = true;
    }

    // --- waveform strip: click to move the camera to that time
    Vector2 m = GetMousePosition();
    if (m.y > h - WAVE_H && IsMouseButtonPressed(MOUSE_LEFT_BUTTON) &&
        ed->track.analysis && ed->map_valid) {
        const td_analysis *a = ed->track.analysis;
        // same window as drawn in draw_waveform
        float zoomw = ed->zoom * (float)h / 720.0f;
        double tiles_visible = w / zoomw / TD_TILE;
        double t_span = tiles_visible * (TD_TILE / TD_BASE_SPEED) * 0.55;
        if (t_span < 4) t_span = 4;
        if (t_span > a->duration) t_span = a->duration;
        double t0 = ed->wave_left < 0 ? 0 : ed->wave_left;
        if (t0 > a->duration - t_span) t0 = a->duration - t_span;
        if (t0 < 0) t0 = 0;
        double t = t0 + (m.x / (double)w) * t_span;
        if (t > a->duration) t = a->duration;
        if (t < 0) t = 0;
        double px = td_world_x_at_time(&ed->map, t);
        ed->cam_x = (float)px;
    }

    // --- canvas mouse (only when not over the side panel; the panel occupies
    // the left 260 px and the waveform strip at the bottom)
    bool over_panel = m.x < 260;
    bool over_wave = m.y > h - WAVE_H;
    if (!over_panel && !over_wave && !ed->panning) {
        float wx = ed->cam_x + (m.x - w / 2.0f) / zoom;
        float wy = ed->cam_y + (m.y - h / 2.0f) / zoom;
        int gx = (int)floorf(wx / TD_TILE);
        int gy = (int)floorf(-wy / TD_TILE); // +y is down; tiles above floor

        if (IsMouseButtonPressed(MOUSE_LEFT_BUTTON)) {
            int hit = hit_test(ed, (float)gx * TD_TILE, (float)gy * TD_TILE);
            if (hit >= 0) {
                ed->sel = hit;
                ed->dragging = true;
                ed->drag_from_x = ed->lvl->objs[hit].x;
                ed->drag_from_y = ed->lvl->objs[hit].y;
            } else {
                place(ed, (float)gx, (float)gy);
            }
        }
        if (ed->dragging && ed->sel >= 0) {
            if (IsMouseButtonDown(MOUSE_LEFT_BUTTON)) {
                td_obj *o = &ed->lvl->objs[ed->sel];
                float nx = (float)gx, ny = (float)gy;
                if (nx != o->x || ny != o->y) {
                    o->x = nx;
                    o->y = o->type == TD_OBJ_PIT ? 0 : ny;
                    ed->dirty = true;
                }
            } else {
                ed->dragging = false;
                td_obj moved = ed->lvl->objs[ed->sel];
                if (moved.x != ed->drag_from_x || moved.y != ed->drag_from_y) {
                    td_obj before = moved;
                    before.x = ed->drag_from_x;
                    before.y = ed->drag_from_y;
                    ed_cmd c = {ED_CMD_MOVE, ed->sel, before, moved};
                    push_undo(ed, c);
                    mark_dirty(ed);
                }
            }
        }
    } else if (ed->dragging && !IsMouseButtonDown(MOUSE_LEFT_BUTTON)) {
        ed->dragging = false;
    }
}

// --- draw ----------------------------------------------------------------------

static void draw_waveform(td_editor *ed, td_app *app) {
    int w = GetScreenWidth();
    int h = GetScreenHeight();
    Rectangle r = {0, h - WAVE_H, (float)w, WAVE_H};
    DrawRectangleRec(r, (Color){10, 12, 24, 245});
    DrawLine(0, (int)r.y, w, (int)r.y, TD_UI_EDGE);

    if (!ed->track.analysis) {
        td_text("no track attached - use [Attach track] to load one and see the "
                "waveform + beats",
                16, (int)(r.y + WAVE_H / 2 - 10), 16, TD_TEXT_DIM);
        return;
    }
    const td_analysis *a = ed->track.analysis;

    // visible time window: anchored to ed->wave_left, width from the zoom
    float zoomw = ed->zoom * (float)h / 720.0f;
    double tiles_visible = w / zoomw / TD_TILE;
    double t_span = tiles_visible * (TD_TILE / TD_BASE_SPEED) * 0.55;
    if (t_span < 4) t_span = 4;
    if (t_span > a->duration) t_span = a->duration;
    double t0 = ed->wave_left;
    if (t0 < 0) t0 = 0;
    if (t0 > a->duration - t_span) t0 = a->duration - t_span;
    if (t0 < 0) t0 = 0;

    // waveform
    int mid = (int)(r.y + WAVE_H / 2);
    int n = (int)w;
    for (int i = 0; i < n; i++) {
        double t = t0 + (double)i / n * t_span;
        int b = (int)(t / a->bucket_seconds);
        if (b < 0 || b >= a->n_buckets) continue;
        float mn = a->peak_min[b], mx = a->peak_max[b];
        int y0 = mid - (int)(mx * WAVE_H * 0.45f);
        int y1 = mid - (int)(mn * WAVE_H * 0.45f);
        if (y1 - y0 < 1) y1 = y0 + 1;
        DrawLine(i, y0, i, y1, td_fade(TD_PLAYER, 0.8f));
    }

    // beat markers
    for (int i = 0; i < a->n_beats; i++) {
        double t = a->beats[i];
        if (t < t0 || t > t0 + t_span) continue;
        int x = (int)((t - t0) / t_span * w);
        DrawLine(x, (int)r.y + 4, x, (int)(r.y + WAVE_H - 4), td_fade(TD_PAD, 0.75f));
    }

    // playtest position marker (camera position)
    if (ed->map_valid) {
        double t_cam = td_world_time_at_x(&ed->map, ed->cam_x / TD_TILE);
        if (t_cam >= t0 && t_cam <= t0 + t_span) {
            int x = (int)((t_cam - t0) / t_span * w);
            DrawLine(x, (int)r.y, x, (int)(r.y + WAVE_H), TD_TEXT);
        }
    }

    // time labels
    char lab[64];
    snprintf(lab, sizeof lab, "%.1fs", t0);
    td_text(lab, 8, (int)(r.y + 6), 14, TD_TEXT_DIM);
    snprintf(lab, sizeof lab, "%.1fs", t0 + t_span);
    int tw = td_text_width(lab, 14);
    td_text(lab, w - tw - 8, (int)(r.y + 6), 14, TD_TEXT_DIM);
    snprintf(lab, sizeof lab, "%d beats", a->n_beats);
    td_text(lab, w / 2 - td_text_width(lab, 14) / 2, (int)(r.y + WAVE_H - 22), 14,
            TD_TEXT_DIM);
    (void)app; // input for the waveform strip lives in td_editor_update
}

void td_editor_draw(td_editor *ed, td_app *app) {
    int w = GetScreenWidth();
    int h = GetScreenHeight();
    float zoom = ed->zoom * (float)h / 720.0f;
    float view_w = w / zoom, view_h = h / zoom;
    float cam_left = ed->cam_x - view_w / 2;
    float cam_top = ed->cam_y - view_h / 2;

    ClearBackground(TD_BG);

    // grid
    int tx0 = (int)floorf(cam_left / TD_TILE);
    int tx1 = (int)ceilf((cam_left + view_w) / TD_TILE);
    int ty0 = (int)floorf(-cam_top / TD_TILE);
    int ty1 = (int)ceilf(-(cam_top + view_h) / TD_TILE);
    for (int tx = tx0; tx <= tx1; tx++) {
        float sx = (tx * TD_TILE - cam_left) * zoom;
        DrawLine((int)sx, 0, (int)sx, h - WAVE_H, td_fade(TD_GRID, 0.9f));
    }
    for (int ty = ty0; ty <= ty1; ty++) {
        float sy = (-ty * TD_TILE - cam_top) * zoom;
        if (sy < 0 || sy > h - WAVE_H) continue;
        DrawLine(260, (int)sy, w, (int)sy, td_fade(TD_GRID_DIM, 0.9f));
    }
    // ground line
    float gy = (0 - cam_top) * zoom;
    if (gy >= 0 && gy <= h - WAVE_H) {
        DrawLine(260, (int)gy, w, (int)gy, TD_GROUND_HI);
        DrawRectangle(260, (int)gy, w, (int)(h - WAVE_H - gy), td_fade(TD_GROUND, 0.6f));
    }

    // objects
    for (int i = 0; i < ed->lvl->n_objs; i++) {
        td_obj *o = &ed->lvl->objs[i];
        if (o->x * TD_TILE > cam_left + view_w + 2 * TD_TILE) continue;
        if ((o->x + (o->type == TD_OBJ_BLOCK || o->type == TD_OBJ_PIT ? (float)o->w : 1)) *
                TD_TILE < cam_left - 2 * TD_TILE)
            continue;
        if (o->type == TD_OBJ_PIT) {
            // draw pits as hatched gaps
            float sx = (o->x * TD_TILE - cam_left) * zoom;
            float sw = o->w * TD_TILE * zoom;
            float syy = (0 - cam_top) * zoom;
            DrawRectangle((int)sx, (int)syy, (int)sw, (int)(h - WAVE_H - syy),
                          td_fade(BLACK, 0.55f));
            for (int k = 0; k < o->w; k++)
                DrawText("X", (int)(sx + k * TD_TILE * zoom + 8),
                         (int)(syy + 8), 24, td_fade(TD_SPIKE, 0.6f));
        } else if (o->type == TD_OBJ_BG_COLOR) {
            Color c = GetColor((o->color << 8) | 0xff);
            float sx = (o->x * TD_TILE - cam_left) * zoom;
            float sy = (-o->y * TD_TILE - cam_top) * zoom;
            DrawRectangle((int)sx, (int)sy - 24, 48 * zoom, 24 * zoom, c);
            DrawRectangleLines((int)sx, (int)sy - 24, (int)(48 * zoom), (int)(24 * zoom),
                               TD_UI_EDGE);
        } else {
            td_draw_obj(o, cam_left, cam_top, zoom, GetTime(), NULL);
        }
        if (i == ed->sel) {
            float sx = (o->x * TD_TILE - cam_left) * zoom;
            float sy = (-(o->y + (o->type == TD_OBJ_BLOCK ? (float)o->h : 1.0f)) * TD_TILE -
                        cam_top) * zoom;
            float sw = (o->type == TD_OBJ_BLOCK || o->type == TD_OBJ_PIT
                             ? (float)o->w : 1.0f) * TD_TILE * zoom;
            float sh = (o->type == TD_OBJ_BLOCK ? (float)o->h : 1.0f) * TD_TILE * zoom;
            DrawRectangleLines((int)sx - 2, (int)sy - 2, (int)sw + 4, (int)sh + 4,
                               TD_ACCENT);
        }
    }

    // mouse cell highlight
    Vector2 m = GetMousePosition();
    if (m.x > 260 && m.y < h - WAVE_H) {
        float wx = cam_left + m.x / zoom;
        float wy = cam_top + m.y / zoom;
        int gx = (int)floorf(wx / TD_TILE);
        int gy = (int)floorf(-wy / TD_TILE);
        float sx = (gx * TD_TILE - cam_left) * zoom;
        float sy = (-(gy + 1) * TD_TILE - cam_top) * zoom;
        DrawRectangleLines((int)sx, (int)sy, (int)(TD_TILE * zoom), (int)(TD_TILE * zoom),
                           td_fade(TD_ACCENT, 0.9f));
    }

    // --- left panel (raygui)
    Rectangle panel = {0, 0, 252, (float)h - WAVE_H};
    DrawRectangleRec(panel, TD_UI_BG);
    DrawLine(252, 0, 252, (int)(h - WAVE_H), TD_UI_EDGE);

    int y = 10;
    // --- metadata text fields (click to focus, Enter/Escape to finish)
    static char name_buf[65];
    static char author_buf[65];
    if (ed_text_focus == 0) {
        snprintf(name_buf, sizeof name_buf, "%s", ed->lvl->name);
        snprintf(author_buf, sizeof author_buf, "%s", ed->lvl->author);
    }
    td_text("LEVEL EDITOR", 14, y, 20, TD_ACCENT);
    y += 30;

    Rectangle name_r = {70, (float)y, 170, 24};
    Rectangle author_r = {70, (float)y + 30, 170, 24};
    if (IsMouseButtonPressed(MOUSE_LEFT_BUTTON)) {
        Vector2 m = GetMousePosition();
        ed_text_focus = CheckCollisionPointRec(m, name_r) ? 1
                    : CheckCollisionPointRec(m, author_r) ? 2 : 0;
    }
    if (IsKeyPressed(KEY_ENTER) || IsKeyPressed(KEY_KP_ENTER) ||
        IsKeyPressed(KEY_ESCAPE))
        ed_text_focus = 0;

    GuiLabel((Rectangle){12, (float)y, 100, 20}, "Name");
    if (GuiTextBox(name_r, name_buf, 64, ed_text_focus == 1) && ed_text_focus != 1)
        ed_text_focus = 1;
    if (ed_text_focus != 1 && strcmp(name_buf, ed->lvl->name) != 0) {
        snprintf(ed->lvl->name, sizeof ed->lvl->name, "%s", name_buf);
        ed->dirty = true;
    }
    y += 30;
    GuiLabel((Rectangle){12, (float)y, 100, 20}, "Author");
    if (GuiTextBox(author_r, author_buf, 64, ed_text_focus == 2) && ed_text_focus != 2)
        ed_text_focus = 2;
    if (ed_text_focus != 2 && strcmp(author_buf, ed->lvl->author) != 0) {
        snprintf(ed->lvl->author, sizeof ed->lvl->author, "%s", author_buf);
        ed->dirty = true;
    }
    y += 30;
    GuiLabel((Rectangle){12, (float)y, 100, 20}, "Difficulty");
    int diff = ed->lvl->difficulty;
    GuiSpinner((Rectangle){90, (float)y, 100, 24}, NULL, &diff, 1, 5, false);
    if (diff != ed->lvl->difficulty) {
        ed->lvl->difficulty = diff;
        ed->dirty = true;
    }
    y += 36;

    // tool palette
    td_text("TOOLS", 14, y, 16, TD_TEXT_DIM);
    y += 24;
    static const char *tool_names[] = {"Block", "Spike", "Pad", "Pit", "Speed",
                                       "Check", "Finish", "BG"};
    for (int i = 0; i < TD_OBJ_TYPE_COUNT; i++) {
        bool active = (ed->tool == (td_obj_type)i);
        GuiToggle((Rectangle){12, (float)y, 108, 24}, tool_names[i], &active);
        if (active) ed->tool = (td_obj_type)i;
        // properties preview for this tool
        const char *hint = "";
        switch (i) {
        case TD_OBJ_BLOCK: hint = "W/H props"; break;
        case TD_OBJ_SPIKE: hint = "R rotates"; break;
        case TD_OBJ_PAD: hint = "power"; break;
        case TD_OBJ_PIT: hint = "ground gap"; break;
        case TD_OBJ_PORTAL_SPEED: hint = "speed"; break;
        case TD_OBJ_CHECKPOINT: hint = "respawn"; break;
        case TD_OBJ_FINISH: hint = "one only"; break;
        case TD_OBJ_BG_COLOR: hint = "tint"; break;
        default: break;
        }
        GuiLabel((Rectangle){124, (float)y, 120, 24}, hint);
        y += 28;
        if (y > h - WAVE_H - 300) break;
    }
    y += 6;

    // tool properties
    switch (ed->tool) {
    case TD_OBJ_BLOCK:
        GuiLabel((Rectangle){12, (float)y, 60, 20}, "W");
        GuiSpinner((Rectangle){40, (float)y, 60, 24}, NULL, &ed->tool_w, 1, 16, false);
        GuiLabel((Rectangle){110, (float)y, 20, 20}, "H");
        GuiSpinner((Rectangle){130, (float)y, 60, 24}, NULL, &ed->tool_h, 1, 16, false);
        y += 30;
        break;
    case TD_OBJ_SPIKE:
        GuiLabel((Rectangle){12, (float)y, 200, 20}, "R on selection rotates");
        y += 26;
        bool small = ed->tool_small;
        GuiCheckBox((Rectangle){12, (float)y, 18, 18}, "small", &small);
        ed->tool_small = small;
        y += 26;
        break;
    case TD_OBJ_PAD: {
        GuiLabel((Rectangle){12, (float)y, 60, 20}, "power");
        int pw = (int)(ed->tool_power * 100.0f);
        GuiSpinner((Rectangle){70, (float)y, 70, 24}, NULL, &pw, 100, 250, false);
        ed->tool_power = (float)pw / 100.0f;
        y += 30;
        break;
    }
    case TD_OBJ_PIT:
        GuiLabel((Rectangle){12, (float)y, 30, 20}, "W");
        GuiSpinner((Rectangle){40, (float)y, 60, 24}, NULL, &ed->tool_w, 1, 8, false);
        y += 30;
        break;
    case TD_OBJ_PORTAL_SPEED: {
        GuiLabel((Rectangle){12, (float)y, 60, 20}, "speed");
        int sp = (int)(ed->tool_speed * 100.0f);
        GuiSpinner((Rectangle){70, (float)y, 70, 24}, NULL, &sp, 25, 400, false);
        ed->tool_speed = (float)sp / 100.0f;
        y += 30;
        break;
    }
    case TD_OBJ_BG_COLOR: {
        static const struct { unsigned hex; const char *name; } swatches[] = {
            {0x0d1021, "indigo"}, {0x101d33, "navy"}, {0x0d2421, "pine"},
            {0x221024, "plum"},  {0x241510, "ember"}, {0x111726, "slate"},
        };
        for (int i = 0; i < 6; i++) {
            Rectangle sb = {12 + (i % 3) * 78, (float)y + (i / 3) * 30, 70, 24};
            Color c = GetColor((swatches[i].hex << 8) | 0xff);
            DrawRectangleRec(sb, c);
            DrawRectangleLinesEx(sb, 1.0f, ed->tool_color == swatches[i].hex
                                                 ? TD_ACCENT : TD_UI_EDGE);
            DrawText(swatches[i].name, (int)sb.x + 4, (int)sb.y + 6, 12, TD_TEXT_DIM);
            if (CheckCollisionPointRec(GetMousePosition(), sb) &&
                IsMouseButtonPressed(MOUSE_LEFT_BUTTON)) {
                ed->tool_color = swatches[i].hex;
            }
        }
        y += 64;
        break;
    }
    default:
        break;
    }

    // selected object properties
    if (ed->sel >= 0 && ed->sel < ed->lvl->n_objs) {
        td_obj *o = &ed->lvl->objs[ed->sel];
        char lab[96];
        snprintf(lab, sizeof lab, "SEL: %s @(%d,%d)", td_obj_type_name(o->type),
                 (int)o->x, (int)o->y);
        td_text(lab, 12, y, 14, TD_TEXT);
        y += 22;
        if (o->type == TD_OBJ_BLOCK) {
            GuiSpinner((Rectangle){12, (float)y, 110, 24}, "W", &o->w, 1, 16, false);
            GuiSpinner((Rectangle){130, (float)y, 110, 24}, "H", &o->h, 1, 16, false);
            y += 28;
        } else if (o->type == TD_OBJ_PIT) {
            GuiSpinner((Rectangle){12, (float)y, 110, 24}, "W", &o->w, 1, 8, false);
            y += 28;
        } else if (o->type == TD_OBJ_PAD) {
            int pw = (int)(o->power * 100.0f);
            GuiSpinner((Rectangle){12, (float)y, 120, 24}, "pwr", &pw, 100, 250, false);
            o->power = (float)pw / 100.0f;
            y += 28;
        } else if (o->type == TD_OBJ_PORTAL_SPEED) {
            int sp = (int)(o->speed * 100.0f);
            GuiSpinner((Rectangle){12, (float)y, 120, 24}, "spd", &sp, 25, 400, false);
            o->speed = (float)sp / 100.0f;
            y += 28;
        }
    }

    // music + actions at the bottom of the panel
    int by = (int)(h - WAVE_H - 118);
    if (GuiButton((Rectangle){12, (float)by, 110, 26}, "Attach track"))
        ed->request = TD_ED_REQ_BROWSER_MUSIC;
    if (GuiButton((Rectangle){130, (float)by, 110, 26}, "New"))
        td_editor_new(ed);
    by += 32;
    if (GuiButton((Rectangle){12, (float)by, 110, 26}, "Save (Ctrl+S)")) {
        if (ed->path[0]) td_editor_save_file(ed, ed->path);
        else ed->request = TD_ED_REQ_BROWSER_SAVE;
    }
    if (GuiButton((Rectangle){130, (float)by, 110, 26}, "Save As"))
        ed->request = TD_ED_REQ_BROWSER_SAVE;
    by += 32;
    if (GuiButton((Rectangle){12, (float)by, 110, 26}, "Import"))
        ed->request = TD_ED_REQ_BROWSER_OPEN;
    if (GuiButton((Rectangle){130, (float)by, 110, 26}, "Test (P)"))
        ed->request = TD_ED_REQ_PLAYTEST;
    by += 32;
    bool snap = ed->wave_snap;
    GuiCheckBox((Rectangle){12, (float)by, 18, 18}, "snap to beats", &snap);
    ed->wave_snap = snap;
    GuiLabel((Rectangle){130, (float)by, 120, 20},
             ed->dirty ? "unsaved changes" : "saved");

    // status
    if (ed->status_time > 0)
        td_text(ed->status, 262, h - WAVE_H - 26, 16, TD_TEXT_DIM);

    draw_waveform(ed, app);

    // music info line
    if (ed->track.valid) {
        char info[768];
        snprintf(info, sizeof info, "%s - %.1fs  %s", ed->lvl->music_title,
                 ed->lvl->music_duration, ed->path[0] ? ed->path : "(unsaved)");
        td_text(info, 262, 16, 16, TD_TEXT_DIM);
    }
}

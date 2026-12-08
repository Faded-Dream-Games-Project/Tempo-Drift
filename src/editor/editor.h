// editor/editor.h — in-game level editor
#ifndef TD_EDITOR_H
#define TD_EDITOR_H

#include "audio/audio.h"
#include "game/play.h"
#include "game/world.h"
#include "levels/level.h"
#include "raylib.h"

struct td_app; // ui/app.h (kept out to avoid a header cycle)

typedef enum {
    TD_ED_REQ_NONE,
    TD_ED_REQ_PLAYTEST,
    TD_ED_REQ_BROWSER_OPEN,
    TD_ED_REQ_BROWSER_SAVE,
    TD_ED_REQ_BROWSER_MUSIC,
} td_editor_request;

typedef enum {
    ED_CMD_PLACE, // insert objs[index] (stored in after)
    ED_CMD_DELETE, // remove objs[index] (stored in before)
    ED_CMD_MOVE,  // change x/y (before -> after)
    ED_CMD_MODIFY, // change properties (before -> after)
} ed_cmd_type;

typedef struct {
    ed_cmd_type type;
    int index;      // stable: the editor keeps objects in insertion order
    td_obj before;  // state before the command
    td_obj after;   // state after the command
} ed_cmd;

#define ED_UNDO_MAX 512

typedef struct td_editor {
    td_level *lvl;
    char path[512]; // empty = unsaved
    bool dirty;

    // view (world-space camera)
    float cam_x, cam_y; // world px at view center
    float zoom;         // screen px per world unit

    // current tool + its properties
    td_obj_type tool;
    int tool_w, tool_h;
    float tool_power, tool_speed;
    bool tool_small;
    unsigned tool_color;

    // selection & interaction
    int sel; // index into lvl->objs, -1 = none
    bool dragging;
    float drag_from_x, drag_from_y;
    bool panning;
    Vector2 pan_anchor;
    float pan_cam_anchor_x, pan_cam_anchor_y;

    // undo / redo
    ed_cmd undo_stack[ED_UNDO_MAX];
    int undo_n;
    ed_cmd redo_stack[ED_UNDO_MAX];
    int redo_n;

    // music + analysis for the waveform view
    td_track track;
    bool music_ok;

    // a lightweight world copy used for x <-> time mapping (portals)
    td_world map;
    bool map_valid;

    // waveform
    double wave_left; // seconds shown at the left edge
    bool wave_snap;   // snap object placement to beats

    // misc UI
    char status[256];
    float status_time;
    bool quit;
    td_editor_request request;
    float playtest_x; // tiles, where P starts the test
} td_editor;

// Starts a fresh untitled level.
void td_editor_new(td_editor *ed);
// Frees everything the editor owns.
void td_editor_free(td_editor *ed);

// Loads a level file, replacing the current one (rejects invalid files).
bool td_editor_load_file(td_editor *ed, const char *path);
// Saves to path (updates ed->path).
bool td_editor_save_file(td_editor *ed, const char *path);
// Attaches a music track to the level (hash + duration + waveform).
bool td_editor_attach_music(td_editor *ed, const char *path);

// Per-frame input handling; may set request/quit for the app.
void td_editor_update(td_editor *ed, struct td_app *app, double dt);
// Per-frame drawing (canvas + panels).
void td_editor_draw(td_editor *ed, struct td_app *app);

#endif // TD_EDITOR_H

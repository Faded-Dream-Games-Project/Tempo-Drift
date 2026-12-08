// levels/level.h — the Tempo Drift level format (JSON data files)
//
// A level file is pure JSON:
// {
//   "version": 1,
//   "meta":   { "name": ..., "author": ..., "description": ..., "difficulty": 1-5 },
//   "music":  { "title": ..., "artist": ..., "file": ..., "duration": sec,
//               "sha256": "<64 lowercase hex>" },      // optional
//   "objects": [
//     { "type": "block", "x": 10, "y": 0, "rot": 0, "props": { "w": 2, "h": 1 } },
//     ...
//   ]
// }
//
// Object types and properties (positions in tiles; y = tiles above the floor):
//   block        solid platform.            props: w (1..16), h (1..16)
//   spike        deadly triangle.            props: small (bool); rot 0/90/180/270
//   pad          bounce pad.                 props: power (1.0..2.5); rot 0/180
//   pit          hole in the floor.          props: w (1..8); y must be 0
//   speed        speed portal.               props: speed (0.25..4.0)
//   checkpoint   respawn flag.
//   finish       end-of-level gate.          at most one
//   bg_color     background tint from here.  props: color ("#RRGGBB")
//
// Music is referenced by metadata + SHA-256, never embedded.
#ifndef TD_LEVEL_H
#define TD_LEVEL_H

#include "core/sha256.h"
#include "core/td.h"

typedef enum {
    TD_OBJ_BLOCK,        // solid platform
    TD_OBJ_SPIKE,        // deadly triangle
    TD_OBJ_PAD,          // bounce pad
    TD_OBJ_PIT,          // hole in the ground
    TD_OBJ_PORTAL_SPEED, // speed multiplier from here on
    TD_OBJ_CHECKPOINT,   // respawn point
    TD_OBJ_FINISH,       // end of level
    TD_OBJ_BG_COLOR,     // background tint from here on
    TD_OBJ_TYPE_COUNT
} td_obj_type;

#define TD_DEFAULT_BG 0x0d1021u
#define TD_FINISH_NONE (-1.0f)

typedef struct {
    td_obj_type type;
    float x, y;      // tiles; y = tiles above the floor (0 = resting on it)
    int rot;         // degrees (spike: 0/90/180/270, pad: 0/180, others 0)
    int w, h;        // block: size in tiles; pit: width in tiles
    float power;     // pad: launch power multiplier
    float speed;     // speed portal: speed multiplier
    bool small;      // spike: half-height variant
    unsigned color;  // bg_color: 0xRRGGBB
} td_obj;

typedef struct {
    char name[65];
    char author[65];
    char description[257];
    int difficulty; // 1..5
    bool has_music;
    char music_title[129];
    char music_artist[129];
    char music_file[129];
    double music_duration; // seconds
    char music_sha256[TD_SHA256_HEX];
    td_obj *objs;
    int n_objs;
} td_level;

// Loads, parses and validates a level file. Returns NULL on failure with a
// human-readable reason in err. A malformed file never crashes the game.
td_level *td_level_load_file(const char *path, char *err, size_t errsz);

// Same, from an in-memory JSON string (NUL-terminated).
td_level *td_level_parse(const char *json_text, char *err, size_t errsz);

// Serializes to a JSON string (caller frees with free()).
char *td_level_to_json(const td_level *lvl);

// Serializes to a file. Returns 0 on success.
int td_level_save_file(const td_level *lvl, const char *path);

void td_level_free(td_level *lvl);

// X position (tiles) where the level ends: the finish gate, or a computed
// fallback (furthest object + 20 tiles) when no finish is placed yet.
float td_level_end_x(const td_level *lvl);

// Human-readable type name ("block", "spike", ...).
const char *td_obj_type_name(td_obj_type t);

#endif // TD_LEVEL_H

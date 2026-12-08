// levels/level.c — level loading, validation and serialization
#include "levels/level.h"

#include "core/json.h"
#include "core/log.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define X_MIN (-16.0f)
#define X_MAX 100000.0f
#define Y_MIN (-4.0f)
#define Y_MAX 64.0f

static bool copy_str(char *dst, size_t dstsz, const char *src, const char *what,
                     char *err, size_t errsz) {
    if (strlen(src) >= dstsz) {
        snprintf(err, errsz, "%s is too long (max %zu characters)", what, dstsz - 1);
        return false;
    }
    snprintf(dst, dstsz, "%s", src);
    return true;
}

static bool valid_hex_color(const char *s, unsigned *out) {
    // "#RRGGBB"
    if (strlen(s) != 7 || s[0] != '#') return false;
    unsigned v = 0;
    for (int i = 1; i < 7; i++) {
        char c = s[i];
        int d;
        if (c >= '0' && c <= '9') d = c - '0';
        else if (c >= 'a' && c <= 'f') d = c - 'a' + 10;
        else if (c >= 'A' && c <= 'F') d = c - 'A' + 10;
        else return false;
        v = (v << 4) | (unsigned)d;
    }
    *out = v;
    return true;
}

static bool valid_sha256_hex(const char *s) {
    if (strlen(s) != 64) return false;
    for (int i = 0; i < 64; i++) {
        char c = s[i];
        if (!((c >= '0' && c <= '9') || (c >= 'a' && c <= 'f'))) return false;
    }
    return true;
}

static int obj_cmp(const void *a, const void *b) {
    const td_obj *oa = a, *ob = b;
    if (oa->x < ob->x) return -1;
    if (oa->x > ob->x) return 1;
    if (oa->type != ob->type) return (int)oa->type - (int)ob->type;
    if (oa->y < ob->y) return -1;
    if (oa->y > ob->y) return 1;
    return 0;
}

static td_level *parse_root(const td_json_val *root, char *err, size_t errsz) {
    if (!root || root->type != TD_JSON_OBJECT) {
        snprintf(err, errsz, "top level of a level file must be a JSON object");
        return NULL;
    }

    double version = td_json_num(root, "version", 0);
    if (version != 1.0) {
        snprintf(err, errsz, "unsupported level version %.10g (expected 1)",
                 version);
        return NULL;
    }

    td_level *lvl = calloc(1, sizeof *lvl);
    if (!lvl) {
        snprintf(err, errsz, "out of memory");
        return NULL;
    }

    const td_json_val *meta = td_json_get(root, "meta");
    if (!meta || meta->type != TD_JSON_OBJECT) {
        snprintf(err, errsz, "missing 'meta' object");
        goto fail;
    }
    const char *name = td_json_str(meta, "name", "");
    if (!name[0]) {
        snprintf(err, errsz, "meta.name must not be empty");
        goto fail;
    }
    if (!copy_str(lvl->name, sizeof lvl->name, name, "meta.name", err, errsz)) goto fail;
    if (!copy_str(lvl->author, sizeof lvl->author, td_json_str(meta, "author", ""),
                  "meta.author", err, errsz)) goto fail;
    if (!copy_str(lvl->description, sizeof lvl->description,
                  td_json_str(meta, "description", ""), "meta.description", err, errsz))
        goto fail;
    lvl->difficulty = td_json_int(meta, "difficulty", 1);
    if (lvl->difficulty < 1 || lvl->difficulty > 5) {
        snprintf(err, errsz, "meta.difficulty must be 1..5 (got %d)", lvl->difficulty);
        goto fail;
    }

    // Optional music reference (by metadata + hash, never embedded audio).
    const td_json_val *music = td_json_get(root, "music");
    if (music) {
        if (music->type != TD_JSON_OBJECT) {
            snprintf(err, errsz, "'music' must be an object");
            goto fail;
        }
        const char *title = td_json_str(music, "title", "");
        if (!title[0]) {
            snprintf(err, errsz, "music.title must not be empty when 'music' exists");
            goto fail;
        }
        if (!copy_str(lvl->music_title, sizeof lvl->music_title, title,
                      "music.title", err, errsz)) goto fail;
        if (!copy_str(lvl->music_artist, sizeof lvl->music_artist,
                      td_json_str(music, "artist", ""), "music.artist", err, errsz))
            goto fail;
        if (!copy_str(lvl->music_file, sizeof lvl->music_file,
                      td_json_str(music, "file", ""), "music.file", err, errsz))
            goto fail;
        lvl->music_duration = td_json_num(music, "duration", 0);
        if (lvl->music_duration < 0.1 || lvl->music_duration > 1800.0) {
            snprintf(err, errsz, "music.duration must be 0.1..1800 seconds");
            goto fail;
        }
        const char *sha = td_json_str(music, "sha256", "");
        if (!valid_sha256_hex(sha)) {
            snprintf(err, errsz,
                     "music.sha256 must be 64 lowercase hex characters");
            goto fail;
        }
        memcpy(lvl->music_sha256, sha, 64);
        lvl->has_music = true;
    }

    const td_json_val *objs = td_json_get(root, "objects");
    if (!objs || objs->type != TD_JSON_ARRAY) {
        snprintf(err, errsz, "missing 'objects' array");
        goto fail;
    }
    if (objs->count > TD_LEVEL_MAX_OBJECTS) {
        snprintf(err, errsz, "too many objects (%zu, limit %d)", objs->count,
                 TD_LEVEL_MAX_OBJECTS);
        goto fail;
    }
    lvl->n_objs = (int)objs->count;
    if (lvl->n_objs > 0) {
        lvl->objs = calloc((size_t)lvl->n_objs, sizeof *lvl->objs);
        if (!lvl->objs) {
            snprintf(err, errsz, "out of memory");
            goto fail;
        }
    }

    int finish_count = 0;
    for (int i = 0; i < lvl->n_objs; i++) {
        const td_json_val *jo = objs->items[i];
        char where[64];
        snprintf(where, sizeof where, "objects[%d]", i);
        if (!jo || jo->type != TD_JSON_OBJECT) {
            snprintf(err, errsz, "%s: each object must be a JSON object", where);
            goto fail;
        }
        const char *type = td_json_str(jo, "type", "");
        td_obj *o = &lvl->objs[i];

        if (strcmp(type, "block") == 0) o->type = TD_OBJ_BLOCK;
        else if (strcmp(type, "spike") == 0) o->type = TD_OBJ_SPIKE;
        else if (strcmp(type, "pad") == 0) o->type = TD_OBJ_PAD;
        else if (strcmp(type, "pit") == 0) o->type = TD_OBJ_PIT;
        else if (strcmp(type, "speed") == 0) o->type = TD_OBJ_PORTAL_SPEED;
        else if (strcmp(type, "checkpoint") == 0) o->type = TD_OBJ_CHECKPOINT;
        else if (strcmp(type, "finish") == 0) o->type = TD_OBJ_FINISH;
        else if (strcmp(type, "bg_color") == 0) o->type = TD_OBJ_BG_COLOR;
        else {
            snprintf(err, errsz, "%s: unknown object type '%s'", where, type);
            goto fail;
        }

        double x = td_json_num(jo, "x", 1e30);
        double y = td_json_num(jo, "y", 0);
        if (x == 1e30) {
            snprintf(err, errsz, "%s: missing 'x'", where);
            goto fail;
        }
        if (x < X_MIN || x > X_MAX) {
            snprintf(err, errsz, "%s: x out of range (%.10g, allowed %g..%g)",
                     where, x, (double)X_MIN, (double)X_MAX);
            goto fail;
        }
        if (y < Y_MIN || y > Y_MAX) {
            snprintf(err, errsz, "%s: y out of range (%.10g, allowed %g..%g)",
                     where, y, (double)Y_MIN, (double)Y_MAX);
            goto fail;
        }
        o->x = (float)x;
        o->y = (float)y;
        o->rot = td_json_int(jo, "rot", 0);

        const td_json_val *props = td_json_get(jo, "props");
        if (props && props->type != TD_JSON_OBJECT) {
            snprintf(err, errsz, "%s: 'props' must be an object", where);
            goto fail;
        }

        switch (o->type) {
        case TD_OBJ_BLOCK:
            o->w = td_json_int(props, "w", 1);
            o->h = td_json_int(props, "h", 1);
            if (o->w < 1 || o->w > 16 || o->h < 1 || o->h > 16) {
                snprintf(err, errsz, "%s: block w/h must be 1..16 tiles", where);
                goto fail;
            }
            if (o->rot != 0) {
                snprintf(err, errsz, "%s: block does not use 'rot'", where);
                goto fail;
            }
            break;
        case TD_OBJ_SPIKE:
            o->small = td_json_bool(props, "small", false);
            if (o->rot != 0 && o->rot != 90 && o->rot != 180 && o->rot != 270) {
                snprintf(err, errsz, "%s: spike rot must be 0/90/180/270", where);
                goto fail;
            }
            break;
        case TD_OBJ_PAD:
            o->power = (float)td_json_num(props, "power", 1.35);
            if (o->power < 1.0f || o->power > 2.5f) {
                snprintf(err, errsz, "%s: pad power must be 1.0..2.5", where);
                goto fail;
            }
            if (o->rot != 0 && o->rot != 180) {
                snprintf(err, errsz, "%s: pad rot must be 0 or 180", where);
                goto fail;
            }
            break;
        case TD_OBJ_PIT:
            o->w = td_json_int(props, "w", 1);
            if (o->w < 1 || o->w > 8) {
                snprintf(err, errsz, "%s: pit w must be 1..8 tiles", where);
                goto fail;
            }
            if (o->y != 0.0f) {
                snprintf(err, errsz, "%s: pit y must be 0", where);
                goto fail;
            }
            break;
        case TD_OBJ_PORTAL_SPEED:
            o->speed = (float)td_json_num(props, "speed", 1.0);
            if (o->speed < 0.25f || o->speed > 4.0f) {
                snprintf(err, errsz, "%s: speed must be 0.25..4.0", where);
                goto fail;
            }
            break;
        case TD_OBJ_CHECKPOINT:
            break;
        case TD_OBJ_FINISH:
            finish_count++;
            if (finish_count > 1) {
                snprintf(err, errsz, "%s: only one finish gate is allowed", where);
                goto fail;
            }
            break;
        case TD_OBJ_BG_COLOR: {
            const char *hex = td_json_str(props, "color", "");
            if (!valid_hex_color(hex, &o->color)) {
                snprintf(err, errsz, "%s: bg_color needs props.color \"#RRGGBB\"",
                         where);
                goto fail;
            }
            break;
        }
        default:
            break;
        }
    }

    // Deterministic order for simulation and rendering.
    qsort(lvl->objs, (size_t)lvl->n_objs, sizeof *lvl->objs, obj_cmp);
    return lvl;

fail:
    td_level_free(lvl);
    return NULL;
}

td_level *td_level_parse(const char *json_text, char *err, size_t errsz) {
    if (err && errsz) err[0] = '\0';
    char jerr[256] = {0};
    td_json_val *root = td_json_parse(json_text, strlen(json_text), jerr, sizeof jerr);
    if (!root) {
        snprintf(err, errsz, "invalid JSON: %s", jerr);
        return NULL;
    }
    td_level *lvl = parse_root(root, err, errsz);
    td_json_free(root);
    return lvl;
}

td_level *td_level_load_file(const char *path, char *err, size_t errsz) {
    if (err && errsz) err[0] = '\0';
    FILE *f = fopen(path, "rb");
    if (!f) {
        snprintf(err, errsz, "cannot open '%s'", path);
        return NULL;
    }
    if (fseek(f, 0, SEEK_END) != 0) {
        fclose(f);
        snprintf(err, errsz, "cannot seek '%s'", path);
        return NULL;
    }
    long size = ftell(f);
    if (size < 0 || (unsigned long)size > TD_LEVEL_MAX_FILE_BYTES) {
        fclose(f);
        snprintf(err, errsz, "level file too large (limit %u bytes)",
                 TD_LEVEL_MAX_FILE_BYTES);
        return NULL;
    }
    rewind(f);
    char *text = malloc((size_t)size + 1);
    if (!text) {
        fclose(f);
        snprintf(err, errsz, "out of memory");
        return NULL;
    }
    size_t got = fread(text, 1, (size_t)size, f);
    fclose(f);
    text[got] = '\0';
    td_level *lvl = td_level_parse(text, err, errsz);
    free(text);
    return lvl;
}

const char *td_obj_type_name(td_obj_type t) {
    switch (t) {
    case TD_OBJ_BLOCK: return "block";
    case TD_OBJ_SPIKE: return "spike";
    case TD_OBJ_PAD: return "pad";
    case TD_OBJ_PIT: return "pit";
    case TD_OBJ_PORTAL_SPEED: return "speed";
    case TD_OBJ_CHECKPOINT: return "checkpoint";
    case TD_OBJ_FINISH: return "finish";
    case TD_OBJ_BG_COLOR: return "bg_color";
    default: return "?";
    }
}

float td_level_end_x(const td_level *lvl) {
    // a finish gate defines the end; otherwise a fallback past the last object
    for (int i = 0; i < lvl->n_objs; i++)
        if (lvl->objs[i].type == TD_OBJ_FINISH) return lvl->objs[i].x + 1.0f;
    float max_x = 0;
    for (int i = 0; i < lvl->n_objs; i++) {
        float end = lvl->objs[i].x;
        if (lvl->objs[i].type == TD_OBJ_BLOCK || lvl->objs[i].type == TD_OBJ_PIT)
            end += (float)lvl->objs[i].w;
        if (end > max_x) max_x = end;
    }
    return max_x + 20.0f;
}

static bool emit_obj(td_sb *sb, const td_obj *o, int idx) {
    if (!td_sb_puts(sb, "    {\"type\": ")) return false;
    if (!td_sb_put_json_str(sb, td_obj_type_name(o->type))) return false;
    if (!td_sb_printf(sb, ", \"x\": %.10g, \"y\": %.10g", (double)o->x, (double)o->y))
        return false;
    if (o->rot != 0 && !td_sb_printf(sb, ", \"rot\": %d", o->rot)) return false;

    bool has_props = true;
    switch (o->type) {
    case TD_OBJ_BLOCK:
        if (o->w != 1 || o->h != 1) {
            if (!td_sb_printf(sb, ", \"props\": {\"w\": %d, \"h\": %d}", o->w, o->h))
                return false;
        } else {
            has_props = false;
        }
        break;
    case TD_OBJ_SPIKE:
        if (o->small) {
            if (!td_sb_puts(sb, ", \"props\": {\"small\": true}")) return false;
        } else {
            has_props = false;
        }
        break;
    case TD_OBJ_PAD:
        if (o->power != 1.35f) {
            if (!td_sb_printf(sb, ", \"props\": {\"power\": %.10g}", (double)o->power))
                return false;
        } else {
            has_props = false;
        }
        break;
    case TD_OBJ_PIT:
        if (o->w != 1) {
            if (!td_sb_printf(sb, ", \"props\": {\"w\": %d}", o->w)) return false;
        } else {
            has_props = false;
        }
        break;
    case TD_OBJ_PORTAL_SPEED:
        if (!td_sb_printf(sb, ", \"props\": {\"speed\": %.10g}", (double)o->speed))
            return false;
        break;
    case TD_OBJ_BG_COLOR: {
        char hex[10];
        snprintf(hex, sizeof hex, "#%06x", o->color & 0xffffff);
        if (!td_sb_puts(sb, ", \"props\": {\"color\": ")) return false;
        if (!td_sb_put_json_str(sb, hex)) return false;
        if (!td_sb_puts(sb, "}")) return false;
        break;
    }
    default:
        has_props = false;
        break;
    }
    (void)has_props;
    (void)idx;
    if (!td_sb_puts(sb, "}")) return false;
    return true;
}

char *td_level_to_json(const td_level *lvl) {
    td_sb sb;
    td_sb_init(&sb);
    bool ok = td_sb_puts(&sb, "{\n  \"version\": 1,\n  \"meta\": {\n");
    ok = ok && td_sb_puts(&sb, "    \"name\": ") &&
         td_sb_put_json_str(&sb, lvl->name) && td_sb_puts(&sb, ",\n") &&
         td_sb_puts(&sb, "    \"author\": ") &&
         td_sb_put_json_str(&sb, lvl->author) && td_sb_puts(&sb, ",\n") &&
         td_sb_puts(&sb, "    \"description\": ") &&
         td_sb_put_json_str(&sb, lvl->description) && td_sb_puts(&sb, ",\n") &&
         td_sb_printf(&sb, "    \"difficulty\": %d\n", lvl->difficulty) &&
         td_sb_puts(&sb, "  }");
    if (lvl->has_music) {
        ok = ok && td_sb_puts(&sb, ",\n  \"music\": {\n") &&
             td_sb_puts(&sb, "    \"title\": ") &&
             td_sb_put_json_str(&sb, lvl->music_title) && td_sb_puts(&sb, ",\n") &&
             td_sb_puts(&sb, "    \"artist\": ") &&
             td_sb_put_json_str(&sb, lvl->music_artist) && td_sb_puts(&sb, ",\n") &&
             td_sb_puts(&sb, "    \"file\": ") &&
             td_sb_put_json_str(&sb, lvl->music_file) && td_sb_puts(&sb, ",\n") &&
             td_sb_printf(&sb, "    \"duration\": %.6f,\n", lvl->music_duration) &&
             td_sb_puts(&sb, "    \"sha256\": ") &&
             td_sb_put_json_str(&sb, lvl->music_sha256) && td_sb_puts(&sb, "\n  }");
    }
    ok = ok && td_sb_puts(&sb, ",\n  \"objects\": [");
    if (lvl->n_objs == 0) {
        ok = ok && td_sb_puts(&sb, "]");
    } else {
        for (int i = 0; ok && i < lvl->n_objs; i++) {
            if (i > 0 && !td_sb_puts(&sb, ",")) { ok = false; break; }
            if (!td_sb_puts(&sb, "\n")) { ok = false; break; }
            if (!emit_obj(&sb, &lvl->objs[i], i)) { ok = false; break; }
        }
        ok = ok && td_sb_puts(&sb, "\n  ]");
    }
    ok = ok && td_sb_puts(&sb, "\n}\n");
    if (!ok) {
        td_sb_free(&sb);
        return NULL;
    }
    return sb.buf;
}

int td_level_save_file(const td_level *lvl, const char *path) {
    char *text = td_level_to_json(lvl);
    if (!text) return -1;
    FILE *f = fopen(path, "wb");
    if (!f) {
        free(text);
        return -1;
    }
    size_t n = strlen(text);
    bool ok = fwrite(text, 1, n, f) == n;
    ok = (fclose(f) == 0) && ok;
    free(text);
    return ok ? 0 : -1;
}

void td_level_free(td_level *lvl) {
    if (!lvl) return;
    free(lvl->objs);
    free(lvl);
}

// game/settings.c — settings persistence in a small JSON file
#include "game/settings.h"
#include "core/json.h"
#include "core/log.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#ifdef _WIN32
#include <direct.h>
#define mkdir_one(p) _mkdir(p)
#else
#include <sys/stat.h>
static int mkdir_one(const char *path) { return mkdir(path, 0755); }
#endif

static char g_settings_path[1024] = {0};

static void fill_settings_path(void) {
    if (g_settings_path[0]) return;
    const char *xdg = getenv("XDG_CONFIG_HOME");
    const char *home = getenv("HOME");
    const char *appdata = getenv("APPDATA");
    char base[768];
    if (xdg && *xdg) snprintf(base, sizeof base, "%s/tempo-drift", xdg);
    else if (appdata && *appdata) snprintf(base, sizeof base, "%s/TempoDrift", appdata);
    else if (home && *home) snprintf(base, sizeof base, "%s/.config/tempo-drift", home);
    else snprintf(base, sizeof base, ".");
    snprintf(g_settings_path, sizeof g_settings_path, "%s/settings.json", base);
}

const char *td_settings_path(void) {
    fill_settings_path();
    return g_settings_path;
}

void td_settings_default(td_settings *s) {
    memset(s, 0, sizeof *s);
    s->master_volume = 0.9f;
    s->music_volume = 0.8f;
    s->fullscreen = false;
    s->vsync = true;
    s->show_fps = false;
    s->nonstop_best = 0;
}

void td_settings_load(td_settings *s) {
    td_settings_default(s);
    fill_settings_path();
    FILE *f = fopen(g_settings_path, "rb");
    if (!f) return;
    fseek(f, 0, SEEK_END);
    long sz = ftell(f);
    if (sz < 0 || sz > 1024 * 1024) {
        fclose(f);
        return;
    }
    rewind(f);
    char *text = malloc((size_t)sz + 1);
    if (!text) {
        fclose(f);
        return;
    }
    size_t got = fread(text, 1, (size_t)sz, f);
    fclose(f);
    text[got] = '\0';

    char err[256];
    td_json_val *root = td_json_parse(text, got, err, sizeof err);
    free(text);
    if (!root || root->type != TD_JSON_OBJECT) {
        if (root) td_json_free(root);
        TD_WARN("ignoring invalid settings file: %s", err);
        return;
    }
    s->master_volume = (float)td_json_num(root, "master_volume", 0.9);
    s->music_volume = (float)td_json_num(root, "music_volume", 0.8);
    s->fullscreen = td_json_bool(root, "fullscreen", false);
    s->vsync = td_json_bool(root, "vsync", true);
    s->show_fps = td_json_bool(root, "show_fps", false);
    s->nonstop_best = td_json_num(root, "nonstop_best", 0);

    const td_json_val *bests = td_json_get(root, "level_bests");
    if (bests && bests->type == TD_JSON_ARRAY) {
        s->n_bests = 0;
        for (size_t i = 0; i < bests->count && s->n_bests < 128; i++) {
            const td_json_val *b = bests->items[i];
            if (!b || b->type != TD_JSON_OBJECT) continue;
            const char *name = td_json_str(b, "name", "");
            if (!name[0]) continue;
            snprintf(s->bests[s->n_bests].level_name, 65, "%.64s", name);
            snprintf(s->bests[s->n_bests].level_author, 65, "%.64s",
                     td_json_str(b, "author", ""));
            s->bests[s->n_bests].best = td_json_num(b, "best", 0);
            s->n_bests++;
        }
    }
    const td_json_val *recent = td_json_get(root, "recent_music");
    if (recent && recent->type == TD_JSON_ARRAY) {
        s->n_recent = 0;
        for (size_t i = 0; i < recent->count && s->n_recent < TD_RECENT_MUSIC; i++) {
            if (recent->items[i]->type != TD_JSON_STRING) continue;
            snprintf(s->recent_music[s->n_recent], 1024, "%.1023s",
                     recent->items[i]->str);
            s->n_recent++;
        }
    }
    td_json_free(root);
}

int td_settings_save(const td_settings *s) {
    fill_settings_path();
    // ensure the directory exists
    char dir[1024];
    snprintf(dir, sizeof dir, "%s", g_settings_path);
    char *slash = strrchr(dir, '/');
    if (slash) {
        *slash = '\0';
        // best-effort recursive mkdir of the final component's parent chain
        for (char *p = dir + 1; *p; p++) {
            if (*p == '/') {
                *p = '\0';
                mkdir_one(dir);
                *p = '/';
            }
        }
        mkdir_one(dir);
    }

    td_sb sb;
    td_sb_init(&sb);
    bool ok = td_sb_puts(&sb, "{\n");
    ok = ok && td_sb_printf(&sb, "  \"master_volume\": %.10g,\n", (double)s->master_volume);
    ok = ok && td_sb_printf(&sb, "  \"music_volume\": %.10g,\n", (double)s->music_volume);
    ok = ok && td_sb_printf(&sb, "  \"fullscreen\": %s,\n", s->fullscreen ? "true" : "false");
    ok = ok && td_sb_printf(&sb, "  \"vsync\": %s,\n", s->vsync ? "true" : "false");
    ok = ok && td_sb_printf(&sb, "  \"show_fps\": %s,\n", s->show_fps ? "true" : "false");
    ok = ok && td_sb_printf(&sb, "  \"nonstop_best\": %.10g,\n", s->nonstop_best);
    ok = ok && td_sb_puts(&sb, "  \"level_bests\": [");
    for (int i = 0; ok && i < s->n_bests; i++) {
        if (i > 0 && !td_sb_puts(&sb, ",")) { ok = false; break; }
        if (!td_sb_puts(&sb, "\n    {\"name\": ")) { ok = false; break; }
        if (!td_sb_put_json_str(&sb, s->bests[i].level_name)) { ok = false; break; }
        if (!td_sb_puts(&sb, ", \"author\": ")) { ok = false; break; }
        if (!td_sb_put_json_str(&sb, s->bests[i].level_author)) { ok = false; break; }
        if (!td_sb_printf(&sb, ", \"best\": %.10g}", s->bests[i].best)) { ok = false; break; }
    }
    if (s->n_bests > 0) ok = ok && td_sb_puts(&sb, "\n  ");
    ok = ok && td_sb_puts(&sb, "],\n  \"recent_music\": [");
    for (int i = 0; ok && i < s->n_recent; i++) {
        if (i > 0 && !td_sb_puts(&sb, ", ")) { ok = false; break; }
        if (!td_sb_put_json_str(&sb, s->recent_music[i])) { ok = false; break; }
    }
    ok = ok && td_sb_puts(&sb, "]\n}\n");
    if (!ok) {
        td_sb_free(&sb);
        return -1;
    }
    FILE *f = fopen(g_settings_path, "wb");
    if (!f) {
        td_sb_free(&sb);
        return -1;
    }
    size_t len = strlen(sb.buf);
    bool wok = fwrite(sb.buf, 1, len, f) == len;
    wok = (fclose(f) == 0) && wok;
    td_sb_free(&sb);
    return wok ? 0 : -1;
}

bool td_settings_record_level(td_settings *s, const char *name, const char *author,
                               double best) {
    if (best < 0) best = 0;
    if (best > 1) best = 1;
    for (int i = 0; i < s->n_bests; i++) {
        if (strcmp(s->bests[i].level_name, name) == 0 &&
            strcmp(s->bests[i].level_author, author) == 0) {
            if (best > s->bests[i].best) {
                s->bests[i].best = best;
                return true;
            }
            return false;
        }
    }
    if (s->n_bests < 128) {
        snprintf(s->bests[s->n_bests].level_name, 65, "%.64s", name);
        snprintf(s->bests[s->n_bests].level_author, 65, "%.64s", author);
        s->bests[s->n_bests].best = best;
        s->n_bests++;
        return true;
    }
    return false;
}

bool td_settings_record_nonstop(td_settings *s, double tiles) {
    if (tiles > s->nonstop_best) {
        s->nonstop_best = tiles;
        return true;
    }
    return false;
}

double td_settings_level_best(const td_settings *s, const char *name,
                              const char *author) {
    for (int i = 0; i < s->n_bests; i++)
        if (strcmp(s->bests[i].level_name, name) == 0 &&
            strcmp(s->bests[i].level_author, author) == 0)
            return s->bests[i].best;
    return 0;
}

void td_settings_add_recent_music(td_settings *s, const char *path) {
    if (!path[0]) return;
    for (int i = 0; i < s->n_recent; i++)
        if (strcmp(s->recent_music[i], path) == 0) return;
    int start = s->n_recent < TD_RECENT_MUSIC - 1 ? s->n_recent : TD_RECENT_MUSIC - 1;
    for (int i = start; i > 0; i--)
        memcpy(s->recent_music[i], s->recent_music[i - 1], 1024);
    snprintf(s->recent_music[0], 1024, "%.1023s", path);
    if (s->n_recent < TD_RECENT_MUSIC) s->n_recent++;
}

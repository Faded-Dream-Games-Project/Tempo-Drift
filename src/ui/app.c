// ui/app.c — screens, HUD and input routing
#include "ui/app.h"

#include "editor/editor.h"
#include "game/nonstop.h"
#include "render/theme.h"
#include "render/world_render.h"
#include "ui/filebrowser.h"

#include <dirent.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>

// --- helpers ---------------------------------------------------------------

// Scans dir for files with the given extensions, appending to list.
static int scan_dir(const char *dir, char out[][512], int max, int offset,
                    const char *const *exts) {
    DIR *d = opendir(dir);
    if (!d) return offset;
    struct dirent *e;
    int n = offset;
    while ((e = readdir(d)) != NULL && n < max) {
        if (e->d_name[0] == '.') continue;
        bool ok = !exts;
        for (int i = 0; !ok && exts[i]; i++) {
            size_t le = strlen(exts[i]);
            if (strlen(e->d_name) > le &&
                strcmp(e->d_name + strlen(e->d_name) - le, exts[i]) == 0)
                ok = true;
        }
        if (!ok) continue;
        snprintf(out[n], 512, "%s/%s", dir, e->d_name);
        n++;
    }
    closedir(d);
    return n;
}

static const char *level_exts[] = {".json", NULL};
static const char *music_exts[] = {".wav", ".mp3", ".ogg", ".flac", NULL};

void td_app_scan_levels(td_app *app) {
    app->n_levels = scan_dir("levels/campaign", app->levels, 64, 0,
                             (const char *const *)level_exts);
    app->n_user_levels = scan_dir("levels/user", app->user_levels, 64, 0,
                                   (const char *const *)level_exts);
    if (app->sel_level >= app->n_levels + app->n_user_levels)
        app->sel_level = 0;
}

void td_app_init(td_app *app) {
    memset(app, 0, sizeof *app);
    td_settings_load(&app->settings);
    td_audio_set_volumes(app->settings.master_volume, app->settings.music_volume);
    td_app_scan_levels(app);
    app->state = TD_APP_TITLE;
}

void td_app_shutdown(td_app *app) {
    td_play_free(&app->play);
    td_nonstop_free(app->nonstop);
    free(app->nonstop);
    app->nonstop = NULL;
    if (app->editor) td_editor_free(app->editor);
    free(app->editor);
    app->editor = NULL;
    free(app->browser);
    app->browser = NULL;
    td_settings_save(&app->settings);
    td_audio_shutdown();
}

void td_app_show_dialog(td_app *app, const char *title, const char *msg) {
    app->dialog_open = true;
    snprintf(app->dialog_title, sizeof app->dialog_title, "%s", title);
    snprintf(app->dialog_msg, sizeof app->dialog_msg, "%s", msg);
}

void td_app_open_browser(td_app *app, td_browse_purpose why, const char *start_dir,
                         const char *title) {
    if (!app->browser) {
        app->browser = calloc(1, sizeof(td_browser));
        if (!app->browser) return;
    }
    const char *const *exts = NULL;
    if (why == TD_BROWSE_NONSTOP_MUSIC || why == TD_BROWSE_MISSING_LEVEL_MUSIC ||
        why == TD_BROWSE_EDITOR_ATTACH_MUSIC)
        exts = music_exts;
    else if (why == TD_BROWSE_EDITOR_OPEN || why == TD_BROWSE_EDITOR_SAVE ||
             why == TD_BROWSE_IMPORT_LEVEL)
        exts = level_exts;
    td_browser_open(app->browser, start_dir, title, exts);
    app->browse_purpose = why;
    app->browser_open = true;
}

// --- drag & drop ------------------------------------------------------------

static void handle_dropped_files(td_app *app) {
    if (!IsFileDropped()) return;
    FilePathList dropped = LoadDroppedFiles();
    const char *path = dropped.count > 0 ? dropped.paths[0] : NULL;
    if (path) {
        bool is_music = false;
        for (int i = 0; music_exts[i]; i++) {
            size_t lp = strlen(path), le = strlen(music_exts[i]);
            if (lp > le && strcmp(path + lp - le, music_exts[i]) == 0)
                is_music = true;
        }
        bool is_level = false;
        {
            size_t lp = strlen(path);
            if (lp > 5 && strcmp(path + lp - 5, ".json") == 0) is_level = true;
        }
        if (is_music) {
            char err[256];
            td_track t;
            if (app->state == TD_APP_PLAY && app->play.needs_music) {
                if (td_track_load(&t, path, err, sizeof err)) {
                    bool match = false;
                    td_play_set_music_file(&app->play, path, &match);
                    if (!match)
                        td_app_show_dialog(app, "Track loaded",
                                           "Loaded, but this file differs from the "
                                           "track the level was built for.");
                } else {
                    td_app_show_dialog(app, "Cannot load audio", err);
                }
            } else if (app->state == TD_APP_NONSTOP || app->state == TD_APP_NONSTOP_RUN) {
                if (td_track_load(&t, path, err, sizeof err)) {
                    td_app_start_nonstop(app, &t);
                } else {
                    td_app_show_dialog(app, "Cannot load audio", err);
                }
            } else if (app->state == TD_APP_EDITOR) {
                if (app->editor) td_editor_attach_music(app->editor, path);
            } else {
                td_app_show_dialog(app, "Dropped audio file",
                                   "Drop music while in Non-Stop, in a run or in "
                                   "the editor to use it.");
            }
        } else if (is_level) {
            if (app->state == TD_APP_EDITOR && app->editor) {
                td_editor_load_file(app->editor, path);
            } else {
                td_app_start_level(app, path);
            }
        } else {
            td_app_show_dialog(app, "Unsupported file",
                               "Supported: .wav .mp3 .ogg .flac .json");
        }
    }
    UnloadDroppedFiles(dropped);
}

// --- runs -------------------------------------------------------------------

void td_app_start_level(td_app *app, const char *path) {
    char err[256];
    td_play_free(&app->play);
    if (!td_play_load(&app->play, path, err, sizeof err)) {
        td_app_show_dialog(app, "Cannot load level", err);
        return;
    }
    app->state = TD_APP_PLAY;
    int found = td_play_find_music(&app->play, "assets/music");
    if (found < 0 && app->play.needs_music) {
        char msg[400];
        snprintf(msg, sizeof msg,
                 "This level was built for \"%s\" by %s.\n"
                 "The game could not find the file. Load it from your disk,\n"
                 "or drop the file into the window at any time.",
                 app->play.level->music_title, app->play.level->music_artist);
        td_app_show_dialog(app, "Missing track", msg);
    } else if (found == 0) {
        td_app_show_dialog(app, "Different track",
                           "Playing your file, but its hash differs from the one "
                           "the level was built for.");
    }
    td_play_start(&app->play);
}

void td_app_start_nonstop(td_app *app, td_track *track) {
    td_nonstop_free(app->nonstop);
    free(app->nonstop);
    app->nonstop = calloc(1, sizeof(td_nonstop));
    if (!app->nonstop) return;
    td_nonstop_start(app->nonstop, track);
    app->state = TD_APP_NONSTOP_RUN;
}

// --- input -------------------------------------------------------------------

static bool touch_was_down = false;

static bool jump_input_held(void) {
    return IsKeyDown(KEY_SPACE) || IsKeyDown(KEY_UP) || IsKeyDown(KEY_W) ||
           IsMouseButtonDown(MOUSE_LEFT_BUTTON) ||
           GetTouchPointCount() > 0;
}

static bool jump_input_pressed(void) {
    return IsKeyPressed(KEY_SPACE) || IsKeyPressed(KEY_UP) || IsKeyPressed(KEY_W) ||
           IsMouseButtonPressed(MOUSE_LEFT_BUTTON) ||
           (GetTouchPointCount() > 0 && !touch_was_down);
}

// --- per-state update ---------------------------------------------------------

static void update_title(td_app *app) {
    bool any = false;
    while (GetKeyPressed() != 0) any = true; // drains the key queue
    if (any || IsMouseButtonPressed(MOUSE_LEFT_BUTTON) ||
        GetTouchPointCount() > 0) {
        app->state = TD_APP_MENU;
        td_sfx_play(TD_SFX_CLICK);
    }
}

static void update_menu(td_app *app, int w, int h) {
    (void)w;
    (void)h;
    if (IsKeyPressed(KEY_ESCAPE)) app->state = TD_APP_TITLE;
}

static void update_levels(td_app *app) {
    int total = app->n_levels + app->n_user_levels;
    if (IsKeyPressed(KEY_DOWN)) {
        app->sel_level = (app->sel_level + 1) % (total > 0 ? total : 1);
        td_sfx_play(TD_SFX_CLICK);
    }
    if (IsKeyPressed(KEY_UP)) {
        app->sel_level = (app->sel_level - 1 + total) % (total > 0 ? total : 1);
        td_sfx_play(TD_SFX_CLICK);
    }
    if (IsKeyPressed(KEY_ESCAPE)) app->state = TD_APP_MENU;
}

static void update_play(td_app *app, double dt) {
    td_play *p = &app->play;

    if (p->needs_music && p->state == TD_PLAY_RUN) {
        // waiting for the player to provide the level's track
        return;
    }

    if (IsKeyPressed(KEY_ESCAPE)) {
        // ESC pauses and unpauses; during the completion screen it leaves
        app->paused = !app->paused;
        td_sfx_play(TD_SFX_CLICK);
        if (app->paused && p->track.valid && p->track.playable)
            td_track_pause(&p->track, true);
        else if (!app->paused && p->track.valid && p->track.playable)
            td_track_pause(&p->track, false);
    }
    if (IsKeyPressed(KEY_R) && p->state != TD_PLAY_FINISHED) {
        td_play_start(p);
    }

    if (app->paused) return;

    if (jump_input_pressed()) td_world_press_jump(&p->world);
    unsigned ev = td_play_update(p, jump_input_held(), dt);
    if (ev & TD_EV_JUMP) td_sfx_play(TD_SFX_JUMP);
    if (ev & TD_EV_PAD) td_sfx_play(TD_SFX_PAD);
    if (ev & TD_EV_CHECKPOINT) td_sfx_play(TD_SFX_CHECKPOINT);
    if (ev & TD_EV_SPEED) td_sfx_play(TD_SFX_WHOOSH);
    if (ev & TD_EV_DEATH) td_sfx_play(TD_SFX_DEATH);
    if (ev & TD_EV_FINISH) {
        td_sfx_play(TD_SFX_FINISH);
        bool improved = td_settings_record_level(
            &app->settings, p->level->name, p->level->author, 1.0);
        td_settings_add_recent_music(&app->settings, p->track.path);
        (void)improved;
    }
    // record best progress continuously
    if (p->state == TD_PLAY_DEAD) {
        td_settings_record_level(&app->settings, p->level->name, p->level->author,
                                 p->best_run_pct);
    }
}

static void update_nonstop_run(td_app *app, double dt) {
    td_nonstop *ns = app->nonstop;
    if (!ns) {
        app->state = TD_APP_MENU;
        return;
    }
    if (ns->state == TD_NS_DEAD) {
        bool improved = td_settings_record_nonstop(&app->settings, ns->score);
        if (improved) td_settings_save(&app->settings);
        bool retry = IsKeyPressed(KEY_R) || app->nonstop_retry;
        app->nonstop_retry = false;
        if (retry) {
            // reload the track from disk: td_nonstop_free unloads the stream
            char track_path[1024];
            snprintf(track_path, sizeof track_path, "%s", ns->track.path);
            bool had_track = ns->track.valid && track_path[0];
            td_nonstop_free(ns);
            free(app->nonstop);
            app->nonstop = calloc(1, sizeof(td_nonstop));
            td_track t;
            char terr[256];
            bool ok = had_track && td_track_load(&t, track_path, terr, sizeof terr);
            td_nonstop_start(app->nonstop, ok ? &t : NULL);
        } else if (IsKeyPressed(KEY_ESCAPE)) {
            app->state = TD_APP_NONSTOP;
        }
        return;
    }
    if (IsKeyPressed(KEY_ESCAPE)) {
        td_settings_record_nonstop(&app->settings, ns->score);
        td_settings_save(&app->settings);
        app->state = TD_APP_NONSTOP;
        return;
    }
    if (jump_input_pressed()) td_world_press_jump(&ns->world);
    unsigned ev = td_nonstop_update(ns, jump_input_held(), dt);
    if (ev & TD_EV_JUMP) td_sfx_play(TD_SFX_JUMP);
    if (ev & TD_EV_PAD) td_sfx_play(TD_SFX_PAD);
    if (ev & TD_EV_SPEED) td_sfx_play(TD_SFX_WHOOSH);
    if (ev & TD_EV_DEATH) td_sfx_play(TD_SFX_DEATH);
}

static void update_settings(td_app *app) {
    if (IsKeyPressed(KEY_ESCAPE)) app->state = TD_APP_MENU;
    (void)app;
}

void td_app_update(td_app *app, double dt) {
    app->time += dt;
    handle_dropped_files(app);

    if (app->browser_open) {
        bool done = td_browser_ui(app->browser, GetScreenWidth(), GetScreenHeight());
        if (done) td_app_close_browser(app, app->browser->result[0] != '\0');
        return; // modal
    }
    if (app->dialog_open) {
        if (IsKeyPressed(KEY_ESCAPE) || IsKeyPressed(KEY_ENTER) ||
            IsKeyPressed(KEY_SPACE) || IsMouseButtonPressed(MOUSE_LEFT_BUTTON)) {
            // pressing the dialog away should not also trigger a jump
            app->dialog_open = false;
            touch_was_down = GetTouchPointCount() > 0;
        }
        return;
    }

    // global quit: Ctrl+Q from anywhere
    if (IsKeyDown(KEY_LEFT_CONTROL) && IsKeyPressed(KEY_Q)) app->quit = true;

    switch (app->state) {
    case TD_APP_TITLE: update_title(app); break;
    case TD_APP_MENU: update_menu(app, GetScreenWidth(), GetScreenHeight()); break;
    case TD_APP_LEVELS: update_levels(app); break;
    case TD_APP_PLAY: update_play(app, dt); break;
    case TD_APP_NONSTOP_RUN: update_nonstop_run(app, dt); break;
    case TD_APP_SETTINGS: update_settings(app); break;
    case TD_APP_NONSTOP: {
        if (IsKeyPressed(KEY_ESCAPE)) app->state = TD_APP_MENU;
        break;
    }
    case TD_APP_EDITOR: {
        td_editor *ed = app->editor;
        if (!ed) {
            app->editor = calloc(1, sizeof(td_editor));
            if (!app->editor) {
                app->state = TD_APP_MENU;
                break;
            }
            td_editor_new(app->editor);
            ed = app->editor;
        }
        td_editor_update(ed, app, dt);
        if (ed->quit) {
            ed->quit = false;
            app->state = TD_APP_MENU;
        }
        if (ed->request == TD_ED_REQ_PLAYTEST) {
            ed->request = TD_ED_REQ_NONE;
            // build the playtest run from the current editor state
            char *json = td_level_to_json(ed->lvl);
            char err[256];
            td_level *clone = json ? td_level_parse(json, err, sizeof err) : NULL;
            free(json);
            if (!clone) {
                snprintf(ed->status, sizeof ed->status, "playtest: %s", err);
            } else {
                td_play_free(&app->play);
                td_play_load_level(&app->play, clone);
                app->play.from_editor = true;
                td_play_start_at(&app->play, ed->playtest_x);
                app->state = TD_APP_PLAY;
            }
        }
        break;
    }
    }
    touch_was_down = GetTouchPointCount() > 0;
}

void td_app_close_browser(td_app *app, bool accept) {
    char result[1024];
    snprintf(result, sizeof result, "%s", app->browser->result);
    app->browser_open = false;
    td_browse_purpose why = app->browse_purpose;
    app->browse_purpose = TD_BROWSE_NONE;
    if (!accept) return;

    switch (why) {
    case TD_BROWSE_NONSTOP_MUSIC: {
        char err[256];
        td_track t;
        if (td_track_load(&t, result, err, sizeof err)) {
            td_settings_add_recent_music(&app->settings, result);
            td_app_start_nonstop(app, &t);
        } else {
            snprintf(app->nonstop_music_err, sizeof app->nonstop_music_err, "%s", err);
        }
        break;
    }
    case TD_BROWSE_MISSING_LEVEL_MUSIC: {
        bool match = false;
        if (td_play_set_music_file(&app->play, result, &match)) {
            td_play_start(&app->play);
            if (!match)
                td_app_show_dialog(app, "Different track",
                                   "Playing your file, but its hash differs from the "
                                   "one the level was built for.");
        }
        break;
    }
    case TD_BROWSE_EDITOR_OPEN:
    case TD_BROWSE_IMPORT_LEVEL:
        if (app->editor) td_editor_load_file(app->editor, result);
        break;
    case TD_BROWSE_EDITOR_SAVE:
        if (app->editor) td_editor_save_file(app->editor, result);
        break;
    case TD_BROWSE_EDITOR_ATTACH_MUSIC:
        if (app->editor) td_editor_attach_music(app->editor, result);
        break;
    default:
        break;
    }
}

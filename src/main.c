// main.c — entry point, window, fixed frame loop, CLI flags
//
// Usage: tempo_drift [--level <file.json>] [--smoke [prefix]] [--fullscreen] [--help]
#include "core/log.h"
#include "ui/app.h"

#include "raylib.h"
#include <dirent.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h> // rename() fallback

// Headless smoke run: drives the app through scripted states, takes
// screenshots and exits 0. Used by `make smoke` and CI to verify the
// game really runs end to end on this machine.
static void run_smoke(td_app *app, const char *prefix);

int main(int argc, char **argv) {
    const char *level_arg = NULL;
    const char *smoke_prefix = NULL;
    bool fullscreen = false;

    for (int i = 1; i < argc; i++) {
        if (strcmp(argv[i], "--level") == 0 && i + 1 < argc) level_arg = argv[++i];
        else if (strcmp(argv[i], "--smoke") == 0)
            smoke_prefix = (i + 1 < argc && argv[i + 1][0] != '-') ? argv[++i] : "build/smoke";
        else if (strcmp(argv[i], "--fullscreen") == 0) fullscreen = true;
        else if (strcmp(argv[i], "--help") == 0) {
            printf("Tempo Drift %s\n"
                   "  --level <file.json>  start directly in a level\n"
                   "  --smoke [prefix]     scripted headless run + screenshots\n"
                   "  --fullscreen         start fullscreen\n",
                   TD_VERSION);
            return 0;
        }
    }

    td_log_set_level(TD_LOG_INFO);

    td_app app;
    td_app_init(&app);
    if (fullscreen || app.settings.fullscreen) ToggleFullscreen();

    SetConfigFlags(FLAG_WINDOW_RESIZABLE | FLAG_VSYNC_HINT);
    InitWindow(1280, 720, TD_NAME " " TD_VERSION);
    SetTargetFPS(60);

    if (!td_audio_init())
        TD_WARN("continuing without audio");
    td_audio_set_volumes(app.settings.master_volume, app.settings.music_volume);

    if (level_arg) {
        td_app_start_level(&app, level_arg);
    }

    if (smoke_prefix) {
        run_smoke(&app, smoke_prefix);
        td_app_shutdown(&app);
        CloseWindow();
        printf("smoke run OK (screenshots under %s-*.png)\n", smoke_prefix);
        return 0;
    }

    while (!app.quit && !WindowShouldClose()) {
        double dt = GetFrameTime();
        if (dt > 0.1) dt = 0.1; // clamp after stalls; the sim is clock-driven
        td_app_update(&app, dt);
        BeginDrawing();
        td_app_draw(&app);
        EndDrawing();
    }

    td_app_shutdown(&app);
    CloseWindow();
    return 0;
}

// --- scripted smoke run ---------------------------------------------------------

#include "editor/editor.h"
#include "game/nonstop.h"
#include "render/world_render.h"

// feeds synthetic input by calling the app the way a player would
static void smoke_frames(td_app *app, int n) {
    for (int i = 0; i < n; i++) {
        double dt = GetFrameTime();
        if (dt <= 0) dt = 1.0 / 60.0;
        if (dt > 0.1) dt = 0.1;
        td_app_update(app, dt);
        BeginDrawing();
        td_app_draw(app);
        EndDrawing();
    }
}

static void smoke_shot(const char *prefix, const char *tag) {
    char path[512];
    snprintf(path, sizeof path, "%s-%s.png", prefix, tag);
    char base[128];
    snprintf(base, sizeof base, "smoke-%s.png", tag);
    // raylib's TakeScreenshot writes into the current directory using the
    // file name only; move it into place afterwards
    TakeScreenshot(base);
    if (rename(base, path) != 0)
        TD_WARN("could not move screenshot to %s", path);
    else
        TD_INFO("screenshot: %s", path);
}

static void run_smoke(td_app *app, const char *prefix) {
    TD_INFO("smoke: title");
    smoke_frames(app, 40);
    smoke_shot(prefix, "01-title");

    TD_INFO("smoke: menu");
    app->state = TD_APP_MENU;
    smoke_frames(app, 20);
    smoke_shot(prefix, "02-menu");

    TD_INFO("smoke: levels");
    app->state = TD_APP_LEVELS;
    td_app_scan_levels(app);
    smoke_frames(app, 20);
    smoke_shot(prefix, "03-levels");

    if (app->n_levels > 0) {
        TD_INFO("smoke: play level 1 (%s)", app->levels[0]);
        td_app_start_level(app, app->levels[0]);
        app->dialog_open = false; // auto-dismiss any missing-track notice
        // let the run play for a few seconds
        smoke_frames(app, 240);
        smoke_shot(prefix, "04-play");
        // let it run longer (auto-restart on deaths is fine)
        smoke_frames(app, 300);
        smoke_shot(prefix, "05-play-late");
    }

    TD_INFO("smoke: nonstop (bundled track if present)");
    {
        // scan for any audio file in assets/music
        DIR *d = opendir("assets/music");
        char track_path[512] = {0};
        if (d) {
            struct dirent *e;
            while ((e = readdir(d)) != NULL) {
                size_t len = strlen(e->d_name);
                if (len > 4 &&
                    (strcmp(e->d_name + len - 4, ".wav") == 0 ||
                     strcmp(e->d_name + len - 4, ".ogg") == 0 ||
                     (len > 5 && strcmp(e->d_name + len - 5, ".flac") == 0))) {
                    snprintf(track_path, sizeof track_path, "assets/music/%s",
                             e->d_name);
                    break;
                }
            }
            closedir(d);
        }
        td_track track;
        char err[256];
        bool have = track_path[0] && td_track_load(&track, track_path, err, sizeof err);
        td_app_start_nonstop(app, have ? &track : NULL);
        smoke_frames(app, 240);
        smoke_shot(prefix, "06-nonstop");
        smoke_frames(app, 200);
        smoke_shot(prefix, "07-nonstop-late");
    }

    TD_INFO("smoke: editor");
    app->state = TD_APP_EDITOR;
    smoke_frames(app, 40);
    if (app->editor) {
        // place a couple of objects so the canvas is not empty
        app->editor->cam_x = 12 * TD_TILE;
        smoke_frames(app, 20);
        smoke_shot(prefix, "08-editor");
    }
    TD_INFO("smoke: done");
}

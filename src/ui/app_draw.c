// ui/app_draw.c — all screen rendering + in-game HUD
#include "ui/app.h"

#include "editor/editor.h"
#include "game/nonstop.h"
#include "render/theme.h"
#include "render/world_render.h"
#include "ui/filebrowser.h"

#include <dirent.h>
#include <math.h>
#include <stdio.h>
#include <string.h>
#include <sys/stat.h>

// animated background shared by menus: drifting bars + grid
static void draw_menu_bg(td_app *app, int w, int h) {
    DrawRectangle(0, 0, w, h, TD_BG);
    double t = app->time;
    for (int i = 0; i < 18; i++) {
        float x = fmodf((float)i * 173.0f - (float)t * (12 + (i % 5) * 9), w + 200) - 100;
        float bh = 60 + (i * 97) % 220;
        float y = h - bh - ((i * 53) % 160);
        DrawRectangleRounded((Rectangle){x, y, 34, bh}, 0.3f, 4,
                             td_fade(TD_GRID, 0.9f));
    }
    for (int i = 0; i < 40; i++) {
        float x = fmodf((float)i * 91.0f - (float)t * 24.0f, w + 40) - 20;
        float y = (float)((i * 173) % (h - 80)) + 40;
        DrawCircle((int)x, (int)y, 2, td_fade(TD_GROUND_HI, 0.7f));
    }
}

static void draw_title_screen(td_app *app, int w, int h) {
    draw_menu_bg(app, w, h);

    // big drifting title with layered echo
    const char *title = "TEMPO DRIFT";
    int size = (int)(w * 0.085f);
    if (size > 110) size = 110;
    int tw = MeasureText(title, size);
    int x = w / 2 - tw / 2;
    int y = h / 2 - size - 30;
    float t = (float)app->time;
    for (int i = 3; i >= 1; i--) {
        Color c = i == 1 ? TD_TEXT : td_fade(TD_ACCENT, 0.12f * (4 - i));
        DrawText(title, x + (int)(sinf(t * 1.2f + i) * 6), y + i * 8, size, c);
    }
    // underline pulse (like a beat)
    float beat = fmodf((float)app->time, 0.5f);
    float pulse = beat < 0.1f ? 1.0f - beat * 10 : 0;
    DrawRectangle(w / 2 - tw / 2, y + size + 14, tw, 4,
                  td_fade(TD_ACCENT, 0.45f + pulse * 0.5f));

    if (fmodf((float)app->time, 1.2f) < 0.7f)
        td_text("press any key / tap", w / 2 - 120, y + size + 48, 22, TD_TEXT_DIM);
    td_text("a free open-source rhythm platformer", w / 2 - 208, y + size + 86, 18,
            TD_TEXT_DIM);
}

static bool menu_button(int x, int y, int w, const char *label, bool hot, bool *any) {
    Rectangle r = {(float)x, (float)y, (float)w, 54};
    bool pressed = td_button(r, label, hot, NULL);
    if (pressed) *any = true;
    return pressed;
}

static void draw_menu_screen(td_app *app, int w, int h) {
    draw_menu_bg(app, w, h);
    td_text("TEMPO DRIFT", 40, 42, 34, TD_TEXT);
    td_text("main menu", 42, 82, 16, TD_TEXT_DIM);

    int bw = (int)(w * 0.4f);
    if (bw > 420) bw = 420;
    if (bw < 260) bw = 260;
    int bx = w / 2 - bw / 2;
    int y = h / 2 - 140;
    bool clicked = false;

    if (menu_button(bx, y, bw, "PLATFORM MODE", false, &clicked)) {
        app->state = TD_APP_LEVELS;
        td_app_scan_levels(app);
    }
    y += 66;
    if (menu_button(bx, y, bw, "NON-STOP MODE", false, &clicked)) {
        app->state = TD_APP_NONSTOP;
    }
    y += 66;
    if (menu_button(bx, y, bw, "LEVEL EDITOR", false, &clicked)) {
        app->state = TD_APP_EDITOR;
    }
    y += 66;
    if (menu_button(bx, y, bw, "SETTINGS", false, &clicked)) {
        app->state = TD_APP_SETTINGS;
    }
    y += 66;
    if (menu_button(bx, y, bw, "QUIT", false, &clicked)) {
        app->quit = true;
    }
    if (clicked) td_sfx_play(TD_SFX_CLICK);
}

static void draw_levels_screen(td_app *app, int w, int h) {
    draw_menu_bg(app, w, h);
    td_text("PLATFORM MODE", 40, 42, 34, TD_TEXT);
    td_text("choose a level - arrow keys + enter, click to play", 42, 82, 16,
            TD_TEXT_DIM);

    int bx = w / 2 - 330;
    int y = 130;
    if (bx < 10) bx = 10;
    Vector2 m = GetMousePosition();
    bool hover_any = false;

    for (int i = 0; i < app->n_levels + app->n_user_levels; i++) {
        const char *path = i < app->n_levels ? app->levels[i]
                                             : app->user_levels[i - app->n_levels];
        char err[256];
        td_level *lvl = td_level_load_file(path, err, sizeof err);
        Rectangle r = {(float)bx, (float)y, 660, 52};
        bool hover = CheckCollisionPointRec(m, r);
        bool sel = (i == app->sel_level);
        DrawRectangleRec(r, hover || sel ? TD_UI_HOVER : TD_UI_BG);
        if (sel) DrawRectangleLinesEx(r, 1.5f, TD_ACCENT);
        else DrawRectangleLinesEx(r, 1.0f, TD_UI_EDGE);

        if (lvl) {
            char line[256];
            double best = td_settings_level_best(&app->settings, lvl->name,
                                                  lvl->author);
            snprintf(line, sizeof line, "%s  by %s", lvl->name, lvl->author);
            td_text(line, (int)r.x + 14, (int)r.y + 6, 20, TD_TEXT);
            char sub[160];
            if (best >= 1.0) snprintf(sub, sizeof sub, "CLEARED - best 100%%");
            else if (best > 0) snprintf(sub, sizeof sub, "best run %d%%", (int)(best * 100));
            else snprintf(sub, sizeof sub, "%d objects", lvl->n_objs);
            td_text(sub, (int)r.x + 16, (int)r.y + 30, 14, TD_TEXT_DIM);
            // difficulty dots
            for (int d = 0; d < 5; d++)
                DrawCircle((int)(r.x + r.width - 90 + d * 16), (int)(r.y + 26), 5,
                           d < lvl->difficulty ? TD_SPIKE : td_fade(TD_UI_EDGE, 0.7f));
            td_level_free(lvl);
        } else {
            td_text("(invalid level)", (int)r.x + 14, (int)r.y + 16, 18, TD_SPIKE);
        }

        if (hover && IsMouseButtonPressed(MOUSE_LEFT_BUTTON)) {
            app->sel_level = i;
            hover_any = true;
            td_app_start_level(app, path);
            return;
        }
        y += 58;
        if (y > h - 80) break;
    }
    if (app->n_levels + app->n_user_levels == 0)
        td_text("no levels found in levels/campaign - add some .json files", bx,
                y + 20, 18, TD_TEXT_DIM);

    (void)hover_any;
    td_text("ESC back", 40, h - 40, 16, TD_TEXT_DIM);
}

static void draw_nonstop_screen(td_app *app, int w, int h) {
    draw_menu_bg(app, w, h);
    td_text("NON-STOP MODE", 40, 42, 34, TD_TEXT);
    td_text("endless run that keeps speeding up - pick your soundtrack", 42, 82, 16,
            TD_TEXT_DIM);

    int bx = w / 2 - 330;
    if (bx < 10) bx = 10;
    int y = 150;
    Vector2 m = GetMousePosition();

    // bundled tracks
    static char tracks[32][512];
    static int n_tracks = -1;
    if (n_tracks < 0) {
        n_tracks = 0;
        const char *exts[] = {".wav", ".mp3", ".ogg", ".flac", NULL};
        // reuse scan: minimal local implementation
        DIR *d = opendir("assets/music");
        if (d) {
            struct dirent *e;
            while ((e = readdir(d)) != NULL && n_tracks < 32) {
                if (e->d_name[0] == '.') continue;
                size_t len = strlen(e->d_name);
                bool ok = false;
                for (int i = 0; exts[i]; i++) {
                    size_t le = strlen(exts[i]);
                    if (len > le && strcmp(e->d_name + len - le, exts[i]) == 0)
                        ok = true;
                }
                if (!ok) continue;
                snprintf(tracks[n_tracks], 512, "assets/music/%s", e->d_name);
                n_tracks++;
            }
            closedir(d);
        }
    }

    td_text("bundled tracks", bx, y, 18, TD_TEXT_DIM);
    y += 26;
    for (int i = 0; i < n_tracks; i++) {
        Rectangle r = {(float)bx, (float)y, 660, 46};
        bool hover = CheckCollisionPointRec(m, r);
        DrawRectangleRec(r, hover ? TD_UI_HOVER : TD_UI_BG);
        DrawRectangleLinesEx(r, 1.0f, TD_UI_EDGE);
        const char *base = strrchr(tracks[i], '/') + 1;
        td_text(base, (int)r.x + 14, (int)r.y + 12, 18, TD_TEXT);
        if (hover && IsMouseButtonPressed(MOUSE_LEFT_BUTTON)) {
            char err[256];
            td_track t;
            if (td_track_load(&t, tracks[i], err, sizeof err)) {
                td_app_start_nonstop(app, &t);
                return;
            }
        }
        y += 52;
    }

    // own file + recent
    Rectangle own = {(float)bx, (float)y + 6, 320, 46};
    if (td_button(own, "LOAD MY OWN TRACK...", false, NULL)) {
        td_app_open_browser(app, TD_BROWSE_NONSTOP_MUSIC, NULL, "Pick a track");
    }
    Rectangle silent = {(float)bx + 340, (float)y + 6, 320, 46};
    if (td_button(silent, "RUN WITHOUT MUSIC", false, NULL)) {
        td_app_start_nonstop(app, NULL);
    }
    y += 66;
    if (app->settings.n_recent > 0) {
        td_text("recent tracks", bx, y, 18, TD_TEXT_DIM);
        y += 24;
        for (int i = 0; i < app->settings.n_recent && i < 5; i++) {
            Rectangle r = {(float)bx, (float)y, 660, 40};
            bool hover = CheckCollisionPointRec(m, r);
            DrawRectangleRec(r, hover ? TD_UI_HOVER : td_fade(TD_UI_BG, 0.6f));
            const char *base = strrchr(app->settings.recent_music[i], '/');
            base = base ? base + 1 : app->settings.recent_music[i];
            td_text(base, (int)r.x + 12, (int)r.y + 10, 16, TD_TEXT_DIM);
            if (hover && IsMouseButtonPressed(MOUSE_LEFT_BUTTON)) {
                char err[256];
                td_track t;
                if (td_track_load(&t, app->settings.recent_music[i], err, sizeof err)) {
                    td_app_start_nonstop(app, &t);
                    return;
                }
            }
            y += 44;
        }
    }
    if (app->nonstop_music_err[0])
        td_text(app->nonstop_music_err, bx, h - 76, 16, TD_SPIKE);
    td_text("ESC back - drop an audio file into the window at any time", 40, h - 40,
            16, TD_TEXT_DIM);
}

static void draw_settings_screen(td_app *app, int w, int h) {
    draw_menu_bg(app, w, h);
    td_text("SETTINGS", 40, 42, 34, TD_TEXT);
    int bx = w / 2 - 300;
    if (bx < 10) bx = 10;
    int y = 150;

    td_text("master volume", bx, y, 20, TD_TEXT);
    td_text("music volume", bx, y + 64, 20, TD_TEXT);

    // horizontal sliders
    Rectangle r1 = {(float)bx + 220, (float)y - 4, 260, 26};
    Rectangle r2 = {(float)bx + 220, (float)y + 60, 260, 26};
    static bool drag1 = false, drag2 = false;
    Vector2 m = GetMousePosition();
    bool in1 = CheckCollisionPointRec(m, r1);
    bool in2 = CheckCollisionPointRec(m, r2);
    if (IsMouseButtonPressed(MOUSE_LEFT_BUTTON)) {
        drag1 = in1;
        drag2 = in2;
    }
    if (!IsMouseButtonDown(MOUSE_LEFT_BUTTON)) drag1 = drag2 = false;
    if (drag1) {
        app->settings.master_volume = (m.x - r1.x) / r1.width;
        if (app->settings.master_volume < 0) app->settings.master_volume = 0;
        if (app->settings.master_volume > 1) app->settings.master_volume = 1;
        td_audio_set_volumes(app->settings.master_volume, app->settings.music_volume);
    }
    if (drag2) {
        app->settings.music_volume = (m.x - r2.x) / r2.width;
        if (app->settings.music_volume < 0) app->settings.music_volume = 0;
        if (app->settings.music_volume > 1) app->settings.music_volume = 1;
        td_audio_set_volumes(app->settings.master_volume, app->settings.music_volume);
    }
    DrawRectangleRec(r1, TD_GRID_DIM);
    DrawRectangle((int)r1.x, (int)r1.y, (int)(r1.width * app->settings.master_volume),
                  (int)r1.height, TD_ACCENT);
    DrawRectangleRec(r2, TD_GRID_DIM);
    DrawRectangle((int)r2.x, (int)r2.y, (int)(r2.width * app->settings.music_volume),
                  (int)r2.height, TD_PORTAL);
    char lab[32];
    snprintf(lab, sizeof lab, "%d%%", (int)(app->settings.master_volume * 100));
    td_text(lab, (int)r1.x + r1.width + 12, y, 20, TD_TEXT_DIM);
    snprintf(lab, sizeof lab, "%d%%", (int)(app->settings.music_volume * 100));
    td_text(lab, (int)r2.x + r2.width + 12, y + 64, 20, TD_TEXT_DIM);

    y += 130;
    Rectangle fs = {(float)bx, (float)y, 340, 44};
    if (td_button(fs, app->settings.fullscreen ? "fullscreen: ON" : "fullscreen: OFF",
                  false, NULL)) {
        ToggleFullscreen();
        app->settings.fullscreen = !app->settings.fullscreen;
    }
    Rectangle fps = {(float)bx + 360, (float)y, 340, 44};
    if (td_button(fps, app->settings.show_fps ? "show fps: ON" : "show fps: OFF",
                  false, NULL)) {
        app->settings.show_fps = !app->settings.show_fps;
    }

    y += 80;
    char best[128];
    snprintf(best, sizeof best, "non-stop best: %d tiles",
             (int)app->settings.nonstop_best);
    td_text(best, bx, y, 22, TD_TEXT);

    td_text("settings are saved to disk on exit - ESC back", 40, h - 40, 16,
            TD_TEXT_DIM);
    if (IsKeyPressed(KEY_ESCAPE)) {
        td_settings_save(&app->settings);
        app->state = TD_APP_MENU;
    }
}

// --- in-run HUD ----------------------------------------------------------------

static void draw_play_hud(td_app *app, td_play *p, int w, int h) {
    // top bar: level info + progress + stats
    DrawRectangle(0, 0, w, 46, td_fade(TD_UI_BG, 0.75f));
    char line[192];
    snprintf(line, sizeof line, "%s  -  %s", p->level->name, p->level->author);
    td_text(line, 14, 12, 18, TD_TEXT);

    float prog = td_world_progress(&p->world);
    Rectangle pb = {(float)w / 2 - 200, 18, 400, 10};
    DrawRectangleRec(pb, TD_GRID_DIM);
    DrawRectangle((int)pb.x, (int)pb.y, (int)(pb.width * prog), (int)pb.height,
                  TD_ACCENT);
    char pc[32];
    snprintf(pc, sizeof pc, "%d%%", (int)(prog * 100));
    td_text(pc, (int)pb.x + pb.width + 10, 12, 18, TD_TEXT_DIM);

    char stats[96];
    snprintf(stats, sizeof stats, "attempt %d   jumps %d   %.1fs", p->attempts,
             p->world.player.jumps, p->world.time);
    int sw = td_text_width(stats, 16);
    td_text(stats, w - sw - 14, 14, 16, TD_TEXT_DIM);

    // needs-music prompt
    if (p->needs_music) {
        Rectangle r = {w / 2.0f - 290, h / 2.0f - 90, 580, 140};
        td_draw_panel(r);
        td_text("MISSING TRACK", (int)r.x + 20, (int)r.y + 14, 22, TD_PAD);
        char msg[420];
        snprintf(msg, sizeof msg,
                 "\"%s\" by %s\nDrop the file into this window, or:",
                 p->level->music_title, p->level->music_artist);
        td_text(msg, (int)r.x + 20, (int)r.y + 48, 18, TD_TEXT);
        Rectangle b = {r.x + 20, r.y + 96, 260, 34};
        if (td_button(b, "LOAD TRACK FROM DISK", false, NULL)) {
            td_app_open_browser(app, TD_BROWSE_MISSING_LEVEL_MUSIC, NULL,
                                "Find the track");
        }
        return;
    }

    // death overlay
    if (p->state == TD_PLAY_DEAD) {
        float a = p->death_timer * 2.4f;
        if (a > 0.55f) a = 0.55f;
        DrawRectangle(0, 0, w, h, td_fade(TD_SPIKE, a * 0.35f));
        char att[64];
        snprintf(att, sizeof att, "attempt %d", p->attempts + 1);
        td_text(att, w / 2 - td_text_width(att, 30) / 2, h / 2 - 20, 30, TD_TEXT);
    }

    // completion overlay
    if (p->state == TD_PLAY_FINISHED && p->finish_timer > 0.35f) {
        Rectangle r = {w / 2.0f - 260, h / 2.0f - 130, 520, 260};
        td_draw_panel(r);
        td_text("LEVEL COMPLETE", (int)r.x + 26, (int)r.y + 22, 30, TD_CHECK);
        char line1[96], line2[96];
        snprintf(line1, sizeof line1, "attempts %d   jumps %d", p->attempts,
                 p->world.player.jumps);
        snprintf(line2, sizeof line2, "time %.2fs", p->world.time);
        td_text(line1, (int)r.x + 26, (int)r.y + 84, 22, TD_TEXT);
        td_text(line2, (int)r.x + 26, (int)r.y + 118, 22, TD_TEXT);
        double best = td_settings_level_best(&app->settings, p->level->name,
                                             p->level->author);
        if (best >= 1.0)
            td_text("cleared - 100%", (int)r.x + 26, (int)r.y + 152, 20, TD_CHECK);

        Rectangle b1 = {r.x + 26, r.y + r.height - 60, 140, 40};
        Rectangle b2 = {r.x + 190, r.y + r.height - 60, 140, 40};
        Rectangle b3 = {r.x + 354, r.y + r.height - 60, 140, 40};
        if (td_button(b1, "REPLAY (R)", false, NULL) || IsKeyPressed(KEY_R)) {
            td_play_start(p);
        }
        if (td_button(b2, "NEXT", p->attempts > 0, NULL)) {
            // next bundled level in the list, if any
            td_app_scan_levels(app);
            for (int i = 0; i < app->n_levels; i++) {
                if (strcmp(app->levels[i], p->level_path) == 0 && i + 1 < app->n_levels) {
                    td_app_start_level(app, app->levels[i + 1]);
                    return;
                }
            }
            td_app_show_dialog(app, "No next level",
                               "That was the last bundled level.");
        }
        if (td_button(b3, p->from_editor ? "EDITOR (ESC)" : "MENU (ESC)", false,
                      NULL)) {
            if (p->from_editor) app->state = TD_APP_EDITOR;
            else app->state = TD_APP_MENU;
        }
    }

    // pause overlay
    if (app->paused) {
        DrawRectangle(0, 0, w, h, td_fade(BLACK, 0.55f));
        td_text("PAUSED", w / 2 - 70, h / 2 - 80, 34, TD_TEXT);
        Rectangle r1 = {w / 2.0f - 150, h / 2.0f - 10, 300, 44};
        Rectangle r2 = {w / 2.0f - 150, h / 2.0f + 46, 300, 44};
        if (td_button(r1, "RESUME (ESC)", true, NULL) || IsKeyPressed(KEY_ESCAPE)) {
            app->paused = false;
            if (p->track.valid && p->track.playable) td_track_pause(&p->track, false);
        }
        if (td_button(r2, "QUIT TO MENU", false, NULL)) {
            app->paused = false;
            if (p->from_editor) app->state = TD_APP_EDITOR;
            else app->state = TD_APP_MENU;
        }
    }
}

static void draw_nonstop_hud(td_app *app, td_nonstop *ns, int w, int h) {
    DrawRectangle(0, 0, w, 46, td_fade(TD_UI_BG, 0.75f));
    char line[128];
    snprintf(line, sizeof line, "NON-STOP - speed %.2gx", ns->world.speed_mult);
    td_text(line, 14, 12, 18, TD_TEXT);

    snprintf(line, sizeof line, "%d tiles   best %d", (int)ns->score,
              (int)app->settings.nonstop_best);
    int sw = td_text_width(line, 16);
    td_text(line, w - sw - 14, 14, 16, TD_TEXT_DIM);

    if (ns->state == TD_NS_DEAD) {
        Rectangle r = {w / 2.0f - 240, h / 2.0f - 110, 480, 220};
        td_draw_panel(r);
        td_text("RUN OVER", (int)r.x + 26, (int)r.y + 18, 30, TD_SPIKE);
        char s1[96], s2[96];
        snprintf(s1, sizeof s1, "score: %d tiles", (int)ns->score);
        bool is_best = ns->score >= app->settings.nonstop_best;
        snprintf(s2, sizeof s2, "%s", is_best ? "new best!" : "best: %d tiles");
        td_text(s1, (int)r.x + 26, (int)r.y + 70, 24, TD_TEXT);
        td_text(s2, (int)r.x + 26, (int)r.y + 106, 20,
                is_best ? TD_CHECK : TD_TEXT_DIM);
        Rectangle b1 = {r.x + 26, r.y + r.height - 60, 200, 40};
        Rectangle b2 = {r.x + 254, r.y + r.height - 60, 200, 40};
        if (td_button(b1, "RETRY (R)", true, NULL)) {
            app->nonstop_retry = true; // handled by update_nonstop_run
        }
        if (td_button(b2, "MENU (ESC)", false, NULL)) {
            app->state = TD_APP_NONSTOP;
        }
    }
}

void td_app_draw(td_app *app) {
    int w = GetScreenWidth();
    int h = GetScreenHeight();

    switch (app->state) {
    case TD_APP_TITLE:
        draw_title_screen(app, w, h);
        break;
    case TD_APP_MENU:
        draw_menu_screen(app, w, h);
        break;
    case TD_APP_LEVELS:
        draw_levels_screen(app, w, h);
        break;
    case TD_APP_NONSTOP:
        draw_nonstop_screen(app, w, h);
        break;
    case TD_APP_SETTINGS:
        draw_settings_screen(app, w, h);
        break;
    case TD_APP_PLAY: {
        td_play *p = &app->play;
        if (p->level) {
            td_rw_draw(&p->rw, &p->world, w, h, app->time);
            draw_play_hud(app, p, w, h);
        } else {
            ClearBackground(TD_BG);
            td_text("no level loaded", 40, 40, 20, TD_TEXT_DIM);
        }
        break;
    }
    case TD_APP_NONSTOP_RUN: {
        td_nonstop *ns = app->nonstop;
        if (ns) {
            td_rw_draw(&ns->rw, &ns->world, w, h, app->time);
            draw_nonstop_hud(app, ns, w, h);
        }
        break;
    }
    case TD_APP_EDITOR: {
        if (app->editor)
            td_editor_draw(app->editor, app);
        break;
    }
    }

    // modal dialog
    if (app->dialog_open) {
        DrawRectangle(0, 0, w, h, (Color){0, 0, 0, 150});
        int dw = 560, dh = 200;
        Rectangle r = {w / 2.0f - dw / 2, h / 2.0f - dh / 2, dw, dh};
        td_draw_panel(r);
        td_text(app->dialog_title, (int)r.x + 22, (int)r.y + 18, 24, TD_ACCENT);
        // message with simple line wrapping
        int y = (int)r.y + 58;
        char buf[512];
        snprintf(buf, sizeof buf, "%s", app->dialog_msg);
        char *line = buf;
        while (line && y < r.y + r.height - 30) {
            char *nl = strchr(line, '\n');
            if (nl) *nl = '\0';
            td_text(line, (int)r.x + 22, y, 18, TD_TEXT);
            y += 26;
            line = nl ? nl + 1 : NULL;
        }
        td_text("press any key", (int)r.x + 22, (int)(r.y + r.height - 30), 14,
                TD_TEXT_DIM);
    }

    if (app->settings.show_fps) DrawFPS(8, h - 26);
}

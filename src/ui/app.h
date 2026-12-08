// ui/app.h — central application state machine
#ifndef TD_APP_H
#define TD_APP_H

#include "audio/audio.h"
#include "core/td.h"
#include "game/play.h"
#include "game/settings.h"
#include "raylib.h"

// forward decls (kept out of the header to limit include weight)
struct td_nonstop;
struct td_editor;
struct td_browser;

typedef enum {
    TD_APP_TITLE,
    TD_APP_MENU,
    TD_APP_LEVELS,
    TD_APP_NONSTOP,
    TD_APP_SETTINGS,
    TD_APP_PLAY,
    TD_APP_NONSTOP_RUN,
    TD_APP_EDITOR,
} td_app_state;

// Why the file browser was opened.
typedef enum {
    TD_BROWSE_NONE,
    TD_BROWSE_NONSTOP_MUSIC,
    TD_BROWSE_MISSING_LEVEL_MUSIC,
    TD_BROWSE_EDITOR_OPEN,
    TD_BROWSE_EDITOR_SAVE,
    TD_BROWSE_EDITOR_ATTACH_MUSIC,
    TD_BROWSE_IMPORT_LEVEL,
} td_browse_purpose;

typedef struct td_app {
    td_app_state state;
    td_settings settings;
    double time; // wall-clock seconds since launch
    bool quit;
    bool paused;

    // level lists (paths scanned from disk)
    char levels[64][512];
    int n_levels;
    char user_levels[64][512];
    int n_user_levels;
    int sel_level; // index in levels[]

    // active runs
    td_play play;                 // platform mode (incl. editor playtests)
    struct td_nonstop *nonstop;   // allocated on demand
    struct td_editor *editor;    // allocated on demand

    // non-stop music chooser
    char nonstop_music_err[256];
    bool nonstop_retry; // set by the death-screen button, handled in update

    // modal file browser
    struct td_browser *browser;
    bool browser_open;
    td_browse_purpose browse_purpose;

    // generic modal dialog
    bool dialog_open;
    char dialog_title[96];
    char dialog_msg[512];
} td_app;

void td_app_init(td_app *app);
void td_app_update(td_app *app, double dt);
void td_app_draw(td_app *app);
void td_app_shutdown(td_app *app);

// helpers
void td_app_start_level(td_app *app, const char *path);
void td_app_start_nonstop(td_app *app, td_track *track); // takes track ownership
void td_app_open_browser(td_app *app, td_browse_purpose why, const char *start_dir,
                         const char *title);
void td_app_close_browser(td_app *app, bool accept);
void td_app_scan_levels(td_app *app);
void td_app_show_dialog(td_app *app, const char *title, const char *msg);

#endif // TD_APP_H

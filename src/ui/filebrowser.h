// ui/filebrowser.h — modal file picker (music, levels, saves)
#ifndef TD_FILEBROWSER_H
#define TD_FILEBROWSER_H

#include "raylib.h"

#define TD_BROWSER_MAX_ENTRIES 256

typedef struct td_browser {
    char cwd[1024];
    char title[64];
    // NULL-terminated list of lowercase extensions like ".wav"; entries are
    // all shown when exts == NULL (dirs are always shown)
    const char *const *exts;
    char names[TD_BROWSER_MAX_ENTRIES][256];
    char paths[TD_BROWSER_MAX_ENTRIES][1024];
    bool is_dir[TD_BROWSER_MAX_ENTRIES];
    int n;
    int sel;
    int scroll;
    bool loaded;
    char result[1024]; // chosen path; empty when cancelled
} td_browser;

// Opens a browser at start_dir (or the current directory when NULL).
void td_browser_open(td_browser *b, const char *start_dir, const char *title,
                     const char *const *exts);

// Immediate-mode update+draw in one call (keyboard + mouse). Returns true
// when the user accepted (b->result) or cancelled (b->result empty).
bool td_browser_ui(td_browser *b, int screen_w, int screen_h);

#endif // TD_FILEBROWSER_H

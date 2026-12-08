// ui/filebrowser.c — modal file picker: one immediate-mode call per frame
#include "ui/filebrowser.h"
#include "render/theme.h"

#include <dirent.h>
#include <stdio.h>
#include <string.h>
#include <sys/stat.h>
#include <unistd.h>

static bool has_allowed_ext(const char *name, const char *const *exts) {
    if (!exts) return true;
    const char *dot = strrchr(name, '.');
    if (!dot) return false;
    for (int i = 0; exts[i]; i++)
        if (strcmp(dot, exts[i]) == 0) return true;
    return false;
}

static void browser_reload(td_browser *b) {
    b->n = 0;
    b->sel = 0;
    b->scroll = 0;
    DIR *d = opendir(b->cwd);
    if (!d) return;
    struct dirent *e;
    while ((e = readdir(d)) != NULL) {
        if (b->n >= TD_BROWSER_MAX_ENTRIES) break;
        const char *name = e->d_name;
        if (name[0] == '.') continue; // hidden entries, "." and ".."
        char full[2048];
        snprintf(full, sizeof full, "%s/%s", b->cwd, name);
        struct stat st;
        if (stat(full, &st) != 0) continue;
        bool is_dir = S_ISDIR(st.st_mode);
        if (!is_dir && !has_allowed_ext(name, b->exts)) continue;
        snprintf(b->names[b->n], 256, "%s", name);
        snprintf(b->paths[b->n], 1024, "%s", full);
        b->is_dir[b->n] = is_dir;
        b->n++;
    }
    closedir(d);
    // selection sort: directories first, then alphabetical
    for (int i = 0; i < b->n - 1; i++) {
        int best = i;
        for (int j = i + 1; j < b->n; j++) {
            if (b->is_dir[j] != b->is_dir[best]) {
                if (b->is_dir[j]) best = j;
            } else if (strcmp(b->names[j], b->names[best]) < 0) {
                best = j;
            }
        }
        if (best != i) {
            char tn[256], tp[1024];
            bool td = b->is_dir[i];
            memcpy(tn, b->names[i], 256);
            memcpy(tp, b->paths[i], 1024);
            b->is_dir[i] = b->is_dir[best];
            memcpy(b->names[i], b->names[best], 256);
            memcpy(b->paths[i], b->paths[best], 1024);
            b->is_dir[best] = td;
            memcpy(b->names[best], tn, 256);
            memcpy(b->paths[best], tp, 1024);
        }
    }
}

void td_browser_open(td_browser *b, const char *start_dir, const char *title,
                     const char *const *exts) {
    memset(b, 0, sizeof *b);
    if (start_dir && start_dir[0])
        snprintf(b->cwd, sizeof b->cwd, "%s", start_dir);
    else if (!getcwd(b->cwd, sizeof b->cwd))
        snprintf(b->cwd, sizeof b->cwd, ".");
    snprintf(b->title, sizeof b->title, "%s", title ? title : "Open file");
    b->exts = exts;
}

static void go_up(td_browser *b) {
    char *slash = strrchr(b->cwd, '/');
    if (!slash || slash == b->cwd)
        snprintf(b->cwd, sizeof b->cwd, "/");
    else
        *slash = '\0';
}

bool td_browser_ui(td_browser *b, int screen_w, int screen_h) {
    if (!b->loaded) {
        browser_reload(b);
        b->loaded = true;
    }

    // --- keyboard ---
    if (IsKeyPressed(KEY_UP)) {
        b->sel--;
        if (b->sel < 0) b->sel = 0;
    }
    if (IsKeyPressed(KEY_DOWN)) {
        b->sel++;
        if (b->sel > b->n - 1) b->sel = b->n - 1;
    }
    if (IsKeyPressed(KEY_PAGE_UP)) {
        b->sel -= 8;
        if (b->sel < 0) b->sel = 0;
    }
    if (IsKeyPressed(KEY_PAGE_DOWN)) {
        b->sel += 8;
        if (b->sel > b->n - 1) b->sel = b->n - 1;
    }
    if (IsKeyPressed(KEY_BACKSPACE)) {
        go_up(b);
        browser_reload(b);
    }
    bool accept = IsKeyPressed(KEY_ENTER) || IsKeyPressed(KEY_KP_ENTER);
    bool cancel = IsKeyPressed(KEY_ESCAPE);

    // --- layout ---
    float panel_w = screen_w * 0.72f;
    if (panel_w > 900) panel_w = 900;
    float panel_h = screen_h * 0.8f;
    Rectangle panel = {screen_w / 2.0f - panel_w / 2, screen_h / 2.0f - panel_h / 2,
                       panel_w, panel_h};
    if (panel.x < 10) panel.x = 10;
    if (panel.y < 10) panel.y = 10;

    // dim behind
    DrawRectangle(0, 0, screen_w, screen_h, (Color){0, 0, 0, 160});
    td_draw_panel(panel);

    float row_h = 34;
    int rows = (int)((panel.height - 120) / row_h);
    if (rows < 1) rows = 1;
    if (b->n > 0) {
        if (b->sel < b->scroll) b->scroll = b->sel;
        if (b->sel > b->scroll + rows - 1) b->scroll = b->sel - rows + 1;
    }

    td_text(b->title, (int)(panel.x + 20), (int)(panel.y + 14), 24, TD_TEXT);
    // path line
    char pathline[1100];
    snprintf(pathline, sizeof pathline, "%s", b->cwd);
    int fs = 16;
    if (strlen(pathline) > 70) {
        snprintf(pathline, sizeof pathline, "...%s", b->cwd + strlen(b->cwd) - 67);
    }
    td_text(pathline, (int)(panel.x + 20), (int)(panel.y + 48), fs, TD_TEXT_DIM);

    // --- entries ---
    Rectangle list = {panel.x + 12, panel.y + 74, panel.width - 24, rows * row_h};
    Vector2 m = GetMousePosition();
    int clicked = -1;
    bool double_click = false;
    for (int i = 0; i < rows && b->scroll + i < b->n; i++) {
        int idx = b->scroll + i;
        Rectangle row = {list.x, list.y + i * row_h, list.width, row_h - 4};
        bool hover = CheckCollisionPointRec(m, row);
        if (hover && IsMouseButtonDown(MOUSE_LEFT_BUTTON) && b->sel != idx) {
            b->sel = idx;
        }
        if (hover && IsMouseButtonPressed(MOUSE_LEFT_BUTTON)) {
            clicked = idx;
            if (b->sel == idx) double_click = true; // second click = open
            b->sel = idx;
        }
        bool sel = (idx == b->sel);
        if (sel)
            DrawRectangleRec(row, TD_UI_HOVER);
        else if (hover)
            DrawRectangleRec(row, td_fade(TD_UI_HOVER, 0.5f));
        Color col = b->is_dir[idx] ? TD_CHECK : TD_TEXT;
        td_text(b->names[idx], (int)(row.x + 10), (int)(row.y + 6), 18, col);
    }

    // activate (keyboard Enter or double click)
    if (accept || clicked >= 0) {
        int pick = accept ? b->sel : clicked;
        if (pick >= 0 && pick < b->n) {
            if (b->is_dir[pick]) {
                size_t pl = strlen(b->paths[pick]) + 1;
                memmove(b->cwd, b->paths[pick], pl > sizeof b->cwd ? sizeof b->cwd : pl);
                browser_reload(b);
            } else if (accept || double_click) {
                size_t rl = strlen(b->paths[pick]) + 1;
                memmove(b->result, b->paths[pick], rl > sizeof b->result ? sizeof b->result : rl);
                b->loaded = false;
                return true;
            }
        }
    }

    // up + cancel buttons
    Rectangle up = {panel.x + 12, panel.y + panel.height - 44, 150, 32};
    if (td_button(up, "Up (Backspace)", false, NULL)) {
        go_up(b);
        browser_reload(b);
    }
    Rectangle cancel_r = {panel.x + panel.width - 160, panel.y + panel.height - 44,
                          148, 32};
    if (td_button(cancel_r, "Cancel (Esc)", false, NULL) || cancel) {
        b->result[0] = '\0';
        b->loaded = false;
        return true;
    }
    return false;
}

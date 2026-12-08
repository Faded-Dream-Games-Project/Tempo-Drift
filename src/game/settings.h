// game/settings.h — persisted settings, per-level bests and high scores
#ifndef TD_SETTINGS_H
#define TD_SETTINGS_H

#include <stdbool.h>
#include <stddef.h>

#define TD_RECENT_MUSIC 8

typedef struct {
    char level_name[65];
    char level_author[65];
    double best; // best progress fraction 0..1
} td_level_best;

typedef struct {
    float master_volume; // 0..1
    float music_volume;  // 0..1
    bool fullscreen;
    bool vsync;
    bool show_fps;
    double nonstop_best; // tiles
    td_level_best bests[128];
    int n_bests;
    char recent_music[TD_RECENT_MUSIC][1024];
    int n_recent;
} td_settings;

void td_settings_default(td_settings *s);
// Loads settings from the user config dir (creating defaults if absent).
void td_settings_load(td_settings *s);
// Persists settings; returns 0 on success.
int td_settings_save(const td_settings *s);
// Where the settings file lives (for display purposes).
const char *td_settings_path(void);

// Records a run result. `best` in 0..1. Returns true when it improved.
bool td_settings_record_level(td_settings *s, const char *name,
                               const char *author, double best);
bool td_settings_record_nonstop(td_settings *s, double tiles);
// Looks up the stored best (0 when unknown).
double td_settings_level_best(const td_settings *s, const char *name,
                              const char *author);
void td_settings_add_recent_music(td_settings *s, const char *path);

#endif // TD_SETTINGS_H

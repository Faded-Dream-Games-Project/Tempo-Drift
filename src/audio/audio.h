// audio/audio.h — device, music tracks and synthesized sound effects
#ifndef TD_AUDIO_H
#define TD_AUDIO_H

#include "core/sha256.h"
#include "core/td.h"
#include "raylib.h"

#include <stdbool.h>
#include <stddef.h>

typedef struct {
    bool valid;      // loaded successfully (hash + duration + analysis)
    bool playable;   // music stream exists (audio device ready)
    Music music;
    char path[1024];
    char title[129]; // derived from the file name (editable in the editor)
    char sha256[TD_SHA256_HEX];
    double duration; // seconds
    struct td_analysis *analysis; // may be NULL
} td_track;

typedef enum {
    TD_SFX_JUMP,
    TD_SFX_PAD,
    TD_SFX_DEATH,
    TD_SFX_CHECKPOINT,
    TD_SFX_FINISH,
    TD_SFX_CLICK,
    TD_SFX_WHOOSH,
    TD_SFX_COUNT
} td_sfx;

// Initializes the audio device and synthesizes sound effects. Returns false
// (and the game keeps running silent) if no audio device is available.
bool td_audio_init(void);
void td_audio_shutdown(void);
bool td_audio_ready(void);
void td_audio_set_volumes(float master, float music);

// Loads a track: hashes the file, decodes it for beat/energy analysis and
// opens a raylib music stream for playback. Returns false if the file cannot
// be read/decoded; err gets a human-readable reason.
bool td_track_load(td_track *t, const char *path, char *err, size_t errsz);
void td_track_unload(td_track *t);
bool td_track_play(td_track *t, double from_seconds);
void td_track_stop(td_track *t);
void td_track_pause(td_track *t, bool pause);
void td_track_update(td_track *t); // pump the stream each frame
double td_track_time(const td_track *t); // current playback time (seconds)

void td_sfx_play(td_sfx sfx);

#endif // TD_AUDIO_H

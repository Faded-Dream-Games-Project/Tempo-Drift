// audio/audio.c — device, tracks, synthesized SFX
#include "audio/audio.h"
#include "audio/analysis.h"
#include "audio/decode.h"
#include "core/log.h"

#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static bool g_ready = false;
static Sound g_sfx[TD_SFX_COUNT];
static float g_master_volume = 1.0f;
static float g_music_volume = 0.8f;

// --- tiny synthesizer --------------------------------------------------------

#define SFX_RATE 44100

typedef struct {
    float *samples;
    int count;
} sfxbuf;

static sfxbuf sfx_new(double seconds) {
    sfxbuf b = {0};
    b.count = (int)(seconds * SFX_RATE);
    b.samples = calloc((size_t)(b.count > 0 ? b.count : 1), sizeof(float));
    return b;
}

static void tone(sfxbuf *b, double t0, double dur, float f0, float f1,
                 float amp, bool square) {
    int start = (int)(t0 * SFX_RATE);
    int n = (int)(dur * SFX_RATE);
    for (int i = 0; i < n; i++) {
        int idx = start + i;
        if (idx < 0 || idx >= b->count) break;
        double t = (double)i / SFX_RATE;
        double frac = (double)i / n;
        double f = f0 + (f1 - f0) * frac;
        double phase = 2 * 3.141592653589793 * f * t;
        double s = square ? (fmod(phase / (2 * 3.141592653589793), 1.0) < 0.5 ? 1.0 : -1.0)
                          : sin(phase);
        double env = (1.0 - frac) * (1.0 - frac); // decay
        b->samples[idx] += (float)(s * env * amp);
    }
}

static void noise(sfxbuf *b, double t0, double dur, float amp) {
    static unsigned rng = 0x9e3779b9u; // fixed seed: identical every run
    int start = (int)(t0 * SFX_RATE);
    int n = (int)(dur * SFX_RATE);
    for (int i = 0; i < n; i++) {
        int idx = start + i;
        if (idx < 0 || idx >= b->count) break;
        rng = rng * 1664525u + 1013904223u;
        double frac = (double)i / n;
        double env = sin(3.141592653589793 * frac); // fade in+out
        b->samples[idx] += (float)(((double)(int32_t)rng / 2147483648.0) * env * amp);
    }
}

static Sound sfx_to_sound(const sfxbuf *b) {
    Wave w = {0};
    w.frameCount = (unsigned int)b->count;
    w.sampleRate = SFX_RATE;
    w.sampleSize = 32;
    w.channels = 1;
    w.data = b->samples;
    return LoadSoundFromWave(w); // copies the data internally
}

static void synth_all(void) {
    struct { td_sfx id; sfxbuf b; } defs[TD_SFX_COUNT] = {0};
    for (int i = 0; i < TD_SFX_COUNT; i++) defs[i].id = (td_sfx)i;

    defs[TD_SFX_JUMP].b = sfx_new(0.09);
    tone(&defs[TD_SFX_JUMP].b, 0, 0.09, 680, 240, 0.35f, false);

    defs[TD_SFX_PAD].b = sfx_new(0.18);
    tone(&defs[TD_SFX_PAD].b, 0, 0.18, 260, 940, 0.4f, false);

    defs[TD_SFX_DEATH].b = sfx_new(0.35);
    tone(&defs[TD_SFX_DEATH].b, 0, 0.35, 500, 70, 0.45f, true);
    noise(&defs[TD_SFX_DEATH].b, 0, 0.12, 0.3f);

    defs[TD_SFX_CHECKPOINT].b = sfx_new(0.15);
    tone(&defs[TD_SFX_CHECKPOINT].b, 0.0, 0.07, 660, 660, 0.3f, false);
    tone(&defs[TD_SFX_CHECKPOINT].b, 0.07, 0.08, 990, 990, 0.3f, false);

    defs[TD_SFX_FINISH].b = sfx_new(0.4);
    tone(&defs[TD_SFX_FINISH].b, 0.00, 0.1, 523, 523, 0.32f, false);
    tone(&defs[TD_SFX_FINISH].b, 0.10, 0.1, 659, 659, 0.32f, false);
    tone(&defs[TD_SFX_FINISH].b, 0.20, 0.1, 784, 784, 0.32f, false);
    tone(&defs[TD_SFX_FINISH].b, 0.30, 0.1, 1047, 1047, 0.32f, false);

    defs[TD_SFX_CLICK].b = sfx_new(0.03);
    tone(&defs[TD_SFX_CLICK].b, 0, 0.03, 1150, 1150, 0.22f, false);

    defs[TD_SFX_WHOOSH].b = sfx_new(0.16);
    noise(&defs[TD_SFX_WHOOSH].b, 0, 0.16, 0.25f);

    for (int i = 0; i < TD_SFX_COUNT; i++) {
        if (!IsAudioDeviceReady()) break;
        g_sfx[i] = sfx_to_sound(&defs[i].b);
        free(defs[i].b.samples);
    }
}

// --- device ------------------------------------------------------------

bool td_audio_init(void) {
    if (g_ready) return true;
    InitAudioDevice();
    if (!IsAudioDeviceReady()) {
        TD_WARN("no audio device available; running silent");
        return false;
    }
    SetMasterVolume(g_master_volume);
    synth_all();
    g_ready = true;
    return true;
}

void td_audio_shutdown(void) {
    if (!g_ready) return;
    for (int i = 0; i < TD_SFX_COUNT; i++)
        if (g_sfx[i].frameCount > 0) UnloadSound(g_sfx[i]);
    CloseAudioDevice();
    g_ready = false;
}

bool td_audio_ready(void) { return g_ready && IsAudioDeviceReady(); }

void td_audio_set_volumes(float master, float music) {
    g_master_volume = master < 0 ? 0 : (master > 1 ? 1 : master);
    g_music_volume = music < 0 ? 0 : (music > 1 ? 1 : music);
    if (g_ready) SetMasterVolume(g_master_volume);
}

// --- tracks ---------------------------------------------------------------

static void derive_title(char *dst, size_t dstsz, const char *path) {
    const char *base = strrchr(path, '/');
#ifdef _WIN32
    const char *bs = strrchr(path, '\\');
    if (bs && (!base || bs > base)) base = bs;
#endif
    base = base ? base + 1 : path;
    snprintf(dst, dstsz, "%s", base);
    char *dot = strrchr(dst, '.');
    if (dot && dot != dst) *dot = '\0';
}

bool td_track_load(td_track *t, const char *path, char *err, size_t errsz) {
    memset(t, 0, sizeof *t);
    if (err && errsz) err[0] = '\0';
    if (strlen(path) >= sizeof t->path) {
        snprintf(err, errsz, "path too long");
        return false;
    }
    snprintf(t->path, sizeof t->path, "%s", path);
    derive_title(t->title, sizeof t->title, path);

    // hash the file
    FILE *f = fopen(path, "rb");
    if (!f) {
        snprintf(err, errsz, "cannot open '%s'", path);
        return false;
    }
    char buf[64 * 1024];
    size_t n;
    td_sha256_stream_init();
    while ((n = fread(buf, 1, sizeof buf, f)) > 0) {
        if (!td_sha256_stream_update(buf, n)) {
            fclose(f);
            snprintf(err, errsz, "out of memory");
            return false;
        }
    }
    fclose(f);
    td_sha256_stream_final(t->sha256);

    // decode + analyze (PCM is freed right after; only compact data remains)
    td_pcm pcm;
    char derr[256];
    if (!td_decode_file(path, &pcm, derr, sizeof derr)) {
        snprintf(err, errsz, "%s", derr);
        return false;
    }
    t->duration = pcm.duration;
    t->analysis = td_analyze(pcm.mono, pcm.frames, pcm.rate);
    free(pcm.mono);

    // open the playback stream (requires an audio device)
    if (td_audio_ready()) {
        t->music = LoadMusicStream(path);
        t->playable = t->music.frameCount > 0;
        if (t->playable) {
            SetMusicVolume(t->music, g_music_volume);
        } else {
            TD_WARN("LoadMusicStream failed for '%s' (playing without music)",
                    path);
        }
    }
    t->valid = true;
    return true;
}

void td_track_unload(td_track *t) {
    if (!t) return;
    if (t->playable) UnloadMusicStream(t->music);
    td_analysis_free(t->analysis);
    memset(t, 0, sizeof *t);
}

bool td_track_play(td_track *t, double from_seconds) {
    if (!t || !t->playable) return false;
    if (from_seconds > 0.0 && from_seconds < t->duration)
        SeekMusicStream(t->music, (float)from_seconds);
    PlayMusicStream(t->music);
    UpdateMusicStream(t->music);
    return true;
}

void td_track_stop(td_track *t) {
    if (t && t->playable) StopMusicStream(t->music);
}

void td_track_pause(td_track *t, bool pause) {
    if (!t || !t->playable) return;
    if (pause) PauseMusicStream(t->music);
    else ResumeMusicStream(t->music);
}

void td_track_update(td_track *t) {
    if (t && t->playable && IsMusicStreamPlaying(t->music))
        UpdateMusicStream(t->music);
}

double td_track_time(const td_track *t) {
    if (!t || !t->playable) return 0.0;
    return (double)GetMusicTimePlayed(t->music);
}

void td_sfx_play(td_sfx sfx) {
    if (!g_ready || sfx < 0 || sfx >= TD_SFX_COUNT) return;
    if (g_sfx[sfx].frameCount == 0) return;
    PlaySound(g_sfx[sfx]);
}

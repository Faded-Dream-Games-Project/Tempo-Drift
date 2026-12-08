// audio/decode.c — decode-only wrapper around public-domain decoders
// (dr_wav, dr_mp3, dr_flac, stb_vorbis). By default only DECLARATIONS are
// used: the vendored raylib build embeds the same implementations (built
// with -DSUPPORT_FILEFORMAT_FLAC) and provides the symbols at link time.
// When linking a system raylib that lacks dr_flac, the Makefile defines
// TD_OWN_DRFLAC so this file compiles its own dr_flac copy.
#ifdef TD_OWN_DRFLAC
#define DR_FLAC_IMPLEMENTATION
#endif
#include "dr_flac.h"
#include "dr_mp3.h"
#include "dr_wav.h"
#define STB_VORBIS_HEADER_ONLY
#include "stb_vorbis.c"
#include "decode.h"
#include "core/log.h"

#include <ctype.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define DECODE_MAX_SECONDS 600.0

static unsigned char *read_file_all(const char *path, size_t *out_len,
                                    size_t cap, char *err, size_t errsz) {
    FILE *f = fopen(path, "rb");
    if (!f) {
        snprintf(err, errsz, "cannot open '%s'", path);
        return NULL;
    }
    if (fseek(f, 0, SEEK_END) != 0) {
        fclose(f);
        snprintf(err, errsz, "cannot seek '%s'", path);
        return NULL;
    }
    long sz = ftell(f);
    if (sz < 0 || (unsigned long)sz > cap) {
        fclose(f);
        snprintf(err, errsz, "file too large (limit %zu bytes)", cap);
        return NULL;
    }
    rewind(f);
    unsigned char *data = malloc((size_t)sz ? (size_t)sz : 1);
    if (!data) {
        fclose(f);
        snprintf(err, errsz, "out of memory");
        return NULL;
    }
    size_t got = fread(data, 1, (size_t)sz, f);
    fclose(f);
    if (got != (size_t)sz) {
        free(data);
        snprintf(err, errsz, "short read on '%s'", path);
        return NULL;
    }
    *out_len = got;
    return data;
}

static bool ends_with(const char *s, const char *suffix) {
    size_t ls = strlen(s), lx = strlen(suffix);
    if (ls < lx) return false;
    for (size_t i = 0; i < lx; i++)
        if (tolower((unsigned char)s[ls - lx + i]) != (unsigned char)tolower((unsigned char)suffix[i]))
            return false;
    return true;
}

static bool try_wav(const unsigned char *data, size_t len, td_pcm *out) {
    drwav wav;
    if (!drwav_init_memory(&wav, data, len, NULL)) return false;
    unsigned frames_cap = (unsigned)(wav.sampleRate * DECODE_MAX_SECONDS);
    unsigned total = (unsigned)wav.totalPCMFrameCount;
    unsigned frames = total < frames_cap ? total : frames_cap;
    float *stereo = malloc((size_t)frames * wav.channels * sizeof(float));
    float *mono = malloc((size_t)frames * sizeof(float));
    if (!stereo || !mono) {
        free(stereo);
        free(mono);
        drwav_uninit(&wav);
        return false;
    }
    drwav_uint64 got = drwav_read_pcm_frames_f32(&wav, frames, stereo);
    for (drwav_uint64 i = 0; i < got; i++) {
        float sum = 0;
        for (unsigned c = 0; c < wav.channels; c++) sum += stereo[i * wav.channels + c];
        mono[i] = sum / (float)wav.channels;
    }
    free(stereo);
    drwav_uninit(&wav);
    out->mono = mono;
    out->frames = (int)got;
    out->rate = (int)wav.sampleRate;
    out->channels = (int)wav.channels;
    out->duration = got > 0 ? (double)got / wav.sampleRate : 0;
    return got > 0;
}

static bool try_flac(const unsigned char *data, size_t len, td_pcm *out) {
    drflac *flac = drflac_open_memory(data, len, NULL);
    if (!flac) return false;
    unsigned frames_cap = (unsigned)(flac->sampleRate * DECODE_MAX_SECONDS);
    unsigned total = (unsigned)flac->totalPCMFrameCount;
    unsigned frames = total < frames_cap ? total : frames_cap;
    float *stereo = malloc((size_t)frames * flac->channels * sizeof(float));
    float *mono = malloc((size_t)frames * sizeof(float));
    if (!stereo || !mono) {
        free(stereo);
        free(mono);
        drflac_close(flac);
        return false;
    }
    drflac_uint64 got = drflac_read_pcm_frames_f32(flac, frames, stereo);
    for (drflac_uint64 i = 0; i < got; i++) {
        float sum = 0;
        for (unsigned c = 0; c < flac->channels; c++) sum += stereo[i * flac->channels + c];
        mono[i] = sum / (float)flac->channels;
    }
    free(stereo);
    drflac_close(flac);
    out->mono = mono;
    out->frames = (int)got;
    out->rate = (int)flac->sampleRate;
    out->channels = (int)flac->channels;
    out->duration = got > 0 ? (double)got / flac->sampleRate : 0;
    return got > 0;
}

static bool try_mp3(const unsigned char *data, size_t len, td_pcm *out) {
    drmp3 mp3;
    if (!drmp3_init_memory(&mp3, data, len, NULL)) return false;
    drmp3_uint32 frames_cap = (drmp3_uint32)(mp3.sampleRate * DECODE_MAX_SECONDS);
    float *inter = malloc((size_t)frames_cap * mp3.channels * sizeof(float));
    float *mono = malloc((size_t)frames_cap * sizeof(float));
    if (!inter || !mono) {
        free(inter);
        free(mono);
        drmp3_uninit(&mp3);
        return false;
    }
    drmp3_uint64 got = drmp3_read_pcm_frames_f32(&mp3, frames_cap, inter);
    drmp3_uninit(&mp3);
    if (got == 0) {
        free(inter);
        free(mono);
        return false;
    }
    for (drmp3_uint64 i = 0; i < got; i++) {
        float sum = 0;
        for (unsigned c = 0; c < mp3.channels; c++) sum += inter[i * mp3.channels + c];
        mono[i] = sum / (float)mp3.channels;
    }
    free(inter);
    out->mono = mono;
    out->frames = (int)got;
    out->rate = (int)mp3.sampleRate;
    out->channels = (int)mp3.channels;
    out->duration = (double)got / mp3.sampleRate;
    return true;
}

static bool try_ogg(const unsigned char *data, size_t len, td_pcm *out) {
    int err = 0;
    stb_vorbis *v = stb_vorbis_open_memory(data, (int)len, &err, NULL);
    if (!v) return false;
    stb_vorbis_info info = stb_vorbis_get_info(v);
    float **output = NULL;
    int frames_cap = (int)(info.sample_rate * DECODE_MAX_SECONDS);
    // collect channel-interleaved packets into a growing buffer
    size_t cap = 1 << 16, n = 0;
    float *mono = malloc(cap * sizeof(float));
    if (!mono) {
        stb_vorbis_close(v);
        return false;
    }
    int channels = info.channels;
    int samples;
    while ((samples = stb_vorbis_get_frame_float(v, &channels, &output)) > 0) {
        for (int i = 0; i < samples && (int)n < frames_cap; i++) {
            if (n + 1 > cap) {
                cap *= 2;
                float *re = realloc(mono, cap * sizeof(float));
                if (!re) {
                    free(mono);
                    stb_vorbis_close(v);
                    return false;
                }
                mono = re;
            }
            float sum = 0;
            for (int c = 0; c < channels; c++) sum += output[c][i];
            mono[n++] = sum / (float)channels;
        }
        if ((int)n >= frames_cap) break;
    }
    stb_vorbis_close(v);
    if (n == 0) {
        free(mono);
        return false;
    }
    out->mono = mono;
    out->frames = (int)n;
    out->rate = info.sample_rate;
    out->channels = channels;
    out->duration = (double)n / info.sample_rate;
    return true;
}

bool td_decode_file(const char *path, td_pcm *out, char *err, size_t errsz) {
    memset(out, 0, sizeof *out);
    if (err && errsz) err[0] = '\0';
    size_t len = 0;
    unsigned char *data = read_file_all(path, &len, 300u * 1024u * 1024u, err, errsz);
    if (!data) return false;

    // content sniffing first, extension as tiebreaker/fallback
    bool is_wav = len > 12 && memcmp(data, "RIFF", 4) == 0 &&
                  memcmp(data + 8, "WAVE", 4) == 0;
    bool is_ogg = len > 4 && memcmp(data, "OggS", 4) == 0;
    bool is_flac = len > 4 && memcmp(data, "fLaC", 4) == 0;
    bool is_mp3 = len > 3 && (memcmp(data, "ID3", 3) == 0 ||
                              (data[0] == 0xFF && (data[1] & 0xE0) == 0xE0));
    if (!is_wav && !is_ogg && !is_flac && !is_mp3) {
        // fall back to extension
        if (ends_with(path, ".wav")) is_wav = true;
        else if (ends_with(path, ".ogg")) is_ogg = true;
        else if (ends_with(path, ".flac")) is_flac = true;
        else if (ends_with(path, ".mp3")) is_mp3 = true;
    }

    bool ok = false;
    if (is_wav) ok = try_wav(data, len, out);
    if (!ok && is_flac) ok = try_flac(data, len, out);
    if (!ok && is_ogg) ok = try_ogg(data, len, out);
    if (!ok && is_mp3) ok = try_mp3(data, len, out);
    // last resort: try everything (handles mislabeled files)
    if (!ok) ok = try_wav(data, len, out);
    if (!ok) ok = try_flac(data, len, out);
    if (!ok) ok = try_ogg(data, len, out);
    if (!ok) ok = try_mp3(data, len, out);

    free(data);
    if (!ok) {
        snprintf(err, errsz,
                 "'%s' is not a supported audio file (MP3, OGG, WAV, FLAC)", path);
        return false;
    }
    return true;
}

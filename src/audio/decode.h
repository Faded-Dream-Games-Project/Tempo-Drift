// audio/decode.h — decode MP3/OGG/WAV/FLAC files to mono f32 PCM for analysis
#ifndef TD_DECODE_H
#define TD_DECODE_H

#include <stdbool.h>
#include <stddef.h>

typedef struct {
    float *mono;   // mono mixdown (caller frees with free())
    int frames;    // number of mono samples
    int rate;      // sample rate (Hz)
    int channels;  // channel count of the source
    double duration; // seconds
} td_pcm;

// Decodes a local audio file. Format is auto-detected by content (falling
// back to extension). Decoding is capped at 10 minutes; longer files are
// truncated (analysis only). Returns false with a message in err on failure.
bool td_decode_file(const char *path, td_pcm *out, char *err, size_t errsz);

#endif // TD_DECODE_H

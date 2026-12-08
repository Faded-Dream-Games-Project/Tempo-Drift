// audio/analysis.h — waveform, beat and energy analysis of decoded audio
//
// Input is a mono float PCM buffer (any sample rate). Output:
//   - waveform min/max peak pairs per fixed 10 ms bucket (for the editor)
//   - onset/beat times in seconds (simple energy-flux detection)
//   - energy envelope per bucket, normalized 0..1 (drives Non-Stop density)
//
// The algorithm is intentionally simple and documented; it is not a full
// tempo estimator. See docs/ARCHITECTURE.md for the exact method.
#ifndef TD_ANALYSIS_H
#define TD_ANALYSIS_H

#include <stdbool.h>
#include <stddef.h>

typedef struct td_analysis {
    // waveform, n_buckets buckets of 10 ms
    float *peak_min, *peak_max; // interleaved per bucket
    int n_buckets;
    float bucket_seconds;
    // energy per bucket (RMS, normalized so the loudest bucket is 1.0)
    float *energy;
    // detected onsets/beat times in seconds, ascending
    double *beats;
    int n_beats;
    double duration; // seconds
} td_analysis;

td_analysis *td_analyze(const float *mono, int sample_count, int sample_rate);
void td_analysis_free(td_analysis *a);

// Mean normalized energy in [t0, t1) seconds (clamped to the analysis).
// Returns 0 when no data is available.
float td_analysis_energy_at(const td_analysis *a, double t);

// Index of the first beat at or after `t`, or -1 if none.
int td_analysis_beat_after(const td_analysis *a, double t, double *out_time);

#endif // TD_ANALYSIS_H

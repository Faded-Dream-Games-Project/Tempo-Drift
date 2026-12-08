// audio/analysis.c — waveform/beat/energy analysis
//
// Method (kept deliberately simple, works on any track):
//   1. The signal is chopped into hops of `HOP` samples (2048 @ 44.1 kHz,
//      scaled for other rates) at 50% overlap windows of 2*HOP.
//   2. For each window we compute the mean square (energy). The "flux" is
//      the positive difference of consecutive window energies.
//   3. A hop is an onset candidate when its flux is a local maximum
//      (+-2 hops) and above (local average flux * 1.5 + 0.02).
//   4. Two onsets closer than 120 ms are merged (keeps one kick per beat).
// Nothing here assumes a BPM grid, 4/4, or any genre.
#include "audio/analysis.h"
#include "core/log.h"

#include <math.h>
#include <stdlib.h>
#include <string.h>

td_analysis *td_analyze(const float *mono, int sample_count, int sample_rate) {
    if (!mono || sample_count <= 0 || sample_rate <= 0) return NULL;

    td_analysis *a = calloc(1, sizeof *a);
    if (!a) return NULL;
    a->duration = (double)sample_count / (double)sample_rate;
    a->bucket_seconds = 0.01f; // 10 ms buckets

    // --- waveform + energy buckets -------------------------------------
    int nb = (int)(a->duration / a->bucket_seconds) + 1;
    a->n_buckets = nb;
    a->peak_min = calloc((size_t)nb, sizeof *a->peak_min);
    a->peak_max = calloc((size_t)nb, sizeof *a->peak_max);
    a->energy = calloc((size_t)nb, sizeof *a->energy);
    if (!a->peak_min || !a->peak_max || !a->energy) goto fail;

    {
        double samples_per_bucket = a->bucket_seconds * sample_rate;
        int b = 0;
        for (int i = 0; i < sample_count; i++) {
            while ((double)i >= (double)(b + 1) * samples_per_bucket && b < nb - 1)
                b++;
            float s = mono[i];
            if (s < a->peak_min[b]) a->peak_min[b] = s;
            if (s > a->peak_max[b]) a->peak_max[b] = s;
            a->energy[b] += s * s;
        }
        for (int i = 0; i < nb; i++) {
            double n = samples_per_bucket;
            if (i == nb - 1) {
                int rem = sample_count - (int)((double)(nb - 1) * samples_per_bucket);
                if (rem > 0) n = rem;
            }
            if (n < 1) n = 1;
            a->energy[i] = (float)sqrt(a->energy[i] / n); // RMS
        }
        // normalize energy to the loudest bucket
        float max_e = 0;
        for (int i = 0; i < nb; i++)
            if (a->energy[i] > max_e) max_e = a->energy[i];
        if (max_e > 0)
            for (int i = 0; i < nb; i++) a->energy[i] /= max_e;
    }

    // --- onset detection -------------------------------------------------
    {
        int hop = (int)(2048.0 * sample_rate / 44100.0);
        if (hop < 256) hop = 256;
        int win = hop * 2;
        int n_hops = sample_count / hop;
        if (n_hops < 8) return a; // too short for anything meaningful

        double *e = calloc((size_t)n_hops, sizeof *e);
        double *flux = calloc((size_t)n_hops, sizeof *flux);
        if (!e || !flux) {
            free(e);
            free(flux);
            goto fail;
        }
        for (int h = 0; h < n_hops; h++) {
            int start = h * hop;
            int end = start + win < sample_count ? start + win : sample_count;
            double sum = 0;
            for (int i = start; i < end; i++) sum += (double)mono[i] * mono[i];
            e[h] = sum / (double)(end - start + 1);
        }
        for (int h = 1; h < n_hops; h++)
            flux[h] = e[h] - e[h - 1] > 0 ? e[h] - e[h - 1] : 0;

        double hop_t = (double)hop / (double)sample_rate;
        int cap_beats = n_hops;
        double *beats = calloc((size_t)cap_beats, sizeof *beats);
        if (!beats) {
            free(e);
            free(flux);
            goto fail;
        }
        int n_beats = 0;
        double last_t = -10;
        for (int h = 2; h < n_hops - 2; h++) {
            if (flux[h] <= 0) continue;
            // local maximum over +-2 hops
            if (flux[h] < flux[h - 1] || flux[h] < flux[h - 2]) continue;
            if (flux[h] < flux[h + 1] || flux[h] < flux[h + 2]) continue;
            // adaptive threshold: mean flux over +-0.5 s
            int span = (int)(0.5 / hop_t);
            int lo = h - span < 0 ? 0 : h - span;
            int hi = h + span < n_hops ? h + span : n_hops - 1;
            double mean = 0;
            for (int i = lo; i <= hi; i++) mean += flux[i];
            mean /= (double)(hi - lo + 1);
            double thresh = mean * 1.5 + 0.02;
            if (flux[h] < thresh) continue;
            double t = (double)h * hop_t + 1.5 * hop_t; // window center
            if (t - last_t < 0.12) continue; // merge close onsets
            if (n_beats < cap_beats) beats[n_beats++] = t;
            last_t = t;
        }
        free(e);
        free(flux);
        a->beats = beats;
        a->n_beats = n_beats;
    }
    return a;

fail:
    td_analysis_free(a);
    return NULL;
}

void td_analysis_free(td_analysis *a) {
    if (!a) return;
    free(a->peak_min);
    free(a->peak_max);
    free(a->energy);
    free(a->beats);
    free(a);
}

float td_analysis_energy_at(const td_analysis *a, double t) {
    if (!a || !a->energy || a->n_buckets <= 0) return 0;
    int b = (int)(t / a->bucket_seconds);
    if (b < 0) b = 0;
    if (b >= a->n_buckets) b = a->n_buckets - 1;
    return a->energy[b];
}

int td_analysis_beat_after(const td_analysis *a, double t, double *out_time) {
    if (!a || !a->beats) return -1;
    // linear scan is fine: used sparsely by the generator
    for (int i = 0; i < a->n_beats; i++) {
        if (a->beats[i] >= t) {
            if (out_time) *out_time = a->beats[i];
            return i;
        }
    }
    return -1;
}
